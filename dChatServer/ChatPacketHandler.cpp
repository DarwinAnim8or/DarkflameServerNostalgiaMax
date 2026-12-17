#include "ChatPacketHandler.h"
#include "ChatGuilds.h"
#include "PlayerContainer.h"
#include "Database.h"
#include <algorithm>
#include <vector>
#include "PacketUtils.h"
#include "dMessageIdentifiers.h"
#include "Game.h"
#include "dServer.h"
#include "GeneralUtils.h"
#include "dLogger.h"
#include "CDClientDatabase.h"
#include <unordered_map>

namespace {
void WriteAlphaPrivateChatMessage(
	RakNet::BitStream& bitStream,
	LWOOBJID routeTargetID,
	LWOOBJID headerTargetID,
	uint8_t chatChannel,
	const std::string& senderName,
	LWOOBJID senderID,
	const std::string& recipientName,
	uint8_t responseCode,
	const std::string& message)
{
	PacketUtils::WriteHeader(bitStream, CHAT_INTERNAL, MSG_CHAT_INTERNAL_ROUTE_TO_PLAYER);
	bitStream.Write(routeTargetID);

	// 0.179.12 alpha ChatMessage layout (Process_Chat_PrivateChatMessage @ 0x009a1400):
	//   0x00..0x06 (7B)  PacketHeader (CHAT, MSG_CHAT_PRIVATE_CHAT_MESSAGE)
	//   0x07..0x0e (8B)  unused / target padding
	//   0x0f       (1B)  chatChannel
	//   0x10..0x13 (4B)  messageLength (wchars including NUL)
	//   0x14..0x55 (66B) senderName (WCHAR[33])
	//   0x56..0x5d (8B)  unknownRegion86[8]
	//   0x5e..0x65 (8B)  senderID (LWOOBJID)
	//   0x66..0x67 (2B)  sourceID (u16)
	//   0x68..0xa9 (66B) recipientName (WCHAR[33])
	//   0xaa       (1B)  responseCode (0=sent/ok, 1=not-online, 2=could-not-send, 3=received)
	//   0xab..     (var) message (WCHAR[512])
	PacketUtils::WriteHeader(bitStream, CHAT, MSG_CHAT_PRIVATE_CHAT_MESSAGE);
	bitStream.Write(headerTargetID);
	bitStream.Write<uint8_t>(chatChannel);
	bitStream.Write<uint32_t>(static_cast<uint32_t>(std::min<size_t>(message.size(), 511) + 1));
	PacketUtils::WritePacketWString(senderName, 33, &bitStream);
	bitStream.Write<uint64_t>(0); // unknownRegion86[8] @ 0x56
	bitStream.Write(senderID);    // senderID @ 0x5e
	bitStream.Write<uint16_t>(0); // sourceID @ 0x66
	PacketUtils::WritePacketWString(recipientName, 33, &bitStream);
	bitStream.Write<uint8_t>(responseCode); // responseCode @ 0xaa
	PacketUtils::WritePacketWString(message, 512, &bitStream);
}

// The `friends` table stores charinfo ids (no object flag bits); the chat server tracks players by
// their full object id (OBJECT_BIT_CHARACTER | OBJECT_BIT_PERSISTENT set).
LWOOBJID ToCharID(LWOOBJID id) {
	id = GeneralUtils::ClearBit(id, OBJECT_BIT_CHARACTER);
	id = GeneralUtils::ClearBit(id, OBJECT_BIT_PERSISTENT);
	return id;
}

}

// Zone name for a map id, taken from the top folder of ZoneTable.zoneName
// ("Gnarled Forest/nd_gnarled_forest.luz" -> "Gnarled Forest"). Cached; falls back to the id.
std::string ChatZoneName(uint32_t mapID) {
	static std::unordered_map<uint32_t, std::string> cache;
	const auto it = cache.find(mapID);
	if (it != cache.end()) return it->second;

	std::string name;
	try {
		auto query = CDClientDatabase::ExecuteQuery("SELECT zoneName FROM ZoneTable WHERE zoneID = " + std::to_string(mapID) + " LIMIT 1;");
		if (!query.eof()) {
			std::string path = query.getStringField(0, "");
			if (path.rfind("01_Live_Maps", 0) == 0 && path.size() > 13) path = path.substr(13);
			name = path.substr(0, path.find_first_of("/\\"));
			if (name.find('.') != std::string::npos) name.clear(); // no folder, just a file name
			std::replace(name.begin(), name.end(), '_', ' ');
		}
	} catch (CppSQLite3Exception& ex) {
		Game::logger->Log("ChatPacketHandler", "Zone name lookup for %u failed: %s\n", mapID, ex.errorMessage());
	}

	if (name.empty()) name = std::to_string(mapID);
	cache[mapID] = name;
	return name;
}

namespace {
LWOOBJID ToObjectID(LWOOBJID id) {
	id = GeneralUtils::SetBit(id, OBJECT_BIT_CHARACTER);
	id = GeneralUtils::SetBit(id, OBJECT_BIT_PERSISTENT);
	return id;
}

// The alpha friends list has a free-form "location" string per friend and shows it as is,
// so send a readable zone name ("Gnarled Forest") rather than a bare map id.
std::string FriendLocation(const PlayerData* player) {
	if (player == nullptr) return "Offline";
	return ChatZoneName(player->zoneID.GetMapID());
}

std::string LookupCharacterName(LWOOBJID charID) {
	std::string name;
	auto stmt = Database::CreatePreppedStmt("SELECT name FROM charinfo WHERE id = ? LIMIT 1");
	stmt->setUInt64(1, charID);
	auto res = stmt->executeQuery();
	while (res->next()) {
		name = res->getString(1);
	}
	delete res;
	delete stmt;
	return name;
}

void EraseFriend(PlayerData* player, LWOOBJID friendID) {
	auto& friends = player->friends;
	friends.erase(std::remove_if(friends.begin(), friends.end(), [friendID](const FriendData& fd) {
		return fd.friendID == friendID;
	}), friends.end());
}
}

