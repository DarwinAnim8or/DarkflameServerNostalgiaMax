/*
 * Darkflame Universe
 * Copyright 2018
 */

#include "ClientPackets.h"
#include "UserManager.h"
#include "User.h"
#include "Character.h"
#include "EntityManager.h"
#include "Entity.h"
#include "ControllablePhysicsComponent.h"
#include "Game.h"
#include "dLogger.h"
#include "WorldPackets.h"
#include "NiPoint3.h"
#include "NiQuaternion.h"
#include "dCommonVars.h"
#include "BitStream.h"
#include "dChatFilter.h"
#include "WorldPackets.h"
#include "ChatPackets.h"
#include "dServer.h"
#include "GameMessages.h"
#include "dZoneManager.h"
#include "Player.h"
#include "Zone.h"
#include "PossessorComponent.h"
#include <cmath>
#include <chrono>
#include <map>
#include "PossessableComponent.h"
#include "VehiclePhysicsComponent.h"
#include "dConfig.h"
#include "CharacterComponent.h"

void ClientPackets::HandleChatMessage(const SystemAddress& sysAddr, Packet* packet) {
	User* user = UserManager::Instance()->GetUser(sysAddr);
	if (!user || !user->GetLastUsedChar()) {
		Game::logger->Log("ClientPackets", "Unable to get user to parse chat message\n");
		return;
	}

	if (user->GetIsMuted()) {
		user->GetLastUsedChar()->SendMuteNotice();
		return;
	}

	CINSTREAM;
	uint64_t header;
	inStream.Read(header);

	char chatChannel = 0;
	uint16_t unknown = 0;
	uint32_t messageLength = 0;
	std::u16string message;

	inStream.Read(chatChannel);
	inStream.Read(unknown);
	inStream.Read(messageLength);

	if (messageLength == 0 || messageLength > 513) {
		return;
	}

	for (uint32_t i = 0; i < (messageLength - 1); ++i) {
		uint16_t character;
		if (!inStream.Read(character)) break;
		message.push_back(character);
	}

	std::string playerName = user->GetLastUsedChar()->GetName();
	bool isMythran = user->GetLastUsedChar()->GetGMLevel() > 0;

	std::string sMessage = GeneralUtils::UTF16ToWTF8(message);

	// The alpha client only sends a STRING_CHECK first in some chat modes; otherwise the line arrives here unchecked,
	// and requiring an earlier approval silently dropped all non-GM chat. Filter the line itself in that case.
	if (!isMythran && !user->GetLastChatMessageApproved() &&
		!Game::chatFilter->IsSentenceOkay(sMessage, user->GetLastUsedChar()->GetGMLevel())) {
		Game::logger->Log("Chat", "Blocked by the word filter: %s: %s\n", playerName.c_str(), sMessage.c_str());
		return;
	}

	Game::logger->Log("Chat", "%s: %s\n", playerName.c_str(), sMessage.c_str());
	ChatPackets::SendChatMessage(sysAddr, chatChannel, playerName, user->GetLoggedInChar(), isMythran, message);
}

