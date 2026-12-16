#include "ChatGuilds.h"
#include "ChatPacketHandler.h"

#include <algorithm>
#include <cctype>
#include <string>
#include <unordered_map>
#include <vector>

#include "Database.h"
#include "Game.h"
#include "GeneralUtils.h"
#include "PacketUtils.h"
#include "PlayerContainer.h"
#include "dLogger.h"
#include "dMessageIdentifiers.h"
#include "dServer.h"

extern PlayerContainer playerContainer;

// Packet layouts, all binary-verified against LEGO_MMOG_alpha.exe (0.179.12). Offsets are as the client
// sees them: +0x00..+0x06 is the packet header, so the first byte after WriteHeader() lands at +0x07.
//
// Requests (as they arrive here after the world server forwarded them; see WorldServer.cpp):
//   GUILD_CREATE          +0x08 objectID, +0x10 wchar name[31]   (client sends WORLD 20, world re-wraps it)
//   GUILD_INVITE          +0x08 objectID, +0x14 wchar name[33]   (SlashCommandGuildInvite @ 0x00a09740)
//   GUILD_INVITE_RESPONSE +0x08 objectID, +0x14 u8 0=accept 1=decline (LWOGuildComponent msg 0x1d8)
//   GUILD_LEAVE           +0x08 objectID                         (SlashCommandGuildLeave @ 0x00a09e30)
//   GUILD_KICK            +0x08 objectID, +0x14 wchar name[33]   (SlashCommandGuildKick @ 0x00a0a030)
//   GUILD_GET_ALL         +0x08 objectID                         (GetGuildDataFromServer @ 0x00ca6120)
//
// Replies (CLIENT, routed through the player's world server):
//   47 CREATE_RESPONSE      @0x009a5340 +07 u8 code (0 ok, 1 name can't be used, 2 name in use, else failed)
//                                       +08 i64 guildID, +10 wchar name[31]
//   49 INVITE               @0x009a56b0 +07 wchar inviter[33], +49 wchar guildName[31]
//   50 INVITE_INITIAL_RESP  @0x009a5aa0 +07 u8 code (0 sent, 1 not online, 2 already in a guild, 3 pending,
//                                       else could not invite), +08 wchar name[33]
//   51 INVITE_FINAL_RESP    @0x009a5da0 +07 u8 code (0 joined, 1 declined, 2 not online), +08 wchar name[33]
//   52 INVITE_CONFIRM       @0x009a6040 +07 u8 code (0 joined), +08 wchar guildName[31]
//   53 ADD_PLAYER           @0x009a62f0 +07 wchar name[33], +49 i64 id, +51 u8 rank, +52 wchar location[33],
//                                       +94 u8 online
//   54 REMOVE_PLAYER        @0x009a6590 +07 u8 reason (0 left, 1 kicked), +08 wchar name[33], +4a i64 id
//   55 LOGIN_LOGOUT         @0x009a6920 +07 wchar name[33], +49 i64 id, +51 u8 online, +52 wchar location[33]
//   57 GUILD_DATA           @0x009a6bf0 +07 u8 code (must be 0), +08 wchar guildName[31], +46 wchar[11],
//                                       +5c wchar[11], +72 u32, +76 u32, +7a u32, +7e u16, +80 u16 count,
//                                       +82 count x { u8 rank, u8 online, wchar name[33], i64 id,
//                                                     wchar location[33] }
// The alpha has no handlers for 48 GET_STATUS_RESPONSE, 56 RANK_CHANGE or 58 STATUS, so they are never sent.
namespace {
constexpr uint32_t kGuildNameLength = 31;
constexpr uint32_t kPlayerNameLength = 33;
constexpr size_t kMaxGuildName = kGuildNameLength - 1;

constexpr uint8_t kRankMember = 0;
constexpr uint8_t kRankLeader = 1;

struct GuildInfo {
	int64_t id = 0;
	std::string name;
	int64_t leaderCharID = 0;
};

struct GuildMember {
	int64_t charID = 0;
	std::string name;
	uint8_t rank = kRankMember;
};

struct PendingInvite {
	int64_t guildID = 0;
	LWOOBJID inviterID = LWOOBJID_EMPTY;
};

// Keyed by the invitee's charinfo id.
std::unordered_map<int64_t, PendingInvite> pendingInvites;

int64_t ToCharID(LWOOBJID id) {
	id = GeneralUtils::ClearBit(id, OBJECT_BIT_CHARACTER);
	id = GeneralUtils::ClearBit(id, OBJECT_BIT_PERSISTENT);
	return static_cast<int64_t>(id);
}

LWOOBJID ToObjectID(int64_t charID) {
	LWOOBJID id = static_cast<LWOOBJID>(charID);
	id = GeneralUtils::SetBit(id, OBJECT_BIT_CHARACTER);
	id = GeneralUtils::SetBit(id, OBJECT_BIT_PERSISTENT);
	return id;
}

std::string Truncate(const std::string& text, size_t maxLength) {
	return text.size() > maxLength ? text.substr(0, maxLength) : text;
}

void WriteWString(RakNet::BitStream& bitStream, const std::string& text, uint32_t length) {
	// Leave room for the terminator: the client copies these with wcscpy-style reads.
	PacketUtils::WritePacketWString(Truncate(text, length - 1), length, &bitStream);
}

std::string Location(const PlayerData* player) {
	if (player == nullptr) return "";
	return ChatZoneName(player->zoneID.GetMapID());
}

std::string PlayerName(const PlayerData* player) {
	return player->playerName.C_String();
}

bool LoadGuildOf(int64_t charID, GuildInfo& out) {
	bool found = false;
	auto* stmt = Database::CreatePreppedStmt(
		"SELECT g.id, g.name, g.leader_id FROM guild_members m JOIN guilds g ON g.id = m.guild_id WHERE m.character_id = ? LIMIT 1");
	stmt->setInt64(1, charID);
	auto* res = stmt->executeQuery();
	if (res->next()) {
		out.id = res->getInt64(1);
		out.name = res->getString(2).c_str();
		out.leaderCharID = res->getInt64(3);
		found = true;
	}
	delete res;
	delete stmt;
	return found;
}

bool LoadGuild(int64_t guildID, GuildInfo& out) {
	bool found = false;
	auto* stmt = Database::CreatePreppedStmt("SELECT id, name, leader_id FROM guilds WHERE id = ? LIMIT 1");
	stmt->setInt64(1, guildID);
	auto* res = stmt->executeQuery();
	if (res->next()) {
		out.id = res->getInt64(1);
		out.name = res->getString(2).c_str();
		out.leaderCharID = res->getInt64(3);
		found = true;
	}
	delete res;
	delete stmt;
	return found;
}

std::vector<GuildMember> LoadMembers(int64_t guildID) {
	std::vector<GuildMember> members;
	auto* stmt = Database::CreatePreppedStmt(
		"SELECT m.character_id, c.name, m.`rank` FROM guild_members m JOIN charinfo c ON c.id = m.character_id "
		"WHERE m.guild_id = ? ORDER BY m.joined_at, m.character_id");
	stmt->setInt64(1, guildID);
	auto* res = stmt->executeQuery();
	while (res->next()) {
		GuildMember member;
		member.charID = res->getInt64(1);
		member.name = res->getString(2).c_str();
		member.rank = static_cast<uint8_t>(res->getInt(3));
		members.push_back(member);
	}
	delete res;
	delete stmt;
	return members;
}

bool FindCharacter(const std::string& name, int64_t& charID, std::string& exactName) {
	bool found = false;
	auto* stmt = Database::CreatePreppedStmt("SELECT id, name FROM charinfo WHERE name = ? LIMIT 1");
	stmt->setString(1, name.c_str());
	auto* res = stmt->executeQuery();
	if (res->next()) {
		charID = res->getInt64(1);
		exactName = res->getString(2).c_str();
		found = true;
	}
	delete res;
	delete stmt;
	return found;
}

bool IsValidGuildName(const std::string& name) {
	if (name.empty() || name.size() > kMaxGuildName) return false;
	if (name.front() == ' ' || name.back() == ' ') return false;
	return std::all_of(name.begin(), name.end(), [](char c) {
		return std::isalnum(static_cast<unsigned char>(c)) || c == ' ' || c == '\'' || c == '-';
	});
}

bool GuildNameTaken(const std::string& name) {
	auto* stmt = Database::CreatePreppedStmt("SELECT 1 FROM guilds WHERE name = ? LIMIT 1");
	stmt->setString(1, name.c_str());
	auto* res = stmt->executeQuery();
	const bool taken = res->next();
	delete res;
	delete stmt;
	return taken;
}

void RemoveMembership(int64_t charID) {
	auto* stmt = Database::CreatePreppedStmt("DELETE FROM guild_members WHERE character_id = ?");
	stmt->setInt64(1, charID);
	stmt->executeUpdate();
	delete stmt;
}

void BeginRoute(RakNet::BitStream& bitStream, const PlayerData* receiver, uint32_t messageID) {
	PacketUtils::WriteHeader(bitStream, CHAT_INTERNAL, MSG_CHAT_INTERNAL_ROUTE_TO_PLAYER);
	bitStream.Write(receiver->playerID);
	PacketUtils::WriteHeader(bitStream, CLIENT, messageID);
}

void Send(RakNet::BitStream& bitStream, const PlayerData* receiver) {
	Game::server->Send(&bitStream, receiver->sysAddr, false);
}

// Tells the player's world server to update the guild name shown over their head.
void SendWorldGuildUpdate(const PlayerData* player, int64_t guildID, const std::string& guildName) {
	if (player == nullptr) return;

	CBITSTREAM;
	PacketUtils::WriteHeader(bitStream, CHAT_INTERNAL, MSG_CHAT_INTERNAL_GUILD_UPDATE);
	bitStream.Write(player->playerID);
	bitStream.Write<int64_t>(guildID);
	const auto name = Truncate(guildName, kMaxGuildName);
	bitStream.Write<uint16_t>(static_cast<uint16_t>(name.size()));
	for (char c : name) bitStream.Write<uint16_t>(static_cast<uint8_t>(c));
	Send(bitStream, player);
}

void SendCreateResponse(const PlayerData* receiver, uint8_t code, int64_t guildID, const std::string& guildName) {
	CBITSTREAM;
	BeginRoute(bitStream, receiver, MSG_CLIENT_GUILD_CREATE_RESPONSE);
	bitStream.Write<uint8_t>(code);
	bitStream.Write<int64_t>(guildID);
	WriteWString(bitStream, guildName, kGuildNameLength);
	Send(bitStream, receiver);
}

void SendInvite(const PlayerData* receiver, const std::string& inviterName, const std::string& guildName) {
	CBITSTREAM;
	BeginRoute(bitStream, receiver, MSG_CLIENT_GUILD_INVITE);
	WriteWString(bitStream, inviterName, kPlayerNameLength);
	WriteWString(bitStream, guildName, kGuildNameLength);
	Send(bitStream, receiver);
}

void SendInviteInitialResponse(const PlayerData* receiver, uint8_t code, const std::string& name) {
	CBITSTREAM;
	BeginRoute(bitStream, receiver, MSG_CLIENT_GUILD_INVITE_INITIAL_RESPONSE);
	bitStream.Write<uint8_t>(code);
	WriteWString(bitStream, name, kPlayerNameLength);
	Send(bitStream, receiver);
}

void SendInviteFinalResponse(const PlayerData* receiver, uint8_t code, const std::string& name) {
	CBITSTREAM;
	BeginRoute(bitStream, receiver, MSG_CLIENT_GUILD_INVITE_FINAL_RESPONSE);
	bitStream.Write<uint8_t>(code);
	WriteWString(bitStream, name, kPlayerNameLength);
	Send(bitStream, receiver);
}

void SendInviteConfirm(const PlayerData* receiver, uint8_t code, const std::string& guildName) {
	CBITSTREAM;
	BeginRoute(bitStream, receiver, MSG_CLIENT_GUILD_INVITE_CONFIRM);
	bitStream.Write<uint8_t>(code);
	WriteWString(bitStream, guildName, kGuildNameLength);
	Send(bitStream, receiver);
}

void SendAddPlayer(const PlayerData* receiver, const PlayerData* added, uint8_t rank) {
	CBITSTREAM;
	BeginRoute(bitStream, receiver, MSG_CLIENT_GUILD_ADD_PLAYER);
	WriteWString(bitStream, PlayerName(added), kPlayerNameLength);
	bitStream.Write(added->playerID);
	bitStream.Write<uint8_t>(rank);
	WriteWString(bitStream, Location(added), kPlayerNameLength);
	bitStream.Write<uint8_t>(1); // online: only an online player can accept an invite
	Send(bitStream, receiver);
}

void SendRemovePlayer(const PlayerData* receiver, uint8_t reason, const std::string& name, LWOOBJID removedID) {
	CBITSTREAM;
	BeginRoute(bitStream, receiver, MSG_CLIENT_GUILD_REMOVE_PLAYER);
	bitStream.Write<uint8_t>(reason);
	WriteWString(bitStream, name, kPlayerNameLength);
	bitStream.Write(removedID);
	Send(bitStream, receiver);
}

void SendLoginLogout(const PlayerData* receiver, const PlayerData* changed, bool online) {
	CBITSTREAM;
	BeginRoute(bitStream, receiver, MSG_CLIENT_GUILD_LOGIN_LOGOUT);
	WriteWString(bitStream, PlayerName(changed), kPlayerNameLength);
	bitStream.Write(changed->playerID);
	bitStream.Write<uint8_t>(online ? 1 : 0);
	WriteWString(bitStream, online ? Location(changed) : "", kPlayerNameLength);
	Send(bitStream, receiver);
}

void SendGuildData(const PlayerData* receiver, const GuildInfo& guild, const std::vector<GuildMember>& members) {
	if (members.empty()) return; // the client ignores an empty roster

	CBITSTREAM;
	BeginRoute(bitStream, receiver, MSG_CLIENT_GUILD_DATA);
	bitStream.Write<uint8_t>(0);
	WriteWString(bitStream, guild.name, kGuildNameLength);
	WriteWString(bitStream, "", 11); // +0x46, meaning unknown
	WriteWString(bitStream, "", 11); // +0x5c, meaning unknown
	bitStream.Write<uint32_t>(0);    // +0x72
	bitStream.Write<uint32_t>(0);    // +0x76
	bitStream.Write<uint32_t>(0);    // +0x7a
	bitStream.Write<uint16_t>(0);    // +0x7e
	bitStream.Write<uint16_t>(static_cast<uint16_t>(std::min<size_t>(members.size(), 0xFFFF)));

	for (const auto& member : members) {
		const auto objectID = ToObjectID(member.charID);
		const auto* online = playerContainer.GetPlayerDataOrMoving(objectID);
		bitStream.Write<uint8_t>(member.rank);
		bitStream.Write<uint8_t>(online != nullptr ? 1 : 0);
		WriteWString(bitStream, member.name, kPlayerNameLength);
		bitStream.Write(objectID);
		WriteWString(bitStream, Location(online), kPlayerNameLength);
	}

	Send(bitStream, receiver);
}

void SendGuildData(const PlayerData* receiver, const GuildInfo& guild) {
	SendGuildData(receiver, guild, LoadMembers(guild.id));
}

// Runs fn for every online member of the guild, except the one with charID `except`.
template <typename Fn>
void ForEachOnlineMember(int64_t guildID, int64_t except, Fn fn) {
	for (const auto& member : LoadMembers(guildID)) {
		if (member.charID == except) continue;
		auto* online = playerContainer.GetPlayerData(ToObjectID(member.charID));
		if (online != nullptr) fn(online, member);
	}
}

LWOOBJID ReadSender(Packet* packet) {
	CINSTREAM;
	LWOOBJID playerID = LWOOBJID_EMPTY;
	inStream.Read(playerID); // header
	inStream.Read(playerID);
	return playerID;
}
}