extern PlayerContainer playerContainer;

void ChatPacketHandler::HandleFriendlistRequest(Packet* packet) {
	CINSTREAM;
	LWOOBJID playerID = 0;
	inStream.Read(playerID);
	inStream.Read(playerID);

	auto player = playerContainer.GetPlayerData(playerID);
	if (!player) return;

	const LWOOBJID charID = ToCharID(playerID);

	auto stmt = Database::CreatePreppedStmt("SELECT player_id, friend_id, best_friend FROM friends WHERE player_id = ? OR friend_id = ?");
	stmt->setUInt64(1, charID);
	stmt->setUInt64(2, charID);

	std::vector<FriendData> friends;

	auto res = stmt->executeQuery();
	while (res->next()) {
		LWOOBJID otherCharID = res->getInt64(1);
		if (otherCharID == charID) otherCharID = res->getInt64(2);
		if (otherCharID == charID) continue;

		const LWOOBJID otherID = ToObjectID(otherCharID);
		const bool duplicate = std::any_of(friends.begin(), friends.end(), [otherID](const FriendData& fd) {
			return fd.friendID == otherID;
		});
		if (duplicate) continue;

		FriendData fd;
		fd.isFTP = false;
		fd.friendID = otherID;
		fd.isBestFriend = res->getInt(3) == 2;
		fd.friendName = LookupCharacterName(otherCharID);
		if (fd.friendName.empty()) continue; // deleted character

		auto fr = playerContainer.GetPlayerDataOrMoving(fd.friendID);
		if (fr) {
			fd.isOnline = true;
			fd.zoneID = fr->zoneID;

			//Since this friend is online, we need to update them on the fact that we've just logged in (not after a
			//world change; a friend between worlds gets a fresh list when they arrive):
			if (!player->announced && playerContainer.GetPlayerData(fd.friendID) != nullptr) SendFriendUpdate(fr, player, 1);
		} else {
			fd.isOnline = false;
			fd.zoneID = LWOZONEID();
		}

		friends.push_back(fd);
	}

	delete res;
	delete stmt;

	player->friends = friends;
	player->announced = true;

	SendFriendList(player);
}

void ChatPacketHandler::OnWorldChanged(PlayerData* player) {
	if (!player) return;
	for (const auto& fr : player->friends) {
		auto* online = playerContainer.GetPlayerData(fr.friendID);
		if (online) SendFriendList(online);
	}
}

void ChatPacketHandler::SendFriendList(PlayerData* player) {
	if (!player) return;
	const auto& friends = player->friends;

	// 0.179.12 alpha GetFriendsListResponse (Process_Chat_GetFriendsListResponse @ 0x009a2370,
	// records parsed by LWOFriendsListComponent::InitFriendsList, iSendMessage case 0xfc):
	//   +0x07 u8   responseCode (must be 0, else the list is ignored)
	//   +0x08 u16  unused
	//   +0x0a u16  count (0 = list left untouched)
	//   +0x0c      count x { u8 online; wchar location[33]; wchar name[33] }  (133 bytes each; order confirmed in game)
	// This is not the 1.10.64 FriendData record. The client replaces its whole list and refreshes the window without
	// a chat line, so this also serves to update a friend's location.
	CBITSTREAM;
	PacketUtils::WriteHeader(bitStream, CHAT_INTERNAL, MSG_CHAT_INTERNAL_ROUTE_TO_PLAYER);
	bitStream.Write(player->playerID);

	PacketUtils::WriteHeader(bitStream, CLIENT, MSG_CLIENT_GET_FRIENDS_LIST_RESPONSE);
	bitStream.Write<uint8_t>(0);
	bitStream.Write<uint16_t>(0);
	bitStream.Write<uint16_t>(static_cast<uint16_t>(friends.size()));

	for (const auto& data : friends) {
		const auto* online = playerContainer.GetPlayerDataOrMoving(data.friendID);
		bitStream.Write<uint8_t>(online != nullptr);
		// Observed in game: the list shows these two fields swapped when name comes first (the
		// AddFriendResponse/UpdateFriendNotify packets are name, location and display correctly),
		// so the list record is { online; location; name }.
		PacketUtils::WritePacketWString(FriendLocation(online), 33, &bitStream);
		PacketUtils::WritePacketWString(data.friendName, 33, &bitStream);
	}

	SystemAddress sysAddr = player->sysAddr;
	SEND_PACKET;
}

