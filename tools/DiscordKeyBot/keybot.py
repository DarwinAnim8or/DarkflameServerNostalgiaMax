"""Discord bot that hands out play keys to members with the alpha tester role.

/playkey  - gives the caller a play key (only visible to them). Members without
            the role are refused. Each Discord user gets one key; asking again
            shows the same key. Keys are tagged in play_keys.notes as
            "discord:<user id> (<name>)" so they can be found in the dashboard.

Configuration comes from keybot.ini next to this file (see keybot.example.ini).
"""

import configparser
import secrets
import string
from pathlib import Path

import discord
import pymysql
from discord import app_commands

CONFIG_PATH = Path(__file__).with_name("keybot.ini")
KEY_ALPHABET = string.ascii_uppercase + string.digits

config = configparser.ConfigParser()
if not config.read(CONFIG_PATH):
    raise SystemExit(f"Missing config file: {CONFIG_PATH} (copy keybot.example.ini)")

BOT_TOKEN = config["discord"]["token"]
GUILD_ID = int(config["discord"]["guild_id"])
ROLE_NAME = config["discord"].get("role_name", "Alpha tester")
KEY_USES = config["keys"].getint("key_uses", 1)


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


@client.event
async def on_ready():
    await tree.sync(guild=guild)
    print(f"[keybot] logged in as {client.user}, /playkey synced to guild {GUILD_ID}")


client.run(BOT_TOKEN)
