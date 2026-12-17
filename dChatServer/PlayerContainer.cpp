#include "PlayerContainer.h"
#include "dNetCommon.h"
#include <iostream>
#include <algorithm>
#include <cstdlib>
#include <memory>
#include "Game.h"
#include "dLogger.h"
#include "dConfig.h"
#include "ChatPacketHandler.h"
#include "ChatGuilds.h"
#include "GeneralUtils.h"
#include "dMessageIdentifiers.h"
#include "PacketUtils.h"
#include "Database.h"

// activity_log is bookkeeping only: a failed insert (e.g. a character_id that does not exist) must not
// take the chat server down with an uncaught sql::SQLException.
static void LogActivity(LWOOBJID playerID, int activity, uint32_t mapID) {
	try {
		std::unique_ptr<sql::PreparedStatement> insertLog(Database::CreatePreppedStmt("INSERT INTO activity_log (character_id, activity, time, map_id) VALUES (?, ?, ?, ?);"));
		insertLog->setInt(1, playerID);
		insertLog->setInt(2, activity);
		insertLog->setUInt64(3, time(nullptr));
		insertLog->setInt(4, mapID);
		insertLog->executeUpdate();
	} catch (const std::exception& e) {
		Game::logger->Log("PlayerContainer", "activity_log insert failed for %llu: %s\n", playerID, e.what());
	}
}

PlayerContainer::PlayerContainer() {
}

void PlayerContainer::CloseStaleSessions() {
	try {
		std::unique_ptr<sql::PreparedStatement> close(Database::CreatePreppedStmt(
			"INSERT INTO activity_log (character_id, activity, time, map_id) "
			"SELECT l.character_id, 1, ?, l.map_id FROM activity_log l "
			"JOIN (SELECT MAX(id) AS id FROM activity_log GROUP BY character_id) newest ON newest.id = l.id WHERE l.activity = 0;"));
		close->setUInt64(1, time(nullptr));
		const int closed = close->executeUpdate();
		if (closed > 0) Game::logger->Log("PlayerContainer", "Closed %i sessions left open by the last run\n", closed);
	} catch (const std::exception& e) {
		Game::logger->Log("PlayerContainer", "Closing old sessions failed: %s\n", e.what());
	}
}

PlayerContainer::~PlayerContainer() {
	mPlayers.clear();
}

void PlayerContainer::InsertPlayer(Packet* packet) {
	CINSTREAM;
	PlayerData* data = new PlayerData();
	inStream.Read(data->playerID);
	const bool readOk = inStream.Read(data->playerID) && inStream.Read(data->playerName) && inStream.Read(data->zoneID);
	inStream.Read(data->muteExpire);
	data->sysAddr = packet->systemAddress;

	if (!readOk || data->playerID == LWOOBJID_EMPTY) {
		Game::logger->Log("PlayerContainer", "Ignoring malformed player-added packet (%u bytes, player %llu)\n", packet->length, data->playerID);
		delete data;
		return;
	}

	mNames[data->playerID] = GeneralUtils::ASCIIToUTF16(std::string(data->playerName.C_String()));

	// Still listed (the old world's removal hasn't arrived, or never will): close that visit, keep only the new one.
	auto* old = this->GetPlayerData(data->playerID);
	if (old != nullptr) LogActivity(data->playerID, 1, old->zoneID.GetMapID());

	// Left another world moments ago: a world change, so friends and guild get no log in/out message.
	const auto leaving = mLeaving.find(data->playerID);
	if (leaving != mLeaving.end()) {
		if (old == nullptr) old = leaving->second.data;
		mLeaving.erase(leaving);
	}
	const bool changedWorld = old != nullptr;
	if (changedWorld) {
		data->friends = old->friends; // until the client asks for its list again
		data->announced = old->announced;
		delete old;
	}
	mPlayers[data->playerID] = data;
	Game::logger->Log("PlayerContainer", "Added user: %s (%llu), zone: %i\n", data->playerName.C_String(), data->playerID, data->zoneID.GetMapID());

	LogActivity(data->playerID, 0, data->zoneID.GetMapID());

	if (changedWorld) {
		ChatPacketHandler::OnWorldChanged(data);
		ChatGuilds::OnWorldChanged(data);
	} else {
		ChatGuilds::OnPlayerOnline(data);
	}
}