void ChatPacketHandler::HandleAddFriend(Packet* packet) {
	CINSTREAM;
	LWOOBJID playerID;
	inStream.Read(playerID);
	inStream.Read(playerID);

	// Alpha ADD_FRIEND (built in LWOFriendsListComponent::iSendMessage case 0xf9):
	//   hdr(7) objid(8) wchar name[33] @ inner 0x0f -> forwarded 0x14
	std::string requestedName = PacketUtils::ReadString(0x14, packet, true);

	auto* player = playerContainer.GetPlayerData(playerID);
	if (!player) return;

	const LWOOBJID charID = ToCharID(playerID);

	LWOOBJID friendCharID = 0;
	std::string friendName = requestedName;
	{
		auto stmt = Database::CreatePreppedStmt("SELECT id, name FROM charinfo WHERE name = ? LIMIT 1");
		stmt->setString(1, requestedName.c_str());
		auto res = stmt->executeQuery();
		while (res->next()) {
			friendCharID = res->getInt64(1);
			friendName = res->getString(2);
		}
		delete res;
		delete stmt;
	}

	if (friendCharID == 0) {
		SendFriendResponse(player, requestedName, 2); // MSG_GENERIC_NAME_IS_NOT_VALID_PLAYER
		return;
	}

	friendCharID = ToCharID(friendCharID);

	if (friendCharID == charID) {
		SendFriendResponse(player, friendName, 3); // MSG_FRIEND_COULD_NOT_ADD_NAME
		return;
	}

	bool alreadyFriends = false;
	{
		auto stmt = Database::CreatePreppedStmt("SELECT 1 FROM friends WHERE (player_id = ? AND friend_id = ?) OR (player_id = ? AND friend_id = ?) LIMIT 1");
		stmt->setUInt64(1, charID);
		stmt->setUInt64(2, friendCharID);
		stmt->setUInt64(3, friendCharID);
		stmt->setUInt64(4, charID);
		auto res = stmt->executeQuery();
		alreadyFriends = res->next();
		delete res;
		delete stmt;
	}

	if (alreadyFriends) {
		SendFriendResponse(player, friendName, 1); // MSG_FRIEND_NAME_IS_ALREADY_FRIEND
		return;
	}

	{
		auto stmt = Database::CreatePreppedStmt("INSERT INTO `friends`(`player_id`, `friend_id`, `best_friend`) VALUES (?,?,?)");
		stmt->setUInt64(1, charID);
		stmt->setUInt64(2, friendCharID);
		stmt->setInt(3, 0);
		stmt->execute();
		delete stmt;
	}

	// The alpha has no accept step, so the friendship is mutual straight away:
	// tell both sides (if the other one is online) so their lists update.
	auto* other = playerContainer.GetPlayerData(ToObjectID(friendCharID));

	SendFriendResponse(player, friendName, 0, other);
	FriendData added;
	added.friendID = ToObjectID(friendCharID);
	added.friendName = friendName;
	added.isOnline = other != nullptr;
	if (other) added.zoneID = other->zoneID;
	player->friends.push_back(added);

	if (other) {
		const std::string playerName = player->playerName.C_String();
		SendFriendResponse(other, playerName, 0, player);
		FriendData reverse;
		reverse.friendID = player->playerID;
		reverse.friendName = playerName;
		reverse.isOnline = true;
		reverse.zoneID = player->zoneID;
		other->friends.push_back(reverse);
	}
}

void ChatPacketHandler::HandleRemoveFriend(Packet* packet) {
	CINSTREAM;
	LWOOBJID playerID;
	inStream.Read(playerID);
	inStream.Read(playerID);

	// Alpha REMOVE_FRIEND (built in LWOFriendsListComponent::iSendMessage case 0x103): same layout as
	// ADD_FRIEND, name @ forwarded 0x14.
	std::string friendName = PacketUtils::ReadString(0x14, packet, true);

	auto* player = playerContainer.GetPlayerData(playerID);
	if (!player) return;

	const LWOOBJID charID = ToCharID(playerID);

	// Query the DB since you can remove friends while they're offline.
	LWOOBJID friendCharID = 0;
	{
		auto stmt = Database::CreatePreppedStmt("SELECT id, name FROM charinfo WHERE name = ? LIMIT 1");
		stmt->setString(1, friendName.c_str());
		auto res = stmt->executeQuery();
		while (res->next()) {
			friendCharID = ToCharID(res->getInt64(1));
			friendName = res->getString(2);
		}
		delete res;
		delete stmt;
	}

	int removed = 0;
	if (friendCharID != 0) {
		auto stmt = Database::CreatePreppedStmt("DELETE FROM `friends` WHERE (player_id = ? AND friend_id = ?) OR (player_id = ? AND friend_id = ?)");
		stmt->setUInt64(1, charID);
		stmt->setUInt64(2, friendCharID);
		stmt->setUInt64(3, friendCharID);
		stmt->setUInt64(4, charID);
		removed = stmt->executeUpdate();
		delete stmt;
	}

	SendRemoveFriend(player, friendName, removed > 0);
	if (removed == 0) return;

	const LWOOBJID friendID = ToObjectID(friendCharID);
	EraseFriend(player, friendID);

	auto* other = playerContainer.GetPlayerData(friendID);
	if (!other) return;

	std::string playerName = player->playerName.C_String();
	SendRemoveFriend(other, playerName, true);
	EraseFriend(other, player->playerID);
}