void ChatGuilds::EnsureTables() {
	const char* statements[] = {
		"CREATE TABLE IF NOT EXISTS `guilds` ("
		"`id` BIGINT NOT NULL AUTO_INCREMENT PRIMARY KEY, "
		"`name` VARCHAR(35) NOT NULL UNIQUE, "
		"`leader_id` BIGINT NOT NULL, "
		"`created_at` TIMESTAMP NOT NULL DEFAULT CURRENT_TIMESTAMP)",

		"CREATE TABLE IF NOT EXISTS `guild_members` ("
		"`character_id` BIGINT NOT NULL PRIMARY KEY, "
		"`guild_id` BIGINT NOT NULL, "
		"`rank` TINYINT NOT NULL DEFAULT 0, "
		"`joined_at` TIMESTAMP NOT NULL DEFAULT CURRENT_TIMESTAMP, "
		"FOREIGN KEY (`guild_id`) REFERENCES `guilds`(`id`) ON DELETE CASCADE, "
		"FOREIGN KEY (`character_id`) REFERENCES `charinfo`(`id`) ON DELETE CASCADE)",
	};

	for (const char* sql : statements) {
		try {
			auto* stmt = Database::CreatePreppedStmt(sql);
			stmt->execute();
			delete stmt;
		} catch (sql::SQLException& ex) {
			Game::logger->Log("ChatGuilds", "Could not create guild tables: %s\n", ex.what());
		}
	}
}