void PlayerContainer::RemovePlayer(Packet* packet) {
	CINSTREAM;
	LWOOBJID playerID;
	inStream.Read(playerID); //skip header
	inStream.Read(playerID);

	auto player = this->GetPlayerData(playerID);

	if (player == nullptr) {
		return;
	}

	// A late removal from the world they left must not take them offline in the world they are in now.
	if (player->sysAddr != packet->systemAddress) return;

	RemovePlayer(playerID);
}

void PlayerContainer::RemovePlayersOf(const SystemAddress& world) {
	std::vector<LWOOBJID> gone;
	for (const auto& player : mPlayers) {
		if (player.second != nullptr && player.second->sysAddr == world) gone.push_back(player.first);
	}
	for (const auto playerID : gone) RemovePlayer(playerID);
}

void PlayerContainer::RemovePlayer(LWOOBJID playerID) {
	auto player = this->GetPlayerData(playerID);
	if (player == nullptr) return;

	// Team membership is kept: a zone transfer also removes the player here before the next world adds
	// them back, and the client asks for TEAM_GET_STATUS once it has loaded. The alpha has no
	// "off world" team packet, so teammates are not told. Pending invites to/from the player are dropped.
	ClearTeamInvites(playerID);
	ChatGuilds::ClearInvite(playerID);

	Game::logger->Log("PlayerContainer", "Removed user: %llu\n", playerID);
	mPlayers.erase(playerID);
	LogActivity(playerID, 1, player->zoneID.GetMapID());

	// Friends and guild are told by Update(), unless the player turns up in another world first.
	const auto setting = Game::config->GetValue("logout_notify_delay");
	const int delay = setting.empty() ? 30 : std::max<int>(0, std::atoi(setting.c_str()));
	mLeaving[playerID] = { player, std::chrono::steady_clock::now() + std::chrono::seconds(delay) };
}

void PlayerContainer::Update() {
	const auto now = std::chrono::steady_clock::now();
	for (auto it = mLeaving.begin(); it != mLeaving.end();) {
		if (now < it->second.until) { ++it; continue; }
		auto* player = it->second.data;
		it = mLeaving.erase(it); // first, so the leaver is not counted as online

		for (const auto& fr : player->friends) {
			auto* fd = this->GetPlayerData(fr.friendID);
			if (fd) ChatPacketHandler::SendFriendUpdate(fd, player, 0);
		}
		ChatGuilds::OnPlayerOffline(player);
		delete player;
	}
}

void PlayerContainer::MuteUpdate(Packet* packet) 
{
	CINSTREAM;
	LWOOBJID playerID;
	inStream.Read(playerID); //skip header
	inStream.Read(playerID);
	time_t expire = 0;
	inStream.Read(expire);

	auto* player = this->GetPlayerData(playerID);

	if (player == nullptr)
	{
		Game::logger->Log("PlayerContainer", "Failed to find user: %llu\n", playerID);

		return;
	}

	player->muteExpire = expire;

	BroadcastMuteUpdate(playerID, expire);
}

void PlayerContainer::CreateTeamServer(Packet* packet) 
{
	CINSTREAM;
	LWOOBJID playerID;
	inStream.Read(playerID); //skip header
	inStream.Read(playerID);
	size_t membersSize = 0;
	inStream.Read(membersSize);

	std::vector<LWOOBJID> members;

	members.reserve(membersSize);

	for (size_t i = 0; i < membersSize; i++)
	{
		LWOOBJID member;
		inStream.Read(member);
		members.push_back(member);
	}

	LWOZONEID zoneId;

	inStream.Read(zoneId);
	
	auto* team = CreateLocalTeam(members);

	if (team != nullptr)
	{
		team->zoneId = zoneId;
		UpdateTeamsOnWorld(team, false);
	}
}