void ChatPacketHandler::HandleChatMessage(Packet* packet) 
{
	CINSTREAM;
	LWOOBJID playerID = LWOOBJID_EMPTY;
	inStream.Read(playerID);
	inStream.Read(playerID);

	auto* sender = playerContainer.GetPlayerData(playerID);

	if (sender == nullptr) return;

	if (playerContainer.GetIsMuted(sender)) return;

	const auto senderName = std::string(sender->playerName.C_String());

	inStream.SetReadOffset(0x14 * 8);

	uint8_t channel = 0;
	inStream.Read(channel);
	
	// Alpha SendChatGeneral places message at inner+0x68 -> forwarded[0x6d]
	std::string message = PacketUtils::ReadString(0x6D, packet, true);

	Game::logger->Log("ChatPacketHandler", "Got a message from (%s) [%d]: %s\n", senderName.c_str(), channel, message.c_str());

	//PacketUtils::SavePacket("chat.bin", reinterpret_cast<char*>(packet->data), packet->length);

	// Channel 8 is team chat, 9 is guild chat (both go to every online member, the sender included).
	std::vector<PlayerData*> recipients;
	if (channel == 8) {
		auto* team = playerContainer.GetTeam(playerID);
		if (team == nullptr) return;
		for (const auto memberId : team->memberIDs) {
			auto* member = playerContainer.GetPlayerData(memberId);
			if (member != nullptr) recipients.push_back(member);
		}
	} else if (channel == 9) {
		recipients = ChatGuilds::GetOnlineGuildmates(playerID);
	} else {
		return;
	}

	for (auto* otherMember : recipients)
	{

		const auto otherName = std::string(otherMember->playerName.C_String());

		CBITSTREAM;
		WriteAlphaPrivateChatMessage(
			bitStream,
			otherMember->playerID,
			otherMember->playerID,
			channel,
			senderName,
			sender->playerID,
			otherName,
			0,
			message);

		SystemAddress sysAddr = otherMember->sysAddr;
		SEND_PACKET;
	}
}

void ChatPacketHandler::HandlePrivateChatMessage(Packet* packet) {
	LWOOBJID senderID = PacketUtils::ReadPacketS64(0x08, packet);
	// Alpha SendChatPrivate places receiver_name at inner+0x68 -> forwarded[0x6d]
	// and message at inner+0xab -> forwarded[0xb0].
	std::string receiverName = PacketUtils::ReadString(0x6D, packet, true);
	std::string message = PacketUtils::ReadString(0xB0, packet, true);

	//Get the bois:
	auto goonA = playerContainer.GetPlayerData(senderID);
	if (!goonA) return;

	if (playerContainer.GetIsMuted(goonA)) return;

	std::string goonAName = goonA->playerName.C_String();
	// Names are typed by hand in the whisper box: match them case-insensitively.
	auto goonB = playerContainer.GetPlayerDataCaseInsensitive(receiverName);

	// Whispering yourself would route both the sender's echo and the "received" copy back to the
	// sender (two lines, both from yourself). The slash command refuses it client-side; refuse it
	// here too for the chat box.
	if (goonB == goonA) {
		CBITSTREAM;
		WriteAlphaPrivateChatMessage(
			bitStream,
			goonA->playerID,
			goonA->playerID,
			7,
			goonAName,
			goonA->playerID,
			receiverName,
			2, // MSG_WHISPER_WHISPER_TO_NAME_COULD_NOT_BE_SENT
			message);

		SystemAddress sysAddr = goonA->sysAddr;
		SEND_PACKET;
		return;
	}

	if (!goonB) {
		CBITSTREAM;
		WriteAlphaPrivateChatMessage(
			bitStream,
			goonA->playerID,
			goonA->playerID,
			7,
			goonAName,
			goonA->playerID,
			receiverName,
			1, // not online
			message);

		SystemAddress sysAddr = goonA->sysAddr;
		SEND_PACKET;
		return;
	}

	std::string goonBName = goonB->playerName.C_String();

	//To the sender:
	{
		CBITSTREAM;
		WriteAlphaPrivateChatMessage(
			bitStream,
			goonA->playerID,
			goonA->playerID,
			7,
			goonAName,
			goonA->playerID,
			goonBName,
			0, // success
			message);

		SystemAddress sysAddr = goonA->sysAddr;
		SEND_PACKET;
	}

	//To the receiver:
	{
		CBITSTREAM;
		WriteAlphaPrivateChatMessage(
			bitStream,
			goonB->playerID,
			goonA->playerID,
			7,
			goonAName,
			goonA->playerID,
			goonBName,
			3, // new whisper
			message);

		SystemAddress sysAddr = goonB->sysAddr;
		SEND_PACKET;
	}
}

void ChatPacketHandler::HandleMinimumChatModeRequest(Packet* packet, bool isPrivate) {
	// Forwarded offsets are the alpha request's offsets + 5 (see HandlePrivateChatMessage).
	// LwoChatBox::RequestMinimumChatMode (0x008c6eb0): channel u8 @0x0f, private adds wsRecipient[33] @0x10.
	const LWOOBJID senderID = PacketUtils::ReadPacketS64(0x08, packet);
	auto* sender = playerContainer.GetPlayerData(senderID);
	if (sender == nullptr) return;

	const uint8_t channel = packet->length > 0x14 ? packet->data[0x14] : 0;
	const std::string recipient = isPrivate ? PacketUtils::ReadString(0x15, packet, true) : "";

	// Chat mode follows the GM level (UpdateChatMode); general chat runs at the civilian mode 0 and the
	// world's moderation check filters the text, so answer 0 for every channel.
	const uint8_t chatMode = 0;

	CBITSTREAM;
	PacketUtils::WriteHeader(bitStream, CHAT_INTERNAL, MSG_CHAT_INTERNAL_ROUTE_TO_PLAYER);
	bitStream.Write(sender->playerID);

	// Process_Chat_MinimumChatModeResponse(Private) (0x009a10d0 / 0x009a1200): mode @7, channel @8, wsRecipient[33] @9.
	PacketUtils::WriteHeader(bitStream, CLIENT, isPrivate ? MSG_CLIENT_MINIMUM_CHAT_MODE_RESPONSE_PRIVATE : MSG_CLIENT_MINIMUM_CHAT_MODE_RESPONSE);
	bitStream.Write<uint8_t>(chatMode);
	bitStream.Write<uint8_t>(channel);
	if (isPrivate) {
		PacketUtils::WritePacketWString(recipient, 33, &bitStream);
	}

	SystemAddress sysAddr = sender->sysAddr;
	SEND_PACKET;
}