void ChatGuilds::HandleCreate(Packet* packet) {
	auto* player = playerContainer.GetPlayerData(ReadSender(packet));
	if (player == nullptr) return;

	const std::string requested = PacketUtils::ReadString(0x10, packet, true);
	const int64_t charID = ToCharID(player->playerID);

	GuildInfo existing;
	if (LoadGuildOf(charID, existing)) {
		SendCreateResponse(player, 3, 0, requested);
		return;
	}

	if (!IsValidGuildName(requested)) {
		SendCreateResponse(player, 1, 0, requested);
		return;
	}

	if (GuildNameTaken(requested)) {
		SendCreateResponse(player, 2, 0, requested);
		return;
	}

	auto* insertGuild = Database::CreatePreppedStmt("INSERT INTO guilds (name, leader_id) VALUES (?, ?)");
	insertGuild->setString(1, requested.c_str());
	insertGuild->setInt64(2, charID);
	const bool inserted = insertGuild->executeUpdate() > 0;
	delete insertGuild;

	GuildInfo guild;
	if (inserted) {
		auto* findGuild = Database::CreatePreppedStmt("SELECT id FROM guilds WHERE name = ? LIMIT 1");
		findGuild->setString(1, requested.c_str());
		auto* res = findGuild->executeQuery();
		if (res->next()) guild.id = res->getInt64(1);
		delete res;
		delete findGuild;
	}

	if (guild.id == 0) {
		SendCreateResponse(player, 3, 0, requested);
		return;
	}

	auto* insertMember = Database::CreatePreppedStmt("INSERT INTO guild_members (character_id, guild_id, `rank`) VALUES (?, ?, ?)");
	insertMember->setInt64(1, charID);
	insertMember->setInt64(2, guild.id);
	insertMember->setInt(3, kRankLeader);
	insertMember->executeUpdate();
	delete insertMember;

	Game::logger->Log("ChatGuilds", "%s created guild '%s' (%lli)\n", PlayerName(player).c_str(), requested.c_str(), guild.id);

	SendCreateResponse(player, 0, guild.id, requested);
	SendWorldGuildUpdate(player, guild.id, requested);
	// Push the roster as well: GUILD_DATA makes the client post POPULATE_GUILD, which shows the chatbox's
	// guild button ("PlayerInGuild"). Don't rely on the client asking for it.
	guild.name = requested;
	SendGuildData(player, guild);
}