void PlayerContainer::PullPlayer(Packet* packet)
{
	CINSTREAM;
	uint64_t header = 0;
	LWOOBJID gmObjectID = LWOOBJID_EMPTY;
	RakNet::RakString gmName;
	RakNet::RakString targetName;
	uint32_t zoneID = 0;
	uint32_t zoneInstance = 0;
	uint32_t zoneClone = 0;
	uint16_t serverPort = 0;
	RakNet::RakString fallbackIP;

	const bool readOk = inStream.Read(header)
		&& inStream.Read(gmObjectID)
		&& inStream.Read(gmName)
		&& inStream.Read(targetName)
		&& inStream.Read(zoneID)
		&& inStream.Read(zoneInstance)
		&& inStream.Read(zoneClone)
		&& inStream.Read(serverPort)
		&& inStream.Read(fallbackIP);

	if (!readOk)
	{
		Game::logger->Log("PlayerContainer", "Ignoring malformed pull-player packet (%u bytes)\n", packet->length);
		return;
	}

	const auto sendResult = [&](bool success, const std::string& message) {
		CBITSTREAM;
		PacketUtils::WriteHeader(bitStream, CHAT_INTERNAL, MSG_CHAT_INTERNAL_PULL_PLAYER_RESULT);
		bitStream.Write(gmObjectID);
		bitStream.Write(success);
		bitStream.Write(targetName);
		bitStream.Write(RakNet::RakString(message.c_str()));
		Game::server->Send(&bitStream, packet->systemAddress, false);
	};

	auto* target = GetPlayerDataCaseInsensitive(targetName.C_String());
	if (target == nullptr)
	{
		const auto lower = [](std::string s) {
			std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
			return s;
		};
		const auto wanted = lower(targetName.C_String());
		for (const auto& kv : mLeaving)
		{
			if (kv.second.data != nullptr && lower(kv.second.data->playerName.C_String()) == wanted)
			{
				sendResult(false, std::string(kv.second.data->playerName.C_String()) + " is currently changing maps, try again in a moment.");
				return;
			}
		}

		sendResult(false, "Could not find online player: " + std::string(targetName.C_String()));
		return;
	}

	if (target->playerID == gmObjectID)
	{
		sendResult(false, "You cannot pull yourself.");
		return;
	}

	// ChatServer holds external_ip (same public address MasterServer hands out for world transfers).
	const std::string serverIP = !Game::server->GetIP().empty() ? Game::server->GetIP() : std::string(fallbackIP.C_String());

	CBITSTREAM;
	PacketUtils::WriteHeader(bitStream, CHAT_INTERNAL, MSG_CHAT_INTERNAL_PULL_PLAYER);
	bitStream.Write(target->playerID);
	bitStream.Write(gmName);
	bitStream.Write(zoneID);
	bitStream.Write(zoneInstance);
	bitStream.Write(zoneClone);
	bitStream.Write(serverPort);
	bitStream.Write(RakNet::RakString(serverIP.c_str()));
	Game::server->Send(&bitStream, target->sysAddr, false);

	Game::logger->Log("PlayerContainer", "GM %s (%llu) pulling %s (%llu) from zone %u to zone %u/%u/%u (%s:%u)\n",
		gmName.C_String(), gmObjectID, target->playerName.C_String(), target->playerID,
		target->zoneID.GetMapID(), zoneID, zoneInstance, zoneClone, serverIP.c_str(), serverPort);

	sendResult(true, "Pulling " + std::string(target->playerName.C_String()) + " to your map...");
}

void PlayerContainer::BroadcastMuteUpdate(LWOOBJID player, time_t time) 
{
	CBITSTREAM;
	PacketUtils::WriteHeader(bitStream, CHAT_INTERNAL, MSG_CHAT_INTERNAL_MUTE_UPDATE);

	bitStream.Write(player);
	bitStream.Write(time);

	Game::server->Send(&bitStream, UNASSIGNED_SYSTEM_ADDRESS, true);
}

TeamData* PlayerContainer::CreateLocalTeam(std::vector<LWOOBJID> members) 
{
	if (members.empty())
	{
		return nullptr;
	}

	TeamData* newTeam = nullptr;

	for (const auto member : members)
	{
		auto* team = GetTeam(member);

		if (team != nullptr)
		{
			RemoveMember(team, member, false, false, true);
		}

		if (newTeam == nullptr)
		{
			newTeam = CreateTeam(member, true);
			newTeam->lootFlag = 1;
		}
		else
		{
			AddMember(newTeam, member);
		}
	}

	UpdateTeamsOnWorld(newTeam, false);

	return newTeam;
}

TeamData* PlayerContainer::CreateTeam(LWOOBJID leader, bool local) 
{
	auto* team = new TeamData();
	
	team->teamID = ++mTeamIDCounter;
	team->leaderID = leader;
	team->local = local;
	
	mTeams.push_back(team);

	AddMember(team, leader);

	return team;
}

