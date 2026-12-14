#include "PlayerContainer.h"
#include "dNetCommon.h"
#include <iostream>
#include <algorithm>
#include <memory>
#include "Game.h"
#include "dLogger.h"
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

	mPlayers.insert(std::make_pair(data->playerID, data));
	Game::logger->Log("PlayerContainer", "Added user: %s (%llu), zone: %i\n", data->playerName.C_String(), data->playerID, data->zoneID.GetMapID());

	LogActivity(data->playerID, 0, data->zoneID.GetMapID());

	ChatGuilds::OnPlayerOnline(data);
}

void PlayerContainer::RemovePlayer(Packet* packet) {
	CINSTREAM;
	LWOOBJID playerID;
	inStream.Read(playerID); //skip header
	inStream.Read(playerID);

	//Before they get kicked, we need to also send a message to their friends saying that they disconnected.
	auto player = this->GetPlayerData(playerID);

	if (player == nullptr) {
		return;
	}

	for (auto& fr : player->friends) {
		//if (!fr.isOnline) continue;

		auto fd = this->GetPlayerData(fr.friendID);
		if (fd) ChatPacketHandler::SendFriendUpdate(fd, player, 0);
	}

	// Team membership is kept: a zone transfer also removes the player here before the next world adds
	// them back, and the client asks for TEAM_GET_STATUS once it has loaded. The alpha has no
	// "off world" team packet, so teammates are not told. Pending invites to/from the player are dropped.
	ClearTeamInvites(playerID);

	Game::logger->Log("PlayerContainer", "Removed user: %llu\n", playerID);
	mPlayers.erase(playerID);
	ChatGuilds::OnPlayerOffline(player); // after the erase, so the leaver is not counted as online

	LogActivity(playerID, 1, player->zoneID.GetMapID());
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