void ChatGuilds::HandleInvite(Packet* packet) {
	auto* inviter = playerContainer.GetPlayerData(ReadSender(packet));
	if (inviter == nullptr) return;

	const std::string requested = PacketUtils::ReadString(0x14, packet, true);

	Game::logger->Log("ChatGuilds", "%s invites '%s'\n", PlayerName(inviter).c_str(), requested.c_str());

	GuildInfo guild;
	if (!LoadGuildOf(ToCharID(inviter->playerID), guild)) {
		// The client checks this before sending, but say so rather than drop it.
		SendInviteInitialResponse(inviter, 4, requested);
		return;
	}

	// Names are typed by hand: match them case-insensitively, like team invites.
	auto* invitee = playerContainer.GetPlayerDataCaseInsensitive(requested);
	if (invitee == nullptr) {
		SendInviteInitialResponse(inviter, 1, requested);
		return;
	}

	if (invitee == inviter) return;

	const int64_t inviteeCharID = ToCharID(invitee->playerID);
	GuildInfo inviteeGuild;
	if (LoadGuildOf(inviteeCharID, inviteeGuild)) {
		SendInviteInitialResponse(inviter, 2, PlayerName(invitee));
		return;
	}

	if (pendingInvites.find(inviteeCharID) != pendingInvites.end()) {
		SendInviteInitialResponse(inviter, 3, PlayerName(invitee));
		return;
	}

	pendingInvites[inviteeCharID] = { guild.id, inviter->playerID };

	SendInvite(invitee, PlayerName(inviter), guild.name);
	SendInviteInitialResponse(inviter, 0, PlayerName(invitee));
}