// ---------------------------------------------------------------------------------------------------
// Teams, 0.179.12 alpha protocol (all binary-verified in LEGO_MMOG_alpha.exe).
//
// Requests (CHAT, client -> world ROUTE_PACKET -> here; forwarded offset = client offset + 5, the
// sender's object id the world inserted is at 0x08):
//   13 TEAM_INVITE           wchar name[33] @0x14        (LWOTeamsComponent::InvitePlayer 0x00d74400)
//   14 TEAM_INVITE_RESPONSE  u8 declined @0x14           (iSendMessage 0x00d71fd0, msg-box case 0x1d8)
//                            NOTE: no inviter/leader id: the server has to remember who invited whom.
//   15 TEAM_KICK             wchar name[33] @0x14        (0x00d74ae0)
//   16 TEAM_LEAVE            -                           (LeaveTeam 0x00d747e0)
//   17 TEAM_SET_LOOT         u8 option @0x14 (0 rr, 1 ffa) (SetTeamLoot 0x00d749c0)
//   18 TEAM_SET_LEADER       wchar name[33] @0x14        (0x00d74c70)
//   19 TEAM_GET_STATUS       -                           (GetTeamStatusFromServer 0x00d71f40)
//
// Replies (CLIENT, routed; client offsets, +0x07 = first byte after WriteHeader):
//   38 TEAM_INVITE          @0x009a3090 +07 wchar inviterName[33]
//   39 INITIAL_RESPONSE     @0x009a3430 +07 u8 code (0 sent, 1 not online, 2 already in a team,
//                                       3 invite pending, else could not invite), +08 wchar name[33]
//   40 FINAL_RESPONSE       @0x009a3730 +07 u8 code (0 accepted, 1 declined, 2 not online, else failed),
//                                       +08 u8 unused, +09 wchar name[33], +4b i64 id.
//                                       On accept a client without a team adds itself as leader first.
//   41 INVITE_CONFIRM       @0x009a3d90 +07 u8 code (0 ok), +08 u8 loot, +09 wchar leaderName[33],
//                                       +4b i64 leaderID, +53 u8 count, +54 count x { wchar name[33], i64 id }
//                                       (everyone but the leader and the receiver; it adds itself last)
//   42 SET_LOOT             @0x009a5160 +07 u8 (1 = free for all, else round robin) - chat line only
//   43 SET_LEADER           @0x009a4f10 +07 wchar leaderName[33]
//   44 ADD_PLAYER           @0x009a42e0 +07 u8 unused, +08 wchar name[33], +4a i64 id
//   45 REMOVE_PLAYER        @0x009a45b0 +07 u8 unused, +08 wchar name[33], +4a wchar leaderName[33],
//                                       +8c i64 id, +94 u8 disband, +95 u8 kicked
//   46 GET_STATUS_RESPONSE  @0x009a4c40 +07 u8 inTeam (must be 1), +08 u8 loot, +09 wchar leaderName[33],
//                                       +4b i64 leaderID, +53 u8 count, +54 count x { wchar name[33], i64 id }
//                                       (everyone but the leader); only applied by a client with no team.
// ---------------------------------------------------------------------------------------------------
namespace {
constexpr size_t kMaxTeamSize = 4;

std::string ReadTeamName(Packet* packet) {
	if (packet->length <= 0x14) return "";
	return PacketUtils::ReadString(0x14, packet, true);
}

void BeginTeamRoute(RakNet::BitStream& bitStream, const PlayerData* receiver, uint32_t messageID) {
	PacketUtils::WriteHeader(bitStream, CHAT_INTERNAL, MSG_CHAT_INTERNAL_ROUTE_TO_PLAYER);
	bitStream.Write(receiver->playerID);
	PacketUtils::WriteHeader(bitStream, CLIENT, messageID);
}

void WriteTeamName(RakNet::BitStream& bitStream, const std::string& name) {
	// 32 characters + terminator; the client copies these with wcscpy-style reads.
	PacketUtils::WritePacketWString(name.size() > 32 ? name.substr(0, 32) : name, 33, &bitStream);
}

void WriteTeamMembers(RakNet::BitStream& bitStream, const std::vector<ChatPacketHandler::TeamMemberEntry>& members) {
	const auto count = std::min<size_t>(members.size(), 0xFF);
	bitStream.Write<uint8_t>(static_cast<uint8_t>(count));
	for (size_t i = 0; i < count; i++) {
		WriteTeamName(bitStream, members[i].name);
		bitStream.Write(members[i].id);
	}
}

LWOOBJID ReadTeamSender(Packet* packet) {
	return PacketUtils::ReadPacketS64(0x08, packet);
}
}

