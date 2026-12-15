"""Discord bot that hands out play keys to members with the alpha tester role.

/playkey  - gives the caller a play key (only visible to them). Members without
            the role are refused. Each Discord user gets one key; asking again
            shows the same key. Keys are tagged in play_keys.notes as
            "discord:<user id> (<name>)" so they can be found in the dashboard.

/invite   - gives the caller one single-use Discord invite link for a +1 (only
            visible to them). One invite per member, ever; asking again shows the
            link while it is still unused, otherwise says it was already used.
            The invitee makes their own key with /playkey once they have the role.

Configuration comes from keybot.ini next to this file (see keybot.example.ini).
"""

import configparser
import secrets
import sqlite3
import string
import time
from pathlib import Path

import discord
import pymysql
from discord import app_commands

CONFIG_PATH = Path(__file__).with_name("keybot.ini")
INVITES_DB = Path(__file__).with_name("invites.sqlite3")
KEY_ALPHABET = string.ascii_uppercase + string.digits

config = configparser.ConfigParser()
if not config.read(CONFIG_PATH):
    raise SystemExit(f"Missing config file: {CONFIG_PATH} (copy keybot.example.ini)")

BOT_TOKEN = config["discord"]["token"]
GUILD_ID = int(config["discord"]["guild_id"])
ROLE_NAME = config["discord"].get("role_name", "Alpha tester")
KEY_USES = config["keys"].getint("key_uses", 1)

# +1 invites: channel the invite points at, how long it stays valid, who may use /invite.
INVITE_CHANNEL_ID = config["invites"].getint("channel_id", 0) if config.has_section("invites") else 0
INVITE_MAX_AGE = (config["invites"].getint("max_age_hours", 168) if config.has_section("invites") else 168) * 3600
INVITE_NEEDS_ROLE = config["invites"].getboolean("require_role", True) if config.has_section("invites") else True


def db_connect():
    db = config["mysql"]
    return pymysql.connect(
        host=db["host"],
        port=db.getint("port", 3306),
        user=db["username"],
        password=db["password"],
        database=db["database"],
        autocommit=True,
    )


def make_key() -> str:
    # Same AAAA-AAAA-AAAA-AAAA format as the account manager (CHAR(19) column).
    return "-".join("".join(secrets.choice(KEY_ALPHABET) for _ in range(4)) for _ in range(4))


def get_or_create_key(user: discord.abc.User) -> tuple[str, bool]:
    """Return (key, created). Reuses the key already issued to this Discord user."""
    tag = f"discord:{user.id}"
    conn = db_connect()
    try:
        with conn.cursor() as cur:
            cur.execute(
                "SELECT key_string FROM play_keys WHERE notes LIKE %s ORDER BY id LIMIT 1",
                (tag + " %",),
            )
            row = cur.fetchone()
            if row:
                return row[0], False

            for _ in range(10):  # retry on the (very unlikely) duplicate key
                key = make_key()
                try:
                    cur.execute(
                        "INSERT INTO play_keys (key_string, key_uses, active, notes) VALUES (%s, %s, 1, %s)",
                        (key, KEY_USES, f"{tag} ({user.name})"),
                    )
                    return key, True
                except pymysql.err.IntegrityError:
                    continue
            raise RuntimeError("Could not generate a unique key")
    finally:
        conn.close()


def has_role(member: discord.Member) -> bool:
    wanted = ROLE_NAME.casefold()
    return any(role.name.casefold() == wanted for role in member.roles)


def invites_db() -> sqlite3.Connection:
    conn = sqlite3.connect(INVITES_DB)
    conn.execute(
        "CREATE TABLE IF NOT EXISTS invites ("
        "user_id INTEGER PRIMARY KEY, user_name TEXT, code TEXT, created_at INTEGER)"
    )
    return conn


def reserve_invite(user: discord.abc.User) -> tuple[bool, str | None]:
    """Claim this user's single invite slot. Returns (claimed, existing_code)."""
    conn = invites_db()
    try:
        try:
            with conn:
                conn.execute(
                    "INSERT INTO invites (user_id, user_name, code, created_at) VALUES (?, ?, NULL, ?)",
                    (user.id, user.name, int(time.time())),
                )
            return True, None
        except sqlite3.IntegrityError:
            row = conn.execute("SELECT code FROM invites WHERE user_id = ?", (user.id,)).fetchone()
            return False, row[0] if row else None
    finally:
        conn.close()