void ChatGuilds::HandleInviteResponse(Packet* packet) {
	auto* invitee = playerContainer.GetPlayerData(ReadSender(packet));
	if (invitee == nullptr || packet->length <= 0x14) return;

	const bool accepted = packet->data[0x14] == 0;
	const int64_t inviteeCharID = ToCharID(invitee->playerID);

	auto it = pendingInvites.find(inviteeCharID);
	if (it == pendingInvites.end()) return;
	const PendingInvite invite = it->second;
	pendingInvites.erase(it);

	auto* inviter = playerContainer.GetPlayerData(invite.inviterID);

	if (!accepted) {
		if (inviter != nullptr) SendInviteFinalResponse(inviter, 1, PlayerName(invitee));
		return;
	}

	GuildInfo guild;
	GuildInfo current;
	if (!LoadGuild(invite.guildID, guild) || LoadGuildOf(inviteeCharID, current)) {
		SendInviteConfirm(invitee, 1, "");
		return;
	}

	auto* insertMember = Database::CreatePreppedStmt("INSERT INTO guild_members (character_id, guild_id, `rank`) VALUES (?, ?, ?)");
	insertMember->setInt64(1, inviteeCharID);
	insertMember->setInt64(2, guild.id);
	insertMember->setInt(3, kRankMember);
	const bool joined = insertMember->executeUpdate() > 0;
	delete insertMember;

	if (!joined) {
		SendInviteConfirm(invitee, 1, "");
		return;
	}

	Game::logger->Log("ChatGuilds", "%s joined guild '%s'\n", PlayerName(invitee).c_str(), guild.name.c_str());

	// The joiner gets the confirm (and then requests the roster); everyone else gets ADD_PLAYER, which
	// both prints "<name> has joined the guild" and adds the roster entry. The inviter is one of them, so
	// they don't also get INVITE_FINAL_RESPONSE, which would print the same line a second time.
	SendInviteConfirm(invitee, 0, guild.name);
	ForEachOnlineMember(guild.id, inviteeCharID, [invitee](PlayerData* member, const GuildMember&) {
		SendAddPlayer(member, invitee, kRankMember);
	});
	SendWorldGuildUpdate(invitee, guild.id, guild.name);
	SendGuildData(invitee, guild);
}