void ChatPacketHandler::HandleTeamInvite(Packet* packet)
{
	const LWOOBJID playerID = ReadTeamSender(packet);
	const std::string invitedName = ReadTeamName(packet);

	auto* player = playerContainer.GetPlayerData(playerID);

	if (player == nullptr) return;

	Game::logger->Log("ChatPacketHandler", "Got team invite: %llu -> %s\n", playerID, invitedName.c_str());

	// Names are typed by hand (/teaminvite): match them case-insensitively.
	auto* other = playerContainer.GetPlayerDataCaseInsensitive(invitedName);

	if (other == nullptr)
	{
		SendTeamInviteInitialResponse(player, 1, invitedName); // MSG_GENERIC_NAME_IS_NOT_ONLINE
		return;
	}

	const std::string otherName = other->playerName.C_String();

	if (other == player)
	{
		SendTeamInviteInitialResponse(player, 4, otherName); // MSG_TEAM_COULD_NOT_INVITE_NAME
		return;
	}

	if (playerContainer.GetTeam(other->playerID) != nullptr)
	{
		SendTeamInviteInitialResponse(player, 2, otherName); // MSG_TEAM_NAME_IS_ALREADY_IN_A_TEAM
		return;
	}

	if (playerContainer.HasTeamInvite(other->playerID))
	{
		SendTeamInviteInitialResponse(player, 3, otherName); // MSG_TEAM_NAME_ALREADY_HAS_A_TEAM_INVITE_PENDING
		return;
	}

	auto* team = playerContainer.GetTeam(playerID);

	// The client only lets the leader invite (MSG_TEAM_NOT_TEAM_LEADER); keep the server honest too.
	if (team != nullptr && (team->leaderID != playerID || team->memberIDs.size() >= kMaxTeamSize))
	{
		SendTeamInviteInitialResponse(player, 4, otherName);
		return;
	}

	// The team itself is only made once the invite is accepted.
	playerContainer.SetTeamInvite(other->playerID, playerID);

	SendTeamInvite(other, player->playerName.C_String());
	SendTeamInviteInitialResponse(player, 0, otherName);
}

void ChatPacketHandler::HandleTeamInviteResponse(Packet* packet)
{
	const LWOOBJID playerID = ReadTeamSender(packet);
	const bool declined = packet->length > 0x14 && packet->data[0x14] != 0;

	auto* player = playerContainer.GetPlayerData(playerID);

	if (player == nullptr) return;

	const LWOOBJID inviterID = playerContainer.TakeTeamInvite(playerID);

	Game::logger->Log("ChatPacketHandler", "Team invite response: %llu -> inviter %llu (declined %d)\n", playerID, inviterID, declined ? 1 : 0);

	// The client sends this for any team message box it closes; with no pending invite there is nothing to answer.
	if (inviterID == LWOOBJID_EMPTY) return;

	const std::string playerName = player->playerName.C_String();
	auto* inviter = playerContainer.GetPlayerData(inviterID);

	if (declined)
	{
		if (inviter != nullptr) SendTeamInviteFinalResponse(inviter, 1, playerName, playerID); // declined
		return;
	}

	if (inviter == nullptr)
	{
		SendTeamInviteConfirm(player, 1, 0, "", LWOOBJID_EMPTY, {}); // MSG_TEAM_NOT_BE_ADDED_TO_THE_TEAM
		return;
	}

	auto* team = playerContainer.GetTeam(inviterID);

	const bool failed = playerContainer.GetTeam(playerID) != nullptr ||
		(team != nullptr && (team->leaderID != inviterID || team->memberIDs.size() >= kMaxTeamSize));

	if (failed)
	{
		SendTeamInviteConfirm(player, 1, 0, "", LWOOBJID_EMPTY, {});
		SendTeamInviteFinalResponse(inviter, 3, playerName, playerID); // MSG_TEAM_COULD_NOT_INVITE_NAME
		return;
	}

	if (team == nullptr)
	{
		team = playerContainer.CreateTeam(inviterID); // just the leader, nothing is sent
	}

	// Inviter: "<name> accepted" and its client adds the member (creating its own team entry first if
	// it had none). Everyone else already in the team gets ADD_PLAYER, the new member gets CONFIRM.
	SendTeamInviteFinalResponse(inviter, 0, playerName, playerID);

	for (const auto memberId : team->memberIDs)
	{
		if (memberId == inviterID) continue;

		auto* otherMember = playerContainer.GetPlayerData(memberId);

		if (otherMember != nullptr) SendTeamAddPlayer(otherMember, playerName, playerID);
	}

	team->memberIDs.push_back(playerID);

	SendTeamInviteConfirm(player, 0, team->lootFlag, playerContainer.GetNameString(team->leaderID), team->leaderID,
		playerContainer.GetTeamEntries(team, team->leaderID, playerID));

	playerContainer.UpdateTeamsOnWorld(team, false);
}

void ChatPacketHandler::HandleTeamLeave(Packet* packet)
{
	const LWOOBJID playerID = ReadTeamSender(packet);

	auto* team = playerContainer.GetTeam(playerID);

	Game::logger->Log("ChatPacketHandler", "(%llu) leaving team\n", playerID);

	if (team != nullptr)
	{
		playerContainer.RemoveMember(team, playerID, false, false, true);
	}
}

void ChatPacketHandler::HandleTeamKick(Packet* packet)
{
	const LWOOBJID playerID = ReadTeamSender(packet);
	const std::string kickedPlayer = ReadTeamName(packet);

	Game::logger->Log("ChatPacketHandler", "(%llu) kicking (%s) from team\n", playerID, kickedPlayer.c_str());

	auto* team = playerContainer.GetTeam(playerID);

	if (team == nullptr || team->leaderID != playerID) return;

	const LWOOBJID kickedId = playerContainer.FindTeamMember(team, kickedPlayer);

	if (kickedId == LWOOBJID_EMPTY || kickedId == playerID) return;

	playerContainer.RemoveMember(team, kickedId, false, true, false);
}

