#pragma once
#include <algorithm>
#include <cctype>
#include <chrono>
#include <map>
#include "dCommonVars.h"
#include "RakString.h"
#include <vector>
#include "Game.h"
#include "dServer.h"
#include <unordered_map>
#include "ChatPacketHandler.h"

struct PlayerData {
	LWOOBJID playerID;
	RakNet::RakString playerName;
	SystemAddress sysAddr;
	LWOZONEID zoneID;
	std::vector<FriendData> friends;
	time_t muteExpire;
	bool announced = false; // friends were told they logged in (kept across world changes)
};

struct TeamData {
	LWOOBJID teamID = LWOOBJID_EMPTY; // Internal use
	LWOOBJID leaderID = LWOOBJID_EMPTY;
	std::vector<LWOOBJID> memberIDs {};
	uint8_t lootFlag = 0;
	bool local = false;
	LWOZONEID zoneId = {};
};

class PlayerContainer {
public:
	PlayerContainer();
	~PlayerContainer();

	void InsertPlayer(Packet* packet);
	void RemovePlayer(Packet* packet);
	void RemovePlayer(LWOOBJID playerID);
	// Takes everyone in a world offline (the world stopped or crashed without saying they left).
	void RemovePlayersOf(const SystemAddress& world);
	// Call every frame: tells friends and guild about players who left and didn't show up in another world in time.
	void Update();
	// Like GetPlayerData, but also finds a player who is between two worlds (friend and guild lists show them online).
	PlayerData* GetPlayerDataOrMoving(const LWOOBJID& playerID) {
		if (auto* online = GetPlayerData(playerID)) return online;
		auto it = mLeaving.find(playerID);
		return it != mLeaving.end() ? it->second.data : nullptr;
	}
	// Chat just started, so nobody is online: ends visits the previous run never closed in activity_log.
	void CloseStaleSessions();
	void MuteUpdate(Packet* packet);
	void CreateTeamServer(Packet* packet);
	void PullPlayer(Packet* packet);
	void BroadcastMuteUpdate(LWOOBJID player, time_t time);

	PlayerData* GetPlayerData(const LWOOBJID& playerID) {
		auto it = mPlayers.find(playerID);
		if (it != mPlayers.end()) return it->second;
		return nullptr;
	}

	PlayerData* GetPlayerData(const std::string& playerName) {
		for (auto player : mPlayers) {
			if (player.second) {
				std::string pn = player.second->playerName.C_String();
				if (pn == playerName) return player.second;
			}
		}

		return nullptr;
	}

	PlayerData* GetPlayerDataCaseInsensitive(const std::string& playerName) {
		const auto lower = [](std::string s) {
			std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
			return s;
		};

		auto* exact = GetPlayerData(playerName);
		if (exact) return exact;

		const auto wanted = lower(playerName);
		for (auto player : mPlayers) {
			if (player.second && lower(player.second->playerName.C_String()) == wanted) return player.second;
		}

		return nullptr;
	}

	TeamData* CreateLocalTeam(std::vector<LWOOBJID> members);
	TeamData* CreateTeam(LWOOBJID leader, bool local = false);
	TeamData* GetTeam(LWOOBJID playerID);
	// Adds a member and tells the team's clients (CONFIRM to the new member, ADD_PLAYER to the others).
	// The invite flow adds the member itself (it answers the inviter with FINAL_RESPONSE instead).
	void AddMember(TeamData* team, LWOOBJID playerID);
	void RemoveMember(TeamData* team, LWOOBJID playerID, bool disband, bool kicked, bool leaving, bool silent = false);
	void PromoteMember(TeamData* team, LWOOBJID newLeader);
	void DisbandTeam(TeamData* team);
	void TeamStatusUpdate(TeamData* team);
	void SendTeamStatus(TeamData* team, PlayerData* receiver);
	void UpdateTeamsOnWorld(TeamData* team, bool deleteTeam);
	std::u16string GetName(LWOOBJID playerID);
	std::string GetNameString(LWOOBJID playerID);
	LWOOBJID GetId(const std::u16string& playerName);
	// Team members (name + id) except the two given ids.
	std::vector<ChatPacketHandler::TeamMemberEntry> GetTeamEntries(TeamData* team, LWOOBJID exclude1, LWOOBJID exclude2 = LWOOBJID_EMPTY);
	// Team member whose name matches case-insensitively, or LWOOBJID_EMPTY.
	LWOOBJID FindTeamMember(TeamData* team, const std::string& name);

	// Pending team invites, keyed by invitee (the alpha's invite response carries no inviter id).
	void SetTeamInvite(LWOOBJID invitee, LWOOBJID inviter) { mTeamInvites[invitee] = inviter; }
	bool HasTeamInvite(LWOOBJID invitee) const { return mTeamInvites.find(invitee) != mTeamInvites.end(); }
	LWOOBJID TakeTeamInvite(LWOOBJID invitee) {
		auto it = mTeamInvites.find(invitee);
		if (it == mTeamInvites.end()) return LWOOBJID_EMPTY;
		const auto inviter = it->second;
		mTeamInvites.erase(it);
		return inviter;
	}
	void ClearTeamInvites(LWOOBJID player) {
		mTeamInvites.erase(player);
		for (auto it = mTeamInvites.begin(); it != mTeamInvites.end();) {
			if (it->second == player) it = mTeamInvites.erase(it);
			else ++it;
		}
	}
	bool GetIsMuted(PlayerData* data);

	std::map<LWOOBJID, PlayerData*>& GetAllPlayerData() { return mPlayers; }

private:
	LWOOBJID mTeamIDCounter = 0;
	std::map<LWOOBJID, PlayerData*> mPlayers;

	// Left a world, but may just be changing worlds: "logged out" waits until `until` (chatconfig logout_notify_delay).
	struct Leaving {
		PlayerData* data;
		std::chrono::steady_clock::time_point until;
	};
	std::map<LWOOBJID, Leaving> mLeaving;
	std::vector<TeamData*> mTeams;
	std::unordered_map<LWOOBJID, std::u16string> mNames;
	std::unordered_map<LWOOBJID, LWOOBJID> mTeamInvites;
};