TeamData* PlayerContainer::GetTeam(LWOOBJID playerID) 
{
	for (auto* team : mTeams)
	{
		if (std::find(team->memberIDs.begin(), team->memberIDs.end(), playerID) == team->memberIDs.end()) continue;

		return team;
	}
	
	return nullptr;
}

void PlayerContainer::AddMember(TeamData* team, LWOOBJID playerID) 
{
	const auto index = std::find(team->memberIDs.begin(), team->memberIDs.end(), playerID);

	if (index != team->memberIDs.end()) return;

	const bool wasSolo = team->memberIDs.size() == 1;
	team->memberIDs.push_back(playerID);

	// A team's first member (its leader, see CreateTeam) has nobody to be told about yet.
	if (team->memberIDs.size() < 2) return;

	const auto memberName = GetNameString(playerID);

	auto* member = GetPlayerData(playerID);
	if (member != nullptr)
	{
		// The client lists the leader, then these, then adds itself.
		ChatPacketHandler::SendTeamInviteConfirm(member, 0, team->lootFlag, GetNameString(team->leaderID), team->leaderID, GetTeamEntries(team, team->leaderID, playerID));
	}

	for (const auto memberId : team->memberIDs)
	{
		if (memberId == playerID) continue;

		auto* otherMember = GetPlayerData(memberId);

		if (otherMember == nullptr) continue;

		// While the leader was alone its client had no team at all: send it the whole team
		// (GET_STATUS_RESPONSE is only applied by a client that has no team yet).
		if (wasSolo) SendTeamStatus(team, otherMember);
		else ChatPacketHandler::SendTeamAddPlayer(otherMember, memberName, playerID);
	}

	UpdateTeamsOnWorld(team, false);
}

void PlayerContainer::RemoveMember(TeamData* team, LWOOBJID playerID, bool disband, bool kicked, bool leaving, bool silent) 
{
	const auto index = std::find(team->memberIDs.begin(), team->memberIDs.end(), playerID);

	if (index == team->memberIDs.end()) return;

	// The alpha REMOVE_PLAYER: a client that sees its own name prints "you left"/"you have been
	// uninvited" and drops its whole team; the others print "<name> left"/"was uninvited", drop that
	// member and take the leader name from the packet, or drop their team when the disband flag is set.
	const auto removedName = GetNameString(playerID);
	auto* removed = silent ? nullptr : GetPlayerData(playerID);

	team->memberIDs.erase(index);

	if (team->memberIDs.size() <= 1)
	{
		if (removed != nullptr)
		{
			ChatPacketHandler::SendTeamRemovePlayer(removed, removedName, playerID, removedName, true, kicked);
		}

		for (const auto memberId : team->memberIDs)
		{
			auto* otherMember = GetPlayerData(memberId);

			if (otherMember == nullptr) continue;

			ChatPacketHandler::SendTeamRemovePlayer(otherMember, removedName, playerID, GetNameString(memberId), true, kicked);
		}

		const auto teamIndex = std::find(mTeams.begin(), mTeams.end(), team);

		UpdateTeamsOnWorld(team, true);

		if (teamIndex != mTeams.end()) mTeams.erase(teamIndex);

		delete team;

		return;
	}

	const bool leaderChanged = playerID == team->leaderID;

	if (leaderChanged)
	{
		team->leaderID = team->memberIDs[0];
	}

	const auto leaderName = GetNameString(team->leaderID);

	if (removed != nullptr)
	{
		ChatPacketHandler::SendTeamRemovePlayer(removed, removedName, playerID, leaderName, false, kicked);
	}

	for (const auto memberId : team->memberIDs)
	{
		auto* otherMember = GetPlayerData(memberId);

		if (otherMember == nullptr) continue;

		ChatPacketHandler::SendTeamRemovePlayer(otherMember, removedName, playerID, leaderName, false, kicked);

		// Prints "<name> has been made leader" and updates the leader marker.
		if (leaderChanged) ChatPacketHandler::SendTeamSetLeader(otherMember, leaderName);
	}

	UpdateTeamsOnWorld(team, false);
}