def store_invite_code(user_id: int, code: str | None) -> None:
    conn = invites_db()
    try:
        with conn:
            if code is None:  # creation failed: free the slot again
                conn.execute("DELETE FROM invites WHERE user_id = ? AND code IS NULL", (user_id,))
            else:
                conn.execute("UPDATE invites SET code = ? WHERE user_id = ?", (code, user_id))
    finally:
        conn.close()


intents = discord.Intents.default()
client = discord.Client(intents=intents)
tree = app_commands.CommandTree(client)
guild = discord.Object(id=GUILD_ID)


@tree.command(name="playkey", description="Get your play key for the alpha", guild=guild)
async def playkey(interaction: discord.Interaction):
    member = interaction.user
    if not isinstance(member, discord.Member) or not has_role(member):
        await interaction.response.send_message(
            f"You need the **{ROLE_NAME}** role to get a play key.", ephemeral=True
        )
        return

    await interaction.response.defer(ephemeral=True, thinking=True)
    try:
        key, created = await client.loop.run_in_executor(None, get_or_create_key, member)
    except Exception as e:  # noqa: BLE001 - report DB trouble to the user and log it
        print(f"[keybot] failed for {member} ({member.id}): {e!r}")
        await interaction.followup.send("Something went wrong getting your key. Ask an admin.", ephemeral=True)
        return

    intro = "Here is your play key:" if created else "You already have a play key:"
    await interaction.followup.send(f"{intro} `{key}`\nDon't share it with anyone.", ephemeral=True)
    print(f"[keybot] {'issued' if created else 're-sent'} key to {member} ({member.id})")


@tree.command(name="invite", description="Invite one friend (+1) to this Discord", guild=guild)
async def invite(interaction: discord.Interaction):
    member = interaction.user
    if INVITE_NEEDS_ROLE and (not isinstance(member, discord.Member) or not has_role(member)):
        await interaction.response.send_message(
            f"You need the **{ROLE_NAME}** role to invite a +1.", ephemeral=True
        )
        return

    channel = client.get_channel(INVITE_CHANNEL_ID) if INVITE_CHANNEL_ID else None
    if channel is None:
        await interaction.response.send_message("Invites are not set up yet. Ask an admin.", ephemeral=True)
        return

    await interaction.response.defer(ephemeral=True, thinking=True)
    claimed, old_code = await client.loop.run_in_executor(None, reserve_invite, member)

    if not claimed:
        # Show the old link if it still works, otherwise the +1 has been spent.
        if old_code:
            try:
                live = {i.code for i in await interaction.guild.invites()}
            except discord.HTTPException:  # missing Manage Server: cannot check
                live = None
            if live is None or old_code in live:
                await interaction.followup.send(
                    f"You already made your +1 invite: https://discord.gg/{old_code}\n"
                    "(If it was already used or has expired, you can't make another.)",
                    ephemeral=True,
                )
                return
        await interaction.followup.send(
            "You already used your +1 invite. Each member gets one.", ephemeral=True
        )
        return

    try:
        inv = await channel.create_invite(
            max_uses=1,
            max_age=INVITE_MAX_AGE,
            unique=True,
            reason=f"+1 invite from {member} ({member.id})",
        )
    except Exception as e:  # noqa: BLE001
        await client.loop.run_in_executor(None, store_invite_code, member.id, None)
        print(f"[keybot] invite failed for {member} ({member.id}): {e!r}")
        await interaction.followup.send("Couldn't create the invite. Ask an admin.", ephemeral=True)
        return

    await client.loop.run_in_executor(None, store_invite_code, member.id, inv.code)
    days = INVITE_MAX_AGE // 86400
    expiry = f"It expires in {days} day(s)" if INVITE_MAX_AGE else "It does not expire"
    await interaction.followup.send(
        f"Here is your +1 invite (works once): {inv.url}\n{expiry}. "
        f"Your friend will need to ask for the **{ROLE_NAME}** role, then use `/playkey` to make their own key.",
        ephemeral=True,
    )
    print(f"[keybot] +1 invite {inv.code} created by {member} ({member.id})")


@client.event
async def on_ready():
    await tree.sync(guild=guild)
    print(f"[keybot] logged in as {client.user}, /playkey and /invite synced to guild {GUILD_ID}")


client.run(BOT_TOKEN)