void ChatGuilds::HandleLeave(Packet* packet) {
	auto* player = playerContainer.GetPlayerData(ReadSender(packet));
	if (player == nullptr) return;

	const int64_t charID = ToCharID(player->playerID);
	GuildInfo guild;
	if (!LoadGuildOf(charID, guild)) return;

	// Tell everyone, the leaver included (their client clears its roster when the id is its own).
	const auto name = PlayerName(player);
	ForEachOnlineMember(guild.id, 0, [&](PlayerData* member, const GuildMember&) {
		SendRemovePlayer(member, 0, name, player->playerID);
	});

	RemoveMembership(charID);
	SendWorldGuildUpdate(player, 0, "");

	const auto remaining = LoadMembers(guild.id);
	if (remaining.empty()) {
		auto* deleteGuild = Database::CreatePreppedStmt("DELETE FROM guilds WHERE id = ?");
		deleteGuild->setInt64(1, guild.id);
		deleteGuild->executeUpdate();
		delete deleteGuild;
		Game::logger->Log("ChatGuilds", "Guild '%s' disbanded\n", guild.name.c_str());
		return;
	}

	if (guild.leaderCharID == charID) {
		// The alpha has no rank-change packet; hand leadership to the longest-standing member.
		const auto& heir = remaining.front();
		auto* promote = Database::CreatePreppedStmt("UPDATE guilds SET leader_id = ? WHERE id = ?");
		promote->setInt64(1, heir.charID);
		promote->setInt64(2, guild.id);
		promote->executeUpdate();
		delete promote;

		auto* rank = Database::CreatePreppedStmt("UPDATE guild_members SET `rank` = ? WHERE character_id = ?");
		rank->setInt(1, kRankLeader);
		rank->setInt64(2, heir.charID);
		rank->executeUpdate();
		delete rank;

		Game::logger->Log("ChatGuilds", "%s now leads guild '%s'\n", heir.name.c_str(), guild.name.c_str());
	}
}