void ClientPackets::HandleClientPositionUpdate(const SystemAddress& sysAddr, Packet* packet) {
	User* user = UserManager::Instance()->GetUser(sysAddr);
	if (!user || !user->GetLastUsedChar()) {
		Game::logger->Log("ClientPackets", "Unable to get user to parse position update\n");
		return;
	}

	CINSTREAM;
	uint64_t header;
	inStream.Read(header);

	Entity* entity = EntityManager::Instance()->GetEntity(user->GetLastUsedChar()->GetObjectID());
	if (!entity) return;

	ControllablePhysicsComponent* comp = static_cast<ControllablePhysicsComponent*>(entity->GetComponent(COMPONENT_TYPE_CONTROLLABLE_PHYSICS));
	if (!comp) return;

	/*
	//If we didn't move, this will match and stop our velocity
	if (packet->length == 37) {
		NiPoint3 zeroVel(0.0f, 0.0f, 0.0f);
		comp->SetVelocity(zeroVel);
		comp->SetAngularVelocity(zeroVel);
		comp->SetIsOnGround(true); //probably8
		EntityManager::Instance()->SerializeEntity(entity);
		return;
	}
	*/

	auto* possessorComponent = entity->GetComponent<PossessorComponent>();

	NiPoint3 position;
	inStream.Read(position.x);
	inStream.Read(position.y);
	inStream.Read(position.z);

	NiQuaternion rotation;
	inStream.Read(rotation.x);
	inStream.Read(rotation.y);
	inStream.Read(rotation.z);
	inStream.Read(rotation.w);

	// Alpha move packet (LWOBasePhysComponent::SendMovePacket 0x00c47e30 -> 0x00c454d0): pos, rot x/y/z/w,
	// ONE onGround bit (no 1.10.64 onRail bit), then velocity, angular velocity and platform blocks.
	bool onGround = false;
	const bool onRail = false;
	inStream.Read(onGround);

	// Never accept a position that can't be real: it would be saved and break the character.
	const auto isSane = [](float v) { return std::isfinite(v) && std::fabs(v) < 100000.0f; };
	if (!isSane(position.x) || !isSane(position.y) || !isSane(position.z)) {
		Game::logger->Log("ClientPackets", "Ignoring position update with invalid position (%f, %f, %f)\n", position.x, position.y, position.z);
		return;
	}

	bool velocityFlag = false;
	inStream.Read(velocityFlag);
	NiPoint3 velocity{};
	if (velocityFlag) {
		inStream.Read(velocity.x);
		inStream.Read(velocity.y);
		inStream.Read(velocity.z);
	}

	bool angVelocityFlag = false;
	inStream.Read(angVelocityFlag);
	NiPoint3 angVelocity{};
	if (angVelocityFlag) {
		inStream.Read(angVelocity.x);
		inStream.Read(angVelocity.y);
		inStream.Read(angVelocity.z);
	}

	// The same for the rest: these go to every other client.
	for (const float value : { rotation.x, rotation.y, rotation.z, rotation.w, velocity.x, velocity.y, velocity.z, angVelocity.x, angVelocity.y, angVelocity.z }) {
		if (!std::isfinite(value)) return;
	}

	bool hasVehicle = false;

	if (possessorComponent != nullptr) {
		auto* possassableEntity = EntityManager::Instance()->GetEntity(possessorComponent->GetPossessable());

		if (possassableEntity != nullptr) {
			auto* vehiclePhysicsComponent = possassableEntity->GetComponent<VehiclePhysicsComponent>();

			if (vehiclePhysicsComponent != nullptr) {
				// This is flipped for whatever reason
				rotation = NiQuaternion(rotation.z, rotation.y, rotation.x, rotation.w);

				vehiclePhysicsComponent->SetPosition(position);
				vehiclePhysicsComponent->SetRotation(rotation);
				vehiclePhysicsComponent->SetIsOnGround(onGround);
				vehiclePhysicsComponent->SetIsOnRail(onRail);
				vehiclePhysicsComponent->SetVelocity(velocity);
				vehiclePhysicsComponent->SetDirtyVelocity(velocityFlag);
				vehiclePhysicsComponent->SetAngularVelocity(angVelocity);
				vehiclePhysicsComponent->SetDirtyAngularVelocity(angVelocityFlag);

				EntityManager::Instance()->SerializeEntity(possassableEntity);

				hasVehicle = true;
			}
		}
	}

	if (hasVehicle) {
		velocity = NiPoint3::ZERO;
		angVelocity = NiPoint3::ZERO;
	}

	// Handle statistics
	auto* characterComponent = entity->GetComponent<CharacterComponent>();
	if (characterComponent != nullptr) {
	    characterComponent->TrackPositionUpdate(position);
	}

	// DEBUG (VE kill plane): the ship death trigger (object 23, LOT 4734) builds a server box at x -895..-36,
	// y 462.2..555.7, z -211..223 (with the HKX convex radius), and players stand on the bottom deck at y 555.1. Log where the server sees a falling player, at most twice a
	// second, to tell whether the client's positions ever reach it. Remove once the VE kill plane works.
	if (dZoneManager::Instance()->GetZoneID().GetMapID() == 1000 && position.y < 575.0f) {
		static std::map<LWOOBJID, std::chrono::steady_clock::time_point> lastFallLog;
		const auto now = std::chrono::steady_clock::now();
		auto& last = lastFallLog[entity->GetObjectID()];
		if (now - last > std::chrono::milliseconds(500)) {
			last = now;
			const bool inPlane = position.x >= -895.0f && position.x <= -36.0f && position.y >= 462.2f && position.y <= 555.7f
				&& position.z >= -211.0f && position.z <= 223.0f;
			Game::logger->Log("VEFallDebug", "%llu at (%.1f, %.1f, %.1f) onGround %i vel (%.1f, %.1f, %.1f) dead %i inKillPlaneAABB %i\n",
				entity->GetObjectID(), position.x, position.y, position.z, onGround, velocity.x, velocity.y, velocity.z,
				entity->GetIsDead(), inPlane);
		}
	}

	comp->SetPosition(position);
	comp->SetRotation(rotation);
	comp->SetIsOnGround(onGround);
	comp->SetIsOnRail(onRail);
	comp->SetVelocity(velocity);
	comp->SetDirtyVelocity(velocityFlag);
	comp->SetAngularVelocity(angVelocity);
	comp->SetDirtyAngularVelocity(angVelocityFlag);

	auto* player = static_cast<Player*>(entity);
	player->SetGhostReferencePoint(position);
	EntityManager::Instance()->QueueGhostUpdate(player->GetObjectID());

	if (!hasVehicle) {
		EntityManager::Instance()->SerializeEntity(entity);
	}

	//TODO: add moving platform stuffs
	/*bool movingPlatformFlag;
	inStream.Read(movingPlatformFlag);
	if (movingPlatformFlag) {
		LWOOBJID objectID;
		NiPoint3 niData2;

		inStream.Read(objectID);
		inStream.Read(niData2.x);
		inStream.Read(niData2.y);
		inStream.Read(niData2.z);



		bool niData3Flag;
		inStream.Read(niData3Flag);
		if (niData3Flag) {
			NiPoint3 niData3;
			inStream.Read(niData3.x);
			inStream.Read(niData3.y);
			inStream.Read(niData3.z);

			controllablePhysics->GetLocationData()->GetMovingPlatformData()->SetData3(niData3);
		}
	}*/

	/*
	for (int i = 0; i < Game::server->GetReplicaManager()->GetParticipantCount(); ++i)
	{
		const auto& player = Game::server->GetReplicaManager()->GetParticipantAtIndex(i);

		if (entity->GetSystemAddress() == player)
		{
			continue;
		}

		EntityManager::Instance()->SerializeEntity(entity, player);
	}
	*/
}