void ChatPacketHandler::HandleTeamPromote(Packet* packet)
{
	const LWOOBJID playerID = ReadTeamSender(packet);
	const std::string promotedPlayer = ReadTeamName(packet);

	Game::logger->Log("ChatPacketHandler", "(%llu) promoting (%s) to team leader\n", playerID, promotedPlayer.c_str());

	auto* team = playerContainer.GetTeam(playerID);

	if (team == nullptr || team->leaderID != playerID) return;

	const LWOOBJID promotedId = playerContainer.FindTeamMember(team, promotedPlayer);

	if (promotedId == LWOOBJID_EMPTY || promotedId == playerID) return;

	playerContainer.PromoteMember(team, promotedId);
}

void ChatPacketHandler::HandleTeamLootOption(Packet* packet)
{
	const LWOOBJID playerID = ReadTeamSender(packet);

	if (packet->length <= 0x14) return;

	const uint8_t option = packet->data[0x14];

	if (option > 1) return; // the client only sends 0 (round robin) or 1 (free for all)

	auto* team = playerContainer.GetTeam(playerID);

	if (team == nullptr || team->leaderID != playerID) return;

	team->lootFlag = option;

	for (const auto memberId : team->memberIDs)
	{
		auto* otherMember = playerContainer.GetPlayerData(memberId);

		if (otherMember != nullptr) SendTeamSetLoot(otherMember, option);
	}

	playerContainer.UpdateTeamsOnWorld(team, false);
}

void ChatPacketHandler::HandleTeamStatusRequest(Packet* packet)
{
	const LWOOBJID playerID = ReadTeamSender(packet);

	auto* team = playerContainer.GetTeam(playerID);
	auto* data = playerContainer.GetPlayerData(playerID);

	if (team == nullptr || data == nullptr) return;

	// Minigame (local) teams only live in the zone they were made for.
	if (team->local && (data->zoneID.GetMapID() != team->zoneId.GetMapID() || data->zoneID.GetCloneID() != team->zoneId.GetCloneID()))
	{
		playerContainer.RemoveMember(team, playerID, false, false, true, true);

		return;
	}

	if (team->memberIDs.size() <= 1)
	{
		playerContainer.DisbandTeam(team);

		return;
	}

	// Sent after every zone load; the client only applies it when it has no team yet (it doesn't keep
	// the team across a world change), so this rebuilds the team UI.
	playerContainer.SendTeamStatus(team, data);

	playerContainer.UpdateTeamsOnWorld(team, false);
}

void ChatPacketHandler::SendTeamInvite(PlayerData* receiver, const std::string& inviterName)
{
	CBITSTREAM;
	BeginTeamRoute(bitStream, receiver, MSG_CLIENT_TEAM_INVITE);
	WriteTeamName(bitStream, inviterName);

	SystemAddress sysAddr = receiver->sysAddr;
	SEND_PACKET;
}

void ChatPacketHandler::SendTeamInviteInitialResponse(PlayerData* receiver, uint8_t responseCode, const std::string& inviteeName)
{
	CBITSTREAM;
	BeginTeamRoute(bitStream, receiver, MSG_CLIENT_TEAM_INVITE_INITIAL_RESPONSE);
	bitStream.Write<uint8_t>(responseCode);
	WriteTeamName(bitStream, inviteeName);

	SystemAddress sysAddr = receiver->sysAddr;
	SEND_PACKET;
}

void ChatPacketHandler::SendTeamInviteFinalResponse(PlayerData* receiver, uint8_t responseCode, const std::string& inviteeName, LWOOBJID inviteeID)
{
	CBITSTREAM;
	BeginTeamRoute(bitStream, receiver, MSG_CLIENT_TEAM_INVITE_FINAL_RESPONSE);
	bitStream.Write<uint8_t>(responseCode);
	bitStream.Write<uint8_t>(0); // +0x08, not read
	WriteTeamName(bitStream, inviteeName);
	bitStream.Write(inviteeID);

	SystemAddress sysAddr = receiver->sysAddr;
	SEND_PACKET;
}

void ChatPacketHandler::SendTeamInviteConfirm(PlayerData* receiver, uint8_t responseCode, uint8_t lootFlag, const std::string& leaderName, LWOOBJID leaderID, const std::vector<TeamMemberEntry>& otherMembers)
{
	CBITSTREAM;
	BeginTeamRoute(bitStream, receiver, MSG_CLIENT_TEAM_INVITE_CONFIRM);
	bitStream.Write<uint8_t>(responseCode);
	bitStream.Write<uint8_t>(lootFlag);
	WriteTeamName(bitStream, leaderName);
	bitStream.Write(leaderID);
	WriteTeamMembers(bitStream, otherMembers);

	SystemAddress sysAddr = receiver->sysAddr;
	SEND_PACKET;
}

void ChatPacketHandler::SendTeamStatus(PlayerData* receiver, uint8_t lootFlag, const std::string& leaderName, LWOOBJID leaderID, const std::vector<TeamMemberEntry>& members)
{
	CBITSTREAM;
	BeginTeamRoute(bitStream, receiver, MSG_CLIENT_TEAM_GET_STATUS_RESPONSE);
	bitStream.Write<uint8_t>(1); // in a team
	bitStream.Write<uint8_t>(lootFlag);
	WriteTeamName(bitStream, leaderName);
	bitStream.Write(leaderID);
	WriteTeamMembers(bitStream, members);

	SystemAddress sysAddr = receiver->sysAddr;
	SEND_PACKET;
}

void ChatPacketHandler::SendTeamSetLoot(PlayerData* receiver, uint8_t lootFlag)
{
	CBITSTREAM;
	BeginTeamRoute(bitStream, receiver, MSG_CLIENT_TEAM_SET_LOOT);
	bitStream.Write<uint8_t>(lootFlag);

	SystemAddress sysAddr = receiver->sysAddr;
	SEND_PACKET;
}