void ChatGuilds::HandleKick(Packet* packet) {
	auto* player = playerContainer.GetPlayerData(ReadSender(packet));
	if (player == nullptr) return;

	const std::string requested = PacketUtils::ReadString(0x14, packet, true);
	const int64_t charID = ToCharID(player->playerID);

	GuildInfo guild;
	if (!LoadGuildOf(charID, guild) || guild.leaderCharID != charID) return;

	int64_t targetCharID = 0;
	std::string targetName;
	if (!FindCharacter(requested, targetCharID, targetName) || targetCharID == charID) return;

	GuildInfo targetGuild;
	if (!LoadGuildOf(targetCharID, targetGuild) || targetGuild.id != guild.id) return;

	const LWOOBJID targetID = ToObjectID(targetCharID);
	ForEachOnlineMember(guild.id, 0, [&](PlayerData* member, const GuildMember&) {
		SendRemovePlayer(member, 1, targetName, targetID);
	});

	RemoveMembership(targetCharID);
	SendWorldGuildUpdate(playerContainer.GetPlayerData(targetID), 0, "");

	Game::logger->Log("ChatGuilds", "%s kicked %s from guild '%s'\n", PlayerName(player).c_str(), targetName.c_str(), guild.name.c_str());
}

void ChatGuilds::HandleGetAll(Packet* packet) {
	auto* player = playerContainer.GetPlayerData(ReadSender(packet));
	if (player == nullptr) return;

	GuildInfo guild;
	const bool inGuild = LoadGuildOf(ToCharID(player->playerID), guild);
	Game::logger->Log("ChatGuilds", "%s asked for their guild roster (%s)\n", PlayerName(player).c_str(), inGuild ? guild.name.c_str() : "no guild");
	if (inGuild) SendGuildData(player, guild);
}

std::vector<PlayerData*> ChatGuilds::GetOnlineGuildmates(LWOOBJID playerID) {
	std::vector<PlayerData*> result;
	GuildInfo guild;
	if (!LoadGuildOf(ToCharID(playerID), guild)) return result;

	ForEachOnlineMember(guild.id, 0, [&result](PlayerData* member, const GuildMember&) {
		result.push_back(member);
	});
	return result;
}

void ChatGuilds::OnPlayerOnline(PlayerData* player) {
	if (player == nullptr) return;
	const int64_t charID = ToCharID(player->playerID);
	GuildInfo guild;
	if (!LoadGuildOf(charID, guild)) return;

	ForEachOnlineMember(guild.id, charID, [player](PlayerData* member, const GuildMember&) {
		SendLoginLogout(member, player, true);
	});
}

void ChatGuilds::OnWorldChanged(PlayerData* player) {
	if (player == nullptr) return;
	const int64_t charID = ToCharID(player->playerID);
	GuildInfo guild;
	if (!LoadGuildOf(charID, guild)) return;

	// GUILD_DATA replaces the roster without a chat line; GUILD_LOGIN_LOGOUT would say they logged in.
	const auto members = LoadMembers(guild.id);
	for (const auto& member : members) {
		if (member.charID == charID) continue;
		const auto* online = playerContainer.GetPlayerData(ToObjectID(member.charID));
		if (online != nullptr) SendGuildData(online, guild, members);
	}
}

void ChatGuilds::ClearInvite(LWOOBJID playerID) {
	pendingInvites.erase(ToCharID(playerID));
}

void ChatGuilds::OnPlayerOffline(PlayerData* player) {
	if (player == nullptr) return;
	const int64_t charID = ToCharID(player->playerID);
	GuildInfo guild;
	if (!LoadGuildOf(charID, guild)) return;

	ForEachOnlineMember(guild.id, charID, [player](PlayerData* member, const GuildMember&) {
		SendLoginLogout(member, player, false);
	});
}