void ClientPackets::HandleChatModerationRequest(const SystemAddress& sysAddr, Packet* packet) {
	User* user = UserManager::Instance()->GetUser(sysAddr);
	if (!user) {
		Game::logger->Log("ClientPackets", "Unable to get user to parse chat moderation request\n");
		return;
	}

	auto* entity = Player::GetPlayer(sysAddr);

	if (entity == nullptr) {
		Game::logger->Log("ClientPackets", "Unable to get player to parse chat moderation request\n");
		return;
	}

	// Check if the player has restricted chat access
	auto* character = entity->GetCharacter();

	if (character->HasPermission(PermissionMap::RestrictedChatAccess))
	{
		// Send a message to the player
		ChatPackets::SendSystemMessage(
			sysAddr,
			u"This character has restricted chat access."
		);

		return;
	}

	RakNet::BitStream stream(packet->data, packet->length, false);

	uint64_t header;
	stream.Read(header);

	// Data
	uint16_t messageLength = 0;

	std::string receiver = "";
	std::string message = "";

	// The alpha header is 7 bytes, so the u64 header read above also took ucChatMode (+0x07, its top byte). There is
	// no request id byte (live has one): reading it shifted the name, length and text by one byte, so every non-GM
	// line failed the word filter.
	const auto chatMode = static_cast<uint8_t>(header >> 56);
	uint8_t chatChannel = 0;
	stream.Read(chatChannel);

	// Alpha WORLD STRING_CHECK (LwoChatBox::RequestStringAcceptable @ 0x008c7940):
	//   +0x07 u8 ucChatMode, +0x08 u8 ucChatChannel, +0x09 wchar wsWhisperName[33], +0x4b u16 length,
	//   +0x4d wchar text[length] (no NUL). Reading 42 name chars ran into the length and the text.
	bool receiverEnded = false;
	for (uint32_t i = 0; i < 33; ++i) {
		uint16_t character = 0;
		if (!stream.Read(character)) break;
		if (character == 0) receiverEnded = true;
		if (!receiverEnded) receiver.push_back(static_cast<uint8_t>(character));
	}

	stream.Read(messageLength);
	for (uint32_t i = 0; i < messageLength; ++i) {
		uint16_t character = 0;
		if (!stream.Read(character)) break;
		message.push_back(static_cast<uint8_t>(character));
	}

	std::unordered_map<char, char> unacceptedItems;
	bool bAllClean = Game::chatFilter->IsSentenceOkay(message, user->GetLastUsedChar()->GetGMLevel());
	if (!bAllClean) {
		unacceptedItems.insert(std::make_pair((char)0, (char)message.length()));
	}

	if (user->GetIsMuted()) {
		bAllClean = false;
	}

	Game::logger->Log("ChatModeration", "%s (mode %i, channel %i): \"%s\" -> %s\n", user->GetLastUsedChar()->GetName().c_str(), int(chatMode), int(chatChannel), message.c_str(), bAllClean ? "ok" : "blocked");
	user->SetLastChatMessageApproved(bAllClean);
	WorldPackets::SendChatModerationResponse(sysAddr, bAllClean, chatChannel, receiver, unacceptedItems, chatMode);
}