void ChatPacketHandler::SendTeamSetLeader(PlayerData* receiver, const std::string& leaderName)
{
	CBITSTREAM;
	BeginTeamRoute(bitStream, receiver, MSG_CLIENT_TEAM_SET_LEADER);
	WriteTeamName(bitStream, leaderName);

	SystemAddress sysAddr = receiver->sysAddr;
	SEND_PACKET;
}

void ChatPacketHandler::SendTeamAddPlayer(PlayerData* receiver, const std::string& playerName, LWOOBJID playerID)
{
	CBITSTREAM;
	BeginTeamRoute(bitStream, receiver, MSG_CLIENT_TEAM_ADD_PLAYER);
	bitStream.Write<uint8_t>(0); // +0x07, not read
	WriteTeamName(bitStream, playerName);
	bitStream.Write(playerID);

	SystemAddress sysAddr = receiver->sysAddr;
	SEND_PACKET;
}

void ChatPacketHandler::SendTeamRemovePlayer(PlayerData* receiver, const std::string& removedName, LWOOBJID removedID, const std::string& leaderName, bool disband, bool kicked)
{
	CBITSTREAM;
	BeginTeamRoute(bitStream, receiver, MSG_CLIENT_TEAM_REMOVE_PLAYER);
	bitStream.Write<uint8_t>(0); // +0x07, not read
	WriteTeamName(bitStream, removedName);
	WriteTeamName(bitStream, leaderName);
	bitStream.Write(removedID);
	bitStream.Write<uint8_t>(disband ? 1 : 0);
	bitStream.Write<uint8_t>(kicked ? 1 : 0);

	SystemAddress sysAddr = receiver->sysAddr;
	SEND_PACKET;
}

void ChatPacketHandler::SendFriendUpdate(PlayerData* friendData, PlayerData* playerData, uint8_t notifyType) {
	// 0.179.12 alpha UpdateFriendNotify (Process_Chat_UpdateFriendNotify @ 0x009a2d00):
	//   +0x07 u8   1 = logged in, anything else = logged out (there is no "changed world" type)
	//   +0x08 wchar name[33]
	//   +0x4a wchar location[33] (only read when logged in)
	if (!friendData || !playerData) return;

	const bool loggedIn = notifyType == 1;

	CBITSTREAM;
	PacketUtils::WriteHeader(bitStream, CHAT_INTERNAL, MSG_CHAT_INTERNAL_ROUTE_TO_PLAYER);
	bitStream.Write(friendData->playerID);

	PacketUtils::WriteHeader(bitStream, CLIENT, MSG_CLIENT_UPDATE_FRIEND_NOTIFY);
	bitStream.Write<uint8_t>(loggedIn ? 1 : 0);
	PacketUtils::WritePacketWString(playerData->playerName.C_String(), 33, &bitStream);
	PacketUtils::WritePacketWString(FriendLocation(loggedIn ? playerData : nullptr), 33, &bitStream);

	SystemAddress sysAddr = friendData->sysAddr;
	SEND_PACKET;
}

void ChatPacketHandler::SendFriendResponse(PlayerData* receiver, const std::string& friendName, uint8_t responseCode, const PlayerData* friendData) {
	// 0.179.12 alpha AddFriendResponse (Process_Chat_AddFriendResponse @ 0x009a1bb0):
	//   +0x07 u8   responseCode: 0 = added, 1 = already a friend, 2 = not a valid player, other = could not add
	//   +0x08 u8   online
	//   +0x09 wchar name[33]
	//   +0x4b wchar location[33] (only read when online)
	if (!receiver) return;

	CBITSTREAM;
	PacketUtils::WriteHeader(bitStream, CHAT_INTERNAL, MSG_CHAT_INTERNAL_ROUTE_TO_PLAYER);
	bitStream.Write(receiver->playerID);

	PacketUtils::WriteHeader(bitStream, CLIENT, MSG_CLIENT_ADD_FRIEND_RESPONSE);
	bitStream.Write<uint8_t>(responseCode);
	bitStream.Write<uint8_t>(friendData != nullptr);
	PacketUtils::WritePacketWString(friendName, 33, &bitStream);
	PacketUtils::WritePacketWString(FriendLocation(friendData), 33, &bitStream);

	SystemAddress sysAddr = receiver->sysAddr;
	SEND_PACKET;
}

void ChatPacketHandler::SendRemoveFriend(PlayerData* receiver, std::string& personToRemove, bool isSuccessful) {
	// 0.179.12 alpha RemoveFriendResponse (Process_Chat_RemoveFriendResponse @ 0x009a1fd0):
	//   +0x07 u8   responseCode: 0 = removed, anything else = MSG_FRIEND_COULD_NOT_REMOVE_NAME
	//   +0x08 wchar name[33]
	if (!receiver) return;

	CBITSTREAM;
	PacketUtils::WriteHeader(bitStream, CHAT_INTERNAL, MSG_CHAT_INTERNAL_ROUTE_TO_PLAYER);
	bitStream.Write(receiver->playerID);

	PacketUtils::WriteHeader(bitStream, CLIENT, MSG_CLIENT_REMOVE_FRIEND_RESPONSE);
	bitStream.Write<uint8_t>(isSuccessful ? 0 : 1);
	PacketUtils::WritePacketWString(personToRemove, 33, &bitStream);

	SystemAddress sysAddr = receiver->sysAddr;
	SEND_PACKET;
}