void PlayerContainer::PromoteMember(TeamData* team, LWOOBJID newLeader)
{
	if (std::find(team->memberIDs.begin(), team->memberIDs.end(), newLeader) == team->memberIDs.end()) return;

	team->leaderID = newLeader;

	const auto leaderName = GetNameString(newLeader);

	for (const auto memberId : team->memberIDs)
	{
		auto* otherMember = GetPlayerData(memberId);

		if (otherMember == nullptr) continue;

		ChatPacketHandler::SendTeamSetLeader(otherMember, leaderName);
	}
}

void PlayerContainer::DisbandTeam(TeamData* team)
{
	const auto index = std::find(mTeams.begin(), mTeams.end(), team);

	if (index == mTeams.end()) return;

	for (const auto memberId : team->memberIDs)
	{
		auto* otherMember = GetPlayerData(memberId);

		if (otherMember == nullptr) continue;

		// An empty name never matches the receiver's own, so the client takes the disband branch.
		ChatPacketHandler::SendTeamRemovePlayer(otherMember, "", LWOOBJID_EMPTY, "", true, false);
	}

	UpdateTeamsOnWorld(team, true);

	mTeams.erase(index);

	delete team;
}

void PlayerContainer::TeamStatusUpdate(TeamData* team)
{
	const auto index = std::find(mTeams.begin(), mTeams.end(), team);

	if (index == mTeams.end()) return;

	for (const auto memberId : team->memberIDs)
	{
		auto* otherMember = GetPlayerData(memberId);

		if (otherMember == nullptr) continue;

		SendTeamStatus(team, otherMember);
	}

	UpdateTeamsOnWorld(team, false);
}

void PlayerContainer::SendTeamStatus(TeamData* team, PlayerData* receiver)
{
	if (team == nullptr || receiver == nullptr || team->memberIDs.size() < 2) return;

	ChatPacketHandler::SendTeamStatus(receiver, team->lootFlag, GetNameString(team->leaderID), team->leaderID, GetTeamEntries(team, team->leaderID));
}

std::string PlayerContainer::GetNameString(LWOOBJID playerID)
{
	return GeneralUtils::UTF16ToWTF8(GetName(playerID));
}

std::vector<ChatPacketHandler::TeamMemberEntry> PlayerContainer::GetTeamEntries(TeamData* team, LWOOBJID exclude1, LWOOBJID exclude2)
{
	std::vector<ChatPacketHandler::TeamMemberEntry> entries;

	if (team == nullptr) return entries;

	for (const auto memberId : team->memberIDs)
	{
		if (memberId == exclude1 || memberId == exclude2) continue;

		ChatPacketHandler::TeamMemberEntry entry;
		entry.name = GetNameString(memberId);
		entry.id = memberId;
		entries.push_back(entry);
	}

	return entries;
}

LWOOBJID PlayerContainer::FindTeamMember(TeamData* team, const std::string& name)
{
	if (team == nullptr) return LWOOBJID_EMPTY;

	const auto lower = [](std::string s) {
		std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
		return s;
	};

	const auto wanted = lower(name);

	for (const auto memberId : team->memberIDs)
	{
		if (lower(GetNameString(memberId)) == wanted) return memberId;
	}

	return LWOOBJID_EMPTY;
}

void PlayerContainer::UpdateTeamsOnWorld(TeamData* team, bool deleteTeam) 
{
	CBITSTREAM;
	PacketUtils::WriteHeader(bitStream, CHAT_INTERNAL, MSG_CHAT_INTERNAL_TEAM_UPDATE);

	bitStream.Write(team->teamID);
	bitStream.Write(deleteTeam);

	if (!deleteTeam)
	{
		bitStream.Write(team->lootFlag);
		bitStream.Write(static_cast<char>(team->memberIDs.size()));
		for (const auto memberID : team->memberIDs)
		{
			bitStream.Write(memberID);
		}
	}

	Game::server->Send(&bitStream, UNASSIGNED_SYSTEM_ADDRESS, true);
}

std::u16string PlayerContainer::GetName(LWOOBJID playerID) 
{
	const auto& pair = mNames.find(playerID);

	if (pair == mNames.end()) return u"";

	return pair->second;
}

LWOOBJID PlayerContainer::GetId(const std::u16string& playerName) 
{
	for (const auto& pair : mNames)
	{
		if (pair.second == playerName)
		{
			return pair.first;
		}
	}
	
	return LWOOBJID_EMPTY;
}

bool PlayerContainer::GetIsMuted(PlayerData* data) 
{
	return data->muteExpire == 1 || data->muteExpire > time(NULL);
}
