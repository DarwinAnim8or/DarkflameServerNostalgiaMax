#pragma once
#include <string>
#include <vector>
#include "dCommonVars.h"
#include "dNetCommon.h"
#include "BitStream.h"

// Readable zone name for a map id (top folder of the zone path), for friend and guild locations.
std::string ChatZoneName(uint32_t mapID);

struct PlayerData;

namespace ChatPacketHandler {
	void HandleFriendlistRequest(Packet* packet);
	// Sends the player their friends list with everyone's current location (shows no message).
	void SendFriendList(PlayerData* player);
	// The player arrived in another world: updates their location in their friends' lists.
	void OnWorldChanged(PlayerData* player);
	void HandleAddFriend(Packet* packet);
	void HandleRemoveFriend(Packet* packet);

	void HandleChatMessage(Packet* packet);
	void HandlePrivateChatMessage(Packet* packet);
	void HandleMinimumChatModeRequest(Packet* packet, bool isPrivate);

	void HandleTeamInvite(Packet* packet);
	void HandleTeamInviteResponse(Packet* packet);
	void HandleTeamLeave(Packet* packet);
	void HandleTeamKick(Packet* packet);
	void HandleTeamPromote(Packet* packet);
	void HandleTeamLootOption(Packet* packet);
	void HandleTeamStatusRequest(Packet* packet);

	// 0.179.12 alpha CLIENT TEAM_* packets (layouts in ChatPacketHandler.cpp). Member lists are
	// (name, id) pairs; names are looked up from PlayerContainer's name cache.
	struct TeamMemberEntry {
		std::string name;
		LWOOBJID id = LWOOBJID_EMPTY;
	};

	void SendTeamInvite(PlayerData* receiver, const std::string& inviterName);
	void SendTeamInviteInitialResponse(PlayerData* receiver, uint8_t responseCode, const std::string& inviteeName);
	void SendTeamInviteFinalResponse(PlayerData* receiver, uint8_t responseCode, const std::string& inviteeName, LWOOBJID inviteeID);
	void SendTeamInviteConfirm(PlayerData* receiver, uint8_t responseCode, uint8_t lootFlag, const std::string& leaderName, LWOOBJID leaderID, const std::vector<TeamMemberEntry>& otherMembers);
	void SendTeamStatus(PlayerData* receiver, uint8_t lootFlag, const std::string& leaderName, LWOOBJID leaderID, const std::vector<TeamMemberEntry>& members);
	void SendTeamSetLoot(PlayerData* receiver, uint8_t lootFlag);
	void SendTeamSetLeader(PlayerData* receiver, const std::string& leaderName);
	void SendTeamAddPlayer(PlayerData* receiver, const std::string& playerName, LWOOBJID playerID);
	void SendTeamRemovePlayer(PlayerData* receiver, const std::string& removedName, LWOOBJID removedID, const std::string& leaderName, bool disband, bool kicked);

	//FriendData is the player we're SENDING this stuff to. Player is the friend that changed state.
	void SendFriendUpdate(PlayerData* friendData, PlayerData* playerData, uint8_t notifyType);

	void SendFriendResponse(PlayerData* receiver, const std::string& friendName, uint8_t responseCode, const PlayerData* friendData = nullptr);
	void SendRemoveFriend(PlayerData* receiver, std::string& personToRemove, bool isSuccessful);
};

