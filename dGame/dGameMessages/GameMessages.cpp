#include "GameMessages.h"
#include <cfloat>
#include "User.h"
#include "Entity.h"
#include "PacketUtils.h"
#include "BitStream.h"
#include "Game.h"
#include "dMessageIdentifiers.h"
#include "SlashCommandHandler.h"
#include "NiPoint3.h"
#include "NiQuaternion.h"
#include "dLogger.h"
#include "GeneralUtils.h"
#include "Character.h"
#include "EntityManager.h"
#include "Database.h"
#include "dServer.h"
#include "../dWorldServer/ObjectIDManager.h"
#include "CppScripts.h"
#include "UserManager.h"
#include "ZoneInstanceManager.h"
#include "WorldPackets.h"
#include "Item.h"
#include "ZCompression.h"
#include "Player.h"
#include "dConfig.h"
#include "TeamManager.h"
#include "ChatPackets.h"
#include "GameConfig.h"

#include <algorithm>
#include <sstream>
#include <future>
#include <chrono>
#include "RakString.h"

#include "../thirdparty/cpp-httplib/httplib.h" //sorry not sorry.

//CDB includes:
#include "CDClientManager.h"
#include "CDEmotesTable.h"

//Component includes:
#include "ControllablePhysicsComponent.h"
#include "CharacterComponent.h"
#include "MissionOfferComponent.h"
#include "MissionComponent.h"
#include "DestroyableComponent.h"
#include "ScriptComponent.h"
#include "RebuildComponent.h"
#include "VendorComponent.h"
#include "RocketLaunchpadControlComponent.h"
#include "ExhibitComponent.h"
#include "ShowcaseModelHandlerComponent.h"
#include "ModularBuildComponent.h"
#include "PropertyEntranceComponent.h"
#include "MovingPlatformComponent.h"
#include "PetComponent.h"
#include "ModuleAssemblyComponent.h"
#include "VehiclePhysicsComponent.h"
#include "PossessableComponent.h"
#include "PossessorComponent.h"
#include "RacingControlComponent.h"
#include "RailActivatorComponent.h"

// Message includes:
#include "dZoneManager.h"
#include "PropertyDataMessage.h"
#include "PropertyManagementComponent.h"
#include "PropertyVendorComponent.h"
#include "PropertySelectQueryProperty.h"
#include "TradingManager.h"
#include "NsJonnyFlagMissionServer.h"
#include "ExhibitModeration.h"
#include "ExhibitVotes.h"
#include "BuildAreas.h"

#include <cmath>
#include <unordered_map>

namespace {
	// False at the end of the packet.
	bool ReadBit(RakNet::BitStream* inStream) {
		bool value = false;
		inStream->Read(value);
		return value;
	}

	// Bags a client may name in a move. The buyback bag is only for the vendor messages: moving an item out of it by
	// hand would return a sold item for free. Unknown numbers would each create a new bag.
	bool IsClientBag(const uint32_t bag) {
		return bag <= eInventoryType::VAULT_MODELS && bag != eInventoryType::VENDOR_BUYBACK;
	}

	bool IsInBuyback(const Item* item) {
		return item != nullptr && item->GetInventory() != nullptr && item->GetInventory()->GetType() == eInventoryType::VENDOR_BUYBACK;
	}

	// For property edits: the sender's player if they own this property, else nullptr.
	Player* GetPropertyOwnerSender(const SystemAddress& sysAddr) {
		auto* propertyManager = PropertyManagementComponent::Instance();
		auto* player = Player::GetPlayer(sysAddr);
		if (propertyManager == nullptr || player == nullptr || propertyManager->GetOwnerId() != player->GetObjectID()) return nullptr;
		return player;
	}

	// Whether the server agrees that a mission can be handed in at this NPC. Talk tasks are the exception to "ready": the
	// alpha client sees them as done when the player talks to the NPC, while the server can still have them open
	// (missions 214, 220, 317 and 329 in our logs).
	bool CanHandInMission(const Mission* mission, Entity* npc) {
		if (mission == nullptr) return false;
		if (mission->IsReadyToComplete()) return true;

		const auto state = mission->GetMissionState();
		if (state != MissionState::MISSION_STATE_ACTIVE && state != MissionState::MISSION_STATE_COMPLETE_ACTIVE) return false;

		const auto tasks = mission->GetTasks();
		const auto npcLot = npc->GetLOT();
		bool isTarget = npcLot == mission->GetClientInfo().target_objectID;
		bool needsTarget = tasks.empty();

		for (const auto* task : tasks) {
			const bool isTalk = task->GetType() == MissionTaskType::MISSION_TASK_TYPE_MISSION_INTERACTION;
			if (isTalk && task->GetClientInfo().target == npcLot) isTarget = true;
			if (task->IsComplete()) continue;
			if (!isTalk) return false;
			needsTarget = true;
		}

		return !needsTarget || isTarget;
	}
}

void GameMessages::SendFireEventClientSide(const LWOOBJID& objectID, const SystemAddress& sysAddr, std::u16string args, const LWOOBJID& object, int64_t param1, int param2, const LWOOBJID& sender) {
	CBITSTREAM
	CMSGHEADER

	bitStream.Write(objectID);
	bitStream.Write(GAME_MSG::GAME_MSG_FIRE_EVENT_CLIENT_SIDE);

	//bitStream.Write(args);
	uint32_t argSize = args.size();
	bitStream.Write(argSize);
	for (uint32_t k = 0; k < argSize; k++) {
		bitStream.Write(static_cast<uint16_t>(args[k]));
	}
	// Alpha FireEventClientSide (1083, Deserialize 0x00bc2c00): u32 length + UTF-16 args, u64 object (@0x50),
	// u64 param (@0x58), u64 sender (@0x20) -- all always present, no 1.10 default flags. param2 has no alpha field.
	// LWORocketLaunchComponent (0x00d40a70) reads "RocketEquipped" as object = rocket item, sender = launching player,
	// and echoes the low dword of param back as FireEventServerSide("ZonePlayer") param1.
	bitStream.Write(object);
	bitStream.Write<int64_t>(param1);
	bitStream.Write(sender);

	SEND_PACKET
}

void GameMessages::SendTeleport(const LWOOBJID& objectID, const NiPoint3& pos, const NiQuaternion& rot, const SystemAddress& sysAddr, bool bSetRotation, bool noGravTeleport) {
    CBITSTREAM
    CMSGHEADER

    bitStream.Write(objectID);
    bitStream.Write(GAME_MSG::GAME_MSG_TELEPORT);

    // Alpha Teleport (15) Serialize 0x00a775f0: bIgnoreY, bSetRotation, pos x/y/z, rot w/x/y/z.
    // No bSkipAllChecks / bUseNavmesh / noGravTeleport and no default-value flags.
    bitStream.Write(pos.y == 0.0f); // bIgnoreY
    bitStream.Write(bSetRotation);
    bitStream.Write(pos.x);
    bitStream.Write(pos.y);
    bitStream.Write(pos.z);
    bitStream.Write(rot.w);
    bitStream.Write(rot.x);
    bitStream.Write(rot.y);
    bitStream.Write(rot.z);

    SEND_PACKET
}

void GameMessages::SendPlayAnimation(Entity* entity, const std::u16string& animationName, float fPriority, float fScale) {
	if (!entity) {
		Game::logger->Log("SendPlayAnimation", "Trying to play animation, but entity var is nullptr!\n");
		return;
	}

	CBITSTREAM;
	CMSGHEADER;

	bitStream.Write(entity->GetObjectID());
	bitStream.Write(GAME_MSG::GAME_MSG_PLAY_ANIMATION);

	// Alpha PlayAnimation (38) Serialize 0x00a7f720: animationID (u32 len + chars), bPlayImmediate, bTriggerOnCompleteMsg, fPriority (names from ToString 0x00a7eda0).
	bitStream.Write<uint32_t>(animationName.size());
	for (const auto c : animationName) bitStream.Write<uint16_t>(c);
	bitStream.Write(false); // bPlayImmediate
	bitStream.Write(false); // bTriggerOnCompleteMsg
	bitStream.Write(fPriority);

	SEND_PACKET_BROADCAST;
}

void GameMessages::SendPlayerReady(Entity* entity, const SystemAddress& sysAddr) {
	CBITSTREAM;
	CMSGHEADER;
	bitStream.Write(entity->GetObjectID());
	bitStream.Write(GAME_MSG::GAME_MSG_PLAYER_READY);
	SEND_PACKET;
}

void GameMessages::SendPlayerAllowedRespawn(LWOOBJID entityID, bool doNotPromptRespawn, const SystemAddress &sysAddr) {
    CBITSTREAM
    CMSGHEADER;

    bitStream.Write(entityID);
    bitStream.Write(GAME_MSG::GAME_MSG_SET_PLAYER_ALLOWED_RESPAWN);
    bitStream.Write(doNotPromptRespawn);

    SEND_PACKET;
}

void GameMessages::SendInvalidZoneTransferList(Entity* entity, const SystemAddress& sysAddr, const std::u16string& feedbackURL, const std::u16string& invalidMapTransferList, bool feedbackOnExit, bool feedbackOnInvalidTransfer) {
	CBITSTREAM
	CMSGHEADER

	bitStream.Write(entity->GetObjectID());
	bitStream.Write(GAME_MSG::GAME_MSG_INVALID_ZONE_TRANSFER_LIST);

	uint32_t CustomerFeedbackURLLength = feedbackURL.size();
	bitStream.Write(CustomerFeedbackURLLength);
	for (uint32_t k = 0; k < CustomerFeedbackURLLength; k++) {
		bitStream.Write(static_cast<uint16_t>(feedbackURL[k]));
	}

	uint32_t InvalidMapTransferListLength = invalidMapTransferList.size();
	bitStream.Write(InvalidMapTransferListLength);
	for (uint32_t k = 0; k < InvalidMapTransferListLength; k++) {
		bitStream.Write(static_cast<uint16_t>(invalidMapTransferList[k]));
	}

	bitStream.Write(feedbackOnExit);
	bitStream.Write(feedbackOnInvalidTransfer);

	SEND_PACKET
}

void GameMessages::SendKnockback(const LWOOBJID& objectID, const LWOOBJID& caster, const LWOOBJID& originator, int knockBackTimeMS, const NiPoint3& vector)
{
	CBITSTREAM
	CMSGHEADER

	bitStream.Write(objectID);
	bitStream.Write(static_cast<uint16_t>(GAME_MSG_KNOCKBACK)); // alpha 175 (Serialize 0x00ab0040): u64 caster, u64 originator, 3 f32 dir

	bitStream.Write(caster);
	bitStream.Write(originator);
	bitStream.Write(vector.x);
	bitStream.Write(vector.y);
	bitStream.Write(vector.z);

	SEND_PACKET_BROADCAST
}

void GameMessages::SendStartArrangingWithItem(
	Entity* entity,
	const SystemAddress& sysAddr,
	bool bFirstTime,
	const LWOOBJID& buildAreaID,
	NiPoint3 buildStartPOS,
	int sourceBAG,
	const LWOOBJID& sourceID,
	LOT sourceLOT,
	int sourceTYPE,
	const LWOOBJID& targetID,
	LOT targetLOT,
	NiPoint3 targetPOS,
	int targetTYPE
) {
	// Not sent: the 0.179.12 alpha has no such message, and this writer put no valid alpha message id on the wire.
	return;

	CBITSTREAM
	CMSGHEADER

	bitStream.Write(entity->GetObjectID());
        bitStream.Write(GAME_MSG::END);

	bitStream.Write(bFirstTime);
	bitStream.Write(buildAreaID != LWOOBJID_EMPTY);
	if (buildAreaID != LWOOBJID_EMPTY) bitStream.Write(buildAreaID);
	bitStream.Write(buildStartPOS);
	bitStream.Write(sourceBAG);
	bitStream.Write(sourceID);
	bitStream.Write(sourceLOT);
	bitStream.Write(sourceTYPE);
	bitStream.Write(targetID);
	bitStream.Write(targetLOT);
	bitStream.Write(targetPOS);
	bitStream.Write(targetTYPE);

	SEND_PACKET
}

void GameMessages::SendPlayerSetCameraCyclingMode(const LWOOBJID& objectID, const SystemAddress& sysAddr,
                                                  bool bAllowCyclingWhileDeadOnly, eCyclingMode cyclingMode) {
	// Not sent: the 0.179.12 alpha has no such message, and this writer put no valid alpha message id on the wire.
	return;

	CBITSTREAM
	CMSGHEADER

	bitStream.Write(objectID);
        bitStream.Write(END);

	bitStream.Write(bAllowCyclingWhileDeadOnly);

	bitStream.Write(cyclingMode != ALLOW_CYCLE_TEAMMATES);
	if (cyclingMode != ALLOW_CYCLE_TEAMMATES) {
	    bitStream.Write<uint32_t>(cyclingMode);
	}

	SEND_PACKET
}

void GameMessages::SendPlayNDAudioEmitter(Entity* entity, const SystemAddress& sysAddr, std::string audioGUID) {
	CBITSTREAM
	CMSGHEADER

	bitStream.Write(entity->GetObjectID());
	bitStream.Write((uint16_t)GAME_MSG_PLAY_ND_AUDIO_EMITTER);

	// Alpha 0.179.12 wire order (Ser 0x00b684c0, field names from ToString 0x00b67b90), no default-value bits:
	// u64 m_NDAudioCallbackMessageData, u32 m_NDAudioEmitterID, u32 len + m_NDAudioEventGUID chars,
	// u32 len + m_NDAudioMetaEventName chars, bit m_Result, u64 m_TargetObjectIDForNDAudioCallbackMessages (always written).
	bitStream.Write<int64_t>(0);
	bitStream.Write<uint32_t>(0);
	bitStream.Write<uint32_t>(audioGUID.size());
	for (const auto character : audioGUID) {
		bitStream.Write(character);
	}
	bitStream.Write<uint32_t>(0);
	bitStream.Write0();
	bitStream.Write<LWOOBJID>(LWOOBJID_EMPTY);

	if (sysAddr == UNASSIGNED_SYSTEM_ADDRESS) {
		SEND_PACKET_BROADCAST
	} else {
		SEND_PACKET
	}
}

void GameMessages::SendStartPathing(Entity* entity) {
	CBITSTREAM;
	CMSGHEADER;

	bitStream.Write(entity->GetObjectID());
	bitStream.Write<uint16_t>(GAME_MSG_START_PATHING);

	SEND_PACKET_BROADCAST;
}

void GameMessages::SendAlphaPlatformResync(Entity* entity, const SystemAddress& sysAddr) {
	if (entity == nullptr) return;
	auto* platform = entity->GetComponent<MovingPlatformComponent>();
	if (platform == nullptr || !platform->HasPath()) return;

	platform->AdvanceSimulation();
	auto* mover = platform->GetMoverSubComponent();
	if (mover == nullptr) return;

	CBITSTREAM
	CMSGHEADER

	bitStream.Write(entity->GetObjectID());
	bitStream.Write(static_cast<uint16_t>(GAME_MSG_PLATFORM_RESYNC)); // 694

	// Alpha GameMessage::PlatformResync (694, Serialize 0x00b56820 / Deserialize 0x00b56580 / ToString 0x00b55320):
	//   bit bFinished (+0x20 -> +0xcc stopped)
	//   bit bReversed (+0x28 -> +0xce reversed)
	//   bit bRotateAtIdle (+0x68 -> +0xdd)
	//   f32[3] idleAngularVelocity (+0x5c/+0x60/+0x64 -> +0xe0/+0xe4/+0xe8)
	//   f32 idleTime (+0x30 -> +0xd0)
	//   u32 pathIndex (+0x24 -> +0xc4)
	//   u32 pathNameLen + wchar_t[pathNameLen] (+0x34)
	//   f32 percentBetweenPoints (+0x2c -> +0xc8)
	// Receiving this clears LWOPlatformComponent::+0x112 (first-resync-pending), unlocking Run() (0x00d091d0).
	bitStream.Write(platform->IsPathingStopped());
	bitStream.Write(mover->mInReverse);
	bitStream.Write(false); // bRotateAtIdle
	bitStream.Write<float>(0.0f);
	bitStream.Write<float>(0.0f);
	bitStream.Write<float>(0.0f);
	bitStream.Write<float>(mover->mIdleTimeElapsed);
	bitStream.Write<uint32_t>(mover->mCurrentWaypointIndex);

	const auto& pathName = platform->GetPathName();
	bitStream.Write<uint32_t>(static_cast<uint32_t>(pathName.size()));
	for (char16_t ch : pathName) {
		bitStream.Write<uint16_t>(static_cast<uint16_t>(ch));
	}

	bitStream.Write<float>(mover->mPercentBetweenPoints);

	if (sysAddr == UNASSIGNED_SYSTEM_ADDRESS) {
		SEND_PACKET_BROADCAST
	} else {
		SEND_PACKET
	}
}

void GameMessages::SendPlatformResync(Entity* entity, const SystemAddress& sysAddr, bool bStopAtDesiredWaypoint,
									  int iIndex, int iDesiredWaypointIndex, int nextIndex,
									  MovementPlatformState movementState) {
	if (entity == nullptr) return;
	(void)sysAddr;
	(void)nextIndex;

	const auto lot = entity->GetLOT();

	if (lot == 12341 || lot == 5027 || lot == 5028 || lot == 14335 || lot == 14447 || lot == 14449)
	{
		iDesiredWaypointIndex = 0;
		iIndex = 0;
		bStopAtDesiredWaypoint = true;
		movementState = MovementPlatformState::Stationary;
	}

	// Alpha: PlatformResync (694) has no desired waypoint, so 1.10's "go from iIndex to iDesiredWaypointIndex"
	// is driven through replica serialization instead. Never fall through to a 1.10 PlatformResync payload.
	if (auto* platform = entity->GetComponent<MovingPlatformComponent>()) {
		if (movementState == MovementPlatformState::Stopped ||
		    (movementState == MovementPlatformState::Stationary && iIndex == iDesiredWaypointIndex && bStopAtDesiredWaypoint)) {
			platform->SetAlphaPathState(static_cast<uint32_t>(std::max(iIndex, 0)), iIndex, true);
		} else {
			platform->SetAlphaPathState(static_cast<uint32_t>(std::max(iIndex, 0)), iDesiredWaypointIndex, bStopAtDesiredWaypoint);
		}
	}
}

void GameMessages::SendRestoreToPostLoadStats(Entity* entity, const SystemAddress& sysAddr) {
	CBITSTREAM
	CMSGHEADER
	bitStream.Write(entity->GetObjectID());
	bitStream.Write(GAME_MSG::GAME_MSG_POST_LOAD_EQUIP);
	SEND_PACKET
}

void GameMessages::SendServerDoneLoadingAllObjects(Entity* entity, const SystemAddress& sysAddr) {
	// Not sent: the 0.179.12 alpha has no such message, and this writer put no valid alpha message id on the wire.
	return;

	CBITSTREAM
	CMSGHEADER
	bitStream.Write(entity->GetObjectID());
	//bitStream.Write(GAME_MSG::GAME_MSG_SERVER_READY);
	SEND_PACKET
}

void GameMessages::SendChatModeUpdate(const LWOOBJID& objectID, uint8_t level, const SystemAddress& sysAddr) {
	CBITSTREAM
	CMSGHEADER
	bitStream.Write(objectID);
	bitStream.Write((uint16_t)GAME_MSG_UPDATE_CHAT_MODE);
	// 0: the chat box has its words checked, 2: it does not. Same rule as "chatmode" in SendCreateCharacter.
	bitStream.Write<uint8_t>(level > GAME_MASTER_LEVEL_FORUM_MODERATOR ? 2 : 0);
	SEND_PACKET // only this player's own chat box
}

void GameMessages::SendGMLevelBroadcast(const LWOOBJID& objectID, uint8_t level) {
	CBITSTREAM
	CMSGHEADER
	bitStream.Write(objectID);
	bitStream.Write((uint16_t)GAME_MSG_SET_GM_LEVEL);
	bitStream.Write1();
	bitStream.Write(level);
	SEND_PACKET_BROADCAST
}

void GameMessages::SendAddItemToInventoryClientSync(Entity* entity, const SystemAddress& sysAddr, Item* item, const LWOOBJID& objectID, bool showFlyingLoot, int itemCount, LWOOBJID subKey) {
	auto* inventory = item->GetInventory();
	const auto inventoryType = inventory != nullptr ? static_cast<uint32_t>(inventory->GetType()) : 0u;

	// Their client shows a challenge's bricks now; it gets the whole bag when they leave the build area.
	if (inventoryType == eInventoryType::BRICKS && BuildAreas::HidesBricks(entity->GetObjectID())) return;

	SendAddItemToInventoryClientSync(entity, sysAddr, item->GetLot(), inventoryType, item->GetSlot(), objectID, showFlyingLoot, itemCount, subKey);
}

void GameMessages::SendAddItemToInventoryClientSync(Entity* entity, const SystemAddress& sysAddr, LOT lot, uint32_t inventoryType, uint32_t slot, const LWOOBJID& objectID, bool showFlyingLoot, int itemCount, LWOOBJID subKey) {
	CBITSTREAM
	CMSGHEADER

	bitStream.Write(entity->GetObjectID());
	bitStream.Write(static_cast<uint16_t>(GAME_MSG_ADD_ITEM_TO_INVENTORY_CLIENT_SYNC));

	// Alpha AddItemToInventoryClientSync (199, Serialize 0x00ab9850; names from the Lua marshaller 0x00ab8da0).
	// Every field is always present: no bound/BOE/BOP bits, no extraInfo, no default flags.
	bitStream.Write<uint32_t>(lot);                                              // iObjTemplate
	bitStream.Write<int64_t>(subKey != LWOOBJID_EMPTY ? subKey : 0);             // iSubkey
	bitStream.Write<uint32_t>(inventoryType);                                    // invType
	bitStream.Write<uint32_t>(itemCount);                                        // itemCount
	bitStream.Write<uint32_t>(0);                                                // lootType
	bitStream.Write(objectID);                                                   // newObjID
	bitStream.Write(0.0f);                                                       // ni3FlyingLootPosit
	bitStream.Write(0.0f);
	bitStream.Write(0.0f);
	bitStream.Write(showFlyingLoot);                                             // showFlyingLoot
	bitStream.Write<uint32_t>(slot);                                             // slotID

	SEND_PACKET
}

void GameMessages::SendNotifyClientFlagChange(const LWOOBJID& objectID, int iFlagID, bool bFlag, const SystemAddress& sysAddr) {
	CBITSTREAM
	CMSGHEADER

	bitStream.Write(objectID);
	bitStream.Write((uint16_t)GAME_MSG_NOTIFY_CLIENT_FLAG_CHANGE);
	bitStream.Write(bFlag);
	bitStream.Write(iFlagID);

	SEND_PACKET
}

void GameMessages::SendChangeObjectWorldState(const LWOOBJID& objectID, int state, const SystemAddress& sysAddr)
{
	CBITSTREAM
	CMSGHEADER

	bitStream.Write(objectID);
	bitStream.Write((uint16_t)GAME_MSG_CHANGE_OBJECT_WORLD_STATE);
	bitStream.Write(state);

	if (sysAddr == UNASSIGNED_SYSTEM_ADDRESS) SEND_PACKET_BROADCAST
	SEND_PACKET
}

void GameMessages::SendOfferMission(const LWOOBJID& entity, const SystemAddress& sysAddr, int32_t missionID, const LWOOBJID& offererID) {
	//You might be wondering.
	//"Why are we sending it twice, once to a non-player object?
	//Well, the first one (sent to the offerer) makes the client zoom into the object.
	//The second, actually makes the UI pop up so you can be offered the mission.
	//Why is it like this? Because LU isn't just a clown, it's the entire circus.

	CBITSTREAM
	CMSGHEADER

	bitStream.Write(offererID);
	bitStream.Write(uint16_t(GAME_MSG_OFFER_MISSION));
	bitStream.Write(missionID);
	bitStream.Write(offererID);

	SEND_PACKET

	{
		CBITSTREAM
		CMSGHEADER

		bitStream.Write(entity);
		bitStream.Write(uint16_t(GAME_MSG_OFFER_MISSION));
		bitStream.Write(missionID);
		bitStream.Write(offererID);

		SEND_PACKET
	}
}

void GameMessages::SendNotifyMission(Entity* entity, const SystemAddress& sysAddr, int missionID, int missionState, bool sendingRewards) {
	CBITSTREAM
	CMSGHEADER

	bitStream.Write(entity->GetObjectID());
	bitStream.Write(uint16_t(GAME_MSG_NOTIFY_MISSION));
	Game::logger->Log("GameMessages", "NotifyMission %i state %i rewards %i\n", missionID, missionState, sendingRewards);
	bitStream.Write(missionID);
	bitStream.Write(missionState);
	bitStream.Write(sendingRewards);

	SEND_PACKET
}

void GameMessages::SendResetMissions(Entity* entity, const SystemAddress& sysAddr, int missionID) {
	CBITSTREAM
	CMSGHEADER

	bitStream.Write(entity->GetObjectID());
	bitStream.Write(uint16_t(GAME_MSG_RESET_MISSIONS));

	// Alpha ResetMissions (364, Deserialize 0x00ae9f40): one u32. The handler (0x00cd3bd0) drops that mission from the
	// player's list and refreshes the mission UI; -1 drops all of them.
	bitStream.Write(missionID);

	SEND_PACKET
}

void GameMessages::SendNotifyMissionTask(Entity* entity, const SystemAddress& sysAddr, int missionID, int taskMask, std::vector<float> updates) {
	CBITSTREAM
	CMSGHEADER

	bitStream.Write(entity->GetObjectID());
	bitStream.Write((uint16_t)GAME_MSG_NOTIFY_MISSION_TASK);

	bitStream.Write(missionID);
	bitStream.Write(taskMask);
	bitStream.Write((unsigned char)updates.size());

	for (uint32_t i = 0; i < updates.size(); ++i) {
		bitStream.Write(updates[i]);
	}

	SEND_PACKET
}

void GameMessages::SendModifyLEGOScore(Entity* entity, const SystemAddress& sysAddr, int64_t score, eLootSourceType sourceType) {
	// The alpha has no ModifyLEGOScore message. With no message id written, the score's low 16 bits went out as
	// the id: a score of 5 became SetPosition (5), whose alpha payload is empty, so the client moved the player
	// to 0,0,0 (Bob's imagination mission rewards 5). Send nothing; the score is tracked server-side.
	(void)entity; (void)sysAddr; (void)score; (void)sourceType;
}

void GameMessages::SendUIMessageServerToSingleClient(Entity* entity, const SystemAddress& sysAddr, const std::string& message, NDGFxValue args) {
	CBITSTREAM
	CMSGHEADER

	bitStream.Write(entity->GetObjectID());
	bitStream.Write((uint16_t)GAME_MSG_UI_MESSAGE_SERVER_TO_SINGLE_CLIENT);

	bitStream.Write(args);
	uint32_t strMessageNameLength = message.size();
	bitStream.Write(strMessageNameLength);

	for (uint32_t k = 0; k < strMessageNameLength; k++) {
		bitStream.Write(static_cast<char>(message[k]));
	}

	SEND_PACKET
}

void GameMessages::SendUIMessageServerToAllClients(const std::string& message, NDGFxValue args) {
	CBITSTREAM;
	CMSGHEADER;

	LWOOBJID empty = 0;
	bitStream.Write(empty);
	bitStream.Write((uint16_t)GAME_MSG_UI_MESSAGE_SERVER_TO_ALL_CLIENTS);

	bitStream.Write(args);
	uint32_t strMessageNameLength = message.size();
	bitStream.Write(strMessageNameLength);

	for (uint32_t k = 0; k < strMessageNameLength; k++) {
		bitStream.Write(static_cast<char>(message[k]));
	}

	SEND_PACKET_BROADCAST;
}

void GameMessages::SendPlayEmbeddedEffectOnAllClientsNearObject(Entity* entity, std::u16string effectName, const LWOOBJID& fromObjectID, float radius)
{
	CBITSTREAM
	CMSGHEADER

	bitStream.Write(entity->GetObjectID());
	bitStream.Write((uint16_t)GAME_MSG_PLAY_EMBEDDED_EFFECT_ON_ALL_CLIENTS_NEAR_OBJECT);

	bitStream.Write(static_cast<uint32_t>(effectName.length()));
	for (uint32_t k = 0; k < effectName.length(); k++) {
		bitStream.Write(static_cast<uint16_t>(effectName[k]));
	}
	bitStream.Write(fromObjectID);
	bitStream.Write(radius);

	SEND_PACKET_BROADCAST
}

void GameMessages::SendPlayFXEffect(Entity* entity, int32_t effectID, const std::u16string& effectType, const std::string& name, LWOOBJID secondary, float priority, float scale, bool serialize) {
	SendPlayFXEffect(entity->GetObjectID(), effectID, effectType, name, secondary, priority, scale, serialize);
}

void GameMessages::SendPlayFXEffect(const LWOOBJID& entity, int32_t effectID, const std::u16string& effectType, const std::string& name, LWOOBJID secondary, float priority, float scale, bool serialize) {
	CBITSTREAM;
	CMSGHEADER;

	bitStream.Write(entity);
	bitStream.Write((uint16_t)GAME_MSG::GAME_MSG_PLAY_FX_EFFECT);

	// Alpha PlayFXEffect (130) Serialize 0x00aa2770: u32 effectID, wstring type, string name, f32 priority,
	// LWOOBJID secondary. No default-value flags, no scale and no serialize bit.
	bitStream.Write<int32_t>(effectID);
	bitStream.Write<uint32_t>(effectType.size());
	for (const auto& k : effectType) bitStream.Write<uint16_t>(k);
	bitStream.Write<uint32_t>(name.size());
	if (!name.empty()) bitStream.Write(name.c_str(), name.size());
	bitStream.Write(priority);
	bitStream.Write(secondary);

	SEND_PACKET_BROADCAST
}

void GameMessages::SendStopFXEffect(Entity* entity, bool killImmediate, std::string name) {
	CBITSTREAM
	CMSGHEADER

	bitStream.Write(entity->GetObjectID());
	bitStream.Write(GAME_MSG::GAME_MSG_STOP_FX_EFFECT);

	// Alpha StopFXEffect (131) Serialize 0x00aa2cf0: only the name string (no killImmediate).
	bitStream.Write<uint32_t>(name.size());
	if (!name.empty()) bitStream.Write(name.c_str(), name.size());

	SEND_PACKET_BROADCAST
}

// Alpha SetSkillRunSpeed (491) Serialize 0x00b12560: u64 caster, then the absolute run speed as a 32-bit int
// (500 = normal; SpeedBehavior::cast/uncast 0x00a37e90/0x00a38300 send run_speed and 500). The client keeps it
// in ControllablePhys +0x1b4 and derives its speed scale from it.
void GameMessages::SendSetSkillRunSpeed(LWOOBJID objectId, int32_t speed, LWOOBJID caster) {
	CBITSTREAM
	CMSGHEADER

	bitStream.Write(objectId);
	bitStream.Write(GAME_MSG::GAME_MSG_SET_SKILL_RUN_SPEED);

	bitStream.Write(caster);
	bitStream.Write(speed);

	SEND_PACKET_BROADCAST
}

void GameMessages::SendBroadcastTextToChatbox(Entity* entity, const SystemAddress& sysAddr, const std::u16string& attrs, const std::u16string& wsText) {
	CBITSTREAM
	CMSGHEADER

	bitStream.Write(entity->GetObjectID());
	//bitStream.Write((uint16_t)GAME_MSG::GAME_MSG_BROADCAST_TEXT_TO_CHATBOX);

	LWONameValue attribs;
	attribs.name = attrs;
	attribs.length = attrs.size();

	bitStream.Write(static_cast<uint32_t>(attribs.length));
	for (uint32_t i = 0; i < attribs.length; ++i) {
		bitStream.Write(static_cast<uint16_t>(attribs.name[i]));
	}
	bitStream.Write(static_cast<uint16_t>(0x00)); // Null Terminator

	uint32_t wsTextLength = wsText.size();
	bitStream.Write(wsTextLength);
	for (uint32_t k = 0; k < wsTextLength; k++) {
		bitStream.Write(static_cast<uint16_t>(wsText[k]));
	}

	SEND_PACKET_BROADCAST
}

void GameMessages::SendSetCurrency(Entity* entity, int64_t currency, int lootType, const LWOOBJID& sourceID, const LOT& sourceLOT, int sourceTradeID, bool overrideCurrent, eLootSourceType sourceType) {
	CBITSTREAM
	CMSGHEADER

	bitStream.Write(entity->GetObjectID());
	bitStream.Write(uint16_t(GAME_MSG_SET_CURRENCY));

	// Alpha SetCurrency (115) Serialize 0x00a9dbe0: u64 currency, three u32 (+0x24/+0x28/+0x2c, looks like a
	// position), then u32 (+0x20, the loot type). No source LOT / id / trade id / source type.
	bitStream.Write(currency);
	bitStream.Write(0.0f);
	bitStream.Write(0.0f);
	bitStream.Write(0.0f);

	// The loot type is the alpha's own source enum (LWOCharacterComponent::setCurrency 0x00c67bb0 turns it into the
	// "source" string of the SetCurrency UI message via 0x00d84f20): none, chest, mission, mail, currency, achievement,
	// trade, quickbuild, deletion, activity, pickup, brick. It has no vendor entry, so from vendor on it is one lower
	// than eLootSourceType. Scoreboardinfo.gfx only queues currency with source "activity" for the shooting gallery
	// summary; with nothing queued, ScoreSummary.startRewards finishes before setAchievementsComplete sets its flag,
	// StartModelVisualization is never sent and the score window never opens.
	int32_t alphaLootType;
	if (sourceType <= LOOT_SOURCE_DELETION) {
		alphaLootType = static_cast<int32_t>(sourceType);
	} else if (sourceType >= LOOT_SOURCE_ACTIVITY && sourceType <= LOOT_SOURCE_BRICK) {
		alphaLootType = static_cast<int32_t>(sourceType) - 1;
	} else {
		alphaLootType = lootType;
	}
	bitStream.Write<int32_t>(alphaLootType);

	SystemAddress sysAddr = entity->GetSystemAddress();
	SEND_PACKET
}

void GameMessages::SendRebuildNotifyState(Entity* entity, int prevState, int state, const LWOOBJID& playerID)
{
	CBITSTREAM
	CMSGHEADER

	bitStream.Write(entity->GetObjectID());
	bitStream.Write((uint16_t)GAME_MSG_REBUILD_NOTIFY_STATE);

	// Alpha RebuildNotifyState (310, Serialize 0x00ad5f50; ToString 0x00ad5830): u32 iPrevState, u32 iState, u64 player.
	bitStream.Write(prevState);
	bitStream.Write(state);
	bitStream.Write(playerID);

	SEND_PACKET_BROADCAST
}

void GameMessages::SendEnableRebuild(Entity* entity, bool enable, bool fail, bool success, int failReason, float duration, const LWOOBJID& playerID)
{
	CBITSTREAM
	CMSGHEADER

	bitStream.Write(entity->GetObjectID());
	bitStream.Write((uint16_t)GAME_MSG_ENABLE_REBUILD);

	// Alpha EnableRebuild (187, Serialize 0x00ab3120; names from ToString 0x00ab2190): bEnable, bFail, bSuccess
	// bits, u32 eFailReason, f32 fDuration, u64 user. No default flag on the fail reason.
	bitStream.Write(enable);
	bitStream.Write(fail);
	bitStream.Write(success);
	bitStream.Write<uint32_t>(failReason);
	bitStream.Write(duration);
	bitStream.Write(playerID);

	SEND_PACKET_BROADCAST
}

void GameMessages::SendEnableActivity(const LWOOBJID& objectID, bool enable, bool flag2, const SystemAddress& sysAddr) {
	CBITSTREAM
	CMSGHEADER

	bitStream.Write(objectID);
	bitStream.Write((uint16_t)GAME_MSG_ENABLE_ACTIVITY);

	// Alpha EnableActivity (345, Deserialize 0x00ae1800): bool fEnable, bool fFlag2. LWOChoiceBuildComponent
	// (0x00c74ac0) shows its window when fEnable is set and hides it otherwise.
	bitStream.Write(enable);
	bitStream.Write(flag2);

	if (sysAddr == UNASSIGNED_SYSTEM_ADDRESS) SEND_PACKET_BROADCAST
	SEND_PACKET
}

void GameMessages::SendLootSelectionUpdate(const LWOOBJID& chestID, const std::vector<LootSelectionItem>& items, const SystemAddress& sysAddr) {
	// Alpha LootSelectionUpdate (455, Serialize 0x00b02750): u32 count, then per item a u64 key and the raw 0x48-byte
	// item record, as in VendorStatusUpdate. LWOChestComponent (case 0x1c7) replaces its loot map with it; the window
	// lists the map in key order and TakeLootChestItem answers with the position. A count of 0 fails to parse, so an
	// emptied chest is closed with LootCloseWindow instead.
	if (items.empty()) return;

	CBITSTREAM
	CMSGHEADER

	bitStream.Write(chestID);
	bitStream.Write((uint16_t)GAME_MSG_LOOT_SELECTION_UPDATE);

	bitStream.Write(static_cast<uint32_t>(items.size()));

	uint16_t slot = 0;
	for (const auto& item : items) {
		bitStream.Write(item.key);

		uint32_t record[18] = {};
		record[0] = static_cast<uint32_t>(item.key & 0xFFFFFFFF);
		record[1] = static_cast<uint32_t>(static_cast<uint64_t>(item.key) >> 32);
		record[2] = static_cast<uint32_t>(item.lot);
		record[6] = static_cast<uint32_t>(item.count); // stack size
		record[7] = slot++;                             // u16 slot (low half of the dword)
		bitStream.WriteAlignedBytes(reinterpret_cast<const unsigned char*>(record), sizeof(record));
	}

	SEND_PACKET
}

void GameMessages::SendLootOpenWindow(const LWOOBJID& chestID, const SystemAddress& sysAddr) {
	// Alpha LootOpenWindow (454), no payload: the chest opens LootSelection.gfx over its loot map (case 0x1c6).
	CBITSTREAM
	CMSGHEADER

	bitStream.Write(chestID);
	bitStream.Write((uint16_t)GAME_MSG_LOOT_OPEN_WINDOW);

	SEND_PACKET
}

void GameMessages::SendLootCloseWindow(const LWOOBJID& chestID, const SystemAddress& sysAddr) {
	// Alpha LootCloseWindow (571), no payload: the chest closes its window (CloseUI 0x00c73140).
	CBITSTREAM
	CMSGHEADER

	bitStream.Write(chestID);
	bitStream.Write((uint16_t)GAME_MSG_LOOT_CLOSE_WINDOW);

	SEND_PACKET
}

void GameMessages::SendTerminateInteraction(const LWOOBJID& objectID, eTerminateType type, const LWOOBJID& terminator) {
	CBITSTREAM
	CMSGHEADER

	bitStream.Write(objectID);
	bitStream.Write((uint16_t)GAME_MSG_TERMINATE_INTERACTION);

	bitStream.Write(terminator);
	bitStream.Write(type);

	SEND_PACKET_BROADCAST
}

void GameMessages::SendDisplayGuildCreateBox(Entity* player, bool show) {
	// Alpha DisplayGuildCreateBox (561): one bit, bShow. LWOGuildComponent (on the player) opens the
	// guild-create window on it without looking at the bit.
	if (player == nullptr) return;

	CBITSTREAM
	CMSGHEADER

	bitStream.Write(player->GetObjectID());
	bitStream.Write((uint16_t)GAME_MSG_DISPLAY_GUILD_CREATE_BOX);
	bitStream.Write(show);

	auto sysAddr = player->GetSystemAddress();
	SEND_PACKET
}

void GameMessages::SendDieNoImplCode(Entity* entity, const LWOOBJID& killerID, const LWOOBJID& lootOwnerID, eKillType killType, std::u16string deathType, float directionRelative_AngleY, float directionRelative_AngleXZ, float directionRelative_Force, bool bClientDeath, bool bSpawnLoot)
{
	CBITSTREAM
	CMSGHEADER

	bitStream.Write(entity->GetObjectID());
	bitStream.Write(uint16_t(GAME_MSG_DIE));
	// Alpha Die (31, Serialize 0x00a7be20): bClientDeath bit, deathType wstring, angleXZ, angleY, force,
	// u32 killType, killerID. No bSpawnLoot, no default flags and no loot owner.
	bitStream.Write(bClientDeath);
	bitStream.Write(static_cast<uint32_t>(deathType.size()));
	for (const auto c : deathType) bitStream.Write(static_cast<uint16_t>(c));
	bitStream.Write(directionRelative_AngleXZ);
	bitStream.Write(directionRelative_AngleY);
	bitStream.Write(directionRelative_Force);
	bitStream.Write(static_cast<uint32_t>(killType));
	bitStream.Write(killerID);

	SEND_PACKET_BROADCAST
}

void GameMessages::SendDie(Entity* entity, const LWOOBJID& killerID, const LWOOBJID& lootOwnerID, bool bDieAccepted, eKillType killType, std::u16string deathType, float directionRelative_AngleY, float directionRelative_AngleXZ, float directionRelative_Force, bool bClientDeath, bool bSpawnLoot, float coinSpawnTime) {
	CBITSTREAM;
	CMSGHEADER;

	bitStream.Write(entity->GetObjectID());

	bitStream.Write((uint16_t)GAME_MSG_DIE);

	// Alpha Die (31, Serialize 0x00a7be20): bClientDeath bit, deathType wstring, angleXZ, angleY, force,
	// u32 killType, killerID. No bSpawnLoot, no default flags and no loot owner.
	bitStream.Write(bClientDeath);

	//bitStream.Write(coinSpawnTime != -1.0f);
	//if (coinSpawnTime != -1.0f) bitStream.Write(coinSpawnTime);

	uint32_t deathTypeLength = deathType.size();
	bitStream.Write(deathTypeLength);
	for (uint32_t k = 0; k < deathTypeLength; k++) {
		bitStream.Write(static_cast<uint16_t>(deathType[k]));
	}

	bitStream.Write(directionRelative_AngleXZ);
	bitStream.Write(directionRelative_AngleY);
	bitStream.Write(directionRelative_Force);

	bitStream.Write(static_cast<uint32_t>(killType));
	bitStream.Write(killerID);

	SEND_PACKET_BROADCAST;
}

void GameMessages::SendSetInventorySize(Entity* entity, int invType, int size) {
	CBITSTREAM
	CMSGHEADER

	bitStream.Write(entity->GetObjectID());
	bitStream.Write(uint16_t(GAME_MSG_SET_INVENTORY_SIZE));
	bitStream.Write(invType);
	bitStream.Write(size);

	SystemAddress sysAddr = entity->GetSystemAddress();
	SEND_PACKET
}

void GameMessages::SendSetEmoteLockState(Entity* entity, bool bLock, int emoteID)
{
	CBITSTREAM
	CMSGHEADER

	bitStream.Write(entity->GetObjectID());
	bitStream.Write(uint16_t(GAME_MSG_SET_EMOTE_LOCK_STATE));
	bitStream.Write(bLock);
	bitStream.Write(emoteID);

	SystemAddress sysAddr = entity->GetSystemAddress();
	SEND_PACKET
}

void GameMessages::SendSetJetPackMode(Entity* entity, bool use, bool bypassChecks, bool doHover, int effectID, float airspeed, float maxAirspeed, float verticalVelocity, int warningEffectID) {
	(void)bypassChecks;
	(void)airspeed;
	(void)maxAirspeed;
	(void)verticalVelocity;
	(void)warningEffectID;

	if (entity == nullptr) return;

	// In 0.179.12 alpha, SetJetPackMode (496) has stub Serialize/Deserialize and cannot carry
	// parameters over the wire. Echo/uncast the jetpack skill (306 = JetPack, 324 = Hover) so the
	// client-side JetPackBehavior (cast 0x00a3abe0) sends SetJetPackMode locally, which sets the flags
	// (+0x120 enabled, +0x1a4 hover, +0x124 effectId) on the active control scheme (0x00d78410).
	// Do not change the control scheme: jetpack handling (TurnOnJetPack 0x009c8440) is inherited by
	// every scheme, and switching schemes destroys the object that holds those flags.
	auto* phys = entity->GetComponent<ControllablePhysicsComponent>();
	if (use) {
		if (phys != nullptr) {
			phys->SetInJetpackMode(true);
			phys->SetJetpackEffectID(effectID);
			phys->SetJetpackFlying(doHover);
		}

		const TSkillID jetpackSkillID = doHover ? 324 : 306;
		EchoStartSkill start;
		start.skillID = jetpackSkillID;
		start.optionalOriginatorID = entity->GetObjectID();
		start.originatorRot = entity->GetRotation();

		CBITSTREAM;
		CMSGHEADER;
		bitStream.Write(entity->GetObjectID());
		start.Serialize(&bitStream);
		SEND_PACKET_BROADCAST;
	} else {
		const bool wasInJetpackMode = (phys == nullptr) || phys->GetInJetpackMode();
		const bool wasHover = (phys != nullptr) && phys->GetJetpackFlying();

		if (phys != nullptr) {
			phys->SetInJetpackMode(false);
			phys->SetJetpackFlying(false);
		}

		if (!wasInJetpackMode) return;

		SendUncastSkill(entity, wasHover ? 324 : 306);
	}
}

void GameMessages::SendResurrect(Entity* entity) {
	DestroyableComponent* dest = static_cast<DestroyableComponent*>(entity->GetComponent(COMPONENT_TYPE_DESTROYABLE));

	if (dest != nullptr && entity->GetLOT() == 1) {
		auto* characterComponent = entity->GetComponent<CharacterComponent>();

		if (characterComponent == nullptr) {
			return;
		}

		// The alpha client finishes its resurrect animation by setting its own health, armor and imagination to
		// their maximums (LWODestroyableComponent::ResurrectEntity), so the server matches that and sends it.
		dest->SetHealth(static_cast<int32_t>(dest->GetMaxHealth()));
		dest->SetArmor(static_cast<int32_t>(dest->GetMaxArmor()));
		dest->SetImagination(static_cast<int32_t>(dest->GetMaxImagination()));
		EntityManager::Instance()->SerializeEntity(entity);
		Game::logger->Log("GameMessages", "Resurrect stats for %llu: health %i/%f armor %i/%f imagination %i/%f\n", entity->GetObjectID(), dest->GetHealth(), dest->GetMaxHealth(), dest->GetArmor(), dest->GetMaxArmor(), dest->GetImagination(), dest->GetMaxImagination());
	}

	// No respawn volume touched yet: fall back to the zone's own spawn point (never the world origin).
	auto respawnPos = entity->GetRespawnPosition();
	auto respawnRot = entity->GetRespawnRotation();
	if (respawnPos == NiPoint3::ZERO && dZoneManager::Instance()->GetZone() != nullptr) {
		respawnPos = dZoneManager::Instance()->GetZone()->GetSpawnPos();
		respawnRot = dZoneManager::Instance()->GetZone()->GetSpawnRot();
	}

	auto cont = static_cast<ControllablePhysicsComponent*>(entity->GetComponent(COMPONENT_TYPE_CONTROLLABLE_PHYSICS));

	// When it resurrects, the alpha client (GetRespawnData 0x00c8bc30) puts the player on the nearest object of the
	// "RespawnPoints" group (LOT 4945, built from its own level files), at that object's exact position. Pick the same
	// one here. Our respawn position is only used in zones without any.
	bool clientPicksRespawnPoint = false;
	if (cont && entity->GetLOT() == 1) {
		const auto deathPos = cont->GetPosition();
		float nearest = 0.0f;

		for (auto* point : EntityManager::Instance()->GetEntitiesInGroup("RespawnPoints")) {
			const auto distance = NiPoint3::DistanceSquared(deathPos, point->GetPosition());
			if (clientPicksRespawnPoint && distance >= nearest) continue;

			clientPicksRespawnPoint = true;
			nearest = distance;
			respawnPos = point->GetPosition();
			respawnRot = point->GetRotation();
		}
	}

	if (entity->GetLOT() == 1) {
		Game::logger->Log("GameMessages", "Respawning %llu at (%f, %f, %f)\n", entity->GetObjectID(), respawnPos.x, respawnPos.y, respawnPos.z);
	}

	if (cont && entity->GetLOT() == 1) {
		cont->SetPosition(respawnPos);
		cont->SetRotation(respawnRot);
	}

	CBITSTREAM;
	CMSGHEADER;

	bool bRezImmediately = false;

	bitStream.Write(entity->GetObjectID());
	bitStream.Write(uint16_t(GAME_MSG_RESURRECT));
	// Alpha Resurrect (136, Serialize 0x00aa3860): a single bit.
	bitStream.Write(bRezImmediately);

	SEND_PACKET_BROADCAST;

	// Without RespawnPoints the client falls back to its zone spawn, so teleport it to the respawn position. Don't do this
	// when it picked a RespawnPoint: the alpha's Teleport handler (0x00c7b393) always moves the player on top of the
	// highest collision above the target, which is the roof in caves and under trees.
	if (entity->GetLOT() == 1 && !clientPicksRespawnPoint) {
		GameMessages::SendTeleport(entity->GetObjectID(), respawnPos, respawnRot, entity->GetSystemAddress(), true);
	}
}

void GameMessages::SendActivateNDAudioMusicCue(Entity* entity, const SystemAddress& sysAddr, const std::string& cueName, float boredomTime) {
	CBITSTREAM
	CMSGHEADER

	bitStream.Write(entity->GetObjectID());
	bitStream.Write((uint16_t)GAME_MSG_ACTIVATE_ND_AUDIO_MUSIC_CUE); // alpha 756 (Serialize 0x00b6a4c0): f32 boredom time, u32 cue id, u32 len, chars, result bit
	bitStream.Write(boredomTime);
	bitStream.Write<uint32_t>(0xFFFFFFFF); // no cue id, the client uses the name
	bitStream.Write<uint32_t>(cueName.size());
	for (const char character : cueName) {
		bitStream.Write(character);
	}
	bitStream.Write0(); // result, filled in by the client

	SEND_PACKET
}

void GameMessages::SendDeactivateNDAudioMusicCue(Entity* entity, const SystemAddress& sysAddr, const std::string& cueName, bool force) {
	CBITSTREAM
	CMSGHEADER

	bitStream.Write(entity->GetObjectID());
	bitStream.Write((uint16_t)GAME_MSG_DEACTIVATE_ND_AUDIO_MUSIC_CUE); // alpha 757 (Serialize 0x00b6ac50): force bit, u32 cue id, u32 len, chars, result bit
	bitStream.Write(force);
	bitStream.Write<uint32_t>(0xFFFFFFFF); // no cue id, the client uses the name
	bitStream.Write<uint32_t>(cueName.size());
	for (const char character : cueName) {
		bitStream.Write(character);
	}
	bitStream.Write0(); // result, filled in by the client

	SEND_PACKET
}

void GameMessages::SendFlashNDAudioMusicCue(Entity* entity, const SystemAddress& sysAddr, const std::string& cueName) {
	CBITSTREAM
	CMSGHEADER

	bitStream.Write(entity->GetObjectID());
	bitStream.Write((uint16_t)GAME_MSG_FLASH_ND_AUDIO_MUSIC_CUE); // alpha 758 (Serialize 0x00b6b2b0): u32 cue id, u32 len, chars, result bit
	bitStream.Write<uint32_t>(0xFFFFFFFF); // no cue id, the client uses the name
	bitStream.Write<uint32_t>(cueName.size());
	for (const char character : cueName) {
		bitStream.Write(character);
	}
	bitStream.Write0(); // result, filled in by the client

	SEND_PACKET
}

// 2D ambient sounds a player has been told to play, with how many Play messages are outstanding per GUID.
// Zone triggers (play2DAmbientSound OnEnter / stop2DAmbientSound OnExit) often put several adjacent volumes on the
// same GUID (GF battle area: 8 volumes, GF/NS paths: 3-5), so enters and exits interleave. The alpha client keeps a
// per-GUID reference count (LWOSoundRepeaterComponent::OnPlay2DAmbientSound 0x00d6c010 / OnStop 0x00d6c240), and the
// 2D sounds are not tied to the world: anything still referenced when the player transfers keeps playing in the next
// zone. So send one Play per GUID, a forced Stop when the last volume is left, and force-stop the rest before a
// world transfer (StopAll2DAmbientSounds).
static std::map<LWOOBJID, std::map<std::string, int32_t>> s_Active2DAmbientSounds;

static void WriteStop2DAmbientSound(Entity* entity, bool force, const std::string& audioGUID, bool result)
{
	CBITSTREAM
	CMSGHEADER

	bitStream.Write(entity->GetObjectID());
	bitStream.Write((uint16_t)GAME_MSG_STOP_2D_AMBIENT_SOUND); // alpha 761 (Serialize 0x00b6c4a0): force bit, u32 len, chars, result bit

	uint32_t audioGUIDSize = audioGUID.size();

	bitStream.Write(force);
	bitStream.Write(audioGUIDSize);

	for (uint32_t k = 0; k < audioGUIDSize; k++)
	{
		bitStream.Write(static_cast<char>(audioGUID[k]));
	}

	bitStream.Write(result);

	SystemAddress sysAddr = entity->GetSystemAddress();

	SEND_PACKET
}

void GameMessages::SendStop2DAmbientSound(Entity* entity, bool force, std::string audioGUID, bool result)
{
	if (entity == nullptr) return;

	auto playerIt = s_Active2DAmbientSounds.find(entity->GetObjectID());
	if (playerIt != s_Active2DAmbientSounds.end()) {
		auto soundIt = playerIt->second.find(audioGUID);
		if (soundIt != playerIt->second.end()) {
			// Still inside another volume with the same sound: keep it playing.
			if (!force && --soundIt->second > 0) return;
			playerIt->second.erase(soundIt);
			if (playerIt->second.empty()) s_Active2DAmbientSounds.erase(playerIt);
			force = true; // clear the client's reference count too, in case it drifted
		}
	}

	WriteStop2DAmbientSound(entity, force, audioGUID, result);
}

void GameMessages::StopAll2DAmbientSounds(Entity* entity)
{
	if (entity == nullptr) return;

	auto playerIt = s_Active2DAmbientSounds.find(entity->GetObjectID());
	if (playerIt == s_Active2DAmbientSounds.end()) return;

	const auto sounds = playerIt->second;
	s_Active2DAmbientSounds.erase(playerIt);

	for (const auto& sound : sounds) {
		WriteStop2DAmbientSound(entity, true, sound.first, false);
	}
}

// Zone background music (worldconfig zone_music_<mapID> = FMOD event GUID), played as a 2D ambient sound so it
// is stopped before world transfers with the rest. Areas with their own music cue (NS concert: trigger
// activateMusicCue Concert_Break_Beat on enter, deactivateMusicCue on exit) pause it; per player, the cues
// currently pausing it.
static std::map<LWOOBJID, std::set<std::string>> s_ZoneMusicPausedBy;

std::string GameMessages::GetZoneMusicGUID()
{
	const auto mapID = dZoneManager::Instance()->GetZoneID().GetMapID();
	return Game::config->GetValue("zone_music_" + std::to_string(mapID));
}

void GameMessages::StartZoneMusic(Entity* player)
{
	if (player == nullptr) return;
	const auto guid = GetZoneMusicGUID();
	if (guid.empty()) return;

	s_ZoneMusicPausedBy.erase(player->GetObjectID());
	Game::logger->Log("GameMessages", "Zone music %s -> %llu\n", guid.c_str(), player->GetObjectID());
	SendPlay2DAmbientSound(player, guid);
}

void GameMessages::OnZoneMusicCue(Entity* player, const std::string& cueName, bool active)
{
	if (player == nullptr) return;
	const auto guid = GetZoneMusicGUID();
	if (guid.empty()) return;

	auto& pausedBy = s_ZoneMusicPausedBy[player->GetObjectID()];
	if (active) {
		const bool wasPlaying = pausedBy.empty();
		pausedBy.insert(cueName);
		if (wasPlaying) SendStop2DAmbientSound(player, true, guid);
	} else if (pausedBy.erase(cueName) > 0 && pausedBy.empty()) {
		s_ZoneMusicPausedBy.erase(player->GetObjectID());
		SendPlay2DAmbientSound(player, guid);
	}
}

void GameMessages::Forget2DAmbientSounds(LWOOBJID playerID)
{
	s_Active2DAmbientSounds.erase(playerID);
	s_ZoneMusicPausedBy.erase(playerID);
}

void GameMessages::SendPlay2DAmbientSound(Entity* entity, std::string audioGUID, bool result) {
	if (entity == nullptr) return;

	// Already playing for this player (overlapping/adjacent trigger volumes): only count it.
	if (s_Active2DAmbientSounds[entity->GetObjectID()][audioGUID]++ > 0) return;

	CBITSTREAM
	CMSGHEADER

	bitStream.Write(entity->GetObjectID());
	bitStream.Write((uint16_t)GAME_MSG_PLAY_2D_AMBIENT_SOUND); // alpha 760 (Serialize 0x00b6bf20): u32 len, chars, result bit

	uint32_t audioGUIDSize = audioGUID.size();

	bitStream.Write(audioGUIDSize);
	for (uint32_t k = 0; k < audioGUIDSize; k++) {
		bitStream.Write(static_cast<char>(audioGUID[k]));
	}
	bitStream.Write(result);

	SystemAddress sysAddr = entity->GetSystemAddress();
	SEND_PACKET
}

void GameMessages::SendSetNetworkScriptVar(Entity* entity, const SystemAddress& sysAddr, std::string data) {
	// Not sent: this writer puts no message id on the wire (dServer would read the data length as the id), and the
	// 0.179.12 alpha ScriptNetworkVarUpdate (713) is payload-less. Entity::SendNetworkVar uses the script replica block.
	return;

	CBITSTREAM
	CMSGHEADER

	bitStream.Write(entity->GetObjectID());
	//bitStream.Write((uint16_t)GAME_MSG_SET_NETWORK_SCRIPT_VAR);

	const auto u16Data = GeneralUtils::ASCIIToUTF16(data);
	uint32_t dataSize = static_cast<uint32_t>(u16Data.size());

	bitStream.Write(dataSize);
	for (auto value : u16Data) {
		bitStream.Write(uint16_t(value));
	}
	if (dataSize > 0) bitStream.Write(uint16_t(0));

	if (sysAddr == UNASSIGNED_SYSTEM_ADDRESS) SEND_PACKET_BROADCAST;
	SEND_PACKET;
}

void GameMessages::SendDropClientLoot(Entity* entity, const LWOOBJID& sourceID, LOT item, int currency, NiPoint3 spawnPos, int count) {
	if (GameConfig::GetValue<int32_t>("no_drops") == 1) {
		return;
	}
	
	bool bUsePosition = false;
	NiPoint3 finalPosition;
	LWOOBJID lootID = LWOOBJID_EMPTY;
	LWOOBJID owner = entity->GetObjectID();

	if (item != LOT_NULL && item != 0) {
		lootID = ObjectIDManager::Instance()->GenerateObjectID();

		Loot::Info info;
		info.id = lootID;
		info.count = count;
		info.lot = item;
		entity->AddLootItem(info);
	}

	if (item == LOT_NULL && currency != 0) {
		entity->RegisterCoinDrop(currency);
	}

	if (spawnPos != NiPoint3::ZERO) {
		bUsePosition = true;

		//Calculate where the loot will go:
		uint16_t degree = GeneralUtils::GenerateRandomNumber<uint16_t>(0, 360);

		double rad = degree * 3.14 / 180;
		double sin_v = sin(rad) * 4.2;
		double cos_v = cos(rad) * 4.2;

		finalPosition = NiPoint3(static_cast<float>(spawnPos.GetX() + sin_v), spawnPos.GetY(), static_cast<float>(spawnPos.GetZ() + cos_v));
	}

	//Write data to packet & send:
	CBITSTREAM;
	CMSGHEADER;

	bitStream.Write(entity->GetObjectID());
	bitStream.Write(uint16_t(GAME_MSG_DROP_LOOT));

	// Alpha DropLoot (26, Serialize 0x00a79ed0): bUsePosition bit, u32 currency, u32 LOT, lootID, owner,
	// sourceObj, then one always-present spawnPosition (no 1.10.64 finalPosition or default flags).
	bitStream.Write(bUsePosition);
	bitStream.Write(currency);
	bitStream.Write(item);
	bitStream.Write(lootID);
	bitStream.Write(owner);
	bitStream.Write(sourceID);
	const NiPoint3 alphaSpawnPosition = bUsePosition ? finalPosition : spawnPos;
	bitStream.Write(alphaSpawnPosition.GetX());
	bitStream.Write(alphaSpawnPosition.GetY());
	bitStream.Write(alphaSpawnPosition.GetZ());

	auto* team = TeamManager::Instance()->GetTeam(owner);
	
	// Currency and powerups should not sync
	if (team != nullptr && currency == 0)
	{
		CDObjectsTable* objectsTable = CDClientManager::Instance()->GetTable<CDObjectsTable>("Objects");

		const CDObjects& object = objectsTable->GetByID(item);

		if (object.type != "Powerup")
		{
			for (const auto memberId : team->members)
			{
				auto* member = EntityManager::Instance()->GetEntity(memberId);

				if (member == nullptr) continue;

				SystemAddress sysAddr = member->GetSystemAddress();
				SEND_PACKET;
			}

			return;
		}
	}
	
	SystemAddress sysAddr = entity->GetSystemAddress();
	SEND_PACKET;
}

void GameMessages::SendSetPlayerControlScheme(Entity* entity, eControlSceme controlScheme) {
	if (entity == nullptr) return;

	CBITSTREAM;
	CMSGHEADER;

	bitStream.Write(entity->GetObjectID());
	bitStream.Write(uint16_t(GAME_MSG_SET_PLAYER_CONTROL_SCHEME));

	// Alpha SetPlayerControlScheme (22) Serialize 0x00a784b0: one bool (+0x24), then u32 scheme (+0x20).
	bitStream.Write(true); // bSwitchCam
	bitStream.Write<uint32_t>(controlScheme);

	SystemAddress sysAddr = entity->GetSystemAddress();
	SEND_PACKET;
}

void GameMessages::SendPlayerToPreviousControlScheme(Entity* entity) {
	if (entity == nullptr) return;

	CBITSTREAM;
	CMSGHEADER;

	// Alpha PlayerToPreviousControlScheme (25): payload-less; restores saved scheme (DAT_0176b540).
	bitStream.Write(entity->GetObjectID());
	bitStream.Write(uint16_t(GAME_MSG_PLAYER_TO_PREVIOUS_CONTROL_SCHEME));

	SystemAddress sysAddr = entity->GetSystemAddress();
	SEND_PACKET;
}

void GameMessages::SendResetPlayerControlScheme(Entity* entity) {
	if (entity == nullptr) return;

	CBITSTREAM;
	CMSGHEADER;

	// Alpha ResetPlayerControlScheme (24): payload-less; restores default scheme.
	bitStream.Write(entity->GetObjectID());
	bitStream.Write(uint16_t(GAME_MSG_RESET_PLAYER_CONTROL_SCHEME));

	SystemAddress sysAddr = entity->GetSystemAddress();
	SEND_PACKET;
}

void GameMessages::SendUncastSkill(Entity* entity, TSkillID skillID) {
	if (entity == nullptr) return;

	CBITSTREAM;
	CMSGHEADER;

	// Alpha UncastSkill (1070, Serialize 0x00bbfcc0): u32 skillID.
	bitStream.Write(entity->GetObjectID());
	bitStream.Write(uint16_t(GAME_MSG_UNCAST_SKILL));
	bitStream.Write<uint32_t>(skillID);

	SEND_PACKET_BROADCAST;
}

void GameMessages::SendPlayerReachedRespawnCheckpoint(Entity* entity, const NiPoint3& position, const NiQuaternion& rotation) {
	CBITSTREAM;
	CMSGHEADER;

	bitStream.Write(entity->GetObjectID());
	bitStream.Write((uint16_t)GAME_MSG_PLAYER_REACHED_RESPAWN_CHECKPOINT);

	bitStream.Write(position.x);
	bitStream.Write(position.y);
	bitStream.Write(position.z);

	auto con = static_cast<ControllablePhysicsComponent*>(entity->GetComponent(COMPONENT_TYPE_CONTROLLABLE_PHYSICS));
	if (con) {
		auto rot = con->GetRotation();
		bitStream.Write(rot.x);
		bitStream.Write(rot.y);
		bitStream.Write(rot.z);
		bitStream.Write(rot.w);
	}

	//bitStream.Write(position);
	//bitStream.Write(rotation);

	SystemAddress sysAddr = entity->GetSystemAddress();
	SEND_PACKET;
}

void GameMessages::SendAddSkill(Entity* entity, TSkillID skillID, int slotID, const SystemAddress& receiver) {
	// Alpha AddSkill (109, Serialize 0x00a9ba90, names from ToString 0x00a9afe0): u32 AICombatWeight, u32 castType,
	// u32 skillID, bit temporary, bit temporaryReplaceAttack -- all always present, no slot. The client
	// (LWOSkillComponent::msgAddSkill 0x00d58060) makes any skill whose castType isn't 3/4/5 the active attack,
	// so an equipped weapon's skill replaces the basic attack. slotID has no alpha field.
	const uint32_t AICombatWeight = 0;
	const uint32_t castType = 0;

	CBITSTREAM;
	CMSGHEADER;

	bitStream.Write(entity->GetObjectID());
	bitStream.Write((uint16_t)GAME_MSG_ADD_SKILL);

	bitStream.Write(AICombatWeight);
	bitStream.Write(castType);
	bitStream.Write(static_cast<uint32_t>(skillID));
	bitStream.Write(false); // temporary
	bitStream.Write(false); // temporaryReplaceAttack

	SystemAddress sysAddr = receiver != UNASSIGNED_SYSTEM_ADDRESS ? receiver : entity->GetSystemAddress();
	SEND_PACKET;
}

void GameMessages::SendRemoveSkill(Entity* entity, TSkillID skillID, const SystemAddress& receiver) {
	CBITSTREAM;
	CMSGHEADER;

	bitStream.Write(entity->GetObjectID());
	bitStream.Write<uint16_t>(GAME_MSG_REMOVE_SKILL);
	// Alpha RemoveSkill (110, Serialize 0x00a9bf20): only the u32 skill id (no 1.10 fromSkillSet bit).
	bitStream.Write(static_cast<uint32_t>(skillID));

	SystemAddress sysAddr = receiver != UNASSIGNED_SYSTEM_ADDRESS ? receiver : entity->GetSystemAddress();
	SEND_PACKET;
}

void GameMessages::SendFinishArrangingWithItem(Entity* entity, const LWOOBJID& buildArea) {
	// Not sent: the 0.179.12 alpha has no such message, and this writer put no valid alpha message id on the wire.
	return;

	CBITSTREAM
	CMSGHEADER

	bool bFirstTime = true;
	const LWOOBJID& buildAreaID = buildArea;
	int newSourceBAG = 0;
	const LWOOBJID& newSourceID = LWOOBJID_EMPTY;
	LOT newSourceLOT = LOT_NULL;
	int newSourceTYPE = 0;
	const LWOOBJID& newTargetID = LWOOBJID_EMPTY;
	LOT newTargetLOT = LOT_NULL;
	int newTargetTYPE = 0;
	NiPoint3 newTargetPOS = NiPoint3();
	int oldItemBAG = 0;
	const LWOOBJID& oldItemID = LWOOBJID_EMPTY;
	LOT oldItemLOT = LOT_NULL;
	int oldItemTYPE = 0;


	bitStream.Write(entity->GetObjectID());
	//bitStream.Write(GAME_MSG::GAME_MSG_FINISH_ARRANGING_WITH_ITEM);

	bitStream.Write(buildAreaID != LWOOBJID_EMPTY);
	if (buildAreaID != LWOOBJID_EMPTY) bitStream.Write(buildAreaID);
	bitStream.Write(newSourceBAG);
	bitStream.Write(newSourceID);
	bitStream.Write(newSourceLOT);
	bitStream.Write(newSourceTYPE);
	bitStream.Write(newTargetID);
	bitStream.Write(newTargetLOT);
	bitStream.Write(newTargetTYPE);
	bitStream.Write(newTargetPOS);
	bitStream.Write(oldItemBAG);
	bitStream.Write(oldItemID);
	bitStream.Write(oldItemLOT);
	bitStream.Write(oldItemTYPE);

	SystemAddress sysAddr = entity->GetSystemAddress();
	SEND_PACKET
}

void GameMessages::SendModularBuildEnd(Entity* entity) {
	CBITSTREAM
	CMSGHEADER

	bitStream.Write(entity->GetObjectID());
	bitStream.Write(GAME_MSG::GAME_MSG_MODULAR_BUILD_END);

	SystemAddress sysAddr = entity->GetSystemAddress();
	SEND_PACKET
}

void GameMessages::SendVendorOpenWindow(Entity* entity, const SystemAddress& sysAddr) {
	CBITSTREAM
	CMSGHEADER

	bitStream.Write(entity->GetObjectID());
	bitStream.Write(GAME_MSG::GAME_MSG_VENDOR_OPEN_WINDOW);

	SEND_PACKET
}

// ah yes, impl code in a send function, beautiful!
void GameMessages::SendVendorStatusUpdate(Entity* entity, const SystemAddress& sysAddr) {
	CBITSTREAM
	CMSGHEADER

	VendorComponent* vendor = static_cast<VendorComponent*>(entity->GetComponent(COMPONENT_TYPE_VENDOR));
	if (!vendor) return;

	std::map<LOT, int> vendorItems = vendor->GetInventory();

	bitStream.Write(entity->GetObjectID());
	bitStream.Write(GAME_MSG::GAME_MSG_VENDOR_STATUS_UPDATE);

	// Alpha VendorStatusUpdate (362, Serialize 0x00ae9540): u32 count, then per item a u64 key and a raw 0x48-byte
	// item record (the InventorySynch element). LWOInventoryComponent::GetItemDetails (0x00cc5070) reads the record
	// as dwords: [0..1] object id, [2] LOT, [4..5] subkey, [6] stack size, [7] (u16) slot. The client sends the
	// key back in BuyFromVendor, so key and object id are the LOT. An empty list is invalid to the client.
	if (vendorItems.empty()) return;
	bitStream.Write(static_cast<uint32_t>(vendorItems.size()));

	uint16_t slot = 0;
	for (const auto& item : vendorItems) {
		const LWOOBJID key = static_cast<LWOOBJID>(item.first);
		bitStream.Write(key);

		uint32_t record[18] = {};
		record[0] = static_cast<uint32_t>(key & 0xFFFFFFFF);
		record[1] = static_cast<uint32_t>(key >> 32);
		record[2] = static_cast<uint32_t>(item.first);
		record[6] = 1;    // stack size
		record[7] = slot++; // u16 slot (low half of the dword)
		bitStream.WriteAlignedBytes(reinterpret_cast<const unsigned char*>(record), sizeof(record));
	}

	SEND_PACKET
}

void GameMessages::SendInventorySynch(Entity* entity, const SystemAddress& sysAddr, uint32_t inventoryType, Inventory* inventory) {
	CBITSTREAM
	CMSGHEADER

	bitStream.Write(entity->GetObjectID());
	bitStream.Write(GAME_MSG::GAME_MSG_INVENTORY_SYNCH);

	// Alpha InventorySynch (265, Serialize 0x00aca140): u32 inventory type, u32 count, then per item a u64 object id
	// and the raw 0x48-byte item record. Record layout as LoadConfigData (0x00cbdd30) builds it: [0..1] object id,
	// [2] LOT, [4..5] subkey, [6] stack count, [7] (u16) slot, [8] inventory type; byte 0x46 = bound.
	std::vector<Item*> items;
	if (inventory != nullptr) {
		for (const auto& pair : inventory->GetItems()) {
			if (pair.second != nullptr) items.push_back(pair.second);
		}
	}

	bitStream.Write<uint32_t>(inventoryType);
	bitStream.Write<uint32_t>(static_cast<uint32_t>(items.size()));

	for (auto* item : items) {
		const LWOOBJID id = item->GetId();
		const LWOOBJID subKey = item->GetSubKey();
		bitStream.Write(id);

		uint32_t record[18] = {};
		record[0] = static_cast<uint32_t>(id & 0xFFFFFFFF);
		record[1] = static_cast<uint32_t>(static_cast<uint64_t>(id) >> 32);
		record[2] = static_cast<uint32_t>(item->GetLot());
		record[4] = static_cast<uint32_t>(subKey & 0xFFFFFFFF);
		record[5] = static_cast<uint32_t>(static_cast<uint64_t>(subKey) >> 32);
		record[6] = item->GetCount();
		record[7] = item->GetSlot() & 0xFFFF;
		record[8] = inventoryType;
		reinterpret_cast<unsigned char*>(record)[0x46] = item->GetBound() ? 1 : 0;
		bitStream.WriteAlignedBytes(reinterpret_cast<const unsigned char*>(record), sizeof(record));
	}

	SEND_PACKET
}

void GameMessages::SendVendorTransactionResult(Entity* entity, const SystemAddress& sysAddr) {
	CBITSTREAM
	CMSGHEADER

	int iResult = 0x02; // success, seems to be the only relevant one
	
	bitStream.Write(entity->GetObjectID());
	bitStream.Write(GAME_MSG::GAME_MSG_VENDOR_TRANSACTION_RESULT);
	bitStream.Write(iResult);

	SEND_PACKET
}

void GameMessages::SendRemoveItemFromInventory(Entity* entity, const SystemAddress& sysAddr, LWOOBJID objectID, LOT templateID, int inventoryType, uint32_t stackCount, uint32_t stackRemaining) {
	CBITSTREAM
	CMSGHEADER
	// this is used for a lot more than just inventory trashing (trades, vendors, etc.) but for now since it's just used for that, that's all im going to implement
	bool bConfirmed = true;
	bool bDeleteItem = true;
	bool bOutSuccess = false;
	int eInvType = inventoryType;
	int eLootTypeSource = LOOTTYPE_NONE;
	bool forceDeletion = true;
	LWOOBJID iLootTypeSource = LWOOBJID_EMPTY;
	LWOOBJID iObjID = objectID;
	LOT iObjTemplate = templateID;
	LWOOBJID iRequestingObjID = LWOOBJID_EMPTY;
	uint32_t iStackCount = stackCount;
	uint32_t iStackRemaining = stackRemaining;
	LWOOBJID iSubkey = LWOOBJID_EMPTY;
	LWOOBJID iTradeID = LWOOBJID_EMPTY;

	bitStream.Write(entity->GetObjectID());
	bitStream.Write(GAME_MSG::GAME_MSG_REMOVE_ITEM_FROM_INVENTORY);
	// Alpha RemoveItemFromInventory (202, Serialize 0x00abb420; names from ToString 0x00ab9c90): bConfirmed,
	// bDeleteItem, bOutSuccess bits, u32 eInvType, u32 eLootTypeSource, forceDeletion bit, u64 iLootTypeSourceID,
	// u64 iObjID, u32 iObjTemplate, u64 iRequestingObjID, u32 iStackCount, u64 iSubkey. No default flags, no
	// extraInfo, no iStackRemaining or iTradeID.
	(void)iStackRemaining; (void)iTradeID;
	bitStream.Write(bConfirmed);
	bitStream.Write(bDeleteItem);
	bitStream.Write(bOutSuccess);
	bitStream.Write<uint32_t>(eInvType);
	bitStream.Write<uint32_t>(eLootTypeSource);
	bitStream.Write(forceDeletion);
	bitStream.Write(iLootTypeSource);
	bitStream.Write(iObjID);
	bitStream.Write<uint32_t>(iObjTemplate);
	bitStream.Write(iRequestingObjID);
	bitStream.Write(iStackCount);
	bitStream.Write(iSubkey);

	SEND_PACKET
}

void GameMessages::SendConsumeClientItem(Entity* entity, bool bSuccess, LWOOBJID item) {
	CBITSTREAM
	CMSGHEADER

	bitStream.Write(entity->GetObjectID());
	bitStream.Write(GAME_MSG_CONSUME_ITEM);
	bitStream.Write(bSuccess);
	bitStream.Write(item);

	SystemAddress sysAddr = entity->GetSystemAddress();
	SEND_PACKET
}

void GameMessages::SendUseItemResult(Entity* entity, LOT templateID, bool useItemResult) {
	// Not sent: the 0.179.12 alpha has no such message, and this writer put no valid alpha message id on the wire.
	return;

	CBITSTREAM
	CMSGHEADER

	bitStream.Write(entity->GetObjectID());
	//bitStream.Write(GAME_MSG_ITEMUSE);
	bitStream.Write(templateID);
	bitStream.Write(useItemResult);

	SystemAddress sysAddr = entity->GetSystemAddress();
	SEND_PACKET
}

void GameMessages::SendMoveInventoryBatch(Entity* entity, uint32_t stackCount, int srcInv, int dstInv, const LWOOBJID& iObjID) {
	// Not sent: the 0.179.12 alpha has no such message, and this writer put no valid alpha message id on the wire.
	return;

	CBITSTREAM
	CMSGHEADER

	InventoryComponent* inv = static_cast<InventoryComponent*>(entity->GetComponent(COMPONENT_TYPE_INVENTORY));
	if (!inv) return;

	Item* itemStack = inv->FindItemById(iObjID);
	if (!itemStack) return;

	bool bAllowPartial = false;
	bool bOutSuccess = false;
	uint32_t count = stackCount;
	int dstBag = dstInv;
	LOT moveLOT = itemStack->GetLot();
	//LWOOBJID moveSubkey = LWOOBJID_EMPTY;
	bool showFlyingLoot = false;
	int srcBag = srcInv;
	LWOOBJID startObjectID = iObjID;

	bitStream.Write(bAllowPartial);
	bitStream.Write(bOutSuccess);
	if (count == 1) {
		bitStream.Write0();
	}
	else {
		bitStream.Write1();
		bitStream.Write(count);
	}
	if (dstBag == 0) {
		bitStream.Write0();
	}
	else {
		bitStream.Write1();
		bitStream.Write(dstBag);
	}
	bitStream.Write0();
	bitStream.Write(showFlyingLoot);
	if (srcBag == 0) {
		bitStream.Write0();
	}
	else {
		bitStream.Write1();
		bitStream.Write(srcBag);
	}
	bitStream.Write1();
	bitStream.Write(startObjectID);

	auto sysAddr = entity->GetSystemAddress();

	SEND_PACKET
}

void GameMessages::SendMatchResponse(Entity* entity, const SystemAddress& sysAddr, int response) {
	CBITSTREAM
	CMSGHEADER

	bitStream.Write(entity->GetObjectID());
	bitStream.Write(GAME_MSG::GAME_MSG_MATCH_RESPONSE);
	bitStream.Write(response);

	SEND_PACKET
}

void GameMessages::SendMatchUpdate(Entity* entity, const SystemAddress& sysAddr, std::string data, int type) {
	CBITSTREAM
	CMSGHEADER

	bitStream.Write(entity->GetObjectID());
	bitStream.Write(GAME_MSG::GAME_MSG_MATCH_UPDATE);
	bitStream.Write(uint32_t(data.size()));
	for (char character : data) {
		bitStream.Write(uint16_t(character));
	}
	// Alpha MatchUpdate (Ser 0x00bdbc30): u32 length, then len*2+2 bytes (incl. NUL) only when non-empty.
	if (!data.empty()) bitStream.Write(uint16_t(0));
	bitStream.Write(type);

	SEND_PACKET
}

void GameMessages::SendRequestActivitySummaryLeaderboardData(const LWOOBJID& objectID, const LWOOBJID& targetID,
                                                             const SystemAddress& sysAddr, const int32_t& gameID,
                                                             const int32_t& queryType, const int32_t& resultsEnd,
                                                             const int32_t& resultsStart, bool weekly) {
    CBITSTREAM
    CMSGHEADER

    bitStream.Write(objectID);
    bitStream.Write(GAME_MSG::GAME_MSG_REQUEST_ACTIVITY_SUMMARY_LEADERBOARD_DATA);

    bitStream.Write(gameID != 0);
    if (gameID != 0) {
        bitStream.Write<int32_t>(gameID);
    }

    bitStream.Write(queryType != 1);
    if (queryType != 1) {
        bitStream.Write<int32_t>(queryType);
    }

    bitStream.Write(resultsEnd != 10);
    if (resultsEnd != 10) {
        bitStream.Write<int32_t>(resultsEnd);
    }

    bitStream.Write(resultsStart != 0);
    if (resultsStart != 0) {
        bitStream.Write<int32_t>(resultsStart);
    }

    bitStream.Write<LWOOBJID>(targetID);
    bitStream.Write(weekly);

    SEND_PACKET
}

void GameMessages::SendActivityPause(LWOOBJID objectId, bool pause, const SystemAddress& sysAddr) {
    CBITSTREAM
    CMSGHEADER

    bitStream.Write(objectId);
    bitStream.Write(GAME_MSG::GAME_MSG_ACTIVITY_PAUSE);
    bitStream.Write(pause);

    if (sysAddr == UNASSIGNED_SYSTEM_ADDRESS) SEND_PACKET_BROADCAST;
    SEND_PACKET
}

void GameMessages::SendStartActivityTime(LWOOBJID objectId, float_t startTime, const SystemAddress& sysAddr) {
    CBITSTREAM
    CMSGHEADER

    bitStream.Write(objectId);
    bitStream.Write(GAME_MSG::GAME_MSG_START_ACTIVITY_TIME);
    bitStream.Write<float_t>(startTime);

    if (sysAddr == UNASSIGNED_SYSTEM_ADDRESS) SEND_PACKET_BROADCAST;
    SEND_PACKET
}

void GameMessages::SendRequestActivityEnter(LWOOBJID objectId, const SystemAddress& sysAddr, bool bStart, LWOOBJID userID) {
    CBITSTREAM
    CMSGHEADER

    bitStream.Write(objectId);
    bitStream.Write(GAME_MSG::GAME_MSG_REQUEST_ACTIVITY_ENTER);
    bitStream.Write<bool>(bStart);
	bitStream.Write<LWOOBJID>(userID);

    if (sysAddr == UNASSIGNED_SYSTEM_ADDRESS) SEND_PACKET_BROADCAST;
    SEND_PACKET
}

void GameMessages::NotifyLevelRewards(LWOOBJID objectID, const SystemAddress& sysAddr, int level, bool sending_rewards) {
	// Not sent: the 0.179.12 alpha has no such message, and this writer put no valid alpha message id on the wire.
	return;

	CBITSTREAM
	CMSGHEADER

	bitStream.Write(objectID);
	bitStream.Write((uint16_t)GAME_MSG::END);

	bitStream.Write(level);
	bitStream.Write(sending_rewards);
	
	SEND_PACKET
}

void GameMessages::SendSetShootingGalleryParams(LWOOBJID objectId, const SystemAddress& sysAddr,
		float cameraFOV,
		float cooldown,
		float minDistance,
		NiPoint3 muzzlePosOffset,
		NiPoint3 playerPosOffset,
		float projectileVelocity,
		float timeLimit,
		bool bUseLeaderboards) 
{
	CBITSTREAM
	CMSGHEADER

	bitStream.Write(objectId);
	bitStream.Write(GAME_MSG::GAME_MSG_SET_SHOOTING_GALLERY_PARAMS);
	/*
	bitStream.Write<float>(cameraFOV);
	bitStream.Write<float>(cooldown);
	bitStream.Write<float>(minDistance);
	bitStream.Write<NiPoint3>(muzzlePosOffset);
	bitStream.Write<NiPoint3>(playerPosOffset);
	bitStream.Write<float>(projectileVelocity);
	bitStream.Write<float>(timeLimit);
	bitStream.Write<bool>(bUseLeaderboards);
	*/
	// No clue about the order here
	bitStream.Write<NiPoint3>(playerPosOffset);
	bitStream.Write<float>(projectileVelocity);
	bitStream.Write<float>(cooldown);
	bitStream.Write<NiPoint3>(muzzlePosOffset);
	bitStream.Write<float>(minDistance);
	bitStream.Write<float>(cameraFOV);
	bitStream.Write<bool>(bUseLeaderboards);
	bitStream.Write<float>(timeLimit);

	if (sysAddr == UNASSIGNED_SYSTEM_ADDRESS) SEND_PACKET_BROADCAST;
	SEND_PACKET
}


void GameMessages::SendNotifyClientShootingGalleryScore(LWOOBJID objectId, const SystemAddress& sysAddr,
		float addTime,
		int32_t score,
		LWOOBJID target,
		NiPoint3 targetPos) 
{
	CBITSTREAM
	CMSGHEADER

	bitStream.Write(objectId);
	bitStream.Write(GAME_MSG::GAME_MSG_NOTIFY_CLIENT_SHOOTING_GALLERY_SCORE);
	bitStream.Write<float>(addTime);
	bitStream.Write<int32_t>(score);
	bitStream.Write<LWOOBJID>(target);
	bitStream.Write<NiPoint3>(targetPos);

	if (sysAddr == UNASSIGNED_SYSTEM_ADDRESS) SEND_PACKET_BROADCAST;
	SEND_PACKET
}


void GameMessages::HandleUpdateShootingGalleryRotation(RakNet::BitStream* inStream, Entity* entity, const SystemAddress& sysAddr) 
{
	float angle = 0.0f;
	NiPoint3 facing = NiPoint3::ZERO;
	NiPoint3 muzzlePos = NiPoint3::ZERO;
	inStream->Read(angle);
	inStream->Read(facing);
	inStream->Read(muzzlePos);
}

// Alpha 357 ShootingGalleryFire (Deserialize 0x00ae69a0): targetPos x/y/z, then four floats (rotation w and the
// x/y/z the reference docs call velocity). The alpha client never casts the cannon skill for the NS duck gallery,
// so this is the only notice the server gets of a shot.
void GameMessages::HandleShootingGalleryFire(RakNet::BitStream* inStream, Entity* entity, const SystemAddress& sysAddr)
{
	NiPoint3 targetPos = NiPoint3::ZERO;
	float rotation[4] = {};
	if (!inStream->Read(targetPos.x) || !inStream->Read(targetPos.y) || !inStream->Read(targetPos.z)) return;
	for (auto& value : rotation) inStream->Read(value);

	for (CppScripts::Script* script : CppScripts::GetEntityScripts(entity)) {
		script->OnShootingGalleryFire(entity, targetPos);
	}
}


void GameMessages::HandleActivitySummaryLeaderboardData(RakNet::BitStream* instream, Entity* entity,
                                                        const SystemAddress& sysAddr) {
    Game::logger->Log("AGS", "We got mail!\n");
}

void GameMessages::SendActivitySummaryLeaderboardData(const LWOOBJID& objectID, const Leaderboard* leaderboard, const SystemAddress& sysAddr) {
    CBITSTREAM
    CMSGHEADER

    bitStream.Write(objectID);
    bitStream.Write(GAME_MSG::GAME_MSG_SEND_ACTIVITY_SUMMARY_LEADERBOARD_DATA);

    bitStream.Write(leaderboard->GetGameID());
    bitStream.Write(leaderboard->GetInfoType());

    // Alpha 588 (Serialize 0x00b349d0): u32 gameID, u32 infoType, then the LWONameValue as "key=type:value" lines
    // (FUN_00638ec0): u32 length in wchars, and only when non-empty the wchars plus a NUL. No trailing flag bits.
    const auto leaderboardString = leaderboard->ToString();
    // Only the size: the full dump grows with every entry and no longer fits a log line.
    Game::logger->Log("GameMessages", "Leaderboard 588 to %llu: game %u, type %u, %zu chars\n", objectID,
        static_cast<uint32_t>(leaderboard->GetGameID()), static_cast<uint32_t>(leaderboard->GetInfoType()), leaderboardString.size());
    bitStream.Write<uint32_t>(leaderboardString.size());
    for (const auto c : leaderboardString) {
        bitStream.Write<uint16_t>(c);
    }
    if (!leaderboardString.empty()) bitStream.Write(uint16_t(0));

    SEND_PACKET
}

void GameMessages::HandleRequestActivitySummaryLeaderboardData(RakNet::BitStream* inStream, Entity* entity, const SystemAddress& sysAddr) {
    int32_t gameID = 0;
    if (ReadBit(inStream)) inStream->Read(gameID);

    int32_t queryType = 1;
    if (ReadBit(inStream)) inStream->Read(queryType);

    int32_t resultsEnd = 10;
    if (ReadBit(inStream)) inStream->Read(resultsEnd);

    int32_t resultsStart = 0;
    if (ReadBit(inStream)) inStream->Read(resultsStart);

    LWOOBJID target {};
    inStream->Read(target);

    bool weekly = ReadBit(inStream);

    const auto* leaderboard = LeaderboardManager::GetLeaderboard(gameID, (InfoType)queryType, weekly, entity->GetObjectID());
    SendActivitySummaryLeaderboardData(entity->GetObjectID(), leaderboard, sysAddr);
    delete leaderboard;
}

void GameMessages::HandleActivityStateChangeRequest(RakNet::BitStream *inStream, Entity *entity) {
    LWOOBJID objectID;
    inStream->Read<LWOOBJID>(objectID);

    int32_t value1;
    inStream->Read<int32_t>(value1);

    int32_t value2;
    inStream->Read<int32_t>(value2);

    uint32_t stringValueLength{};
    inStream->Read<uint32_t>(stringValueLength);

    std::u16string stringValue;
    for (uint32_t i = 0; i < stringValueLength; ++i) {
        uint16_t character;
        if (!inStream->Read(character)) break;
        stringValue.push_back(character);
    }

	auto* assosiate = EntityManager::Instance()->GetEntity(objectID);

    Game::logger->Log("Activity State Change", "%s [%i, %i] from %i to %i\n", GeneralUtils::UTF16ToWTF8(stringValue).c_str(), value1, value2, entity->GetLOT(), assosiate != nullptr ? assosiate->GetLOT() : 0);

	std::vector<Entity*> scriptedActs = EntityManager::Instance()->GetEntitiesByComponent(COMPONENT_TYPE_SHOOTING_GALLERY);
	for (Entity* scriptEntity : scriptedActs) {
		scriptEntity->OnActivityStateChangeRequest(objectID, value1, value2, stringValue);
	}

    entity->OnActivityStateChangeRequest(objectID, value1, value2, stringValue);

	// Alpha zone activities (survival: wsStringValue "gamestate") are handled by the zone control script. Skip zones
	// with a shooting gallery: ZoneSGServer forwards to the cannon, which the loop above already reached.
	auto* zoneControl = EntityManager::Instance()->GetZoneControlEntity();
	if (scriptedActs.empty() && zoneControl != nullptr && zoneControl != entity) {
		zoneControl->OnActivityStateChangeRequest(objectID, value1, value2, stringValue);
	}
}

void GameMessages::SendStartCelebrationEffect(Entity* entity, const SystemAddress& sysAddr, int celebrationID) {
	CBITSTREAM;
	CMSGHEADER;

	bitStream.Write(entity->GetObjectID());
	bitStream.Write(GAME_MSG::END);

	bitStream.Write<uint32_t>(0); //animation
	bitStream.Write0(); //No custom bg obj
	bitStream.Write0(); //custom path
	bitStream.Write0(); //leadin
	bitStream.Write0(); //leadout
	bitStream.Write1();
	bitStream.Write(celebrationID);
	bitStream.Write<float>(0.0f); //duration
	bitStream.Write<uint32_t>(0); //icon
	bitStream.Write<uint32_t>(0); //text
	bitStream.Write<uint32_t>(0); //mixer
	bitStream.Write<uint32_t>(0); //cue
	bitStream.Write<uint32_t>(0); //pathnodename
	bitStream.Write<uint32_t>(0); //soundguid
	bitStream.Write<uint32_t>(0); //subtext

	SEND_PACKET;

	//PacketUtils::SavePacket("StartCelebrationEffect.bin", (char*)bitStream.GetData(), bitStream.GetNumberOfBytesUsed());
}


void GameMessages::SendSetRailMovement(const LWOOBJID& objectID, bool pathGoForward, std::u16string pathName,
                                       uint32_t pathStart, const SystemAddress& sysAddr, int32_t railActivatorComponentID,
                                       LWOOBJID railActivatorObjectID) {
    CBITSTREAM;
    CMSGHEADER;

    bitStream.Write(objectID);
    bitStream.Write(GAME_MSG::END);

    bitStream.Write(pathGoForward);

    bitStream.Write(uint32_t(pathName.size()));
    for (auto character : pathName) {
        bitStream.Write<uint16_t>(character);
    }

    bitStream.Write<uint32_t>(pathStart);

    const auto componentIDIsDefault = railActivatorComponentID == -1;
    bitStream.Write(!componentIDIsDefault);
    if (!componentIDIsDefault)
        bitStream.Write<int32_t>(railActivatorComponentID);

    const auto activatorObjectIDIsDefault = railActivatorObjectID == LWOOBJID_EMPTY;
    bitStream.Write(!activatorObjectIDIsDefault);
    if (!activatorObjectIDIsDefault)
        bitStream.Write<LWOOBJID>(railActivatorObjectID);

    if (sysAddr == UNASSIGNED_SYSTEM_ADDRESS) SEND_PACKET_BROADCAST;
    SEND_PACKET;
}

void GameMessages::SendStartRailMovement(const LWOOBJID &objectID, std::u16string pathName, std::u16string startSound,
                                         std::u16string loopSound, std::u16string stopSound, const SystemAddress& sysAddr,
                                         uint32_t pathStart, bool goForward, bool damageImmune, bool noAggro, bool notifyActor,
                                         bool showNameBillboard, bool cameraLocked, bool collisionEnabled, bool useDB,
                                         int32_t railComponentID, LWOOBJID railActivatorObjectID) {
    CBITSTREAM;
    CMSGHEADER;

    bitStream.Write(objectID);
    bitStream.Write(GAME_MSG::END);

    bitStream.Write(damageImmune);
    bitStream.Write(noAggro);
    bitStream.Write(notifyActor);
    bitStream.Write(showNameBillboard);
    bitStream.Write(cameraLocked);
    bitStream.Write(collisionEnabled);

    bitStream.Write(uint32_t(loopSound.size()));
    for (auto character : loopSound) {
        bitStream.Write<uint16_t>(character);
    }

    bitStream.Write(goForward);

    bitStream.Write(uint32_t(pathName.size()));
    for (auto character : pathName) {
        bitStream.Write<uint16_t>(character);
    }

    const auto pathStartIsDefault = pathStart == 0;
    bitStream.Write(!pathStartIsDefault);
    if (!pathStartIsDefault) {
        bitStream.Write<uint32_t>(pathStart);
    }

    const auto railComponentIDIsDefault = railComponentID == -1;
    bitStream.Write(!railComponentIDIsDefault);
    if (!railComponentIDIsDefault) {
        bitStream.Write<int32_t>(railComponentID);
    }

    const auto railObjectIDIsDefault = railActivatorObjectID == LWOOBJID_EMPTY;
    bitStream.Write(!railObjectIDIsDefault);
    if (!railObjectIDIsDefault) {
        bitStream.Write<LWOOBJID>(railActivatorObjectID);
    }

    bitStream.Write(uint32_t(startSound.size()));
    for (auto character : startSound) {
        bitStream.Write<uint16_t>(character);
    }

    bitStream.Write(uint32_t(stopSound.size()));
    for (auto character : stopSound) {
        bitStream.Write<uint16_t>(character);
    }

    bitStream.Write(useDB);

    if (sysAddr == UNASSIGNED_SYSTEM_ADDRESS) SEND_PACKET_BROADCAST;
    SEND_PACKET;
}

void GameMessages::SendNotifyClientObject(const LWOOBJID& objectID, std::u16string name, int param1, int param2, const LWOOBJID& paramObj, std::string paramStr, const SystemAddress& sysAddr) {
	CBITSTREAM;
	CMSGHEADER;

	bitStream.Write(objectID);
	bitStream.Write(GAME_MSG::GAME_MSG_NOTIFY_CLIENT_OBJECT);

	bitStream.Write(uint32_t(name.size()));
	for (auto character : name) {
		bitStream.Write<uint16_t>(character);
	}
	
	bitStream.Write(param1);
	
	bitStream.Write(param2);

	bitStream.Write(paramObj);
	
	bitStream.Write(uint32_t(paramStr.size()));
	for (auto character : paramStr) {
		bitStream.Write(character);
	}

	if (sysAddr == UNASSIGNED_SYSTEM_ADDRESS) SEND_PACKET_BROADCAST;
	SEND_PACKET;
}

void GameMessages::SendNotifyClientZoneObject(const LWOOBJID& objectID, const std::u16string& name, int param1,
											  int param2, const LWOOBJID& paramObj, const std::string& paramStr,
											  const SystemAddress& sysAddr) {
	CBITSTREAM;
	CMSGHEADER;

	bitStream.Write(objectID);
	bitStream.Write(GAME_MSG::GAME_MSG_NOTIFY_CLIENT_ZONE_OBJECT);

	bitStream.Write(uint32_t(name.size()));
	for (const auto& character : name) {
		bitStream.Write<uint16_t>(character);
	}

	bitStream.Write(param1);
	bitStream.Write(param2);
	bitStream.Write(paramObj);

	bitStream.Write(uint32_t(paramStr.size()));
	for (const auto& character : paramStr) {
		bitStream.Write(character);
	}

	if (sysAddr == UNASSIGNED_SYSTEM_ADDRESS) SEND_PACKET_BROADCAST;
	SEND_PACKET;
}

void GameMessages::SendNotifyClientFailedPrecondition(LWOOBJID objectId, const SystemAddress& sysAddr,
	const std::u16string& failedReason, int preconditionID)
{
	CBITSTREAM;
	CMSGHEADER;

	bitStream.Write(objectId);
	bitStream.Write(GAME_MSG::GAME_MSG_NOTIFY_CLIENT_FAILED_PRECONDITION);

	bitStream.Write(uint32_t(failedReason.size()));
	for (uint16_t character : failedReason) {
		bitStream.Write(uint16_t(character));
	}

	bitStream.Write(preconditionID);

	if (sysAddr == UNASSIGNED_SYSTEM_ADDRESS) SEND_PACKET_BROADCAST;
	SEND_PACKET;
}

void GameMessages::SendToggleGMInvis(LWOOBJID objectId, bool enabled, const SystemAddress& sysAddr)
{
	CBITSTREAM;
	CMSGHEADER;

	bitStream.Write(objectId);
	bitStream.Write(GAME_MSG::GAME_MSG_TOGGLE_GM_INVIS);
	bitStream.Write(enabled); // does not matter?

	if (sysAddr == UNASSIGNED_SYSTEM_ADDRESS) SEND_PACKET_BROADCAST;
	SEND_PACKET;
}

void GameMessages::SendSetName(LWOOBJID objectID, std::u16string name, const SystemAddress& sysAddr)
{
	CBITSTREAM;
	CMSGHEADER;

	bitStream.Write(objectID);
	bitStream.Write<uint16_t>(GAME_MSG::GAME_MSG_SET_NAME);

	bitStream.Write<uint32_t>(name.size());

	for (size_t i = 0; i < name.size(); ++i)
		bitStream.Write(name[i]);

	if (sysAddr == UNASSIGNED_SYSTEM_ADDRESS) SEND_PACKET_BROADCAST;
	SEND_PACKET;
}

void GameMessages::SendBBBSaveResponse(const LWOOBJID& objectId, const LWOOBJID& localID, unsigned char* buffer, uint32_t bufferSize, const SystemAddress& sysAddr) {
	CBITSTREAM;
	CMSGHEADER;

	bitStream.Write(objectId);
        bitStream.Write<uint16_t>(GAME_MSG::END);

	bitStream.Write(localID);

	//Write a fake sd0 header:
	bitStream.Write<unsigned char>(0x73); //s
	bitStream.Write<unsigned char>(0x64); //d
	bitStream.Write<unsigned char>(0x30); //0
	bitStream.Write<unsigned char>(0x01); //1
	bitStream.Write<unsigned char>(0xFF); //end magic

	bitStream.Write(bufferSize);

	for (size_t i = 0; i < bufferSize; ++i)
		bitStream.Write(buffer[i]);

	SEND_PACKET;
	PacketUtils::SavePacket("GAME_MSG_BBB_SAVE_RESPONSE.bin", (char*)bitStream.GetData(), bitStream.GetNumberOfBytesUsed());
}

// Property

void GameMessages::SendOpenPropertyVendor(const LWOOBJID objectId, const SystemAddress& sysAddr)
{
	CBITSTREAM;
	CMSGHEADER;

	bitStream.Write(objectId);
	bitStream.Write(GAME_MSG::GAME_MSG_OPEN_PROPERTY_VENDOR);

	if (sysAddr == UNASSIGNED_SYSTEM_ADDRESS) SEND_PACKET_BROADCAST;
	SEND_PACKET;
}

void GameMessages::SendOpenPropertyManagment(const LWOOBJID objectId, const SystemAddress& sysAddr)
{
	if (PropertyManagementComponent::Instance() == nullptr) return;

	CBITSTREAM
	CMSGHEADER

	bitStream.Write(PropertyManagementComponent::Instance()->GetParent()->GetObjectID());
	bitStream.Write(GAME_MSG::GAME_MSG_OPEN_PROPERTY_MANAGEMENT);

	if (sysAddr == UNASSIGNED_SYSTEM_ADDRESS) SEND_PACKET_BROADCAST;
	SEND_PACKET;
}

void GameMessages::SendDownloadPropertyData(const LWOOBJID objectId, const PropertyDataMessage& data, const SystemAddress& sysAddr)
{
	CBITSTREAM;
	CMSGHEADER;

	bitStream.Write(objectId);
	bitStream.Write(GAME_MSG::GAME_MSG_DOWNLOAD_PROPERTY_DATA);

	data.Serialize(bitStream);

	Game::logger->Log("SendDownloadPropertyData", "(%llu) sending property data (%d)\n", objectId, sysAddr == UNASSIGNED_SYSTEM_ADDRESS);
	
	if (sysAddr == UNASSIGNED_SYSTEM_ADDRESS) { SEND_PACKET_BROADCAST; }
	else { SEND_PACKET; }
}

void GameMessages::SendPropertyModerationStatusUpdate(const LWOOBJID objectId, const uint32_t status, const std::string& reason, const SystemAddress& sysAddr)
{
	// Alpha PropertyModerationStatusUpdate (833, Serialize 0x00b803b0): wstring reason (+0x24), u32 status (+0x20).
	CBITSTREAM;
	CMSGHEADER;

	bitStream.Write(objectId);
	bitStream.Write(GAME_MSG::GAME_MSG_PROPERTY_MODERATION_STATUS_UPDATE);

	const auto utf16 = GeneralUtils::ASCIIToUTF16(reason);
	bitStream.Write<uint32_t>(static_cast<uint32_t>(utf16.size()));
	for (uint32_t i = 0; i < utf16.size(); ++i) {
		bitStream.Write<uint16_t>(static_cast<uint16_t>(utf16[i]));
	}
	bitStream.Write<uint32_t>(status);

	if (sysAddr == UNASSIGNED_SYSTEM_ADDRESS) { SEND_PACKET_BROADCAST; }
	else { SEND_PACKET; }
}

void GameMessages::SendPropertyModerationActionResponse(const LWOOBJID objectId, const LWOOBJID actorId, const LWOOBJID propertyId, const uint32_t result, const uint32_t actionType, const std::string& reason, const SystemAddress& sysAddr)
{
	// Alpha PropertyModerationActionResponse (832, Serialize 0x00b7ff60):
	// wstring reason (+0x3c), u64 id1 (+0x30), u64 id2 (+0x28), u32 result (+0x20), u32 actionType (+0x38).
	CBITSTREAM;
	CMSGHEADER;

	bitStream.Write(objectId);
	bitStream.Write(GAME_MSG::GAME_MSG_PROPERTY_MODERATION_ACTION_RESPONSE);

	const auto utf16 = GeneralUtils::ASCIIToUTF16(reason);
	bitStream.Write<uint32_t>(static_cast<uint32_t>(utf16.size()));
	for (uint32_t i = 0; i < utf16.size(); ++i) {
		bitStream.Write<uint16_t>(static_cast<uint16_t>(utf16[i]));
	}
	bitStream.Write<LWOOBJID>(actorId);
	bitStream.Write<LWOOBJID>(propertyId);
	bitStream.Write<uint32_t>(result);
	bitStream.Write<uint32_t>(actionType);

	if (sysAddr == UNASSIGNED_SYSTEM_ADDRESS) { SEND_PACKET_BROADCAST; }
	else { SEND_PACKET; }
}

void GameMessages::SendPropertyRentalResponse(const LWOOBJID objectId, const LWOCLONEID cloneId, const uint32_t code, const LWOOBJID propertyId, const int64_t rentDue, const SystemAddress& sysAddr)
{
	// Alpha PropertyRentalResponse (682, Serialize 0x00b52700 / Deserialize 0x00b525d0):
	// u32 (+0x38 cloneid), u32 (+0x20 code), u64 (+0x28 propertyid), u64 (+0x30 rentdue).
	CBITSTREAM;
	CMSGHEADER;

	bitStream.Write(objectId);
	bitStream.Write(GAME_MSG::GAME_MSG_PROPERTY_RENTAL_RESPONSE);
	
	bitStream.Write(cloneId);
	bitStream.Write(code);
	bitStream.Write(propertyId);
	bitStream.Write(rentDue);
	
	if (sysAddr == UNASSIGNED_SYSTEM_ADDRESS) SEND_PACKET_BROADCAST;
	SEND_PACKET;
}

void GameMessages::SendLockNodeRotation(Entity* entity, std::string nodeName) {
	CBITSTREAM;
	CMSGHEADER;

	bitStream.Write(entity->GetObjectID());
	bitStream.Write(GAME_MSG::GAME_MSG_LOCK_NODE_ROTATION);

	bitStream.Write(uint32_t(nodeName.size()));
	for (char character : nodeName) {
		bitStream.Write(character);
	}

	SEND_PACKET_BROADCAST;
}

void GameMessages::SendSetBuildMode(LWOOBJID objectId, const SystemAddress& sysAddr, bool start, LWOOBJID playerId, const NiPoint3& startPos)
{
	// Alpha SetBuildMode (948, Serialize 0x00b9f2f0): bit bStart, u64 playerID, 3 floats startPos, all unconditional.
	// Sent to the modular build object (e.g. LOT 4 rocket bay): its client LWOModularBuildComponent (handler 0x00cebbe0)
	// enters build mode on bStart and teleports the player to startPos.
	CBITSTREAM;
	CMSGHEADER;

	bitStream.Write(objectId);
	bitStream.Write(static_cast<uint16_t>(GAME_MSG::GAME_MSG_SET_BUILD_MODE));

	bitStream.Write(start);
	bitStream.Write(playerId);
	bitStream.Write(startPos.x);
	bitStream.Write(startPos.y);
	bitStream.Write(startPos.z);

	if (sysAddr == UNASSIGNED_SYSTEM_ADDRESS) SEND_PACKET_BROADCAST;
	SEND_PACKET;
}

void GameMessages::SendPropertyEditorBegin(LWOOBJID playerId, LWOOBJID propertyId, const SystemAddress& sysAddr)
{
	// Alpha PropertyEditorBegin (658, Serialize 0x00b4c810): one LWOOBJID. Handled on the local player by
	// LWOPropertyEditorComponent::onPropertyEditorBegin (0x00d249f0): with a non-zero id it pushes client state 10
	// (edit mode). Only in state 10 does dropping a brick open the free-build confirmation (NDUIScene::ConfirmEnterBBB)
	// and launch brick-by-brick (NDUIScene::LaunchBBBWithBrickOnClickStick).
	CBITSTREAM;
	CMSGHEADER;

	bitStream.Write(playerId);
	bitStream.Write(static_cast<uint16_t>(GAME_MSG::GAME_MSG_PROPERTY_EDITOR_BEGIN));

	bitStream.Write(propertyId);

	SEND_PACKET;
}

void GameMessages::SendPropertyEditorEnd(LWOOBJID playerId, const SystemAddress& sysAddr)
{
	// Alpha PropertyEditorEnd (659): empty Serialize (0x00b4c940). onPropertyEditorEnd (0x00d25050) leaves edit mode.
	CBITSTREAM;
	CMSGHEADER;

	bitStream.Write(playerId);
	bitStream.Write(static_cast<uint16_t>(GAME_MSG::GAME_MSG_PROPERTY_EDITOR_END));

	SEND_PACKET;
}

Entity* GameMessages::FindBuildAreaExhibit(const NiPoint3& position)
{
	auto* zone = dZoneManager::Instance()->GetZone();
	if (zone == nullptr) return nullptr;

	for (const auto& path : zone->GetPaths()) {
		if (path.pathType != PathType::Showcase || path.pathWaypoints.size() < 3) continue;

		// Even-odd point-in-polygon test on the XZ plane; build areas are flat, so allow some vertical slack.
		bool inside = false;
		float centerX = 0, centerZ = 0, minY = FLT_MAX, maxY = -FLT_MAX;
		const auto& points = path.pathWaypoints;
		for (size_t i = 0, j = points.size() - 1; i < points.size(); j = i++) {
			const auto& a = points[i].position;
			const auto& b = points[j].position;
			if (((a.z > position.z) != (b.z > position.z)) &&
				(position.x < (b.x - a.x) * (position.z - a.z) / (b.z - a.z) + a.x)) {
				inside = !inside;
			}
			centerX += a.x;
			centerZ += a.z;
			minY = std::min(minY, a.y);
			maxY = std::max(maxY, a.y);
		}
		if (!inside || position.y < minY - 10.0f || position.y > maxY + 40.0f) continue;

		centerX /= points.size();
		centerZ /= points.size();

		// Several pedestals can share an instance name (AG has hidden phantom copies), so take the nearest one.
		Entity* best = nullptr;
		float bestDistance = FLT_MAX;
		for (auto* exhibit : EntityManager::Instance()->GetEntitiesByComponent(COMPONENT_TYPE_EXHIBIT)) {
			if (exhibit->GetVarAsString(u"exhibit_instance_name") != path.pathName) continue;
			const auto pos = exhibit->GetPosition();
			const auto distance = (pos.x - centerX) * (pos.x - centerX) + (pos.z - centerZ) * (pos.z - centerZ);
			if (distance < bestDistance) {
				bestDistance = distance;
				best = exhibit;
			}
		}

		return best;
	}

	return nullptr;
}

void GameMessages::SendToggleBBB(LWOOBJID playerId, const SystemAddress& sysAddr, uint32_t mode, bool enable)
{
	// Alpha ToggleBBB (791, Serialize 0x00b74630): u32 (this+0x20), then one bit (this+0x24). Handled by the local
	// player's LWOCharacterComponent, which activates brick-by-brick. NDUIScene::LaunchBBBWithBrickOnClickStick
	// (0x008fe670) sends exactly this (0, true) to the local player to start free build from a dropped brick.
	CBITSTREAM;
	CMSGHEADER;

	bitStream.Write(playerId);
	bitStream.Write(static_cast<uint16_t>(GAME_MSG::GAME_MSG_TOGGLE_BBB));

	bitStream.Write<uint32_t>(mode);
	bitStream.Write(enable);

	SEND_PACKET;
}

void GameMessages::SendSetBuildModeConfirmed(LWOOBJID objectId, const SystemAddress& sysAddr, bool start, bool warnVisitors, bool modePaused, int32_t modeValue, LWOOBJID playerId, NiPoint3 startPos)
{
	CBITSTREAM;
	CMSGHEADER;

	bitStream.Write(objectId);
        bitStream.Write(GAME_MSG::END);

	bitStream.Write(start);
	bitStream.Write(warnVisitors);
	bitStream.Write(modePaused);
	bitStream.Write1();
	bitStream.Write(modeValue);
	bitStream.Write(playerId);
	bitStream.Write1();
	bitStream.Write(startPos);

	if (sysAddr == UNASSIGNED_SYSTEM_ADDRESS) SEND_PACKET_BROADCAST;
	SEND_PACKET;
}

void GameMessages::SendGetModelsOnProperty(LWOOBJID objectId, std::map<LWOOBJID, LWOOBJID> models, const SystemAddress& sysAddr)
{
	// Alpha GetModelsOnProperty (1173, Serialize 0x00bda9a0 / Deserialize 0x00bda8c0):
	// u32 count, then count x u64 (vector<LWOOBJID>, 8 bytes per entry).
	CBITSTREAM;
	CMSGHEADER;

	bitStream.Write(objectId);
	bitStream.Write(GAME_MSG::GAME_MSG_GET_MODELS_ON_PROPERTY);

	bitStream.Write(static_cast<uint32_t>(models.size()));

	for (const auto& pair : models)
	{
		bitStream.Write(pair.first);
	}

	Game::logger->Log("SendGetModelsOnProperty", "Sending property models to (%llu) (%d)\n", objectId, sysAddr == UNASSIGNED_SYSTEM_ADDRESS);

	if (sysAddr == UNASSIGNED_SYSTEM_ADDRESS) SEND_PACKET_BROADCAST;
	SEND_PACKET;
}

void GameMessages::SendZonePropertyModelEquipped(LWOOBJID objectId, LWOOBJID playerId, LWOOBJID propertyId, const SystemAddress& sysAddr)
{
	CBITSTREAM;
	CMSGHEADER;

	bitStream.Write(objectId);
        bitStream.Write(GAME_MSG::END);

	bitStream.Write(playerId);
	bitStream.Write(propertyId);
	
	if (sysAddr == UNASSIGNED_SYSTEM_ADDRESS) SEND_PACKET_BROADCAST;
	SEND_PACKET;
}

void GameMessages::SendPlaceModelResponse(LWOOBJID objectId, const SystemAddress& sysAddr, NiPoint3 position,
	LWOOBJID plaque, int32_t response, NiQuaternion rotation)
{
	// Alpha PlaceModelResponse (485, Serialize 0x00b10480 / Deserialize 0x00b101f0):
	// unconditional 3 floats position (+0x24..+0x2c), u64 plaque (+0x40), u32 response (+0x20),
	// 4 floats rotation (+0x30..+0x3c).
	CBITSTREAM;
	CMSGHEADER;

	bitStream.Write(objectId);
	bitStream.Write(GAME_MSG::GAME_MSG_PLACE_MODEL_RESPONSE);

	bitStream.Write(position.x);
	bitStream.Write(position.y);
	bitStream.Write(position.z);
	bitStream.Write(plaque);
	bitStream.Write(response);
	bitStream.Write(rotation.w);
	bitStream.Write(rotation.x);
	bitStream.Write(rotation.y);
	bitStream.Write(rotation.z);
	
	if (sysAddr == UNASSIGNED_SYSTEM_ADDRESS) SEND_PACKET_BROADCAST;
	SEND_PACKET;
}

void GameMessages::SendPlacePropertyModel(LWOOBJID playerId, LWOOBJID modelItemId, const SystemAddress& sysAddr)
{
	// Alpha PlacePropertyModel (1037 / 0x40d, Serialize 0x00bb5ee0): single u64 objectID (+0x20).
	// Handled by LWOPropertyEditorComponent::onPlacePropertyModel once PropertyEditorBegin (658) is active.
	CBITSTREAM;
	CMSGHEADER;

	bitStream.Write(playerId);
	bitStream.Write(GAME_MSG::GAME_MSG_PLACE_PROPERTY_MODEL);
	bitStream.Write<LWOOBJID>(modelItemId);

	SEND_PACKET;
}

void GameMessages::SendUGCEquipPreCreateBasedOnEditMode(LWOOBJID objectId, const SystemAddress& sysAddr, int modelCount, LWOOBJID model)
{
	// Alpha HandleUGCEquipPreCreateBasedOnEditMode (1166, Serialize 0x00bd9620): single u64 (+0x20).
	CBITSTREAM;
	CMSGHEADER;

	bitStream.Write(objectId);
	bitStream.Write(GAME_MSG::GAME_MSG_HANDLE_UGC_EQUIP_PRE_CREATE_BASED_ON_EDIT_MODE);

	bitStream.Write(model);
	
	if (sysAddr == UNASSIGNED_SYSTEM_ADDRESS) SEND_PACKET_BROADCAST;
	SEND_PACKET;
}

void GameMessages::SendUGCEquipPostDeleteBasedOnEditMode(LWOOBJID objectId, const SystemAddress& sysAddr, LWOOBJID inventoryItem, int itemTotal)
{
	// Alpha HandleUGCEquipPostDeleteBasedOnEditMode (1165, Serialize 0x00bd9420): single u64 (+0x20).
	CBITSTREAM;
	CMSGHEADER;

	bitStream.Write(objectId);
	bitStream.Write(GAME_MSG::GAME_MSG_HANDLE_UGC_EQUIP_POST_DELETE_BASED_ON_EDIT_MODE);

	bitStream.Write(inventoryItem);

	if (sysAddr == UNASSIGNED_SYSTEM_ADDRESS) SEND_PACKET_BROADCAST;
	SEND_PACKET;
}

void GameMessages::HandleSetPropertyAccess(RakNet::BitStream* inStream, Entity* entity, const SystemAddress& sysAddr)
{
	uint8_t accessType{};
	int32_t renew{};

	bool accessTypeIsDefault{};
	inStream->Read(accessTypeIsDefault);
	if (accessTypeIsDefault != 0) inStream->Read(accessType);

	bool renewIsDefault{};
	inStream->Read(renewIsDefault);
	if (renewIsDefault != 0) inStream->Read(renew);

	Game::logger->Log("GameMessages", "Set privacy option to: %i\n", accessType);

	if (PropertyManagementComponent::Instance() == nullptr) return;

	PropertyManagementComponent::Instance()->SetPrivacyOption(static_cast<PropertyPrivacyOption>(accessType));
}

void GameMessages::HandleUpdatePropertyOrModelForFilterCheck(RakNet::BitStream* inStream, Entity* entity, const SystemAddress& sysAddr)
{
	bool isProperty{};
	LWOOBJID objectId{};
	LWOOBJID playerId{};
	LWOOBJID worldId{};
	uint32_t nameLength{};
	std::u16string name{};
	uint32_t descriptionLength{};
	std::u16string description{};

	inStream->Read(isProperty);
	inStream->Read(objectId);
	inStream->Read(playerId);
	inStream->Read(worldId);

	inStream->Read(descriptionLength);
	for (uint32_t i = 0; i < descriptionLength; ++i)
	{
		uint16_t character;
		if (!inStream->Read(character)) break;
		description.push_back(character);
	}

	inStream->Read(nameLength);
	for (uint32_t i = 0; i < nameLength; ++i)
	{
		uint16_t character;
		if (!inStream->Read(character)) break;
		name.push_back(character);
	}

	if (PropertyManagementComponent::Instance() == nullptr) return;
	PropertyManagementComponent::Instance()->UpdatePropertyDetails(GeneralUtils::UTF16ToWTF8(name), GeneralUtils::UTF16ToWTF8(description));
}

void GameMessages::HandleUpdateProperty(RakNet::BitStream* inStream, Entity* entity, const SystemAddress& sysAddr)
{
	// Alpha UpdateProperty (789, Deserialize 0x00b73c30):
	// wstring description (+0x48), wstring name (+0x20), u32 privacyOption (+0x70).
	auto readWString = [inStream]() {
		uint32_t len = 0;
		std::u16string out;
		if (!inStream->Read(len) || len > 1024) return out;
		out.reserve(len);
		for (uint32_t i = 0; i < len; ++i) {
			uint16_t ch = 0;
			if (!inStream->Read(ch)) break;
			out.push_back(ch);
		}
		return out;
	};

	const auto description = GeneralUtils::UTF16ToWTF8(readWString());
	const auto name = GeneralUtils::UTF16ToWTF8(readWString());
	uint32_t privacy = 0;
	inStream->Read(privacy);

	Game::logger->Log("GameMessages", "UpdateProperty on %llu: name=\"%s\", desc=\"%s\", privacy=%u\n",
		entity->GetObjectID(), name.c_str(), description.c_str(), privacy);

	auto* propertyManager = PropertyManagementComponent::Instance();
	if (propertyManager == nullptr) return;

	// Only the owner may rename the property (the plaque UI opens for visitors too).
	auto* sender = Player::GetPlayer(sysAddr);
	if (sender == nullptr || sender->GetObjectID() != propertyManager->GetOwnerId()) return;

	propertyManager->SetPrivacyOption(static_cast<PropertyPrivacyOption>(privacy));
	propertyManager->UpdatePropertyDetails(name, description);
}

void GameMessages::HandlePropertyModerationAction(RakNet::BitStream* inStream, Entity* entity, const SystemAddress& sysAddr)
{
	// Alpha PropertyModerationAction (831, Deserialize 0x00b7f700):
	// u32 actionType (+0x28), u64 objectID (+0x20), wstring reason (+0x2c).
	uint32_t actionType = 0;
	LWOOBJID targetId = LWOOBJID_EMPTY;
	uint32_t reasonLen = 0;
	std::u16string reasonU16;

	inStream->Read(actionType);
	inStream->Read(targetId);
	if (inStream->Read(reasonLen) && reasonLen <= 1024) {
		reasonU16.reserve(reasonLen);
		for (uint32_t i = 0; i < reasonLen; ++i) {
			uint16_t ch = 0;
			if (!inStream->Read(ch)) break;
			reasonU16.push_back(ch);
		}
	}

	const auto reason = GeneralUtils::UTF16ToWTF8(reasonU16);
	Game::logger->Log("GameMessages", "PropertyModerationAction on %llu: action=%u, target=%llu, reason=\"%s\"\n",
		entity->GetObjectID(), actionType, targetId, reason.c_str());

	auto* propertyManager = PropertyManagementComponent::Instance();
	if (propertyManager == nullptr) return;

	// Only the owner (who asks for approval, below) or a moderator.
	auto* player = Player::GetPlayer(sysAddr);
	if (player == nullptr) return;
	const bool isModerator = player->GetGMLevel() >= GAME_MASTER_LEVEL_LEAD_MODERATOR;
	if (propertyManager->GetOwnerId() != player->GetObjectID() && !isModerator) return;
	const LWOOBJID actorId = player->GetObjectID();

	// Statuses: 0 = none, 1 = pending, 2 = approved, 3 = rejected.
	// Auto-approve on request so local/private server players can immediately publish their property. With
	// property_moderation=1 only a moderator can do that; the owner's request waits for one (or for the dashboard).
	uint32_t newStatus = (actionType == 3) ? 3u : 2u;
	if (!isModerator && Game::config->GetValue("property_moderation") == "1") {
		newStatus = propertyManager->LookupModerationStatus().first == 2 ? 2u : 1u;
	}
	const std::string statusMsg = (newStatus == 2u) ? "Property approved!"
		: (newStatus == 1u) ? "Waiting for approval."
		: reason.empty() ? "Rejected by a moderator." : reason;

	if (newStatus == 1u) propertyManager->Save(); // so the review sees the models as they are now
	propertyManager->SetModerationStatus(newStatus, statusMsg);
	if (newStatus == 1u) ExhibitModeration::RequestDashboardReview();
	SendPropertyModerationStatusUpdate(entity->GetObjectID(), newStatus, statusMsg, UNASSIGNED_SYSTEM_ADDRESS);
	SendPropertyModerationActionResponse(entity->GetObjectID(), actorId, propertyManager->GetPropertyId(), 0, actionType, statusMsg, sysAddr);
	propertyManager->OnQueryPropertyData(player != nullptr ? player : entity, UNASSIGNED_SYSTEM_ADDRESS, entity->GetObjectID());
}

void GameMessages::HandleGetPropertyEditValid(RakNet::BitStream* inStream, Entity* entity, const SystemAddress& sysAddr)
{
	// Alpha GetPropertyEditValid (1193, Deserialize 0x00bdfa10): bit flag (+0x28), u64 objectID (+0x20).
	bool flag = false;
	LWOOBJID objId = LWOOBJID_EMPTY;
	inStream->Read(flag);
	inStream->Read(objId);

	Game::logger->Log("GameMessages", "GetPropertyEditValid on %llu: flag=%d, objId=%llu\n",
		entity->GetObjectID(), flag, objId);
}

void GameMessages::HandleQueryPropertyData(RakNet::BitStream* inStream, Entity* entity, const SystemAddress& sysAddr)
{
	Game::logger->Log("HandleQueryPropertyData", "Entity (%i) requesting data\n", entity->GetLOT());

	/*
	auto entites = EntityManager::Instance()->GetEntitiesByComponent(COMPONENT_TYPE_PROPERTY_VENDOR);

	entity = entites[0];
	*/

	auto* propertyVendorComponent = static_cast<PropertyVendorComponent*>(entity->GetComponent(COMPONENT_TYPE_PROPERTY_VENDOR));

	if (propertyVendorComponent != nullptr) {
		propertyVendorComponent->OnQueryPropertyData(entity, sysAddr);
	}

	/*
	entites = EntityManager::Instance()->GetEntitiesByComponent(COMPONENT_TYPE_PROPERTY_MANAGEMENT);

	entity = entites[0];
	*/

	auto* propertyManagerComponent = static_cast<PropertyManagementComponent*>(entity->GetComponent(COMPONENT_TYPE_PROPERTY_MANAGEMENT));

	if (propertyManagerComponent != nullptr) {
		propertyManagerComponent->OnQueryPropertyData(entity, sysAddr);
	}
}

void GameMessages::HandleSetBuildMode(RakNet::BitStream* inStream, Entity* entity, const SystemAddress& sysAddr)
{
	// Alpha SetBuildMode (948, Deserialize 0x00b9f1b0): bit bStart, u64 playerID, NiPoint3 startPos, all always present.
	// There is no SetBuildModeConfirmed in the alpha; the client's LWOModularBuildComponent handles SetBuildMode itself.
	bool start{};
	LWOOBJID playerId{};
	NiPoint3 startPosition = NiPoint3::ZERO;

	inStream->Read(start);
	inStream->Read(playerId);
	inStream->Read(startPosition);

	// The sender can only switch their own build mode.
	auto* player = Player::GetPlayer(sysAddr);
	if (player == nullptr || player->GetCharacter() == nullptr) return;
	if (playerId != LWOOBJID_EMPTY && playerId != player->GetObjectID()) return;

	if (startPosition == NiPoint3::ZERO) startPosition = player->GetPosition();

	player->GetCharacter()->SetBuildMode(start);

	Game::logger->Log("GameMessages", "SetBuildMode from client on %llu (LOT %i): start %d player %llu\n", entity->GetObjectID(), entity->GetLOT(), start, playerId);

	// Echo it back: the client only acts when bStart differs from its current mode, so this is harmless if it already switched.
	SendSetBuildMode(entity->GetObjectID(), sysAddr, start, playerId, startPosition);
}

void GameMessages::HandleStartBuildingWithItem(RakNet::BitStream* inStream, Entity* entity, const SystemAddress& sysAddr)
{
	if (!entity->HasComponent(COMPONENT_TYPE_PROPERTY_MANAGEMENT))
	{
		return;
	}
	
	bool firstTime{};
	bool success{};
	int32_t sourceBag{};
	LWOOBJID sourceId{};
	LOT sourceLot{};
	int32_t sourceType{};
	LWOOBJID targetId{};
	LOT targetLot{};
	NiPoint3 targetPosition{};
	int32_t targetType{};

	inStream->Read(firstTime);
	inStream->Read(success);
	inStream->Read(sourceBag);
	inStream->Read(sourceId);
	inStream->Read(sourceLot);
	inStream->Read(sourceType);
	inStream->Read(targetId);
	inStream->Read(targetLot);
	inStream->Read(targetPosition);
	inStream->Read(targetType);

	if (sourceType == 1) {
		sourceType = 4;
	}

	Game::logger->Log("GameMessages", "Handling start building with item (%i): (%d) (%d) (%i) (%llu) (%i) (%i) (%llu) (%i) (%i)\n", entity->GetLOT(), firstTime, success, sourceBag, sourceId, sourceLot, sourceType, targetId, targetLot, targetType);
	
	auto* user = UserManager::Instance()->GetUser(sysAddr);

	auto* player = EntityManager::Instance()->GetEntity(user->GetLoggedInChar());
	
	SendStartArrangingWithItem(
		player,
		sysAddr,
		firstTime,
		entity->GetObjectID(),
		player->GetPosition(),
		sourceBag,
		sourceId,
		sourceLot,
		sourceType,
		targetId,
		targetLot,
		targetPosition,
		targetType
	);
}

void GameMessages::HandlePropertyEditorBegin(RakNet::BitStream* inStream, Entity* entity, const SystemAddress& sysAddr)
{
	// Showcase build areas (AG) have no PropertyManagementComponent.
	auto* propertyManagement = PropertyManagementComponent::Instance();
	if (propertyManagement != nullptr) {
		// This sends every visitor away, so only for the owner.
		if (GetPropertyOwnerSender(sysAddr) == nullptr) return;
		propertyManagement->OnStartBuilding();
	}

	auto* zoneControl = dZoneManager::Instance()->GetZoneControlObject();
	if (zoneControl != nullptr) zoneControl->OnZonePropertyEditBegin();
}

void GameMessages::HandlePropertyEditorEnd(RakNet::BitStream* inStream, Entity* entity, const SystemAddress& sysAddr)
{
	auto* player = Player::GetPlayer(sysAddr);
	if (player != nullptr && player->GetCharacter() != nullptr) {
		player->GetCharacter()->SetBuildMode(false);
	}

	auto* propertyManagement = PropertyManagementComponent::Instance();
	if (propertyManagement != nullptr) {
		if (GetPropertyOwnerSender(sysAddr) == nullptr) return;
		propertyManagement->OnFinishBuilding();
	}

	auto* zoneControl = dZoneManager::Instance()->GetZoneControlObject();
	if (zoneControl != nullptr) zoneControl->OnZonePropertyEditEnd();
}

void GameMessages::HandlePropertyContentsFromClient(RakNet::BitStream* inStream, Entity* entity, const SystemAddress& sysAddr)
{
	// The client sends this from onPropertyEditorBegin, including in showcase build areas where there is no property.
	auto* propertyManagement = PropertyManagementComponent::Instance();
	if (propertyManagement == nullptr) return;

	User* user = UserManager::Instance()->GetUser(sysAddr);
	if (user == nullptr) return;

	Entity* player = EntityManager::Instance()->GetEntity(user->GetLoggedInChar());
	if (player == nullptr) return;

	SendGetModelsOnProperty(player->GetObjectID(), propertyManagement->GetModels(), UNASSIGNED_SYSTEM_ADDRESS);
}

void GameMessages::HandlePropertyModelEquipped(RakNet::BitStream* inStream, Entity* entity, const SystemAddress& sysAddr)
{
	dZoneManager::Instance()->GetZoneControlObject()->OnZonePropertyModelEquipped();
}

void GameMessages::HandlePlacePropertyModel(RakNet::BitStream* inStream, Entity* entity, const SystemAddress& sysAddr)
{
	// Alpha client sends PlacePropertyModel (1037) when the player clicks to drop the carried model. Its payload is
	// always 0. The server approves by sending PlacePropertyModel back; the client's onPlacePropertyModel then sends
	// CreateModelFromClient (724) with the carried model's id, position and rotation (HandleUpdatePropertyModel).
	LWOOBJID model = LWOOBJID_EMPTY;
	inStream->Read(model);

	auto* propertyManager = PropertyManagementComponent::Instance();
	if (propertyManager == nullptr) return;

	auto* player = Player::GetPlayer(sysAddr);
	if (player == nullptr) return;

	if (propertyManager->GetOwnerId() != player->GetObjectID()) {
		SendPlaceModelResponse(player->GetObjectID(), sysAddr, NiPoint3::ZERO, LWOOBJID_EMPTY, 0x11, NiQuaternion::IDENTITY); // NOT_YOUR_PROPERTY
		return;
	}

	SendPlacePropertyModel(player->GetObjectID(), model, sysAddr);
}

void GameMessages::HandleUpdatePropertyModel(RakNet::BitStream* inStream, Entity* entity, const SystemAddress& sysAddr)
{
	// Alpha CreateModelFromClient (724) and UpdateModelFromClient (725):
	// u64 model (+0x20), 3 floats position (+0x28..+0x30), 4 floats rotation (+0x34..+0x40), all unconditional.
	LWOOBJID model = LWOOBJID_EMPTY;
	NiPoint3 position = NiPoint3::ZERO;
	NiQuaternion rotation = NiQuaternion::IDENTITY;

	inStream->Read(model);
	inStream->Read(position.x);
	inStream->Read(position.y);
	inStream->Read(position.z);
	inStream->Read(rotation.w);
	inStream->Read(rotation.x);
	inStream->Read(rotation.y);
	inStream->Read(rotation.z);

	auto* owner = GetPropertyOwnerSender(sysAddr);
	if (owner == nullptr) return;
	for (const float value : { position.x, position.y, position.z, rotation.w, rotation.x, rotation.y, rotation.z }) {
		if (!std::isfinite(value)) return;
	}
	auto* inventory = owner->GetComponent<InventoryComponent>();
	if (inventory != nullptr && IsInBuyback(inventory->FindItemById(model))) return;

	PropertyManagementComponent::Instance()->UpdateModelPosition(model, position, rotation);
}

void GameMessages::HandleDeletePropertyModel(RakNet::BitStream* inStream, Entity* entity, const SystemAddress& sysAddr)
{
	// Alpha DeleteModelFromClient (726, Deserialize 0x00b60960): single unconditional u64 model (+0x20).
	LWOOBJID model = LWOOBJID_EMPTY;
	inStream->Read(model);

	if (GetPropertyOwnerSender(sysAddr) == nullptr) return;
	PropertyManagementComponent::Instance()->DeleteModel(model, 1);
}

void GameMessages::HandleBBBLoadItemRequest(RakNet::BitStream* inStream, Entity* entity, const SystemAddress& sysAddr) {
	LWOOBJID itemID = LWOOBJID_EMPTY;
	inStream->Read(itemID);

	Game::logger->Log("BBB", "Load item request for: " + std::to_string(itemID) + "\n");

	CBITSTREAM;
	PacketUtils::WriteHeader(bitStream, CLIENT, MSG_CLIENT_BLUEPRINT_LOAD_RESPONSE_ITEMID);
	bitStream.Write(static_cast<uint8_t>(1));
	bitStream.Write<LWOOBJID>(itemID);
	bitStream.Write<LWOOBJID>(itemID);
	SEND_PACKET;
}

void GameMessages::HandleBBBSaveRequest(RakNet::BitStream* inStream, Entity* entity, const SystemAddress& sysAddr) {
	/*
								  ___            ___                                 
		  /\  /\___ _ __ ___     / __\ ___      /   \_ __ __ _  __ _  ___  _ __  ___ 
		 / /_/ / _ \ '__/ _ \   /__\/// _ \    / /\ / '__/ _` |/ _` |/ _ \| '_ \/ __|
		/ __  /  __/ | |  __/  / \/  \  __/   / /_//| | | (_| | (_| | (_) | | | \__ \
		\/ /_/ \___|_|  \___|  \_____/\___|  /___,' |_|  \__,_|\__, |\___/|_| |_|___/
															   |___/                 
		   ___                               _                                       
		  / __\ _____      ____ _ _ __ ___  / \                                      
		 /__\/// _ \ \ /\ / / _` | '__/ _ \/  /                                      
		/ \/  \  __/\ V  V / (_| | | |  __/\_/                                       
		\_____/\___| \_/\_/ \__,_|_|  \___\/                                         
                                                                             
						<>=======()
							   (/\___   /|\\          ()==========<>_
									 \_/ | \\        //|\   ______/ \)
									   \_|  \\      // | \_/
										 \|\/|\_   //  /\/
										  (oo)\ \_//  /
										 //_/\_\/ /  |
										@@/  |=\  \  |
											 \_=\_ \ |
											   \==\ \|\_ snd
											__(\===\(  )\
										   (((~) __(_/   |
												(((~) \  /
												______/ /
												'------'
	*/

	//First, we have Wincent's clean methods of reading in the data received from the client.
	LWOOBJID localId;
	uint32_t timeTaken;

	inStream->Read(localId);

	uint32_t ld0Size;
	inStream->Read(ld0Size);
	for (auto i = 0; i < 5; ++i) {
		uint8_t c;
		if (!inStream->Read(c)) break;
	}
	
	uint32_t lxfmlSize;
	inStream->Read(lxfmlSize);
	uint8_t* inData = static_cast<uint8_t*>(std::malloc(lxfmlSize));

	if (inData == nullptr) {
		return;
	}
	
	for (uint32_t i = 0; i < lxfmlSize; ++i) {
		uint8_t c;
		if (!inStream->Read(c)) break;
		inData[i] = c;
	}
	
	inStream->Read(timeTaken);

	/*
		Disabled this, as it's kinda silly to do this roundabout way of storing plaintext lxfml, then recompressing
		it to send it back to the client.

		On DLU we had agreed that bricks wouldn't be taken anyway, but if your server decides otherwise, feel free to
		comment this back out and add the needed code to get the bricks used from lxfml and take them from the inventory.

		Note, in the live client it'll still display the bricks going out as they're being used, but on relog/world change,
		they reappear as we didn't take them.
	*/

	////Decompress the SD0 from the client so we can process the lxfml properly
	//uint8_t* outData = new uint8_t[327680];
	//int32_t error;
	//int32_t size = ZCompression::Decompress(inData, lxfmlSize, outData, 327680, error);

	//if (size == -1) {
	//	Game::logger->Log("GameMessages", "Failed to decompress LXFML: (%i)\n", error);
	//	return;
	//}
	//
	//std::string lxfml(reinterpret_cast<char*>(outData), size); //std::string version of the decompressed data!

	//Now, the cave of dragons:

	//We runs this in async because the http library here is blocking, meaning it'll halt the thread. 
	//But we don't want the server to go unresponsive, because then the client would disconnect.
	std::async(std::launch::async, [&]() {

		//We need to get a new ID for our model first:
		ObjectIDManager::Instance()->RequestPersistentID([=](uint32_t newID) {
			LWOOBJID newIDL = newID;
			newIDL = GeneralUtils::SetBit(newIDL, OBJECT_BIT_CHARACTER);
			newIDL = GeneralUtils::SetBit(newIDL, OBJECT_BIT_PERSISTENT);

			ObjectIDManager::Instance()->RequestPersistentID([=](uint32_t blueprintIDSmall) {
				blueprintIDSmall = ObjectIDManager::Instance()->GenerateRandomObjectID();
				LWOOBJID blueprintID = blueprintIDSmall;
				blueprintID = GeneralUtils::SetBit(blueprintID, OBJECT_BIT_CHARACTER);
				blueprintID = GeneralUtils::SetBit(blueprintID, OBJECT_BIT_PERSISTENT);

				//We need to get the propertyID: (stolen from Wincent's propertyManagementComp)
				const auto& worldId = dZoneManager::Instance()->GetZone()->GetZoneID();

				const auto zoneId = worldId.GetMapID();
				const auto cloneId = worldId.GetCloneID();

				std::stringstream query;

				query << "SELECT id FROM PropertyTemplate WHERE mapID = " << std::to_string(zoneId) << ";";

				auto result = CDClientDatabase::ExecuteQuery(query.str());

				if (result.eof() || result.fieldIsNull(0)) {
					return;
				}

				int templateId = result.getIntField(0);

				result.finalize();

				auto* propertyLookup = Database::CreatePreppedStmt("SELECT * FROM properties WHERE template_id = ? AND clone_id = ?;");

				propertyLookup->setInt(1, templateId);
				propertyLookup->setInt64(2, cloneId);

				auto* propertyEntry = propertyLookup->executeQuery();
				uint64_t propertyId = 0;

				if (propertyEntry->next()) {
					propertyId = propertyEntry->getUInt64(1);
				}

				delete propertyLookup;

				//Insert into ugc:
				auto ugcs = Database::CreatePreppedStmt("INSERT INTO `ugc`(`id`, `account_id`, `character_id`, `is_optimized`, `lxfml`, `bake_ao`, `filename`) VALUES (?,?,?,?,?,?,?)");
				ugcs->setUInt(1, blueprintIDSmall);
				ugcs->setInt(2, entity->GetParentUser()->GetAccountID());
				ugcs->setInt(3, entity->GetCharacter()->GetID());
				ugcs->setInt(4, 0);

				//whacky stream biz
				std::string s((char*)inData, lxfmlSize);
				std::istringstream iss(s);
				std::istream& stream = iss;

				ugcs->setBlob(5, &iss);
				ugcs->setBoolean(6, false);
				ugcs->setString(7, "weedeater.lxfml");
				ugcs->execute();
				delete ugcs;

				//Insert into the db as a BBB model:
				auto* stmt = Database::CreatePreppedStmt("INSERT INTO `properties_contents`(`id`, `property_id`, `ugc_id`, `lot`, `x`, `y`, `z`, `rx`, `ry`, `rz`, `rw`) VALUES (?,?,?,?,?,?,?,?,?,?,?)");
				stmt->setUInt64(1, newIDL);
				stmt->setUInt64(2, propertyId);
				stmt->setUInt(3, blueprintIDSmall);
				stmt->setUInt(4, 14); //14 is the lot the BBB models use
				stmt->setDouble(5, 0.0f); //x
				stmt->setDouble(6, 0.0f); //y
				stmt->setDouble(7, 0.0f); //z
				stmt->setDouble(8, 0.0f);
				stmt->setDouble(9, 0.0f);
				stmt->setDouble(10, 0.0f);
				stmt->setDouble(11, 0.0f);
				stmt->execute();
				delete stmt;

				/*
					Commented out until UGC server would be updated to use a sd0 file instead of lxfml stream.
					(or you uncomment the lxfml decomp stuff above)
				*/

				////Send off to UGC for processing, if enabled:
				//if (Game::config->GetValue("ugc_remote") == "1") {	
				//	std::string ugcIP = Game::config->GetValue("ugc_ip");
				//	int ugcPort = std::stoi(Game::config->GetValue("ugc_port"));

				//	httplib::Client cli(ugcIP, ugcPort); //connect to UGC HTTP server using our config above ^

				//	//Send out a request:
				//	std::string request = "/3dservices/UGCC150/150" + std::to_string(blueprintID) + ".lxfml";
				//	cli.Put(request.c_str(), lxfml.c_str(), "text/lxfml");

				//	//When the "put" above returns, it means that the UGC HTTP server is done processing our model &
				//	//the nif, hkx and checksum files are ready to be downloaded from cache.
				//}

				//Tell the client their model is saved: (this causes us to actually pop out of our current state):
				CBITSTREAM;
				PacketUtils::WriteHeader(bitStream, CLIENT, MSG_CLIENT_BLUEPRINT_SAVE_RESPONSE);
				bitStream.Write(localId);
				bitStream.Write<unsigned int>(0);
				bitStream.Write<unsigned int>(1);
				bitStream.Write(blueprintID);

				bitStream.Write(lxfmlSize + 9);

				//Write a fake sd0 header:
				bitStream.Write<unsigned char>(0x73); //s
				bitStream.Write<unsigned char>(0x64); //d
				bitStream.Write<unsigned char>(0x30); //0
				bitStream.Write<unsigned char>(0x01); //1
				bitStream.Write<unsigned char>(0xFF); //end magic

				bitStream.Write(lxfmlSize);

				for (size_t i = 0; i < lxfmlSize; ++i)
					bitStream.Write(inData[i]);

				SEND_PACKET;
				PacketUtils::SavePacket("MSG_CLIENT_BLUEPRINT_SAVE_RESPONSE.bin", (char*)bitStream.GetData(), bitStream.GetNumberOfBytesUsed());

				//Now we have to construct this object:
				/*
				* This needs to be sent as config data, but I don't know how to right now.
					'blueprintid': (9, 1152921508346399522),
					'componentWhitelist': (1, 1),
					'modelType': (1, 2),
					'propertyObjectID': (7, True),
					'userModelID': (9, 1152921510759098799)
				*/

				EntityInfo info;
				info.lot = 14;
				info.pos = {};
				info.rot = {};
				info.spawner = nullptr;
				info.spawnerID = entity->GetObjectID();
				info.spawnerNodeID = 0;

				LDFBaseData* ldfBlueprintID = new LDFData<LWOOBJID>(u"blueprintid", blueprintID);
				LDFBaseData* componentWhitelist = new LDFData<int>(u"componentWhitelist", 1);
				LDFBaseData* modelType = new LDFData<int>(u"modelType", 2);
				LDFBaseData* propertyObjectID = new LDFData<bool>(u"propertyObjectID", true);
				LDFBaseData* userModelID = new LDFData<LWOOBJID>(u"userModelID", newIDL);

				info.settings.push_back(ldfBlueprintID);
				info.settings.push_back(componentWhitelist);
				info.settings.push_back(modelType);
				info.settings.push_back(propertyObjectID);
				info.settings.push_back(userModelID);

				Entity* newEntity = EntityManager::Instance()->CreateEntity(info, nullptr);
				if (newEntity) {
					EntityManager::Instance()->ConstructEntity(newEntity);

					//Make sure the propMgmt doesn't delete our model after the server dies
					//Trying to do this after the entity is constructed. Shouldn't really change anything but
					//there was an issue with builds not appearing since it was placed above ConstructEntity.
					if (PropertyManagementComponent::Instance() != nullptr) PropertyManagementComponent::Instance()->AddModel(newEntity->GetObjectID(), newIDL);
				}
			});
		});
	});
}

void GameMessages::HandlePropertyEntranceSync(RakNet::BitStream* inStream, Entity* entity, const SystemAddress& sysAddr)
{
	// Alpha PropertyEntranceSync (769, Serialize 0x00b6e2a0): bit bPlayersOwn (always 0 from the menu), bit bUpdateUI,
	// i32 lNumResults, i32 lReputationTime (always 0 from the menu), i32 lSortMethod, i32 lStartIndex, u32 length + chars sfilterText.
	bool playersOwn{};
	bool updateUi{};
	int32_t numResults{};
	int32_t reputationTime{};
	int32_t sortMethod{};
	int32_t startIndex{};
	uint32_t filterTextLength{};
	std::string filterText{};

	inStream->Read(playersOwn);
	inStream->Read(updateUi);
	inStream->Read(numResults);
	inStream->Read(reputationTime);
	inStream->Read(sortMethod);
	inStream->Read(startIndex);
	inStream->Read(filterTextLength);

	for (auto i = 0u; i < filterTextLength; i++)
	{
		char c;
		if (!inStream->Read(c)) break;
		filterText.push_back(c);
	}

	auto* player = Player::GetPlayer(sysAddr);

	auto* entranceComponent = entity->GetComponent<PropertyEntranceComponent>();

	if (entranceComponent == nullptr || player == nullptr || player->GetCharacter() == nullptr) return;

	// These go into LIMIT and OFFSET, where the database refuses negative values.
	numResults = std::clamp(numResults, 0, 100);
	startIndex = std::max(startIndex, 0);

	entranceComponent->OnPropertyEntranceSync(player, updateUi, numResults, sortMethod, startIndex, filterText);
}

void GameMessages::HandleEnterProperty(RakNet::BitStream* inStream, Entity* entity, const SystemAddress& sysAddr)
{
	// Alpha EnterProperty (768, Serialize 0x00b6dce0): only the u32 clone ID of the chosen property.
	LWOCLONEID cloneId = 0;

	if (!inStream->Read(cloneId)) return;

	auto* player = Player::GetPlayer(sysAddr);

	auto* entranceComponent = entity->GetComponent<PropertyEntranceComponent>();

	if (entranceComponent == nullptr || player == nullptr) return;

	entranceComponent->OnEnterProperty(player, cloneId);
}

void GameMessages::HandleSetConsumableItem(RakNet::BitStream* inStream, Entity* entity, const SystemAddress& sysAddr) 
{
	LOT lot;

	inStream->Read(lot);

	auto* inventory = entity->GetComponent<InventoryComponent>();

	if (inventory == nullptr) return;

	inventory->SetConsumable(lot);
}

void GameMessages::SendPlayCinematic(LWOOBJID objectId, std::u16string pathName, const SystemAddress& sysAddr, 
		bool allowGhostUpdates, bool bCloseMultiInteract, bool bSendServerNotify, bool bUseControlledObjectForAudioListener,
		int endBehavior, bool hidePlayerDuringCine, float leadIn, bool leavePlayerLockedWhenFinished,
		bool lockPlayer, bool result, bool skipIfSamePath, float startTimeAdvance) 
{
	CBITSTREAM;
	CMSGHEADER;

	bitStream.Write(objectId);
	bitStream.Write(GAME_MSG::GAME_MSG_PLAY_CINEMATIC);

	bitStream.Write(allowGhostUpdates);
	bitStream.Write(bCloseMultiInteract);
	bitStream.Write(bSendServerNotify);
	bitStream.Write(bUseControlledObjectForAudioListener);

	bitStream.Write(endBehavior != 0);
	if (endBehavior != 0) bitStream.Write(endBehavior);

	bitStream.Write(hidePlayerDuringCine);

	bitStream.Write(leadIn != -1);
	if (leadIn != -1) bitStream.Write(leadIn);

	bitStream.Write(leavePlayerLockedWhenFinished);
	bitStream.Write(lockPlayer);

	bitStream.Write<uint32_t>(pathName.size());
	for (char16_t c : pathName) {
		bitStream.Write(c);
	}

	bitStream.Write(result);

	bitStream.Write(skipIfSamePath);

	bitStream.Write(startTimeAdvance);

	if (sysAddr == UNASSIGNED_SYSTEM_ADDRESS) SEND_PACKET_BROADCAST;
	SEND_PACKET;
}

void GameMessages::SendEndCinematic(LWOOBJID objectId, std::u16string pathName, const SystemAddress& sysAddr,
		float leadOut, bool leavePlayerLocked) 
{
	CBITSTREAM;
	CMSGHEADER;

	bitStream.Write(objectId);
	bitStream.Write(GAME_MSG::GAME_MSG_END_CINEMATIC);

	bitStream.Write(leadOut != -1);
	if (leadOut != -1) bitStream.Write(leadOut);

	bitStream.Write(leavePlayerLocked);

	bitStream.Write<uint32_t>(pathName.size());
	for (uint32_t i = 0; i < pathName.size(); i++) {
		bitStream.Write(pathName[i]);
	}

	if (sysAddr == UNASSIGNED_SYSTEM_ADDRESS) SEND_PACKET_BROADCAST;
	SEND_PACKET;
}

void GameMessages::HandleCinematicUpdate(RakNet::BitStream *inStream, Entity *entity, const SystemAddress &sysAddr) {
    eCinematicEvent event;
    if (!ReadBit(inStream)) {
        event = STARTED;
    } else {
        inStream->Read<eCinematicEvent>(event);
    }

    float_t overallTime;
    if (!ReadBit(inStream)) {
        overallTime = -1.0f;
    } else {
        inStream->Read<float_t>(overallTime);
    }

    uint32_t pathNameLength{};
    inStream->Read(pathNameLength);

    std::u16string pathName;
    for (size_t i = 0; i < pathNameLength; i++) {
        char16_t character;
        if (!inStream->Read(character)) break;
        pathName.push_back(character);
    }

    float_t pathTime;
    if (!ReadBit(inStream)) {
        pathTime = -1.0f;
    } else {
        inStream->Read<float_t>(pathTime);
    }

    int32_t waypoint;
    if (!ReadBit(inStream)) {
        waypoint = -1;
    } else {
        inStream->Read<int32_t>(waypoint);
    }

    std::vector<Entity*> scriptedActs = EntityManager::Instance()->GetEntitiesByComponent(COMPONENT_TYPE_SCRIPT);
    for (Entity* scriptEntity : scriptedActs) {
        scriptEntity->OnCinematicUpdate(scriptEntity, entity, event, pathName, pathTime, overallTime, waypoint);
    }
}

void GameMessages::SendSetStunned(LWOOBJID objectId, eStunState stateChangeType, const SystemAddress& sysAddr,
		LWOOBJID originator, bool bCantAttack, bool bCantEquip,
		bool bCantInteract, bool bCantJump, bool bCantMove, bool bCantTurn,
		bool bCantUseItem, bool bDontTerminateInteract, bool bIgnoreImmunity,
		bool bCantAttackOutChangeWasApplied, bool bCantEquipOutChangeWasApplied,
		bool bCantInteractOutChangeWasApplied, bool bCantJumpOutChangeWasApplied,
		bool bCantMoveOutChangeWasApplied, bool bCantTurnOutChangeWasApplied,
		bool bCantUseItemOutChangeWasApplied) 
{
	CBITSTREAM;
	CMSGHEADER;

	bitStream.Write(objectId);
	bitStream.Write(GAME_MSG::GAME_MSG_SET_STUNNED);

	bitStream.Write(originator != LWOOBJID_EMPTY);
	if (originator != LWOOBJID_EMPTY) bitStream.Write(originator);

	bitStream.Write(stateChangeType);

	bitStream.Write(bCantAttack);
	bitStream.Write(bCantAttackOutChangeWasApplied);

	bitStream.Write(bCantEquip);
	bitStream.Write(bCantEquipOutChangeWasApplied);

	bitStream.Write(bCantInteract);
	bitStream.Write(bCantInteractOutChangeWasApplied);

	bitStream.Write(bCantJump);
	bitStream.Write(bCantJumpOutChangeWasApplied);

	bitStream.Write(bCantMove);
	bitStream.Write(bCantMoveOutChangeWasApplied);

	bitStream.Write(bCantTurn);
	bitStream.Write(bCantTurnOutChangeWasApplied);

	bitStream.Write(bCantUseItem);
	bitStream.Write(bCantUseItemOutChangeWasApplied);

	bitStream.Write(bDontTerminateInteract);
	
	bitStream.Write(bIgnoreImmunity);

	if (sysAddr == UNASSIGNED_SYSTEM_ADDRESS) SEND_PACKET_BROADCAST;
	SEND_PACKET;
}


void GameMessages::SendOrientToAngle(LWOOBJID objectId, bool bRelativeToCurrent, float fAngle, const SystemAddress& sysAddr) 
{
	CBITSTREAM;
	CMSGHEADER;

	bitStream.Write(objectId);
	bitStream.Write(GAME_MSG::GAME_MSG_ORIENT_TO_ANGLE);

	bitStream.Write(bRelativeToCurrent);
	bitStream.Write(fAngle);

	if (sysAddr == UNASSIGNED_SYSTEM_ADDRESS) SEND_PACKET_BROADCAST;
	SEND_PACKET;
}


void GameMessages::SendAddRunSpeedModifier(LWOOBJID objectId, LWOOBJID caster, uint32_t modifier, const SystemAddress& sysAddr) 
{
	CBITSTREAM;
	CMSGHEADER;

	bitStream.Write(objectId);
        bitStream.Write(GAME_MSG::END);

	bitStream.Write(caster != LWOOBJID_EMPTY);
	if (caster != LWOOBJID_EMPTY) bitStream.Write(caster);

	bitStream.Write(modifier != 500);
	if (modifier != 500) bitStream.Write(modifier);

	if (sysAddr == UNASSIGNED_SYSTEM_ADDRESS) SEND_PACKET_BROADCAST;
	SEND_PACKET;
}

void GameMessages::SendRemoveRunSpeedModifier(LWOOBJID objectId, uint32_t modifier, const SystemAddress& sysAddr) 
{
	CBITSTREAM;
	CMSGHEADER;

	bitStream.Write(objectId);
        bitStream.Write(GAME_MSG::END);

	bitStream.Write(modifier != 500);
	if (modifier != 500) bitStream.Write(modifier);

	if (sysAddr == UNASSIGNED_SYSTEM_ADDRESS) SEND_PACKET_BROADCAST;
	SEND_PACKET;
}

void GameMessages::SendPropertySelectQuery(LWOOBJID objectId, int32_t navOffset, int32_t totalProperties, bool isUISortRequest, int32_t currentSortType, LWOCLONEID myCloneId, const std::vector<PropertySelectQueryProperty>& entries, const SystemAddress& sysAddr)
{
	// Alpha PropertySelectQuery (772, Deserialize 0x00b6eae0): i32 navOffset, i32 totalProperties, bit isUISortRequest,
	// i32 iCurrentSortType, i32 myCloneID, u32 count, entries.
	CBITSTREAM;
	CMSGHEADER;

	bitStream.Write(objectId);
	bitStream.Write(GAME_MSG::GAME_MSG_PROPERTY_SELECT_QUERY);

	bitStream.Write(navOffset);
	bitStream.Write(totalProperties);
	bitStream.Write(isUISortRequest);
	bitStream.Write(currentSortType);
	bitStream.Write(myCloneId);

	bitStream.Write<uint32_t>(entries.size());

	for (const auto& entry : entries)
	{
		entry.Serialize(bitStream);
	}

	if (sysAddr == UNASSIGNED_SYSTEM_ADDRESS) SEND_PACKET_BROADCAST;
	SEND_PACKET;
}

void GameMessages::SendNotifyObject(LWOOBJID objectId, LWOOBJID objIDSender, std::u16string name, const SystemAddress& sysAddr, int param1, int param2) 
{
	CBITSTREAM;
	CMSGHEADER;

	bitStream.Write(objectId);
	bitStream.Write(GAME_MSG::GAME_MSG_NOTIFY_OBJECT);

	bitStream.Write(objIDSender);
	bitStream.Write(static_cast<uint32_t>(name.size()));
	for (const auto character : name)
	{
		bitStream.Write(character);
	}
	
	bitStream.Write(param1);
	bitStream.Write(param2);

	if (sysAddr == UNASSIGNED_SYSTEM_ADDRESS) SEND_PACKET_BROADCAST;
	SEND_PACKET;
}

void GameMessages::HandleVerifyAck(RakNet::BitStream* inStream, Entity* entity, const SystemAddress& sysAddr) 
{
	bool bDifferent;
	std::string sBitStream;
	uint32_t uiHandle = 0;

	bDifferent = ReadBit(inStream);

	uint32_t sBitStreamLength = 0;
	inStream->Read(sBitStreamLength);
	for (uint64_t k = 0; k < sBitStreamLength; k++) {
		uint8_t character;
		if (!inStream->Read(character)) break;
		sBitStream.push_back(character);
	}

	if (ReadBit(inStream))
	{
		inStream->Read(uiHandle);
	}
}

void GameMessages::SendTeamPickupItem(LWOOBJID objectId, LWOOBJID lootID, LWOOBJID lootOwnerID, const SystemAddress& sysAddr) 
{
	CBITSTREAM;
	CMSGHEADER;

	bitStream.Write(objectId);
        bitStream.Write(GAME_MSG::END);

	bitStream.Write(lootID);
	bitStream.Write(lootOwnerID);
	
	if (sysAddr == UNASSIGNED_SYSTEM_ADDRESS) SEND_PACKET_BROADCAST;
	SEND_PACKET;
}

//Trading:

void GameMessages::SendServerTradeInvite(LWOOBJID objectId, bool bNeedInvitePopUp, LWOOBJID i64Requestor, std::u16string wsName, const SystemAddress& sysAddr)
{
	CBITSTREAM;
	CMSGHEADER;

	bitStream.Write(objectId);
	bitStream.Write(GAME_MSG::GAME_MSG_SERVER_TRADE_INVITE);

	bitStream.Write(bNeedInvitePopUp);
	bitStream.Write(i64Requestor);
	bitStream.Write(static_cast<uint32_t>(wsName.size()));
	for (const auto character : wsName)
	{
		bitStream.Write(character);
	}

	if (sysAddr == UNASSIGNED_SYSTEM_ADDRESS) SEND_PACKET_BROADCAST;
	SEND_PACKET;
}

void GameMessages::SendServerTradeInitialReply(LWOOBJID objectId, LWOOBJID i64Invitee, int32_t resultType, std::u16string wsName, const SystemAddress& sysAddr)
{
	CBITSTREAM;
	CMSGHEADER;

	bitStream.Write(objectId);
	bitStream.Write(GAME_MSG::GAME_MSG_SERVER_TRADE_INITIAL_REPLY);

	bitStream.Write(i64Invitee);
	bitStream.Write(resultType);
	bitStream.Write(static_cast<uint32_t>(wsName.size()));
	for (const auto character : wsName)
	{
		bitStream.Write(character);
	}

	if (sysAddr == UNASSIGNED_SYSTEM_ADDRESS) SEND_PACKET_BROADCAST;
	SEND_PACKET;
}

void GameMessages::SendServerTradeFinalReply(LWOOBJID objectId, bool bResult, LWOOBJID i64Invitee, std::u16string wsName, const SystemAddress& sysAddr)
{
	CBITSTREAM;
	CMSGHEADER;

	bitStream.Write(objectId);
	bitStream.Write(GAME_MSG::GAME_MSG_SERVER_TRADE_FINAL_REPLY);

	bitStream.Write(bResult);
	bitStream.Write(i64Invitee);
	bitStream.Write(static_cast<uint32_t>(wsName.size()));
	for (const auto character : wsName)
	{
		bitStream.Write(character);
	}

	if (sysAddr == UNASSIGNED_SYSTEM_ADDRESS) SEND_PACKET_BROADCAST;
	SEND_PACKET;
}

void GameMessages::SendServerTradeAccept(LWOOBJID objectId, bool bFirst, const SystemAddress& sysAddr)
{
	CBITSTREAM;
	CMSGHEADER;

	bitStream.Write(objectId);
	bitStream.Write(GAME_MSG::GAME_MSG_SERVER_TRADE_ACCEPT);

	// Alpha ServerTradeAccept (807, Serialize 0x00b79b30) has no payload. LWOTradeComponent::iSendMessage
	// (0x00d76f70) treats it as "partner accepted": sets confirmed and closes the trade if we accepted too.
	(void)bFirst;

	if (sysAddr == UNASSIGNED_SYSTEM_ADDRESS) SEND_PACKET_BROADCAST;
	SEND_PACKET;
}

void GameMessages::SendServerTradeCancel(LWOOBJID objectId, const SystemAddress& sysAddr) 
{
	CBITSTREAM;
	CMSGHEADER;

	bitStream.Write(objectId);
	bitStream.Write(GAME_MSG::GAME_MSG_SERVER_TRADE_CANCEL);

	if (sysAddr == UNASSIGNED_SYSTEM_ADDRESS) SEND_PACKET_BROADCAST;
	SEND_PACKET;
}

void GameMessages::SendServerTradeUpdate(LWOOBJID objectId, uint64_t coins, const std::vector<TradeItem>& items, const SystemAddress& sysAddr) 
{
	CBITSTREAM;
	CMSGHEADER;

	bitStream.Write(objectId);
	bitStream.Write(GAME_MSG::GAME_MSG_SERVER_TRADE_UPDATE);

	// Alpha ServerTradeUpdate (801, Serialize 0x00b79230): u64 currency, u32 count, then per item a u64 key and the
	// raw 0x48-byte item record (same record as InventorySynch). The client feeds the record to GetItemDetails
	// (0x00cc5070): dwords [0..1] object id, [2] LOT, [6] stack count, [7] (u16) slot.
	bitStream.Write<uint64_t>(coins);
	bitStream.Write(static_cast<uint32_t>(items.size()));

	uint16_t slot = 0;
	for (const auto& item : items)
	{
		bitStream.Write(item.itemId);

		uint32_t record[18] = {};
		record[0] = static_cast<uint32_t>(static_cast<uint64_t>(item.itemId) & 0xFFFFFFFF);
		record[1] = static_cast<uint32_t>(static_cast<uint64_t>(item.itemId) >> 32);
		record[2] = static_cast<uint32_t>(item.itemLot);
		record[6] = item.itemCount;
		record[7] = slot++;
		bitStream.WriteAlignedBytes(reinterpret_cast<const unsigned char*>(record), sizeof(record));
	}

	if (sysAddr == UNASSIGNED_SYSTEM_ADDRESS) SEND_PACKET_BROADCAST;
	SEND_PACKET;
}

void GameMessages::HandleClientTradeRequest(RakNet::BitStream* inStream, Entity* entity, const SystemAddress& sysAddr)
{
	// Check if the player has restricted trade access
	auto* character = entity->GetCharacter();

	if (character == nullptr) return;

	if (character->HasPermission(PermissionMap::RestrictedTradeAccess))
	{
		// Send a message to the player
		ChatPackets::SendSystemMessage(
			sysAddr,
			u"This character has restricted trade access."
		);

		return;
	}

	bool bNeedInvitePopUp = ReadBit(inStream);
	LWOOBJID i64Invitee = LWOOBJID_EMPTY;

	inStream->Read(i64Invitee);

	if (i64Invitee == entity->GetObjectID()) return;

	auto* invitee = EntityManager::Instance()->GetEntity(i64Invitee);

	if (invitee != nullptr && invitee->IsPlayer() && invitee->GetCharacter() != nullptr)
	{
		character = invitee->GetCharacter();

		if (character->HasPermission(PermissionMap::RestrictedTradeAccess))
		{
			// Send a message to the player
			ChatPackets::SendSystemMessage(
				sysAddr,
				u"The character you are trying to trade with has restricted trade access."
			);

			return;
		}

		Game::logger->Log("GameMessages", "Trade request to (%llu), popup (%d)\n", i64Invitee, bNeedInvitePopUp);

		const auto inviteeName = GeneralUtils::ASCIIToUTF16(invitee->GetCharacter()->GetName());

		// Alpha flow (LWOTradeComponent 0x00d76f70): "RequestTrade" (0x00d77950) sends this with the flag set to
		// invite the selected player; "StartTrade" (0x00d77900) sends it with the flag clear to the stored partner
		// once the invitee accepts, so the requester gets a popup-less ServerTradeInvite that opens its window.
		auto* trade = TradingManager::Instance()->GetPlayerTrade(entity->GetObjectID());

		if (!bNeedInvitePopUp && trade != nullptr && trade->IsParticipant(i64Invitee))
		{
			if (!trade->IsInviteAccepted())
			{
				trade->SetInviteAccepted();

				SendServerTradeInvite(
					i64Invitee,
					false,
					entity->GetObjectID(),
					GeneralUtils::ASCIIToUTF16(entity->GetCharacter()->GetName()),
					invitee->GetSystemAddress()
				);
			}

			return;
		}

		auto* inviteeTrade = TradingManager::Instance()->GetPlayerTrade(i64Invitee);

		// Drop a stale trade whose partner left the zone.
		if (inviteeTrade != nullptr && !inviteeTrade->IsParticipant(entity->GetObjectID()) &&
			EntityManager::Instance()->GetEntity(inviteeTrade->GetOther(i64Invitee)) == nullptr)
		{
			TradingManager::Instance()->CancelTrade(inviteeTrade->GetTradeId());
			inviteeTrade = nullptr;
		}

		if (inviteeTrade != nullptr && !inviteeTrade->IsParticipant(entity->GetObjectID()))
		{
			// 3 = "Player already trading."
			SendServerTradeInitialReply(entity->GetObjectID(), i64Invitee, 3, inviteeName, sysAddr);

			return;
		}

		if (trade != nullptr)
		{
			TradingManager::Instance()->CancelTrade(trade->GetTradeId());
		}

		TradingManager::Instance()->NewTrade(entity->GetObjectID(), i64Invitee);

		SendServerTradeInvite(
			i64Invitee,
			bNeedInvitePopUp,
			entity->GetObjectID(),
			GeneralUtils::ASCIIToUTF16(entity->GetCharacter()->GetName()),
			invitee->GetSystemAddress()
		);

		if (bNeedInvitePopUp)
		{
			// 1 = "Trade invitation sent."
			SendServerTradeInitialReply(entity->GetObjectID(), i64Invitee, 1, inviteeName, sysAddr);
		}
	}
	else
	{
		// 0 = "User not in zone."
		SendServerTradeInitialReply(entity->GetObjectID(), i64Invitee, 0, u"", sysAddr);
	}
}

void GameMessages::HandleClientTradeReply(RakNet::BitStream* inStream, Entity* entity, const SystemAddress& sysAddr)
{
	// Alpha ClientTradeReply (795, Deserialize 0x00b76480): bit bResult, u32 name length, wchar name. Sent by the
	// invitee from the "Trade_Invite" message box result (LWOTradeComponent::iSendMessage case 472).
	const bool bResult = ReadBit(inStream);
	uint32_t nameLength = 0;
	inStream->Read(nameLength);
	if (nameLength > 512) nameLength = 512;
	for (uint32_t i = 0; i < nameLength; ++i)
	{
		uint16_t character = 0;
		if (!inStream->Read(character)) break;
	}

	Game::logger->Log("GameMessages", "Trade reply from (%llu) -> (%d)\n", entity->GetObjectID(), bResult);

	auto* trade = TradingManager::Instance()->GetPlayerTrade(entity->GetObjectID());

	if (trade == nullptr) return;

	const auto requesterId = trade->GetOther(entity->GetObjectID());
	auto* requester = EntityManager::Instance()->GetEntity(requesterId);
	const auto name = entity->GetCharacter() != nullptr ? GeneralUtils::ASCIIToUTF16(entity->GetCharacter()->GetName()) : u"";

	if (requester != nullptr)
	{
		// ServerTradeFinalReply (798): bResult 0 -> "User declined trade." and the requester's trade closes.
		SendServerTradeFinalReply(requesterId, bResult, entity->GetObjectID(), name, requester->GetSystemAddress());
	}

	if (!bResult)
	{
		TradingManager::Instance()->CancelTrade(trade->GetTradeId());

		return;
	}

	// Open the requester's trade window (popup-less invite sets its partner id), unless StartTrade already did.
	if (requester != nullptr && !trade->IsInviteAccepted())
	{
		trade->SetInviteAccepted();

		SendServerTradeInvite(requesterId, false, entity->GetObjectID(), name, requester->GetSystemAddress());
	}
}

void GameMessages::HandleClientTradeCancel(RakNet::BitStream* inStream, Entity* entity, const SystemAddress& sysAddr)
{
	Game::logger->Log("GameMessages", "Trade canceled from (%llu)\n", entity->GetObjectID());

	auto* trade = TradingManager::Instance()->GetPlayerTrade(entity->GetObjectID());
	
	if (trade == nullptr) return;

	// Alpha ClientTradeCancel (802) has no payload. The canceller closed its own window already
	// ("We canceled the trade.", 0x00d77b70); tell the partner with ServerTradeCancel (806).
	const auto otherId = trade->GetOther(entity->GetObjectID());
	auto* other = EntityManager::Instance()->GetEntity(otherId);

	if (other != nullptr)
	{
		SendServerTradeCancel(otherId, other->GetSystemAddress());
	}

	TradingManager::Instance()->CancelTrade(trade->GetTradeId());
}

void GameMessages::HandleClientTradeAccept(RakNet::BitStream* inStream, Entity* entity, const SystemAddress& sysAddr)
{
	// Alpha ClientTradeAccept (803, Deserialize 0x00b79620) has no payload (no bFirst like live).
	Game::logger->Log("GameMessages", "Trade accepted from (%llu)\n", entity->GetObjectID());

	auto* trade = TradingManager::Instance()->GetPlayerTrade(entity->GetObjectID());

	if (trade == nullptr) return;

	trade->SetAccepted(entity->GetObjectID(), true);
}

void GameMessages::HandleClientTradeUpdate(RakNet::BitStream* inStream, Entity* entity, const SystemAddress& sysAddr)
{
	uint64_t currency = 0;
	uint32_t itemCount = 0;

	inStream->Read(currency);
	inStream->Read(itemCount);

	Game::logger->Log("GameMessages", "Trade update from (%llu) -> (%llu), (%i)\n", entity->GetObjectID(), currency, itemCount);

	// Alpha ClientTradeUpdate (799, Deserialize 0x00b787a0): u64 currency, u32 count, then per item a u64 key and a
	// raw 0x48-byte item record. The client (SetTradeItems 0x00d77ce0) only fills the record's object id
	// (dwords 0..1), stack count (dword 6, always 1) and slot (dword 7); the LOT stays -1, so look items up by id.
	std::vector<TradeItem> items {};

	auto* inventoryComponent = entity->GetComponent<InventoryComponent>();

	if (itemCount > 512) itemCount = 512;

	for (uint32_t i = 0; i < itemCount; i++)
	{
		LWOOBJID itemId = LWOOBJID_EMPTY;
		uint32_t record[18] = {};

		if (!inStream->Read(itemId)) break;
		if (!inStream->Read(reinterpret_cast<char*>(record), sizeof(record))) break;

		const LWOOBJID recordId = static_cast<LWOOBJID>((static_cast<uint64_t>(record[1]) << 32) | record[0]);
		const uint32_t requested = record[6];

		auto* item = inventoryComponent != nullptr ? inventoryComponent->FindItemById(itemId) : nullptr;

		if (item == nullptr && recordId != itemId && inventoryComponent != nullptr)
		{
			item = inventoryComponent->FindItemById(recordId);
		}

		if (item == nullptr || item->GetBound() || IsInBuyback(item))
		{
			Game::logger->Log("GameMessages", "Trade item (%llu) from (%llu) not found or bound, ignoring\n", itemId, entity->GetObjectID());

			continue;
		}

		// An item offered twice would be given twice.
		if (std::any_of(items.begin(), items.end(), [item](const TradeItem& other) { return other.itemId == item->GetId(); })) continue;

		uint32_t count = requested;
		if (count == 0) count = 1;
		if (count > item->GetCount()) count = item->GetCount();

		items.push_back({item->GetId(), item->GetLot(), count});

		Game::logger->Log("GameMessages", "Trade item from (%llu) -> (%llu), lot (%i), count (%u)\n", entity->GetObjectID(), item->GetId(), item->GetLot(), count);
	}
	
	auto* trade = TradingManager::Instance()->GetPlayerTrade(entity->GetObjectID());
	
	if (trade == nullptr) return;

	auto* tradeCharacter = entity->GetCharacter();
	if (tradeCharacter != nullptr && tradeCharacter->GetCoins() >= 0 && currency > static_cast<uint64_t>(tradeCharacter->GetCoins()))
	{
		currency = static_cast<uint64_t>(tradeCharacter->GetCoins());
	}

	trade->SetCoins(entity->GetObjectID(), currency);
	trade->SetItems(entity->GetObjectID(), items);
	trade->SendUpdateToOther(entity->GetObjectID());
}

//Pets:

void GameMessages::SendNotifyPetTamingMinigame(LWOOBJID objectId, LWOOBJID petId, LWOOBJID playerTamingId, bool bForceTeleport, uint32_t notifyType, NiPoint3 petsDestPos, NiPoint3 telePos, NiQuaternion teleRot, const SystemAddress& sysAddr) 
{
	CBITSTREAM;
	CMSGHEADER;

	bitStream.Write(objectId);
	bitStream.Write(GAME_MSG::GAME_MSG_NOTIFY_PET_TAMING_MINIGAME);

	// Alpha NotifyPetTamingMinigame (600) Serialize 0x00b39610 / Deserialize 0x00b39250, names from ToString
	// 0x00b382c0: PetID, PlayerTamingID, bForceTeleport, notifyType (same enum as NOTIFY_TYPE_*), petsDestPos,
	// telePos, teleRot as w/x/y/z. Every field is always present: no default flag in front of the rotation.
	bitStream.Write(petId);
	bitStream.Write(playerTamingId);
	bitStream.Write(bForceTeleport);
	bitStream.Write(notifyType);
	bitStream.Write(petsDestPos.x);
	bitStream.Write(petsDestPos.y);
	bitStream.Write(petsDestPos.z);
	bitStream.Write(telePos.x);
	bitStream.Write(telePos.y);
	bitStream.Write(telePos.z);
	bitStream.Write(teleRot.w);
	bitStream.Write(teleRot.x);
	bitStream.Write(teleRot.y);
	bitStream.Write(teleRot.z);

	// One or the other: falling through to SEND_PACKET after the broadcast sent every notify twice.
	if (sysAddr == UNASSIGNED_SYSTEM_ADDRESS) { SEND_PACKET_BROADCAST; }
	else { SEND_PACKET; }
}

void GameMessages::SendNotifyTamingModelLoadedOnServer(LWOOBJID objectId, const SystemAddress& sysAddr) 
{
	CBITSTREAM;
	CMSGHEADER;

	bitStream.Write(objectId);
	bitStream.Write(GAME_MSG::GAME_MSG_NOTIFY_TAMING_MODEL_LOADED_ON_SERVER);

	if (sysAddr == UNASSIGNED_SYSTEM_ADDRESS) SEND_PACKET_BROADCAST;
	SEND_PACKET;
}

void GameMessages::SendNotifyPetTamingPuzzleSelected(LWOOBJID objectId, std::vector<Brick>& bricks, const SystemAddress& sysAddr) 
{
	CBITSTREAM;
	CMSGHEADER;

	bitStream.Write(objectId);
        bitStream.Write(GAME_MSG::END);

	bitStream.Write(static_cast<uint32_t>(bricks.size()));
	for (const auto& brick : bricks)
	{
		bitStream.Write(brick.designerID);
		bitStream.Write(brick.materialID);
	}

	if (sysAddr == UNASSIGNED_SYSTEM_ADDRESS) SEND_PACKET_BROADCAST;
	SEND_PACKET;
}

void GameMessages::SendPetTamingTryBuildResult(LWOOBJID objectId, bool bSuccess, int32_t iNumCorrect, const SystemAddress& sysAddr) 
{
	CBITSTREAM;
	CMSGHEADER;

	bitStream.Write(objectId);
        bitStream.Write(GAME_MSG::END);

	bitStream.Write(bSuccess);
	bitStream.Write(iNumCorrect != 0);
	if (iNumCorrect != 0) bitStream.Write(iNumCorrect);

	if (sysAddr == UNASSIGNED_SYSTEM_ADDRESS) SEND_PACKET_BROADCAST;
	SEND_PACKET;
}

void GameMessages::SendPetResponse(LWOOBJID objectId, LWOOBJID objIDPet, int32_t iPetCommandType, int32_t iResponse, int32_t iTypeID, const SystemAddress& sysAddr) 
{
	CBITSTREAM;
	CMSGHEADER;

	bitStream.Write(objectId);
	bitStream.Write(GAME_MSG::GAME_MSG_PET_RESPONSE);

	bitStream.Write(objIDPet);
	bitStream.Write(iPetCommandType);
	bitStream.Write(iResponse);
	bitStream.Write(iTypeID);

	if (sysAddr == UNASSIGNED_SYSTEM_ADDRESS) SEND_PACKET_BROADCAST;
	SEND_PACKET;
}

void GameMessages::SendAddPetToPlayer(LWOOBJID objectId, int32_t iElementalType, std::u16string name, LWOOBJID petDBID, LOT petLOT, const SystemAddress& sysAddr) 
{
	CBITSTREAM;
	CMSGHEADER;

	bitStream.Write(objectId);
	bitStream.Write(GAME_MSG::GAME_MSG_ADD_PET_TO_PLAYER);

	bitStream.Write(iElementalType);
	bitStream.Write(static_cast<uint32_t>(name.size()));
	for (const auto character : name)
	{
		bitStream.Write(character);
	}
	
	bitStream.Write(petDBID);
	bitStream.Write(petLOT);

	if (sysAddr == UNASSIGNED_SYSTEM_ADDRESS) SEND_PACKET_BROADCAST;
	SEND_PACKET;
}

void GameMessages::SendRemovePetFromPlayer(LWOOBJID objectId, LWOOBJID petDBID, const SystemAddress& sysAddr)
{
	CBITSTREAM;
	CMSGHEADER;

	bitStream.Write(objectId);
	bitStream.Write(GAME_MSG::GAME_MSG_REMOVE_PET_FROM_PLAYER);

	// Alpha RemovePetFromPlayer (618, Ser 0x00b3d880): the pet's DB ID; the client drops that entry from its list.
	bitStream.Write(petDBID);

	if (sysAddr == UNASSIGNED_SYSTEM_ADDRESS) { SEND_PACKET_BROADCAST; }
	else { SEND_PACKET; }
}

void GameMessages::SendRegisterPetID(LWOOBJID objectId, LWOOBJID objID, const SystemAddress& sysAddr)
{
	CBITSTREAM;
	CMSGHEADER;

	bitStream.Write(objectId);
	bitStream.Write(GAME_MSG::GAME_MSG_REGISTER_PET_ID);

	bitStream.Write(objID);

	if (sysAddr == UNASSIGNED_SYSTEM_ADDRESS) SEND_PACKET_BROADCAST;
	SEND_PACKET;
}

void GameMessages::SendRegisterPetDBID(LWOOBJID objectId, LWOOBJID petDBID, const SystemAddress& sysAddr) 
{
	CBITSTREAM;
	CMSGHEADER;

	bitStream.Write(objectId);
        bitStream.Write(GAME_MSG::END);

	bitStream.Write(petDBID);

	if (sysAddr == UNASSIGNED_SYSTEM_ADDRESS) SEND_PACKET_BROADCAST;
	SEND_PACKET;
}

void GameMessages::SendMarkInventoryItemAsActive(LWOOBJID objectId, bool bActive, int32_t iType, LWOOBJID itemID, const SystemAddress& sysAddr) 
{
	CBITSTREAM;
	CMSGHEADER;

	bitStream.Write(objectId);
        bitStream.Write(GAME_MSG::END);

	bitStream.Write(bActive);
	
	bitStream.Write(iType != 0);
	if (iType != 0) bitStream.Write(iType);

	bitStream.Write(itemID != LWOOBJID_EMPTY);
	if (itemID != LWOOBJID_EMPTY) bitStream.Write(itemID);

	if (sysAddr == UNASSIGNED_SYSTEM_ADDRESS) SEND_PACKET_BROADCAST;
	SEND_PACKET;
}

void GameMessages::SendClientExitTamingMinigame(LWOOBJID objectId, bool bVoluntaryExit, const SystemAddress& sysAddr) 
{
	CBITSTREAM;
	CMSGHEADER;

	bitStream.Write(objectId);
	bitStream.Write(GAME_MSG::GAME_MSG_CLIENT_EXIT_TAMING_MINIGAME);

	bitStream.Write(bVoluntaryExit);

	if (sysAddr == UNASSIGNED_SYSTEM_ADDRESS) SEND_PACKET_BROADCAST;
	SEND_PACKET;
}

void GameMessages::SendShowPetActionButton(LWOOBJID objectId, int32_t buttonLabel, bool bShow, const SystemAddress& sysAddr) 
{
	CBITSTREAM;
	CMSGHEADER;

	bitStream.Write(objectId);
	bitStream.Write(GAME_MSG::GAME_MSG_SHOW_PET_ACTION_BUTTON);

	bitStream.Write(buttonLabel);
	bitStream.Write(bShow);

	if (sysAddr == UNASSIGNED_SYSTEM_ADDRESS) SEND_PACKET_BROADCAST;
	SEND_PACKET;
}

void GameMessages::SendPlayEmote(LWOOBJID objectId, int32_t emoteID, LWOOBJID target, const SystemAddress& sysAddr)
{
	CBITSTREAM;
	CMSGHEADER;

	bitStream.Write(objectId);
	bitStream.Write(GAME_MSG::GAME_MSG_PLAY_EMOTE);

	bitStream.Write(emoteID);
	bitStream.Write(target);

	if (sysAddr == UNASSIGNED_SYSTEM_ADDRESS) SEND_PACKET_BROADCAST;
	SEND_PACKET;
}


void GameMessages::SendBouncerActiveStatus(LWOOBJID objectId, bool bActive, const SystemAddress& sysAddr) 
{
	CBITSTREAM;
	CMSGHEADER;

	bitStream.Write(objectId);
	bitStream.Write(GAME_MSG::GAME_MSG_BOUNCER_ACTIVE_STATUS);

	// Alpha BouncerActiveStatus (857, Ser 0x00b874f0): one bit. LWOBouncerComponent (0x00c5e990) just sets its
	// active flag, so it only affects players entering the phantom afterwards; see SendRequestClientBounce.
	bitStream.Write(bActive);

	if (sysAddr == UNASSIGNED_SYSTEM_ADDRESS) { SEND_PACKET_BROADCAST; }
	else { SEND_PACKET; }
}

void GameMessages::SendRequestClientBounce(LWOOBJID bouncerId, LWOOBJID bounceTargetId, const NiPoint3& targetPos, bool bAllBounced, const SystemAddress& sysAddr)
{
	CBITSTREAM;
	CMSGHEADER;

	bitStream.Write(bouncerId);
	bitStream.Write(GAME_MSG::GAME_MSG_REQUEST_CLIENT_BOUNCE);

	// Alpha RequestClientBounce (852, Ser 0x00b85dc0): target u64, 3 floats, source u64, bit. The bouncer's handler
	// (LWOBouncerComponent 0x00c5e910) only acts when the source is the bouncer itself and the target is a human
	// player, then bounces it with the bouncer's own config; the floats are not used.
	bitStream.Write(bounceTargetId);
	bitStream.Write(targetPos.x);
	bitStream.Write(targetPos.y);
	bitStream.Write(targetPos.z);
	bitStream.Write(bouncerId);
	bitStream.Write(bAllBounced);

	if (sysAddr == UNASSIGNED_SYSTEM_ADDRESS) { SEND_PACKET_BROADCAST; }
	else { SEND_PACKET; }
}


void GameMessages::SendSetPetName(LWOOBJID objectId, std::u16string name, LWOOBJID petDBID, const SystemAddress& sysAddr) 
{
	CBITSTREAM;
	CMSGHEADER;

	bitStream.Write(objectId);
	bitStream.Write(GAME_MSG::GAME_MSG_SET_PET_NAME);

	// Alpha SetPetName (621, Ser 0x00b3e260) is the name alone: u32 length + UTF-16. No pet DB ID; the client names
	// the pet AddPetToPlayer left pending, else the one its current pet DB ID points at.
	bitStream.Write(static_cast<uint32_t>(name.size()));
	for (const auto character : name)
	{
		bitStream.Write(character);
	}

	if (sysAddr == UNASSIGNED_SYSTEM_ADDRESS) SEND_PACKET_BROADCAST;
	SEND_PACKET;
}


void GameMessages::SendPetNameRejected(LWOOBJID objectId, const SystemAddress& sysAddr)
{
	CBITSTREAM;
	CMSGHEADER;

	// Alpha PetNameRejected (620) has no fields (Ser 0x00b3dda0 writes nothing). LWOPetControlComponent, on the
	// player, shows MSG_PET_NAME_REJECTED.
	bitStream.Write(objectId);
	bitStream.Write(GAME_MSG::GAME_MSG_PET_NAME_REJECTED);

	SEND_PACKET;
}

void GameMessages::SendSetPetNameModerated(LWOOBJID objectId, LWOOBJID petDBID, int32_t nModerationStatus, const SystemAddress& sysAddr) 
{
	CBITSTREAM;
	CMSGHEADER;

	bitStream.Write(objectId);
        bitStream.Write(GAME_MSG::END);
	
	bitStream.Write(petDBID != LWOOBJID_EMPTY);
	if (petDBID != LWOOBJID_EMPTY) bitStream.Write(petDBID);

	bitStream.Write(nModerationStatus);

	if (sysAddr == UNASSIGNED_SYSTEM_ADDRESS) SEND_PACKET_BROADCAST;
	SEND_PACKET;
}


void GameMessages::SendPetNameChanged(LWOOBJID objectId, int32_t moderationStatus, std::u16string name, std::u16string ownerName, const SystemAddress& sysAddr)
{
	// Alpha PetNameChanged (623) has no Serialize/Deserialize: it is client-local, never sent over the wire.
	return;

	CBITSTREAM;
	CMSGHEADER;

	bitStream.Write(objectId);
	bitStream.Write(GAME_MSG::GAME_MSG_PET_NAME_CHANGED);

	bitStream.Write(moderationStatus);

	bitStream.Write(static_cast<uint32_t>(name.size()));
	for (const auto character : name)
	{
		bitStream.Write(character);
	}
	
	bitStream.Write(static_cast<uint32_t>(ownerName.size()));
	for (const auto character : ownerName)
	{
		bitStream.Write(character);
	}

	if (sysAddr == UNASSIGNED_SYSTEM_ADDRESS) SEND_PACKET_BROADCAST;
	SEND_PACKET;
}


void GameMessages::HandleClientExitTamingMinigame(RakNet::BitStream* inStream, Entity* entity, const SystemAddress& sysAddr) 
{
	bool bVoluntaryExit = ReadBit(inStream);

	auto* petComponent = PetComponent::GetTamingPet(entity->GetObjectID());

	if (petComponent == nullptr)
	{
		return;
	}

	petComponent->ClientExitTamingMinigame(bVoluntaryExit);
}

void GameMessages::HandleStartServerPetMinigameTimer(RakNet::BitStream* inStream, Entity* entity, const SystemAddress& sysAddr) 
{
	auto* petComponent = PetComponent::GetTamingPet(entity->GetObjectID());

	if (petComponent == nullptr)
	{
		return;
	}

	petComponent->StartTimer();
}

void GameMessages::HandlePetTamingTryBuild(RakNet::BitStream* inStream, Entity* entity, const SystemAddress& sysAddr) 
{
	uint32_t brickCount = 0;
	std::vector<Brick> bricks;
	bool clientFailed;

	inStream->Read(brickCount);

	for (uint32_t i = 0; i < brickCount; i++)
	{
		Brick brick{};

		if (!inStream->Read(brick)) break;

		bricks.push_back(brick);
	}

	clientFailed = ReadBit(inStream);

	auto* petComponent = PetComponent::GetTamingPet(entity->GetObjectID());

	if (petComponent == nullptr)
	{
		return;
	}

	petComponent->TryBuild(bricks, clientFailed);
}

void GameMessages::HandleNotifyTamingBuildSuccess(RakNet::BitStream* inStream, Entity* entity, const SystemAddress& sysAddr) 
{
	NiPoint3 position = NiPoint3::ZERO;

	inStream->Read(position);

	auto* petComponent = PetComponent::GetTamingPet(entity->GetObjectID());

	if (petComponent == nullptr)
	{
		return;
	}

	petComponent->NotifyTamingBuildSuccess(position);
}

void GameMessages::HandleRequestSetPetName(RakNet::BitStream* inStream, Entity* entity, const SystemAddress& sysAddr) 
{
	uint32_t nameLength{};
	std::u16string name;

	inStream->Read(nameLength);

	for (size_t i = 0; i < nameLength; i++)
	{
		char16_t character;
		if (!inStream->Read(character)) break;
		name.push_back(character);
	}
	
	auto* petComponent = PetComponent::GetTamingPet(entity->GetObjectID());

	if (petComponent == nullptr)
	{
		petComponent = PetComponent::GetActivePet(entity->GetObjectID());

		if (petComponent == nullptr)
		{
			return;
		}
	}

	petComponent->RequestSetPetName(name);
}

void GameMessages::HandleCommandPet(RakNet::BitStream* inStream, Entity* entity, const SystemAddress& sysAddr) 
{
	NiPoint3 genericPosInfo;
	LWOOBJID objIdSource;
	int32_t iPetCommandType;
	int32_t iTypeID;
	bool overrideObey;
	
	inStream->Read(genericPosInfo);
	inStream->Read(objIdSource);
	inStream->Read(iPetCommandType);
	inStream->Read(iTypeID);
	overrideObey = ReadBit(inStream);

	auto* petComponent = entity->GetComponent<PetComponent>();

	if (petComponent == nullptr)
	{
		return;
	}

	petComponent->Command(genericPosInfo, objIdSource, iPetCommandType, iTypeID, overrideObey);
}

void GameMessages::HandleDespawnPet(RakNet::BitStream* inStream, Entity* entity, const SystemAddress& sysAddr) 
{
	// Alpha DespawnPet (0x1b8) has no bDeletePet: its serializer (0x00affb50) writes nothing. Reading the bit took
	// whatever was past the end of the packet, and a 1 there released the pet for good (deleting the database pet
	// and its Models item) when the player only hibernated it. Despawning never deletes.
	auto* petComponent = PetComponent::GetActivePet(entity->GetObjectID());

	if (petComponent == nullptr)
	{
		return;
	}

	petComponent->Deactivate();
}

void GameMessages::HandleMessageBoxResponse(RakNet::BitStream* inStream, Entity* entity, const SystemAddress& sysAddr) 
{
	int32_t iButton;
	uint32_t identifierLength = 0;
	std::u16string identifier;
	uint32_t userDataLength = 0;
	std::u16string userData;

	inStream->Read(iButton);

	inStream->Read(identifierLength);
	for (size_t i = 0; i < identifierLength; i++)
	{
		char16_t character;
		if (!inStream->Read(character)) break;
		identifier.push_back(character);
	}

	// Alpha MessageBoxRespond (Deser 0x00b0b000) is only { u32 button, wstring identifier }: there is no userData
	// string, so only read one if bits are actually left (the retail layout).
	if (inStream->GetNumberOfUnreadBits() >= 32 && inStream->Read(userDataLength))
	{
		for (size_t i = 0; i < userDataLength; i++)
		{
			char16_t character;
			if (!inStream->Read(character)) break;
			userData.push_back(character);
		}
	}

	Game::logger->Log("HandleMessageBoxResponse", "Button: " + std::to_string(iButton) + "; LOT: " + std::to_string(entity->GetLOT()) + " identifier: " + GeneralUtils::UTF16ToWTF8(identifier) + "; userData: " + GeneralUtils::UTF16ToWTF8(userData) + "\n");

	auto* user = UserManager::Instance()->GetUser(sysAddr);

	if (user == nullptr || user->GetLastUsedChar() == nullptr)
	{
		return;
	}

	auto* userEntity = user->GetLastUsedChar()->GetEntity();

	if (userEntity == nullptr)
	{
		return;
	}

	entity->OnMessageBoxResponse(userEntity, iButton, identifier, userData);

	auto* scriptedActivityComponent = entity->GetComponent<ScriptedActivityComponent>();

	if (scriptedActivityComponent != nullptr)
	{
		scriptedActivityComponent->HandleMessageBoxResponse(userEntity, GeneralUtils::UTF16ToWTF8(identifier));
	}

	auto* racingControlComponent = entity->GetComponent<RacingControlComponent>();

	if (racingControlComponent != nullptr)
	{
		racingControlComponent->HandleMessageBoxResponse(userEntity, GeneralUtils::UTF16ToWTF8(identifier));
	}

	for (auto* shootingGallery : EntityManager::Instance()->GetEntitiesByComponent(COMPONENT_TYPE_SHOOTING_GALLERY))
	{
		shootingGallery->OnMessageBoxResponse(userEntity, iButton, identifier, userData);
	}
}

void GameMessages::HandleChoiceBoxRespond(RakNet::BitStream* inStream, Entity* entity, const SystemAddress& sysAddr) 
{
	int32_t iButton;
	uint32_t buttonIdentifierLength{};
	std::u16string buttonIdentifier;
	uint32_t identifierLength{};
	std::u16string identifier;

	inStream->Read(buttonIdentifierLength);
	for (size_t i = 0; i < buttonIdentifierLength; i++)
	{
		char16_t character;
		if (!inStream->Read(character)) break;
		buttonIdentifier.push_back(character);
	}

	inStream->Read(iButton);

	inStream->Read(identifierLength);
	for (size_t i = 0; i < identifierLength; i++)
	{
		char16_t character;
		if (!inStream->Read(character)) break;
		identifier.push_back(character);
	}
	
	Game::logger->Log("HandleChoiceBoxRespond", "Button: " + std::to_string(iButton) + "; LOT: " + std::to_string(entity->GetLOT()) + " buttonIdentifier: " + GeneralUtils::UTF16ToWTF8(buttonIdentifier) + "; userData: " + GeneralUtils::UTF16ToWTF8(identifier) + "\n");

	auto* user = UserManager::Instance()->GetUser(sysAddr);

	if (user == nullptr || user->GetLastUsedChar() == nullptr)
	{
		return;
	}

	auto* userEntity = user->GetLastUsedChar()->GetEntity();

	if (userEntity == nullptr)
	{
		return;
	}

	entity->OnChoiceBoxResponse(userEntity, iButton, buttonIdentifier, identifier);
}

void GameMessages::SendDisplayZoneSummary(LWOOBJID objectId, const SystemAddress& sysAddr, bool isPropertyMap, bool isZoneStart, LWOOBJID sender) 
{
	CBITSTREAM;
	CMSGHEADER;

	bitStream.Write(objectId);
	bitStream.Write(GAME_MSG::GAME_MSG_DISPLAY_ZONE_SUMMARY);

	bitStream.Write(isPropertyMap);
	bitStream.Write(isZoneStart);
	bitStream.Write(sender != LWOOBJID_EMPTY);
	if (sender != LWOOBJID_EMPTY) bitStream.Write(sender);

	if (sysAddr == UNASSIGNED_SYSTEM_ADDRESS) SEND_PACKET_BROADCAST;
	SEND_PACKET;
}

//UI

void GameMessages::SendNotifyNotEnoughInvSpace(LWOOBJID objectId, uint32_t freeSlotsNeeded, eInventoryType inventoryType, const SystemAddress& sysAddr) 
{
	CBITSTREAM;
	CMSGHEADER;

	bitStream.Write(objectId);
        bitStream.Write(GAME_MSG::END);

	bitStream.Write(freeSlotsNeeded);
	bitStream.Write(inventoryType != 0);
	if (inventoryType != 0) bitStream.Write(inventoryType);

	if (sysAddr == UNASSIGNED_SYSTEM_ADDRESS) SEND_PACKET_BROADCAST;
	SEND_PACKET;
}

void GameMessages::SendDisplayMessageBox(LWOOBJID objectId, bool bShow, LWOOBJID callbackClient, const std::u16string& identifier, int32_t imageID, const std::u16string& text, const std::u16string& userData, const SystemAddress& sysAddr) 
{
	CBITSTREAM;
	CMSGHEADER;

	bitStream.Write(objectId);
	bitStream.Write(GAME_MSG::GAME_MSG_DISPLAY_MESSAGE_BOX);

	bitStream.Write(bShow);
	bitStream.Write(callbackClient);

	bitStream.Write(static_cast<uint32_t>(identifier.size()));
	for (const auto character : identifier)
	{
		bitStream.Write(character);
	}

	bitStream.Write(imageID);
	
	bitStream.Write(static_cast<uint32_t>(text.size()));
	for (const auto character : text)
	{
		bitStream.Write(character);
	}

	// The 0.179.12 alpha DisplayMessageBox has no userData field (Ser 0x00b0a810 ends after text).

	if (sysAddr == UNASSIGNED_SYSTEM_ADDRESS) SEND_PACKET_BROADCAST
	else SEND_PACKET
}

void GameMessages::SendDisplayChatBubble(LWOOBJID objectId, const std::u16string& text, const SystemAddress& sysAddr)
{
	// GAME_MSG_DISPLAY_CHAT_BUBBLE
	CBITSTREAM;
	CMSGHEADER;

	bitStream.Write(objectId);
	bitStream.Write(GAME_MSG::GAME_MSG_DISPLAY_CHAT_BUBBLE);

	bitStream.Write(static_cast<uint32_t>(text.size()));
	for (const auto character : text)
	{
		bitStream.Write(character);
	}

	if (sysAddr == UNASSIGNED_SYSTEM_ADDRESS) SEND_PACKET_BROADCAST;
	SEND_PACKET;
}

//Racing

void GameMessages::HandleModuleAssemblyQueryData(RakNet::BitStream* inStream, Entity* entity, const SystemAddress& sysAddr)
{
	auto* moduleAssemblyComponent = entity->GetComponent<ModuleAssemblyComponent>();

	Game::logger->Log("HandleModuleAssemblyQueryData", "Got Query from %i\n", entity->GetLOT());

	if (moduleAssemblyComponent != nullptr)
	{
		Game::logger->Log("HandleModuleAssemblyQueryData", "Returning assembly %s\n", GeneralUtils::UTF16ToWTF8(moduleAssemblyComponent->GetAssemblyPartsLOTs()).c_str());

		{ auto parts = moduleAssemblyComponent->GetAssemblyPartsLOTs(); std::replace(parts.begin(), parts.end(), u'+', u';'); /* alpha splits on , and ; */ SendModuleAssemblyDBDataForClient(entity->GetObjectID(), moduleAssemblyComponent->GetSubKey(), parts, UNASSIGNED_SYSTEM_ADDRESS); }	
	}
}


void GameMessages::HandleModularAssemblyNIFCompleted(RakNet::BitStream* inStream, Entity* entity, const SystemAddress& sysAddr) 
{
	LWOOBJID objectID;

	inStream->Read(objectID);
}


void GameMessages::HandleVehicleSetWheelLockState(RakNet::BitStream* inStream, Entity* entity, const SystemAddress& sysAddr) 
{
	bool bExtraFriction = ReadBit(inStream);
	bool bLocked = ReadBit(inStream);
}


void GameMessages::HandleRacingClientReady(RakNet::BitStream* inStream, Entity* entity, const SystemAddress& sysAddr) 
{
	LWOOBJID playerID;

	inStream->Read(playerID);

	auto* player = EntityManager::Instance()->GetEntity(playerID);

	if (player == nullptr)
	{
		return;
	}

	auto* racingControlComponent = dZoneManager::Instance()->GetZoneControlObject()->GetComponent<RacingControlComponent>();

	if (racingControlComponent == nullptr)
	{
		return;
	}

	racingControlComponent->OnRacingClientReady(player);
}


void GameMessages::HandleAcknowledgePossession(RakNet::BitStream* inStream, Entity* entity, const SystemAddress& sysAddr) 
{
	Game::logger->Log("HandleAcknowledgePossession", "Got AcknowledgePossession from %i\n", entity->GetLOT());

	EntityManager::Instance()->SerializeEntity(entity);
}


void GameMessages::HandleRequestDie(RakNet::BitStream* inStream, Entity* entity, const SystemAddress& sysAddr) 
{
	bool bClientDeath;
	bool bSpawnLoot;
	std::u16string deathType;
	float directionRelativeAngleXZ;
	float directionRelativeAngleY;
	float directionRelativeForce;
	int32_t killType = VIOLENT;
	LWOOBJID killerID;
	LWOOBJID lootOwnerID = LWOOBJID_EMPTY;

	bClientDeath = ReadBit(inStream);
	bSpawnLoot = ReadBit(inStream);
	
	uint32_t deathTypeLength = 0;
	inStream->Read(deathTypeLength);

	for (size_t i = 0; i < deathTypeLength; i++)
	{
		char16_t character;
		if (!inStream->Read(character)) break;

		deathType.push_back(character);
	}

	inStream->Read(directionRelativeAngleXZ);
	inStream->Read(directionRelativeAngleY);
	inStream->Read(directionRelativeForce);

	if (ReadBit(inStream))
	{
		inStream->Read(killType);
	}

	inStream->Read(killerID);

	if (ReadBit(inStream))
	{
		inStream->Read(lootOwnerID);
	}

	auto* zoneController = dZoneManager::Instance()->GetZoneControlObject();
	if (zoneController == nullptr) return;

	auto* racingControlComponent = zoneController->GetComponent<RacingControlComponent>();

	Game::logger->Log("HandleRequestDie", "Got die request: %i\n", entity->GetLOT());

	if (racingControlComponent != nullptr)
	{
		auto* possessableComponent = entity->GetComponent<PossessableComponent>();

		if (possessableComponent != nullptr)
		{
			entity = EntityManager::Instance()->GetEntity(possessableComponent->GetPossessor());

			if (entity == nullptr)
			{
				return;
			}
		}

		auto* sender = Player::GetPlayer(sysAddr);

		// The alpha's cars have no possessable component, so also check it from the driver's side.
		if (sender != nullptr && entity != sender)
		{
			auto* possessorComponent = sender->GetComponent<PossessorComponent>();

			if (possessorComponent != nullptr && possessorComponent->GetPossessable() == entity->GetObjectID())
			{
				entity = sender;
			}
		}

		// Only the sender, or the car they are driving.
		if (sender == nullptr || entity != sender) return;

		racingControlComponent->OnRequestDie(entity);
	}
}


void GameMessages::HandleVehicleNotifyServerAddPassiveBoostAction(RakNet::BitStream* inStream, Entity* entity, const SystemAddress& sysAddr)
{
	//SendVehicleAddPassiveBoostAction(entity->GetObjectID(), sysAddr);
}


void GameMessages::HandleVehicleNotifyServerRemovePassiveBoostAction(RakNet::BitStream* inStream, Entity* entity, const SystemAddress& sysAddr) 
{
	//SendVehicleRemovePassiveBoostAction(entity->GetObjectID(), sysAddr);
}


void GameMessages::HandleRacingPlayerInfoResetFinished(RakNet::BitStream* inStream, Entity* entity, const SystemAddress& sysAddr) 
{
	LWOOBJID playerID;

	inStream->Read(playerID);

	auto* player = EntityManager::Instance()->GetEntity(playerID);

	if (player == nullptr)
	{
		return;
	}

	auto* zoneController = dZoneManager::Instance()->GetZoneControlObject();

	auto* racingControlComponent = zoneController->GetComponent<RacingControlComponent>();

	Game::logger->Log("HandleRacingPlayerInfoResetFinished", "Got finished: %i\n", entity->GetLOT());

	if (racingControlComponent != nullptr)
	{
		racingControlComponent->OnRacingPlayerInfoResetFinished(player);
	}
}


void GameMessages::HandleVehicleNotifyHitImaginationServer(RakNet::BitStream* inStream, Entity* entity, const SystemAddress& sysAddr) 
{
	LWOOBJID pickupObjID = LWOOBJID_EMPTY;
	LWOOBJID pickupSpawnerID = LWOOBJID_EMPTY;
	int32_t pickupSpawnerIndex = -1;
	NiPoint3 vehiclePosition = NiPoint3::ZERO;

	if (ReadBit(inStream)) inStream->Read(pickupObjID);
	if (ReadBit(inStream)) inStream->Read(pickupSpawnerID);
	if (ReadBit(inStream)) inStream->Read(pickupSpawnerIndex);
	if (ReadBit(inStream)) inStream->Read(vehiclePosition);

	auto* pickup = EntityManager::Instance()->GetEntity(pickupObjID);

	if (pickup == nullptr)
	{
		return;
	}

	auto* possessableComponent = entity->GetComponent<PossessableComponent>();

	if (possessableComponent != nullptr)
	{
		entity = EntityManager::Instance()->GetEntity(possessableComponent->GetPossessor());

		if (entity == nullptr)
		{
			return;
		}
	}

    auto* characterComponent = entity->GetComponent<CharacterComponent>();
    if (characterComponent != nullptr) {
        characterComponent->UpdatePlayerStatistic(RacingImaginationPowerUpsCollected);
    }

	pickup->OnFireEventServerSide(entity, "powerup");

	pickup->Kill(entity);
}


void GameMessages::SendModuleAssemblyDBDataForClient(LWOOBJID objectId, LWOOBJID assemblyID, const std::u16string& data, const SystemAddress& sysAddr)
{
	CBITSTREAM;
	CMSGHEADER;

	bitStream.Write(objectId);
	bitStream.Write(GAME_MSG::GAME_MSG_MODULE_ASSEMBLY_DB_DATA_FOR_CLIENT);

	bitStream.Write(assemblyID);

	bitStream.Write(static_cast<uint32_t>(data.size()));
	for (auto character : data)
	{
		bitStream.Write(character);
	}

	if (sysAddr == UNASSIGNED_SYSTEM_ADDRESS) SEND_PACKET_BROADCAST;
	SEND_PACKET;
}


void GameMessages::SendPrepareForPossession(LWOOBJID objectId, LWOOBJID objToPossess, const SystemAddress& sysAddr)
{
	CBITSTREAM;
	CMSGHEADER;

	bitStream.Write(objectId);
	bitStream.Write(GAME_MSG::GAME_MSG_PREPARE_FOR_POSSESSION);

	// The client answers with ReadyToPossess (0x00c64336).
	bitStream.Write(objToPossess);

	if (sysAddr == UNASSIGNED_SYSTEM_ADDRESS) SEND_PACKET_BROADCAST;
	SEND_PACKET;
}


void GameMessages::HandleReadyToPossess(RakNet::BitStream* inStream, Entity* entity, const SystemAddress& sysAddr)
{
	LWOOBJID objToPossess = LWOOBJID_EMPTY;
	if (!inStream->Read(objToPossess)) return;

	// Players may only possess things as themselves.
	if (entity != Player::GetPlayer(sysAddr)) return;

	for (auto* racingController : EntityManager::Instance()->GetEntitiesByComponent(COMPONENT_TYPE_RACING_CONTROL))
	{
		auto* racingControlComponent = racingController->GetComponent<RacingControlComponent>();

		if (racingControlComponent != nullptr) racingControlComponent->OnReadyToPossess(entity, objToPossess);
	}
}


void GameMessages::SendSetPossessedObject(LWOOBJID objectId, LWOOBJID possessedObject, const SystemAddress& sysAddr)
{
	CBITSTREAM;
	CMSGHEADER;

	bitStream.Write(objectId);
	bitStream.Write(GAME_MSG::GAME_MSG_SET_POSSESSED_OBJECT);

	// Sent to the player; the client passes it on to the object as ChangePossession (0x00c65ad3). Empty = get out.
	bitStream.Write(possessedObject);

	if (sysAddr == UNASSIGNED_SYSTEM_ADDRESS) SEND_PACKET_BROADCAST;
	SEND_PACKET;
}


void GameMessages::SendNotifyVehicleOfRacingObject(LWOOBJID objectId, LWOOBJID racingObjectID, const SystemAddress& sysAddr)
{
	CBITSTREAM;
	CMSGHEADER;

	bitStream.Write(objectId);
	bitStream.Write(GAME_MSG::GAME_MSG_NOTIFY_VEHICLE_OF_RACING_OBJECT);

	bitStream.Write(racingObjectID != LWOOBJID_EMPTY);
	if (racingObjectID != LWOOBJID_EMPTY) bitStream.Write(racingObjectID);

	if (sysAddr == UNASSIGNED_SYSTEM_ADDRESS) SEND_PACKET_BROADCAST;
	SEND_PACKET;
}


void GameMessages::SendRacingPlayerLoaded(LWOOBJID objectId, LWOOBJID playerID, LWOOBJID vehicleID, const SystemAddress& sysAddr)
{
	CBITSTREAM;
	CMSGHEADER;

	bitStream.Write(objectId);
        bitStream.Write(GAME_MSG::END);

	bitStream.Write(playerID);
	bitStream.Write(vehicleID);

	if (sysAddr == UNASSIGNED_SYSTEM_ADDRESS) SEND_PACKET_BROADCAST;
	SEND_PACKET;
}


void GameMessages::SendVehicleLockInput(LWOOBJID objectId, bool bLockWheels, const SystemAddress& sysAddr)
{
	CBITSTREAM;
	CMSGHEADER;

	bitStream.Write(objectId);
	bitStream.Write(GAME_MSG::GAME_MSG_VEHICLE_LOCK_INPUT);

	bitStream.Write(bLockWheels);

	if (sysAddr == UNASSIGNED_SYSTEM_ADDRESS) SEND_PACKET_BROADCAST;
	SEND_PACKET;
}

void GameMessages::HandleRacingPlayerClientEvent(RakNet::BitStream* inStream, Entity* entity, const SystemAddress& sysAddr)
{
	// Alpha RacingPlayerClientEvent (1192, Serialize 0x00bdf5d0), sent to the car. The scripts put the car or something
	// else in playerID, so the sender is taken from the connection instead.
	uint32_t clientEventType = 0;
	LWOOBJID objectID = LWOOBJID_EMPTY;
	LWOOBJID playerID = LWOOBJID_EMPTY;

	if (!inStream->Read(clientEventType)) return;
	if (!inStream->Read(objectID)) return;
	if (!inStream->Read(playerID)) return;

	auto* player = Player::GetPlayer(sysAddr);
	if (player == nullptr) return;

	for (auto* racingController : EntityManager::Instance()->GetEntitiesByComponent(COMPONENT_TYPE_RACING_CONTROL))
	{
		auto* racingControlComponent = racingController->GetComponent<RacingControlComponent>();

		if (racingControlComponent != nullptr) racingControlComponent->OnRacingPlayerClientEvent(player, entity, clientEventType, objectID);
	}
}

void GameMessages::SendVehicleUnlockInput(LWOOBJID objectId, bool bLockWheels, const SystemAddress& sysAddr)
{
	CBITSTREAM;
	CMSGHEADER;

	bitStream.Write(objectId);
	bitStream.Write(GAME_MSG::GAME_MSG_VEHICLE_UNLOCK_INPUT);

	bitStream.Write(bLockWheels);

	if (sysAddr == UNASSIGNED_SYSTEM_ADDRESS) SEND_PACKET_BROADCAST;
	SEND_PACKET;
}


void GameMessages::SendVehicleSetWheelLockState(LWOOBJID objectId, bool bExtraFriction, bool bLocked, const SystemAddress& sysAddr)
{
	CBITSTREAM;
	CMSGHEADER;

	bitStream.Write(objectId);
	bitStream.Write(GAME_MSG::GAME_MSG_VEHICLE_SET_WHEEL_LOCK_STATE);

	bitStream.Write(bExtraFriction);
	bitStream.Write(bLocked);

	if (sysAddr == UNASSIGNED_SYSTEM_ADDRESS) SEND_PACKET_BROADCAST;
	SEND_PACKET;
}


void GameMessages::SendRacingSetPlayerResetInfo(LWOOBJID objectId, int32_t currentLap, uint32_t furthestResetPlane, LWOOBJID playerID, NiPoint3 respawnPos, uint32_t upcomingPlane, const SystemAddress& sysAddr)
{
	CBITSTREAM;
	CMSGHEADER;

	bitStream.Write(objectId);
	bitStream.Write(GAME_MSG::GAME_MSG_RACING_SET_PLAYER_RESET_INFO);

	bitStream.Write(currentLap);
	bitStream.Write(furthestResetPlane);
	bitStream.Write(playerID);
	bitStream.Write(respawnPos);
	bitStream.Write(upcomingPlane);

	if (sysAddr == UNASSIGNED_SYSTEM_ADDRESS) SEND_PACKET_BROADCAST;
	SEND_PACKET;
}


void GameMessages::SendRacingResetPlayerToLastReset(LWOOBJID objectId, LWOOBJID playerID, const SystemAddress& sysAddr)
{
	CBITSTREAM;
	CMSGHEADER;

	bitStream.Write(objectId);
	bitStream.Write(GAME_MSG::GAME_MSG_RACING_RESET_PLAYER_TO_LAST_RESET);

	bitStream.Write(playerID);

	if (sysAddr == UNASSIGNED_SYSTEM_ADDRESS) SEND_PACKET_BROADCAST;
	SEND_PACKET;
}


void GameMessages::SendNotifyRacingClient(LWOOBJID objectId, int32_t eventType, int32_t param1, LWOOBJID paramObj, std::u16string paramStr, LWOOBJID singleClient, const SystemAddress& sysAddr) 
{
	CBITSTREAM;
	CMSGHEADER;

	bitStream.Write(objectId);
        bitStream.Write(GAME_MSG::END);

	bitStream.Write(eventType != 0);
	if (eventType != 0) bitStream.Write(eventType);

	bitStream.Write(param1);

	bitStream.Write(paramObj);

	bitStream.Write(static_cast<uint32_t>(paramStr.size()));
	for (auto character : paramStr)
	{
		bitStream.Write(character);
	}

	bitStream.Write(singleClient);

	if (sysAddr == UNASSIGNED_SYSTEM_ADDRESS) SEND_PACKET_BROADCAST;
	SEND_PACKET;
}


void GameMessages::SendActivityEnter(LWOOBJID objectId, const SystemAddress& sysAddr) 
{
	CBITSTREAM;
	CMSGHEADER;

	bitStream.Write(objectId);
	bitStream.Write(GAME_MSG::GAME_MSG_ACTIVITY_ENTER);

	if (sysAddr == UNASSIGNED_SYSTEM_ADDRESS) SEND_PACKET_BROADCAST;
	SEND_PACKET;
}


void GameMessages::SendActivityStart(LWOOBJID objectId, const SystemAddress& sysAddr) 
{
	CBITSTREAM;
	CMSGHEADER;

	bitStream.Write(objectId);
	bitStream.Write(GAME_MSG::GAME_MSG_ACTIVITY_START);

	if (sysAddr == UNASSIGNED_SYSTEM_ADDRESS) SEND_PACKET_BROADCAST;
	SEND_PACKET;
}


void GameMessages::SendActivityExit(LWOOBJID objectId, const SystemAddress& sysAddr) 
{
	CBITSTREAM;
	CMSGHEADER;

	bitStream.Write(objectId);
	bitStream.Write(GAME_MSG::GAME_MSG_ACTIVITY_EXIT);

	if (sysAddr == UNASSIGNED_SYSTEM_ADDRESS) SEND_PACKET_BROADCAST;
	SEND_PACKET;
}


void GameMessages::SendActivityStop(LWOOBJID objectId, bool bExit, bool bUserCancel, const SystemAddress& sysAddr) 
{
	CBITSTREAM;
	CMSGHEADER;

	bitStream.Write(objectId);
	bitStream.Write(GAME_MSG::GAME_MSG_ACTIVITY_STOP);

	bitStream.Write(bExit);
	bitStream.Write(bUserCancel);

	if (sysAddr == UNASSIGNED_SYSTEM_ADDRESS) SEND_PACKET_BROADCAST;
	SEND_PACKET;
}


void GameMessages::SendVehicleAddPassiveBoostAction(LWOOBJID objectId, const SystemAddress& sysAddr)
{
	CBITSTREAM;
	CMSGHEADER;

	bitStream.Write(objectId);
        bitStream.Write(GAME_MSG::END);

	if (sysAddr == UNASSIGNED_SYSTEM_ADDRESS) SEND_PACKET_BROADCAST;
	SEND_PACKET;
}


void GameMessages::SendVehicleRemovePassiveBoostAction(LWOOBJID objectId, const SystemAddress& sysAddr)
{
	CBITSTREAM;
	CMSGHEADER;

	bitStream.Write(objectId);
        bitStream.Write(GAME_MSG::END);

	if (sysAddr == UNASSIGNED_SYSTEM_ADDRESS) SEND_PACKET_BROADCAST;
	SEND_PACKET;
}


void GameMessages::SendVehicleNotifyFinishedRace(LWOOBJID objectId, const SystemAddress& sysAddr) 
{
	CBITSTREAM;
	CMSGHEADER;

	bitStream.Write(objectId);
        bitStream.Write(GAME_MSG::END);

	if (sysAddr == UNASSIGNED_SYSTEM_ADDRESS) SEND_PACKET_BROADCAST;
	SEND_PACKET;
}

void GameMessages::SendAddBuff(LWOOBJID& objectID, const LWOOBJID& casterID, uint32_t buffID, uint32_t msDuration,
                               bool addImmunity, bool cancelOnDamaged, bool cancelOnDeath, bool cancelOnLogout,
                               bool cancelOnRemoveBuff, bool cancelOnUi, bool cancelOnUnequip, bool cancelOnZone,
                               const SystemAddress& sysAddr) {
	CBITSTREAM;
	CMSGHEADER;

	bitStream.Write(objectID);
	bitStream.Write(GAME_MSG::GAME_MSG_ADD_STATUS_EFFECT); //guess

	bitStream.Write(false); // Added by teammate
	bitStream.Write(false); // Apply on teammates
	bitStream.Write(false); // Cancel on damage absorb ran out
	bitStream.Write(cancelOnDamaged);
	bitStream.Write(cancelOnDeath);
	bitStream.Write(cancelOnLogout);
	bitStream.Write(false); // Cancel on move
	bitStream.Write(cancelOnRemoveBuff);

	bitStream.Write(cancelOnUi);
	bitStream.Write(cancelOnUnequip);
	bitStream.Write(cancelOnZone);
	bitStream.Write(false); // Ignore immunities
	bitStream.Write(addImmunity);
	bitStream.Write(false); // Use ref count

	bitStream.Write(buffID);
	bitStream.Write(msDuration);

	bitStream.Write(casterID);
	bitStream.Write(casterID);

	if (sysAddr == UNASSIGNED_SYSTEM_ADDRESS) SEND_PACKET_BROADCAST;
	SEND_PACKET;
}


// NT

void GameMessages::HandleRequestMoveItemBetweenInventoryTypes(RakNet::BitStream* inStream, Entity* entity, const SystemAddress& sysAddr)
{
	bool bAllowPartial;
	int32_t destSlot = -1;
	int32_t iStackCount = 1;
	eInventoryType invTypeDst = ITEMS;
	eInventoryType invTypeSrc = ITEMS;
	LWOOBJID itemID = LWOOBJID_EMPTY;
	bool showFlyingLoot;
	LWOOBJID subkey = LWOOBJID_EMPTY;
	LOT itemLOT = 0;

	bAllowPartial = ReadBit(inStream);
	if (ReadBit(inStream)) inStream->Read(destSlot);
	if (ReadBit(inStream)) inStream->Read(iStackCount);
	if (ReadBit(inStream)) inStream->Read(invTypeDst);
	if (ReadBit(inStream)) inStream->Read(invTypeSrc);
	if (ReadBit(inStream)) inStream->Read(itemID);
	showFlyingLoot = ReadBit(inStream);
	if (ReadBit(inStream)) inStream->Read(subkey);
	if (ReadBit(inStream)) inStream->Read(itemLOT);

	if (invTypeDst == invTypeSrc)
	{
		return;
	}

	auto* inventoryComponent = entity->GetComponent<InventoryComponent>();

	if (inventoryComponent != nullptr)
	{
		if (itemID != LWOOBJID_EMPTY)
		{
			auto* item = inventoryComponent->FindItemById(itemID);

			if (item == nullptr)
			{
				return;
			}

			if (inventoryComponent->IsPet(item->GetSubKey()) || !item->GetConfig().empty())
			{
				return;
			}

			inventoryComponent->MoveItemToInventory(item, invTypeDst, iStackCount, showFlyingLoot, false, false, destSlot);
		}
	}
}


void GameMessages::SendShowActivityCountdown(LWOOBJID objectId, bool bPlayAdditionalSound, bool bPlayCountdownSound, std::u16string sndName, int32_t stateToPlaySoundOn, const SystemAddress& sysAddr) 
{
	CBITSTREAM;
	CMSGHEADER;

	bitStream.Write(objectId);
	bitStream.Write(GAME_MSG::GAME_MSG_SHOW_ACTIVITY_COUNTDOWN);

	bitStream.Write(bPlayAdditionalSound);

	bitStream.Write(bPlayCountdownSound);

	bitStream.Write(static_cast<uint32_t>(sndName.size()));
	for (auto character : sndName)
	{
		bitStream.Write(character);
	}

	bitStream.Write(stateToPlaySoundOn);

	if (sysAddr == UNASSIGNED_SYSTEM_ADDRESS) SEND_PACKET_BROADCAST;
	SEND_PACKET;
}


//-----------------------------------------------------------------------------------------------------------------------------------------------
//------------------------------------------------------------------- Handlers ------------------------------------------------------------------
//-----------------------------------------------------------------------------------------------------------------------------------------------

void GameMessages::HandleToggleGhostReferenceOverride(RakNet::BitStream* inStream, Entity* entity, const SystemAddress& sysAddr) 
{
	bool bOverride = false;

	inStream->Read(bOverride);

	auto* player = Player::GetPlayer(sysAddr);

	if (player != nullptr)
	{
		player->SetGhostOverride(bOverride);
		
		EntityManager::Instance()->UpdateGhosting(player);
	}
}


void GameMessages::HandleSetGhostReferencePosition(RakNet::BitStream* inStream, Entity* entity, const SystemAddress& sysAddr) 
{
	NiPoint3 position;

	inStream->Read(position);

	auto* player = Player::GetPlayer(sysAddr);

	if (player != nullptr)
	{
		player->SetGhostOverridePoint(position);

		EntityManager::Instance()->UpdateGhosting(player);
	}
}


// Faction gear lists a faction token cost, but the alpha client has no UI that shows alt currencies (no gfx reads
// altCurrencyCost/altCurrencyIcon) and nothing in the alpha data awards the tokens. Vendors charge coins only.
static constexpr bool kVendorAltCurrency = false;

void GameMessages::HandleBuyFromVendor(RakNet::BitStream* inStream, Entity* entity, const SystemAddress& sysAddr) {
	bool bConfirmed{}; // this doesnt even do anything, thanks ND!
	int count = 1;
	LOT item = LOT_NULL;

	// Alpha BuyFromVendor (323, Serialize 0x00ada2a0): confirmed bit, u32 count, u64 item (the vendor list key,
	// which is the LOT; see SendVendorStatusUpdate). No default flags.
	inStream->Read(bConfirmed);
	inStream->Read(count);
	uint64_t itemKey = 0;
	inStream->Read(itemKey);
	item = static_cast<LOT>(itemKey);
	if (count <= 0) count = 1;

	User* user = UserManager::Instance()->GetUser(sysAddr);
	if (!user) return;
	Entity* player = EntityManager::Instance()->GetEntity(user->GetLoggedInChar());
	if (!player) return;

	auto* propertyVendorComponent = static_cast<PropertyVendorComponent*>(entity->GetComponent(COMPONENT_TYPE_PROPERTY_VENDOR));

	if (propertyVendorComponent != nullptr)
	{
		propertyVendorComponent->OnBuyFromVendor(player, bConfirmed, item, count);

		return;
	}

	VendorComponent* vend = static_cast<VendorComponent*>(entity->GetComponent(COMPONENT_TYPE_VENDOR));
	if (!vend) return;

	// The client names the item, so it has to be on this vendor's list.
	if (vend->GetInventory().find(item) == vend->GetInventory().end())
	{
		Game::logger->Log("GameMessages", "BuyFromVendor refused: vendor LOT %i does not sell LOT %i\n", entity->GetLOT(), item);
		return;
	}

	// Free items would otherwise let one message create any number of stacks.
	count = std::min(count, 999);

	InventoryComponent* inv = static_cast<InventoryComponent*>(player->GetComponent(COMPONENT_TYPE_INVENTORY));
	if (!inv) return;

	CDComponentsRegistryTable* compRegistryTable = CDClientManager::Instance()->GetTable<CDComponentsRegistryTable>("ComponentsRegistry");
	CDItemComponentTable* itemComponentTable = CDClientManager::Instance()->GetTable<CDItemComponentTable>("ItemComponent");

	int itemCompID = compRegistryTable->GetByIDAndType(item, COMPONENT_TYPE_ITEM);
	CDItemComponent itemComp = itemComponentTable->GetItemComponentByID(itemCompID);

	Character* character = player->GetCharacter();
	if (!character) return;

	{
		float buyScalar = vend->GetBuyScalar();

		// In 64 bits: the count comes from the client, and a 32 bit cost could wrap around to almost nothing.
		const auto coinCost = static_cast<int64_t>(std::floor(static_cast<double>(itemComp.baseValue * buyScalar) * count));

		Game::logger->Log("GameMessages", "BuyFromVendor: LOT %i x%i from vendor %i (coins %lld, have %llu, currency LOT %i x%i)\n", item, count, entity->GetLOT(), static_cast<long long>(coinCost), static_cast<unsigned long long>(character->GetCoins()), itemComp.currencyLOT, itemComp.altCurrencyCost);

		if (coinCost < 0 || character->GetCoins() < coinCost)
		{
			Game::logger->Log("GameMessages", "BuyFromVendor refused: not enough coins\n");
			return;
		}

		if (kVendorAltCurrency && Inventory::IsValidItem(itemComp.currencyLOT))
		{
			const uint32_t altCurrencyCost = std::floor(itemComp.altCurrencyCost * buyScalar) * count;

			if (inv->GetLotCount(itemComp.currencyLOT) < altCurrencyCost)
			{
				Game::logger->Log("GameMessages", "BuyFromVendor refused: need %u of LOT %i, have %u\n", altCurrencyCost, itemComp.currencyLOT, inv->GetLotCount(itemComp.currencyLOT));
				return;
			}

			inv->RemoveItem(itemComp.currencyLOT, altCurrencyCost);
		}

		character->SetCoins(character->GetCoins() - (coinCost), LOOT_SOURCE_VENDOR);
		inv->AddItem(item, count);
	}

	GameMessages::SendVendorTransactionResult(entity, sysAddr);
}

void GameMessages::HandleSellToVendor(RakNet::BitStream* inStream, Entity* entity, const SystemAddress& sysAddr) {
	int count = 1;
	LWOOBJID iObjID = LWOOBJID_EMPTY;

	// Alpha SellToVendor (324, Serialize 0x00ada930): u32 count, u64 item object id. No default flags.
	inStream->Read(count);
	inStream->Read(iObjID);
	if (count <= 0) count = 1;

	User* user = UserManager::Instance()->GetUser(sysAddr);
	if (!user) return;
	Entity* player = EntityManager::Instance()->GetEntity(user->GetLoggedInChar());
	if (!player) return;
	Character* character = player->GetCharacter();
	if (!character) return;
	InventoryComponent* inv = static_cast<InventoryComponent*>(player->GetComponent(COMPONENT_TYPE_INVENTORY));
	if (!inv) return;

	VendorComponent* vend = static_cast<VendorComponent*>(entity->GetComponent(COMPONENT_TYPE_VENDOR));
	if (!vend) return;

	Item* item = inv->FindItemById(iObjID);
	if (!item) return;

	// Something already sold would pay out again, and so would more than the stack holds.
	if (IsInBuyback(item)) return;
	count = std::min(count, static_cast<int>(item->GetCount()));

	CDComponentsRegistryTable* compRegistryTable = CDClientManager::Instance()->GetTable<CDComponentsRegistryTable>("ComponentsRegistry");
	CDItemComponentTable* itemComponentTable = CDClientManager::Instance()->GetTable<CDItemComponentTable>("ItemComponent");

	int itemCompID = compRegistryTable->GetByIDAndType(item->GetLot(), COMPONENT_TYPE_ITEM);
	CDItemComponent itemComp = itemComponentTable->GetItemComponentByID(itemCompID);

	// Items with a base value of 0 or max int are special items that should not be sold if they're not sub items
	if (itemComp.baseValue == 0 || itemComp.baseValue == UINT_MAX) return;

	float sellScalar = vend->GetSellScalar();
	if (kVendorAltCurrency && Inventory::IsValidItem(itemComp.currencyLOT))
	{
		const auto altCurrency = (itemComp.altCurrencyCost * sellScalar) * count;
		inv->AddItem(itemComp.currencyLOT, std::floor(altCurrency)); // Return alt currencies like faction tokens.
	}

	//inv->RemoveItem(count, -1, iObjID);
	inv->MoveItemToInventory(item, VENDOR_BUYBACK, count, true, false, true);
	character->SetCoins(std::floor(character->GetCoins() + ((itemComp.baseValue * sellScalar)*count)), LOOT_SOURCE_VENDOR);
	//EntityManager::Instance()->SerializeEntity(player); // so inventory updates
	GameMessages::SendVendorTransactionResult(entity, sysAddr);
}

void GameMessages::HandleBuybackFromVendor(RakNet::BitStream* inStream, Entity* entity, const SystemAddress& sysAddr) {
	bool confirmed = false;
	bool countIsDefault{};
	int count = 1;
	LWOOBJID iObjID = LWOOBJID_EMPTY;

	inStream->Read(confirmed);
	inStream->Read(countIsDefault);
	if (countIsDefault) inStream->Read(count);
	inStream->Read(iObjID);

	//if (!confirmed) return; they always built in this confirmed garbage... but never used it?

	User* user = UserManager::Instance()->GetUser(sysAddr);
	if (!user) return;
	Entity* player = EntityManager::Instance()->GetEntity(user->GetLoggedInChar());
	if (!player) return;
	Character* character = player->GetCharacter();
	if (!character) return;
	InventoryComponent* inv = static_cast<InventoryComponent*>(player->GetComponent(COMPONENT_TYPE_INVENTORY));
	if (!inv) return;

	VendorComponent* vend = static_cast<VendorComponent*>(entity->GetComponent(COMPONENT_TYPE_VENDOR));
	if (!vend) return;

	Item* item = inv->FindItemById(iObjID);
	if (!item) return;

	// A negative or too large count would give a wrong (even free) price.
	if (count <= 0 || static_cast<uint32_t>(count) > item->GetCount() || !IsInBuyback(item)) return;

	CDComponentsRegistryTable* compRegistryTable = CDClientManager::Instance()->GetTable<CDComponentsRegistryTable>("ComponentsRegistry");
	CDItemComponentTable* itemComponentTable = CDClientManager::Instance()->GetTable<CDItemComponentTable>("ItemComponent");

	int itemCompID = compRegistryTable->GetByIDAndType(item->GetLot(), COMPONENT_TYPE_ITEM);
	CDItemComponent itemComp = itemComponentTable->GetItemComponentByID(itemCompID);

	float sellScalar = vend->GetSellScalar();

	const auto cost = static_cast<int64_t>(std::floor(static_cast<double>(itemComp.baseValue * sellScalar) * count));

	if (cost < 0 || character->GetCoins() < cost)
	{
		return;
	}

	if (kVendorAltCurrency && Inventory::IsValidItem(itemComp.currencyLOT))
	{
		const uint32_t altCurrencyCost = std::floor(itemComp.altCurrencyCost * sellScalar) * count;

		if (inv->GetLotCount(itemComp.currencyLOT) < altCurrencyCost)
		{
			return;
		}

		inv->RemoveItem(itemComp.currencyLOT, altCurrencyCost);
	}

	//inv->RemoveItem(count, -1, iObjID);
	inv->MoveItemToInventory(item, Inventory::FindInventoryTypeForLot(item->GetLot()), count, true, false);
	character->SetCoins(character->GetCoins() - cost, LOOT_SOURCE_VENDOR);
	//EntityManager::Instance()->SerializeEntity(player); // so inventory updates
	GameMessages::SendVendorTransactionResult(entity, sysAddr);
}

void GameMessages::HandleParseChatMessage(RakNet::BitStream* inStream, Entity* entity, const SystemAddress& sysAddr) {
	std::u16string wsString;
	int iClientState;
	inStream->Read(iClientState);

	uint32_t wsStringLength{};
	inStream->Read(wsStringLength);
	for (uint32_t i = 0; i < wsStringLength; ++i) {
		uint16_t character;
		if (!inStream->Read(character)) break;
		wsString.push_back(character);
	}

	Game::logger->Log("HandleParseChatMessage", GeneralUtils::UTF16ToWTF8(wsString));

	if (!wsString.empty() && wsString[0] == L'/') {
		SlashCommandHandler::HandleChatCommand(wsString, entity, sysAddr);
	}
}

void GameMessages::HandleFireEventServerSide(RakNet::BitStream* inStream, Entity* entity, const SystemAddress& sysAddr) {
	uint32_t argsLength{};
	std::u16string args{};
	bool param1IsDefault{};
	int param1 = -1;
	bool param2IsDefault{};
	int param2 = -1;
	bool param3IsDefault{};
	int param3 = -1;
	LWOOBJID senderID{};

	inStream->Read(argsLength);
	for (uint32_t i = 0; i < argsLength; ++i) {
		uint16_t character;
		if (!inStream->Read(character)) break;
		args.push_back(character);
	}
	// Alpha FireEventServerSide (701, Deser 0x00b5aa50): wstring args, then three u32 params and the
	// sender, all always present (no 1.10.64 default flags).
	inStream->Read(param1);
	inStream->Read(param2);
	inStream->Read(param3);
	inStream->Read(senderID);

	auto* sender = EntityManager::Instance()->GetEntity(senderID);
	auto* player = Player::GetPlayer(sysAddr);

	if (!player) {
		return;
	}

	// Scripts treat the sender as the one acting, so another player can't be named here.
	if (sender != nullptr && sender->IsPlayer()) sender = player;

	if (args == u"toggleMail") {
		AMFFalseValue* value = new AMFFalseValue();

		AMFArrayValue args;
		args.InsertValue("visible", value);
		GameMessages::SendUIMessageServerToSingleClient(entity, sysAddr, "ToggleMail", &args);
		delete value;
	}

	// This should probably get it's own "ServerEvents" system or something at some point
	if (args == u"ZonePlayer") {
		// Should probably check to make sure they're using a launcher at some point before someone makes a hack that lets you testmap

		LWOCLONEID cloneId = 0;
		LWOMAPID mapId = 0;
		
		auto* rocketPad = entity->GetComponent<RocketLaunchpadControlComponent>();

		if (rocketPad == nullptr) return;

		cloneId = rocketPad->GetSelectedCloneId(player->GetObjectID());

		// Alpha: the client builds this with param2/param3 left at their -1 defaults (0x00b5ad70) and param1 = the
		// param the server put in FireEventClientSide("RocketEquipped"). Use the zone chosen when the launch started.
		mapId = rocketPad->GetSelectedMapId(player->GetObjectID());

		if (mapId == 0)
		{
			mapId = rocketPad->GetTargetZone();
		}

		if (mapId == 0)
		{
			mapId = dZoneManager::Instance()->GetZoneID().GetMapID(); // Fallback to sending the player back to the same zone.
		}

		// The alpha launchpad (onTimerDone 0x00d43570) leaves the sender empty, so log the player instead.
		Game::logger->Log("FireEventServerSide", "Player %llu has requested zone transfer to (%i, %i).\n", player->GetObjectID(), (int) mapId, (int) cloneId);
		
		if (mapId <= 0) {
			return;
		}

		const auto transferPlayerID = player->GetObjectID();

		ZoneInstanceManager::Instance()->RequestZoneTransfer(Game::server, mapId, cloneId, false, [transferPlayerID](bool mythranShift, uint32_t zoneID, uint32_t zoneInstance, uint32_t zoneClone, std::string serverIP, uint16_t serverPort) {
			// The player can be gone by the time the master answers.
			auto* player = EntityManager::Instance()->GetEntity(transferPlayerID);
			auto* character = player != nullptr ? player->GetCharacter() : nullptr;
			if (character == nullptr) return;

			const auto sysAddr = player->GetSystemAddress();

			Game::logger->Log("UserManager", "Transferring %s to Zone %i (Instance %i | Clone %i | Mythran Shift: %s) with IP %s and Port %i\n", character->GetName().c_str(), zoneID, zoneInstance, zoneClone, mythranShift == true ? "true" : "false", serverIP.c_str(), serverPort);
			
			if (character) {
				character->SetZoneID(zoneID);
				character->SetZoneInstance(zoneInstance);
				character->SetZoneClone(zoneClone);
			}

			// 2D ambient sounds from zone triggers otherwise keep playing in the next world.
			GameMessages::StopAll2DAmbientSounds(player);

			UserManager::Instance()->TransferToWorld(sysAddr, zoneID, zoneInstance, serverIP, serverPort, mythranShift);
			return;
		});
	}

	// Alpha client scripts may leave senderID empty (see the launchpad above); the player who sent it is the sender.
	if (sender == nullptr) sender = player;

    entity->OnFireEventServerSide(sender, GeneralUtils::UTF16ToWTF8(args), param1, param2, param3);
}

void GameMessages::HandleRequestPlatformResync(RakNet::BitStream* inStream, Entity* entity, const SystemAddress& sysAddr) {
	// Alpha: LWOPlatformComponent initializes +0x112 (first-resync-pending) to 1 and sends RequestPlatformResync (693)
	// on PhysicsComponentReady (0x00d078c0 case 0x16e) and after long frames (0x00d08b10). LWOPlatformComponent::Run
	// stays gated off in FUN_00d091d0 until PlatformResync (694) clears +0x112, so we must reply with the live state.
	(void)inStream;
	SendAlphaPlatformResync(entity, sysAddr);
}

void GameMessages::HandleRebuildCancel(RakNet::BitStream* inStream, Entity* entity, const SystemAddress& sysAddr) {
	bool bEarlyRelease = false;
	LWOOBJID userID = LWOOBJID_EMPTY;

	inStream->Read(bEarlyRelease);
	inStream->Read(userID);

	RebuildComponent* rebComp = static_cast<RebuildComponent*>(entity->GetComponent(COMPONENT_TYPE_REBUILD));
	if (!rebComp) return;

	// Only the player who is building can stop the build.
	auto* player = Player::GetPlayer(sysAddr);
	auto* builder = rebComp->GetBuilder();
	if (player == nullptr || (builder != nullptr && builder != player)) return;

	rebComp->CancelRebuild(player, eFailReason::REASON_CANCELED_EARLY);
}

void GameMessages::HandleRequestUse(RakNet::BitStream* inStream, Entity* entity, const SystemAddress& sysAddr) {
	// Alpha RequestUse (312, Deserialize 0x00ad7250): LWOOBJID object, then one bit "secondary".
	// No 1.10.64 multi-interact fields.
	bool bIsMultiInteractUse = false;
	unsigned int multiInteractID = 0;
	int multiInteractType = 0;
	bool secondary = false;
	LWOOBJID objectID = LWOOBJID_EMPTY;

	inStream->Read(objectID);
	inStream->Read(secondary);

	Entity* interactedObject = EntityManager::Instance()->GetEntity(objectID);

	if (interactedObject == nullptr)
	{
		Game::logger->Log("GameMessages", "Object %llu tried to interact, but doesn't exist!\n", objectID);

		return;
	}
	
	Game::logger->Log("GameMessages", "RequestUse on %llu (LOT %i)\n", objectID, interactedObject->GetLOT());

	if (interactedObject->GetLOT() == 9524 && entity->GetCharacter() != nullptr)
	{
		entity->GetCharacter()->SetBuildMode(true);
	}
	
	// Progress "talk to"/interaction tasks before the object's use handler runs, so a mission whose target is this NPC
	// is already ready to turn in when the NPC builds its offers (e.g. 311 "Get Help!" from Wisp Lee completes at
	// Epsilon). Done afterwards, the NPC offered its own next mission (312) while the turn-in was still only "active".
	auto* useMissionComponent = static_cast<MissionComponent*>(entity->GetComponent(COMPONENT_TYPE_MISSION));
	if (useMissionComponent != nullptr) {
		useMissionComponent->Progress(MissionTaskType::MISSION_TASK_TYPE_MISSION_INTERACTION, interactedObject->GetLOT(), interactedObject->GetObjectID());
		// Not for pedestals: clicking one completed 381 "Secret Entrance". Those count when the right model is placed.
		if (interactedObject->GetComponent<ExhibitComponent>() == nullptr) {
			useMissionComponent->Progress(MissionTaskType::MISSION_TASK_TYPE_NON_MISSION_INTERACTION, interactedObject->GetLOT(), interactedObject->GetObjectID());
		}
	}

	if (bIsMultiInteractUse)
	{
		if (multiInteractType == 0)
		{
			auto* missionOfferComponent = static_cast<MissionOfferComponent*>(interactedObject->GetComponent(COMPONENT_TYPE_MISSION_OFFER));

			if (missionOfferComponent != nullptr)
			{
				missionOfferComponent->OfferMissions(entity, multiInteractID);
			}
		}
		else {
			interactedObject->OnUse(entity);
		}
	}
	else
	{
		interactedObject->OnUse(entity);
	}
}

void GameMessages::HandlePlayEmote(RakNet::BitStream* inStream, Entity* entity) {
	int emoteID;
	LWOOBJID targetID;

	inStream->Read(emoteID);
	inStream->Read(targetID);

	Game::logger->Log("GameMessages", "Emote (%i) (%llu)\n", emoteID, targetID);
	
	//TODO: If targetID != 0, and we have one of the "perform emote" missions, complete them.

	if (emoteID == 0) return;
	std::string sAnimationName = "deaded"; //Default name in case we fail to get the emote

	MissionComponent* mission = static_cast<MissionComponent*>(entity->GetComponent(COMPONENT_TYPE_MISSION));
	if (mission) {
		if (targetID != LWOOBJID_EMPTY) {
			mission->Progress(MissionTaskType::MISSION_TASK_TYPE_EMOTE, emoteID, targetID);
		} else {
			// The alpha emote button sends no target unless something is selected (Emote (356) (0) when saluting
			// Commander Beck), but emote tasks name the NPC to perform for (task 315: target LOT 6008). Count the
			// emote for every mission giver close by.
			const auto& origin = entity->GetPosition();
			for (auto* npc : EntityManager::Instance()->GetEntitiesByComponent(COMPONENT_TYPE_MISSION_OFFER)) {
				if (npc == nullptr || npc == entity) continue;
				if (Vector3::DistanceSquared(npc->GetPosition(), origin) > 15.0f * 15.0f) continue;
				mission->Progress(MissionTaskType::MISSION_TASK_TYPE_EMOTE, emoteID, npc->GetObjectID());
			}
		}
	}
	
	if (targetID != LWOOBJID_EMPTY)
	{
		auto* targetEntity = EntityManager::Instance()->GetEntity(targetID);

		Game::logger->Log("GameMessages", "Emote target found (%d)\n", targetEntity != nullptr);
		
		if (targetEntity != nullptr)
		{
			targetEntity->OnEmoteReceived(emoteID, entity);
		}
	}
	else
	{
		const auto scriptedEntities = EntityManager::Instance()->GetEntitiesByComponent(COMPONENT_TYPE_SCRIPT);

		const auto& referencePoint = entity->GetPosition();

		for (auto* scripted : scriptedEntities)
		{
			if (Vector3::DistanceSquared(scripted->GetPosition(), referencePoint) > 5.0f * 5.0f) continue;

			scripted->OnEmoteReceived(emoteID, entity);
		}
	}

	// Emotes.animationName (e.g. 356 -> "salute"); text-only emotes have none and play no animation.
	sAnimationName.clear();
	auto emoteQuery = CDClientDatabase::ExecuteQuery("SELECT animationName FROM Emotes WHERE id = " + std::to_string(emoteID));
	if (!emoteQuery.eof() && !emoteQuery.fieldIsNull(0)) sAnimationName = emoteQuery.getStringField(0);
	emoteQuery.finalize();

	if (!sAnimationName.empty()) GameMessages::SendPlayAnimation(entity, GeneralUtils::ASCIIToUTF16(sAnimationName));
}

void GameMessages::HandleModularBuildConvertModel(RakNet::BitStream* inStream, Entity* entity, const SystemAddress& sysAddr) {
	LWOOBJID modelID;

	inStream->Read(modelID);

	User* user = UserManager::Instance()->GetUser(sysAddr);
	if (!user) return;
	Entity* character = EntityManager::Instance()->GetEntity(user->GetLoggedInChar());
	if (!character) return;
	InventoryComponent* inv = static_cast<InventoryComponent*>(character->GetComponent(COMPONENT_TYPE_INVENTORY));
	if (!inv) return;

	auto* item = inv->FindItemById(modelID);

	if (item == nullptr || IsInBuyback(item))
	{
		return;
	}

	item->Disassemble(TEMP_MODELS);

	item->SetCount(item->GetCount() - 1, false, false);
}

void GameMessages::HandleSetFlag(RakNet::BitStream* inStream, Entity* entity) {
	bool bFlag{};
	int iFlagID{};

	inStream->Read(bFlag);
	inStream->Read(iFlagID);

	auto user = entity->GetParentUser();
	if (user) {
		auto character = user->GetLastUsedChar();
		if (!character) return;

		character->SetPlayerFlag(iFlagID, bFlag);

		// The alpha client keeps tooltip flags (minimap = 2) in a local mask and mirrors them as SetFlag with the same
		// id (LWOCharacterComponent::iSendMessage 0x00c62180, cases 409/410): GetTooltipFlag sends SetFlag(id, true)
		// when its mask bit is set, while SetTooltipFlag sends SetFlag(id, false) whatever the value (the client copies
		// the new message's default onto itself). So only a 'true' adds to the remembered mask, and nothing clears it.
		if (iFlagID >= 0 && iFlagID < 64) {
			Game::logger->Log("GameMessages", "SetFlag %i = %d from client (tooltip range)\n", iFlagID, bFlag);
			if (bFlag) character->SetTooltipFlag(iFlagID, true);
		}
	}
}

void GameMessages::HandleSetTooltipFlag(RakNet::BitStream* inStream, Entity* entity) {
	// Alpha SetTooltipFlag (410, Deserialize 0x00af61c0, verified): bit value, then u32 flag id. The client sets these
	// when a tooltip/help unlock fires (Help{iHelpID = 2} = minimap available) and only restores them from the
	// "tooltip_flags" save key at login, so the server has to remember them. The client normally handles 410 locally
	// and reports it through SetFlag (see HandleSetFlag); this covers it arriving over the wire too.
	bool bFlag{};
	uint32_t iFlagID{};

	inStream->Read(bFlag);
	inStream->Read(iFlagID);

	auto* character = entity->GetCharacter();
	if (character == nullptr) return;

	Game::logger->Log("GameMessages", "SetTooltipFlag %u = %d for %llu\n", iFlagID, bFlag, entity->GetObjectID());
	character->SetTooltipFlag(iFlagID, bFlag);
}

void GameMessages::HandleRespondToMission(RakNet::BitStream* inStream, Entity* entity, const SystemAddress& sysAddr) {
	// Alpha RespondToMission (220, Deserialize 0x00ac0b90): u32 missionID, u32 rewardItem. No player or
	// receiver ids: the player is the sender, and the message is addressed to either the player or the offerer.
	int missionID{};
	LOT reward = LOT_NULL;

	inStream->Read(missionID);
	inStream->Read(reward);
	if (reward == 0) reward = LOT_NULL;

	Entity* playerEntity = nullptr;
	if (auto* user = UserManager::Instance()->GetUser(sysAddr)) {
		if (auto* character = user->GetLastUsedChar()) {
			playerEntity = EntityManager::Instance()->GetEntity(character->GetObjectID());
		}
	}
	if (playerEntity == nullptr) playerEntity = entity;

	const LWOOBJID playerID = playerEntity->GetObjectID();
	const LWOOBJID receiverID = entity->GetObjectID();
	entity = playerEntity;

	MissionComponent* missionComponent = static_cast<MissionComponent*>(entity->GetComponent(COMPONENT_TYPE_MISSION));
	if (!missionComponent) {
		Game::logger->Log("GameMessages", "Unable to get mission component for entity %llu to handle RespondToMission\n", playerID);
		return;
	}

	// Alpha: clicking the check mark sends only RespondToMission (the cross sends MissionDialogueCancelled, 996);
	// there is no MissionDialogueOK step, so this message itself accepts or hands in the mission.
	Mission* mission = missionComponent->GetMission(missionID);
	if (mission == nullptr || (!mission->IsActive() && !mission->IsReadyToComplete())) {
		Game::logger->Log("GameMessages", "RespondToMission: accepting mission %i for %llu\n", missionID, playerID);
		missionComponent->AcceptMission(missionID);
		mission = missionComponent->GetMission(missionID);
		if (mission) mission->SetReward(reward);
		else {
			// Not acceptable yet (prerequisite still open). The alpha faction recruiter offers the next mission
			// (588-591) 0.3 s after 474 while its prerequisite (544/555/566/577) is completed by
			// NsGetFactionMissionServer 1.5 s later; dropping the accept left the client waiting with the player
			// hidden in the faction cinematic. The script accepts this once it has completed the prerequisite.
			Game::logger->Log("GameMessages", "RespondToMission: mission %i not acceptable yet for %llu, keeping it pending\n", missionID, playerID);
			entity->SetVar<int32_t>(u"pendingMissionAccept", missionID);
		}
	}
	else if (mission->IsReadyToComplete()) {
		Game::logger->Log("GameMessages", "RespondToMission: completing mission %i for %llu (reward %i)\n", missionID, playerID, reward);
		mission->SetReward(reward);
		// TEST: Bob's imagination cinematic (mission 173) runs ~12 s on the client; hold the player's update until
		// it is over to see whether that update is what moves the player to 0,0,0.
		if (missionID == 173) EntityManager::Instance()->HoldSerialization(playerID, 13.0f);
		missionComponent->CompleteMission(missionID);
	}
	else {
		mission->SetReward(reward);
	}

	Entity* offerer = EntityManager::Instance()->GetEntity(receiverID);

	// Alpha: the client addresses RespondToMission to the player, so the offering NPC's script (e.g. the faction
	// recruiter NsGetFactionMissionServer) would never run. Find the NPC from the mission's offer/target LOT.
	if (offerer == nullptr || offerer == playerEntity) {
		auto* respondedMission = missionComponent->GetMission(missionID);
		Entity* nearest = nullptr;
		float nearestDist = 0.0f;
		if (respondedMission != nullptr) {
			const auto& missionInfo = respondedMission->GetClientInfo();
			for (const int npcLot : { missionInfo.target_objectID, missionInfo.offer_objectID }) {
				if (npcLot <= 0) continue;
				for (auto* candidate : EntityManager::Instance()->GetEntitiesByLOT(npcLot)) {
					if (candidate == nullptr || candidate == playerEntity || CppScripts::GetEntityScripts(candidate).empty()) continue;
					const auto dist = NiPoint3::Distance(candidate->GetPosition(), playerEntity->GetPosition());
					if (nearest == nullptr || dist < nearestDist) { nearest = candidate; nearestDist = dist; }
				}
				if (nearest != nullptr) break;
			}
		}
		if (nearest != nullptr) offerer = nearest;
	}

	if (offerer == nullptr) {
		Game::logger->Log("GameMessages", "Unable to get receiver entity %llu for RespondToMission\n", receiverID);
		return;
	}

	for (CppScripts::Script* script : CppScripts::GetEntityScripts(offerer)) {
		script->OnRespondToMission(offerer, missionID, EntityManager::Instance()->GetEntity(playerID), reward);
	}
}

void GameMessages::HandleMissionDialogOK(RakNet::BitStream* inStream, Entity* entity, const SystemAddress& sysAddr) {
	bool bIsComplete{};
	MissionState iMissionState{};
	int missionID{};
	LWOOBJID responder{};

	// Alpha MissionDialogueOK (461, Deserialize 0x00b06ae0): bit, mission id, mission state, responder.
	inStream->Read(bIsComplete);
	// The state comes before the mission id on the wire (Serialize 0x00b06be0 writes +0x30 then +0x2c, and a
	// hand-in logged "mission 4, state 173" with the other order).
	inStream->Read(iMissionState);
	inStream->Read(missionID);
	inStream->Read(responder);
	// A player can only answer for themselves.
	auto* player = Player::GetPlayer(sysAddr);
	if (player == nullptr || player->GetObjectID() != responder) {
		Game::logger->Log("GameMessages", "MissionDialogueOK: responder %llu is not the sender\n", responder);
		return;
	}

	Game::logger->Log("GameMessages", "MissionDialogueOK: mission %i, state %i, complete %i, responder %llu, %u server script(s) on %llu\n", missionID, static_cast<int>(iMissionState), bIsComplete, responder, static_cast<uint32_t>(CppScripts::GetEntityScripts(entity).size()), entity->GetObjectID());
	for (CppScripts::Script* script : CppScripts::GetEntityScripts(entity)) {
		script->OnMissionDialogueOK(entity, player, missionID, iMissionState);
	}

	// Get the player's mission component
	MissionComponent* missionComponent = static_cast<MissionComponent*>(player->GetComponent(COMPONENT_TYPE_MISSION));
	if (!missionComponent) {
		Game::logger->Log("GameMessages", "Unable to get mission component for entity %llu to handle MissionDialogueOK\n", player->GetObjectID());
		return;
	}

	if (iMissionState == MissionState::MISSION_STATE_AVAILABLE || iMissionState == MissionState::MISSION_STATE_COMPLETE_AVAILABLE) {
		missionComponent->AcceptMission(missionID);
	}
	else if (iMissionState == MissionState::MISSION_STATE_READY_TO_COMPLETE || iMissionState == MissionState::MISSION_STATE_COMPLETE_READY_TO_COMPLETE) {
		// The state comes from the client. RespondToMission has normally completed the mission already.
		if (CanHandInMission(missionComponent->GetMission(missionID), entity)) {
			missionComponent->CompleteMission(missionID);
		}
	}
}

void GameMessages::HandleRequestLinkedMission(RakNet::BitStream* inStream, Entity* entity, const SystemAddress& sysAddr) {
	LWOOBJID playerId{};
	int missionId{};
	bool bMissionOffered{};

	// Alpha RequestLinkedMission (457, Deserialize 0x00b03320): bMissionOffered bit, missionID, playerID.
	inStream->Read(bMissionOffered);
	inStream->Read(missionId);
	inStream->Read(playerId);

	auto* player = Player::GetPlayer(sysAddr);
	if (player == nullptr || player->GetObjectID() != playerId) {
		Game::logger->Log("GameMessages", "RequestLinkedMission: player %llu is not the sender\n", playerId);
		return;
	}

	auto* missionOfferComponent = static_cast<MissionOfferComponent*>(entity->GetComponent(COMPONENT_TYPE_MISSION_OFFER));
	
	if (missionOfferComponent != nullptr)
	{
		missionOfferComponent->OfferMissions(player, 0);
	}
}

void GameMessages::HandleHasBeenCollected(RakNet::BitStream* inStream, Entity* entity, const SystemAddress& sysAddr) {
	LWOOBJID playerID = LWOOBJID_EMPTY;
	inStream->Read(playerID);

	Entity* player = Player::GetPlayer(sysAddr);
	if (!player || player->GetObjectID() != playerID || !entity || entity->GetCollectibleID() == 0) return;

	MissionComponent* missionComponent = static_cast<MissionComponent*>(player->GetComponent(COMPONENT_TYPE_MISSION));
	if (missionComponent) {
		missionComponent->Progress(MissionTaskType::MISSION_TASK_TYPE_ENVIRONMENT, entity->GetLOT(), entity->GetObjectID());

		// Alpha L_NS_FLAG_COLLECTIBLES.lua (LOT 6726): set flag 'flagNum' and, if mission 482 (Flag Explorer,
		// SCRIPT task, target 6726 x10) is active, progress it. CDClient task type is 1 (script), not 3.
		// The task is set to the number of flags held rather than +1, so a flag picked up again (they come back
		// on relog) doesn't count twice and ones taken before the mission still count.
		if (entity->GetLOT() == NsJonnyFlagMissionServer::FlagLOT) {
			auto* character = player->GetCharacter();
			const auto flagNum = entity->GetVarAs<int32_t>(u"flagNum");
			if (character != nullptr && flagNum > 0) character->SetPlayerFlag(flagNum, true);
			NsJonnyFlagMissionServer::SyncFlagMission(player);
		}
	}
}

void GameMessages::HandleNotifyServerLevelProcessingComplete(RakNet::BitStream* inStream, Entity* entity) {
	auto* character = static_cast<CharacterComponent*>(entity->GetComponent(COMPONENT_TYPE_CHARACTER));
	if (!character) return;
	
	//Update our character's level in memory:
	character->SetLevel(character->GetLevel() + 1);

	character->HandleLevelUp();

	auto* inventoryComponent = entity->GetComponent<InventoryComponent>();

	if (inventoryComponent != nullptr) {
		auto* inventory = inventoryComponent->GetInventory(ITEMS);

		if (inventory != nullptr && Game::config->GetValue("disable_extra_backpack") != "1") {
			inventory->SetSize(inventory->GetSize() + 2);
		}
	}

	//Play the level up effect:
	GameMessages::SendPlayFXEffect(entity, 7074, u"create", "7074", LWOOBJID_EMPTY, 1.0f, 1.0f, true);

	//Send a notification in chat:
	std::stringstream wss;
	wss << "level=1:";
	wss << character->GetLevel();
	wss << "\n";
	wss << "name=0:";
	wss << character->GetName();

	std::u16string attrs = GeneralUtils::ASCIIToUTF16(wss.str());
	std::u16string wsText = u"UI_LEVEL_PROGRESSION_LEVELUP_MESSAGE";

	GameMessages::SendBroadcastTextToChatbox(entity, UNASSIGNED_SYSTEM_ADDRESS, attrs, wsText);
}

void GameMessages::HandlePickupCurrency(RakNet::BitStream* inStream, Entity* entity) {
	unsigned int currency = 0;
	inStream->Read(currency);
	
	if (currency == 0) return;

	auto* ch = entity->GetCharacter();
	if (ch != nullptr && entity->CanPickupCoins(currency)) {
		ch->SetCoins(ch->GetCoins() + currency, LOOT_SOURCE_PICKUP);
	}
}

void GameMessages::HandleRequestDie(RakNet::BitStream* inStream, Entity* entity) {
	LWOOBJID killerID;
	LWOOBJID lootOwnerID;
	bool bDieAccepted = false;
	eKillType killType;
	std::u16string deathType;
	float directionRelative_AngleY;
	float directionRelative_AngleXZ;
	float directionRelative_Force;
	bool bClientDeath = false;
	bool bSpawnLoot = true;
	float coinSpawnTime = -1.0f;

	inStream->Read(bClientDeath);
	inStream->Read(bDieAccepted);
	inStream->Read(bSpawnLoot);
	
	bool coinSpawnTimeIsDefault{};
	inStream->Read(coinSpawnTimeIsDefault);
	if (coinSpawnTimeIsDefault != 0) inStream->Read(coinSpawnTime);

	/*uint32_t deathTypeLength = deathType.size();
	inStream->Read(deathTypeLength);
	for (uint32_t k = 0; k < deathTypeLength; k++) {
		inStream->Read(static_cast<uint16_t>(deathType[k]));
	}*/

	inStream->Read(directionRelative_AngleXZ);
	inStream->Read(directionRelative_AngleY);
	inStream->Read(directionRelative_Force);

	bool killTypeIsDefault{};
	inStream->Read(killTypeIsDefault);
	if (killTypeIsDefault != 0) inStream->Read(killType);

	inStream->Read(lootOwnerID);
	inStream->Read(killerID);
}

void GameMessages::HandleEquipItem(RakNet::BitStream* inStream, Entity* entity) {
	// Alpha EquipInventory (203, Serialize 0x00abbaa0): only the item's u64 object id.
	LWOOBJID objectID;
	inStream->Read(objectID);

	InventoryComponent* inv = static_cast<InventoryComponent*>(entity->GetComponent(COMPONENT_TYPE_INVENTORY));
	if (!inv) return;

	Item* item = inv->FindItemById(objectID);
	if (!item) return;

	// Equipping a model from the Models bag while on your own claimed property enters Property Edit Mode
	// (PropertyEditorBegin, 658). The equipped model is then attached to the player (AttachItem), which is how
	// LWOPropertyEditorComponent::onAttachItem learns which model is being carried (+0x70).
	// Do NOT send PlacePropertyModel here: the client's onPlacePropertyModel (0x00d269a0) is the "commit placement"
	// step. It ignores the payload, sets its placement-pending flag (+0xf2) and sends CreateModelFromClient with the
	// carried model id. Sent before the attach, that was model 0, the server failed it without a response, and the
	// pending flag stayed set, so every later click was ignored. The client asks for it with a click instead
	// (see HandlePlacePropertyModel).
	// Rockets (LOT 6416) and other vehicles also live in the Models bag; equipping one must not enter edit mode.
	auto* propertyManager = PropertyManagementComponent::Instance();
	const auto itemType = static_cast<eItemType>(item->GetInfo().itemType);
	const bool isPropertyModel = item->GetInventory() != nullptr && item->GetInventory()->GetType() == eInventoryType::MODELS
		&& item->GetLot() != 6416 && itemType != ITEM_TYPE_VEHICLE;
	if (isPropertyModel && propertyManager != nullptr && propertyManager->GetOwnerId() == entity->GetObjectID()) {
		propertyManager->BeginPropertyEdit(entity); // also puts the Thinking Hat on (its skill places the model)

		item->Equip();
		EntityManager::Instance()->SerializeEntity(entity);
		return;
	}

	// Putting on a Thinking Hat on your own property also enters edit mode (HandleUnequipItem ends it again).
	// Build mode has to be on before the equip: InventoryComponent::EquipItem refuses hat 6086 outside it.
	if (ModularBuildComponent::IsThinkingHat(item->GetLot()) && propertyManager != nullptr && propertyManager->GetOwnerId() == entity->GetObjectID()) {
		propertyManager->BeginPropertyEdit(entity);

		if (!item->IsEquipped()) item->Equip(); // BeginPropertyEdit may have picked another owned hat
		EntityManager::Instance()->SerializeEntity(entity);
		return;
	}

	/*if (item->GetLot() == 6416) { // if it's a rocket
		std::vector<Entity*> rocketPads = EntityManager::Instance()->GetEntitiesByComponent(COMPONENT_TYPE_ROCKET_LAUNCH);
		for (Entity* rocketPad : rocketPads) {
			RocketLaunchpadControlComponent* rocketComp = static_cast<RocketLaunchpadControlComponent*>(rocketPad->GetComponent(COMPONENT_TYPE_ROCKET_LAUNCH));
			if (rocketComp) {
				rocketComp->RocketEquip(entity, objectID);
			}
		}
	}
	else*/ {
		item->Equip();
		
		EntityManager::Instance()->SerializeEntity(entity);
	}
}

// A built model (LOT 6662 "FreeBuild Model") handed to a showcase NPC (LWOShowcaseModelHandlerComponent, e.g. NS
// "Duck Showcase Operator" LOT 7147, mission 370). The alpha missions use task type 19 with target LOT 6662.
static bool HandleShowcaseNpcModel(Entity* player, Entity* npc, LWOOBJID itemToUse) {
	if (player == nullptr || npc == nullptr || npc->GetComponent<ShowcaseModelHandlerComponent>() == nullptr) return false;

	auto* inv = player->GetComponent<InventoryComponent>();
	auto* item = inv != nullptr ? inv->FindItemById(itemToUse) : nullptr;
	const LOT lot = item != nullptr ? item->GetLot() : LOT_NULL;
	Game::logger->Log("GameMessages", "ShowcaseNpc: item %llu (LOT %i) handed to NPC %llu (LOT %i)\n", itemToUse, lot, npc->GetObjectID(), npc->GetLOT());
	if (lot != 6662) return true;

	auto* missionComponent = player->GetComponent<MissionComponent>();
	if (missionComponent != nullptr && BuildAreas::CountsForShowcaseMission(player, nullptr, ExhibitVotes::ToUgcId(item->GetSubKey()))) {
		missionComponent->Progress(MissionTaskType::MISSION_TASK_TYPE_SHOWCASE_MODEL, 6662, npc->GetObjectID());
	}
	return true;
}

// Opens brick-by-brick for a brick dropped inside a showcase build area or on a claimed property owned by this player.
static bool TryOpenBrickMode(Entity* entity, Item* item, LWOOBJID itemId) {
	// A challenge's bricks are only on the client.
	if (item == nullptr && BuildAreas::IsLent(entity->GetObjectID(), itemId)) {
		GameMessages::SendToggleBBB(entity->GetObjectID(), entity->GetSystemAddress(), 0, true);
		return true;
	}

	if (item == nullptr || item->GetInventory() == nullptr || item->GetInventory()->GetType() != eInventoryType::BRICKS) return false;

	auto* exhibit = GameMessages::FindBuildAreaExhibit(entity->GetPosition());
	if (exhibit != nullptr) {
		BuildAreas::BeforeBrickMode(entity, exhibit);
		Game::logger->Log("GameMessages", "%llu opens brick-by-brick in build area %s (exhibit %llu)\n", entity->GetObjectID(), ExhibitModeration::InstanceOf(exhibit).c_str(), exhibit->GetObjectID());
		GameMessages::SendToggleBBB(entity->GetObjectID(), entity->GetSystemAddress(), 0, true);
		return true;
	}

	auto* propertyManager = PropertyManagementComponent::Instance();
	if (propertyManager != nullptr && propertyManager->GetOwnerId() == entity->GetObjectID()) {
		Game::logger->Log("GameMessages", "%llu opens brick-by-brick on claimed property %llu\n", entity->GetObjectID(), propertyManager->GetPropertyId());
		GameMessages::SendToggleBBB(entity->GetObjectID(), entity->GetSystemAddress(), 0, true);
		return true;
	}

	return false;
}

void GameMessages::HandleRequestUseItemOnTarget(RakNet::BitStream* inStream, Entity* entity, const SystemAddress& sysAddr) {
	// Alpha RequestUseItemOnTarget (545, Deserialize 0x00b228f0): u32 itemLOT, u64 itemToUse, u64 targetObject,
	// NiPoint3 targetPosition -- all always present.
	LOT itemLOT = LOT_NULL;
	LWOOBJID itemToUse = LWOOBJID_EMPTY;
	LWOOBJID targetObject = LWOOBJID_EMPTY;
	NiPoint3 targetPosition{};

	inStream->Read(itemLOT);
	inStream->Read(itemToUse);
	inStream->Read(targetObject);
	inStream->Read(targetPosition.x);
	inStream->Read(targetPosition.y);
	inStream->Read(targetPosition.z);

	Game::logger->Log("GameMessages", "RequestUseItemOnTarget: item %llu (LOT %i) on %llu\n", itemToUse, itemLOT, targetObject);

	if (entity == nullptr) return;

	auto* inventory = entity->GetComponent<InventoryComponent>();
	auto* item = inventory != nullptr ? inventory->FindItemById(itemToUse) : nullptr;

	auto* target = EntityManager::Instance()->GetEntity(targetObject);
	if (target == nullptr) {
		TryOpenBrickMode(entity, item, itemToUse);
		return;
	}

	// A rocket used on a launchpad (e.g. the Venture Explorer pads, LOT 15): Launch() sends FireEventClientSide
	// "RocketEquipped", the client plays the launch and answers with FireEventServerSide "ZonePlayer".
	auto* rocketPad = target->GetComponent<RocketLaunchpadControlComponent>();
	if (rocketPad != nullptr) {
		// Property pads first let the player pick a property; EnterProperty then launches with this rocket.
		auto* propertyEntrance = target->GetComponent<PropertyEntranceComponent>();
		if (propertyEntrance != nullptr) {
			propertyEntrance->OpenMenu(entity, itemToUse);
			return;
		}

		rocketPad->Launch(entity, itemToUse);
		return;
	}

	if (HandleShowcaseNpcModel(entity, target, itemToUse)) return;

	// A FreeBuild Model (LOT 6662) dropped on a showcase pedestal: the alpha client falls back to this server
	// message when the pedestal does not accept the drop locally.
	auto* exhibit = target->GetComponent<ExhibitComponent>();
	if (exhibit != nullptr) {
		HandleExhibitPlacement(entity, target, itemToUse, sysAddr);
		return;
	}

	// The floor of a build area can be an object instead of terrain: GF's idol cave stands on LOT 6485.
	TryOpenBrickMode(entity, item, itemToUse);
}

// `ugc.filename` is stored WTF8 (UTF-8 compatible); decode back to UTF-16 for the wire.
static std::u16string Wtf8ToUtf16(const std::string& name) {
	std::u16string out;
	for (size_t i = 0; i < name.size();) {
		const unsigned char c = static_cast<unsigned char>(name[i]);
		if (c < 0x80) { out.push_back(c); i += 1; }
		else if ((c & 0xE0) == 0xC0 && i + 1 < name.size()) { out.push_back(((c & 0x1F) << 6) | (name[i + 1] & 0x3F)); i += 2; }
		else if ((c & 0xF0) == 0xE0 && i + 2 < name.size()) { out.push_back(((c & 0x0F) << 12) | ((name[i + 1] & 0x3F) << 6) | (name[i + 2] & 0x3F)); i += 3; }
		else { out.push_back(c); i += 1; }
	}
	return out;
}

void GameMessages::HandleExhibitPlacement(Entity* player, Entity* exhibit, LWOOBJID itemToUse, const SystemAddress& sysAddr) {
	// Shared by RequestUseItemOnTarget (545, target in payload) and OldUseItemOn (656, target = the exhibit
	// entity the GM is addressed to): validate the item, remember which blueprint the exhibit instance
	// displays, and tell the clients (placement FX + model list) so the pedestal spawns it.
	if (player == nullptr || exhibit == nullptr) return;

	auto* inv = player->GetComponent<InventoryComponent>();
	auto* item = inv != nullptr ? inv->FindItemById(itemToUse) : nullptr;
	if (item == nullptr || item->GetLot() != 6662 || item->GetSubKey() == LWOOBJID_EMPTY) {
		Game::logger->Log("GameMessages", "ExhibitPlacement: exhibit %llu rejected item %llu (LOT %i)\n",
			exhibit->GetObjectID(), itemToUse, item != nullptr ? item->GetLot() : LOT_NULL);
		SendExhibitPlacementResponse(exhibit->GetObjectID(), 2, sysAddr); // 2 = UGG_EP_Wrong_Model
		return;
	}

	const LWOOBJID blueprintSubKey = item->GetSubKey();
	const uint64_t ugcId = blueprintSubKey & ~((1ULL << 32) | (1ULL << 60));
	const std::string instanceName = ExhibitModeration::InstanceOf(exhibit);
	Game::logger->Log("GameMessages", "ExhibitPlacement: placing blueprint %llu on exhibit %llu (%s)\n",
		blueprintSubKey, exhibit->GetObjectID(), instanceName.c_str());

	// Persist "blueprint X is displayed on exhibit instance Y" (survives relog / zone reload). Unless the player is a
	// moderator (or exhibit_moderation=0), it waits for approval and only the player sees it until then.
	const bool live = ExhibitModeration::Place(instanceName, ugcId, player);

	SendExhibitPlacementResponse(exhibit->GetObjectID(), 0, sysAddr); // 0 = UGG_EP_OK

	// Showcase missions (e.g. 370 "Build a Duck", task type 19, target 6662): dropping the model on the showcase
	// NPC never reaches the server -- the client's LWOShowcaseModelHandlerComponent::onUseItemOnClient
	// (0x00d4f740) hands it to a pedestal in the NPC's groups as local DoNPCShowcaseModelSubmission (1023), which
	// opens the normal pedestal placement UI. So the mission completes when the model lands on the pedestal.
	if (auto* missionComponent = player->GetComponent<MissionComponent>()) {
		if (BuildAreas::CountsForShowcaseMission(player, exhibit, ugcId)) {
			missionComponent->Progress(MissionTaskType::MISSION_TASK_TYPE_SHOWCASE_MODEL, 6662, exhibit->GetObjectID());
		}
		// Pedestal challenges count as interacting with the pedestal, e.g. GF's 381 "Secret Entrance"
		// (task type 15, target 6406): placing the idol unlocks the Battle Trench survival entrance. The client only
		// checks the model's size, so the bricks are checked here. LOT 6406 is not only the idol's pedestal: one
		// without a brick list doesn't count.
		if (!exhibit->GetVarAsString(u"exhibit_must_use_brick_lots").empty()) {
			if (ExhibitModeration::HasRequiredBricks(exhibit, ugcId)) {
				missionComponent->Progress(MissionTaskType::MISSION_TASK_TYPE_NON_MISSION_INTERACTION, exhibit->GetLOT(), exhibit->GetObjectID());
			} else if (missionComponent->GetMissionState(381) == MissionState::MISSION_STATE_ACTIVE && instanceName == "IdolShowcase") {
				ChatPackets::SendSystemMessage(sysAddr, u"That's not the Idol yet. Build it with exactly the bricks Renee gave you.");
			}
		}
	}

	// The pedestal cycles through everything it has shown so far; the new model is shown alone first, so the player
	// sees it. The client asks for the list again when it gets the placement response (ModelsFor answers the same).
	if (live) {
		ExhibitModeration::BroadcastModels(instanceName);
		ExhibitModeration::Spotlight(exhibit, ugcId, nullptr);
	} else {
		ExhibitModeration::Spotlight(exhibit, ugcId, player);
		ChatPackets::SendSystemMessage(sysAddr, u"Your model is being reviewed. Other players will see it once it passes.");
	}
}

void GameMessages::HandleOldUseItemOn(RakNet::BitStream* inStream, Entity* entity, const SystemAddress& sysAddr) {
	// Alpha OldUseItemOn (656, Serialize 0x00b4c3d0; names from ToString 0x00b4b870):
	// u64 itemToUse (+0x20), u64 targetObject (+0x28), NiPoint3 targetPosition (+0x30..0x38).
	// The client sends this to the exhibit entity when a model item is dropped on a pedestal.
	LWOOBJID itemToUse = LWOOBJID_EMPTY;
	LWOOBJID targetObject = LWOOBJID_EMPTY;
	NiPoint3 targetPosition{};

	inStream->Read(itemToUse);
	inStream->Read(targetObject);
	inStream->Read(targetPosition.x);
	inStream->Read(targetPosition.y);
	inStream->Read(targetPosition.z);

	Game::logger->Log("GameMessages", "OldUseItemOn: item %llu on %llu (GM target %llu)\n", itemToUse, targetObject, entity != nullptr ? entity->GetObjectID() : 0ULL);

	if (entity == nullptr) return;

	// The pedestal is the GM target; the payload's targetObject repeats it.
	auto* exhibit = entity->GetComponent<ExhibitComponent>();
	if (exhibit == nullptr && targetObject != LWOOBJID_EMPTY) {
		auto* target = EntityManager::Instance()->GetEntity(targetObject);
		if (target != nullptr) exhibit = target->GetComponent<ExhibitComponent>();
		if (exhibit != nullptr) entity = target;
	}
	if (exhibit == nullptr) {
		auto* npc = entity;
		if (npc->GetComponent<ShowcaseModelHandlerComponent>() == nullptr && targetObject != LWOOBJID_EMPTY) npc = EntityManager::Instance()->GetEntity(targetObject);
		HandleShowcaseNpcModel(Player::GetPlayer(sysAddr), npc, itemToUse);
		return;
	}

	auto* player = Player::GetPlayer(sysAddr);
	HandleExhibitPlacement(player, entity, itemToUse, sysAddr);
}

void GameMessages::HandleExhibitQueryCurrentModel(Entity* exhibit, const SystemAddress& sysAddr) {
	// Alpha ExhibitQueryCurrentModel (642) is payload-less; sent to the exhibit entity on load and after a placement
	// (not by the showcaseRefresh timer). Answer with ExhibitModelQueryResponse (643) carrying the stored models, if any.
	if (exhibit == nullptr) return;

	// The approved models, and the asking player's own pending one. An exhibit that was cleared (row, no model) gets an
	// empty list so a model shown before disappears; one that never had a row is left as the level made it.
	ExhibitModeration::SendModelsFor(exhibit, Player::GetPlayer(sysAddr), sysAddr);
}

void GameMessages::SendExhibitModelList(LWOOBJID exhibitId, const std::vector<std::pair<uint64_t, std::u16string>>& models, const SystemAddress& sysAddr, bool broadcast, bool releaseIfEmpty) {
	// An empty list takes the model off the pedestal, but the client still counts it as shown there, so no other pedestal
	// of the instance can show it (FUN_00c98bf0 skips displayModel, 0x00c982d0, which would clear that). An element in none
	// of the five groups does get there, and then nothing is picked.
	if (models.empty() && releaseIfEmpty) {
		SendExhibitModelList(exhibitId, { { 0, u"" } }, sysAddr, broadcast, true);
		return;
	}
	const bool release = releaseIfEmpty && models.size() == 1 && models.front().first == 0;

	// Alpha ExhibitModelQueryResponse (643, Serialize 0x00b471f0): 5 u32 header counts, u32 element count,
	// then per element (stride 0x1a8) the field list from reference_only/gamemessages/serialization/0500-0749.md.
	// The client (FUN_00c98bf0) stores the counts and copies the vector; FUN_00c97960 then picks one element at random
	// on every showcaseRefresh and spawns it with u_subkey = element e1. So the pedestal only cycles through what is
	// in this list. Every response first removes the shown model (LWOExhibitComponent::removeModel, 0x00c97860) and
	// spawns one only if the vector is not empty, so an empty list clears the pedestal. All models go in category 1
	// ("mine"; exhibit_include_models_mine=1), except on a pedestal with voting: FUN_00c97960 skips that category there,
	// so they go in the fifth ("public"; exhibit_include_models_public=1).
	const bool voting = ExhibitVotes::VotingAllowed(EntityManager::Instance()->GetEntity(exhibitId));
	std::map<uint64_t, ExhibitVotes::ModelInfo> infos;
	if (voting) {
		std::vector<uint64_t> ugcIds;
		for (const auto& model : models) ugcIds.push_back(ExhibitVotes::ToUgcId(model.first));
		infos = ExhibitVotes::InfoFor(ugcIds);
	}
	const auto writeWString = [](RakNet::BitStream& bs, const std::u16string& s) {
		bs.Write(static_cast<uint32_t>(s.size()));
		for (size_t i = 0; i < s.size(); ++i) bs.Write(static_cast<uint16_t>(s[i]));
	};

	CBITSTREAM;
	CMSGHEADER;
	bitStream.Write(exhibitId);
	bitStream.Write(static_cast<uint16_t>(GAME_MSG::GAME_MSG_EXHIBIT_MODEL_QUERY_RESPONSE));
	const uint32_t count = static_cast<uint32_t>(models.size());
	bitStream.Write<uint32_t>(voting || release ? 0 : count); // header count 1: mine
	bitStream.Write<uint32_t>(0);
	bitStream.Write<uint32_t>(0);
	bitStream.Write<uint32_t>(0);
	bitStream.Write<uint32_t>(voting && !release ? count : 0); // header count 5: public
	bitStream.Write<uint32_t>(count); // element count
	for (const auto& model : models) {
		const uint64_t blueprintSubKey = model.first;
		const std::u16string& name = model.second;
		// The voting window refuses a model without an owner name (e9), or whose owner account (e8) is the viewer's. The
		// client believes its own account is 0 (CharacterComponent::Serialize), so the server checks the latter.
		const auto info = infos[ExhibitVotes::ToUgcId(blueprintSubKey)];
		const std::u16string ownerName = GeneralUtils::ASCIIToUTF16(info.ownerName);
		// element (stride 0x1a8):
		bitStream.Write<LWOOBJID>(blueprintSubKey); // e1 +0x00: blueprint id, used as u_subkey of the display model
		bitStream.Write<uint32_t>(0);                // e2 +0x08
		bitStream.Write<uint32_t>(0);                // e3 +0x0c
		bitStream.Write<uint32_t>(0);                // e4 +0x10
		writeWString(bitStream, name);               // e5 +0x14: model name
		writeWString(bitStream, u"");                // e6 +0x3c
		bitStream.Write<LWOOBJID>(0);                // e7 +0x68
		bitStream.Write<LWOOBJID>(info.ownerAccount); // e8 +0x70: owner's account id
		writeWString(bitStream, ownerName);          // e9 +0x78: owner name
		bitStream.Write<LWOOBJID>(0);                // e10 +0xa0
		bitStream.Write<LWOOBJID>(0);                // e11 +0xa8
		writeWString(bitStream, u"");                // e12 +0xb0
		bitStream.Write<LWOOBJID>(0);                // e13 +0xd8
		bitStream.Write<LWOOBJID>(0);                // e14 +0xe0
		writeWString(bitStream, ownerName);          // e15 +0xe8: original creator
		bitStream.Write(false);                      // e16 +0x110 bit
		bitStream.Write(false);                      // e17 +0x111 bit
		bitStream.Write<LWOOBJID>(0);                // e18 +0x118
		bitStream.Write<LWOOBJID>(0);                // e19 +0x120
		bitStream.Write<uint32_t>(0);                // e20 +0x128
		bitStream.Write<uint32_t>(0);                // e21 +0x12c
		bitStream.Write<uint32_t>(info.votes);       // e22 +0x130: total votes
		bitStream.Write<uint32_t>(0);                // e23 +0x134 vec3
		bitStream.Write<uint32_t>(0);
		bitStream.Write<uint32_t>(0);
		bitStream.Write<uint32_t>(0);                // e24 +0x140 vec3
		bitStream.Write<uint32_t>(0);
		bitStream.Write<uint32_t>(0);
		bitStream.Write(false);                      // e25 +0x14c bit
		writeWString(bitStream, u"");                // e26 +0x150
		writeWString(bitStream, u"");                // e27 +0x178
		bitStream.Write(false);                      // e28 +0x1a0 bit
		bitStream.Write<uint32_t>(0);                // e29 +0x1a4
	}
	Game::server->Send(&bitStream, broadcast ? UNASSIGNED_SYSTEM_ADDRESS : sysAddr, broadcast);
}

void GameMessages::SendExhibitPlacementResponse(LWOOBJID exhibitId, uint32_t result, const SystemAddress& sysAddr) {
	// Alpha ExhibitPlacementResponse (684, Serialize 0x00b534b0): single u32 result.
	// FUN_00c95bb0: 0 = success FX ("dropResponse"), 1..15 = localized error tooltip.
	CBITSTREAM;
	CMSGHEADER;
	bitStream.Write(exhibitId);
	bitStream.Write(static_cast<uint16_t>(GAME_MSG::GAME_MSG_EXHIBIT_PLACEMENT_RESPONSE));
	bitStream.Write<uint32_t>(result);
	SEND_PACKET;
}

void GameMessages::HandleExhibitVote(RakNet::BitStream* inStream, Entity* exhibit, const SystemAddress& sysAddr) {
	// Alpha ExhibitVote (616), sent to the pedestal by 0x00c95a50: u64 blueprint id (element e1 of the model list), then
	// a u32 count and that many u64 pedestal ids, which aren't needed: votes belong to the model, not the pedestal.
	uint64_t blueprintSubKey = 0;
	if (exhibit == nullptr || !inStream->Read(blueprintSubKey)) return;
	ExhibitVotes::HandleVote(Player::GetPlayer(sysAddr), exhibit, ExhibitVotes::ToUgcId(blueprintSubKey));
}

void GameMessages::SendExhibitVoteResponse(LWOOBJID exhibitId, int32_t responseCode, int32_t blueprintVotes, int64_t ownerReputation, LWOOBJID voterId, int32_t votesSpent, const SystemAddress& sysAddr) {
	// Alpha ExhibitVoteResponse (645), handled by 0x00c98810, which shows a tooltip for the code (see ExhibitVotes.cpp).
	CBITSTREAM;
	CMSGHEADER;
	bitStream.Write(exhibitId);
	bitStream.Write(static_cast<uint16_t>(GAME_MSG::GAME_MSG_EXHIBIT_VOTE_RESPONSE));
	bitStream.Write<int32_t>(blueprintVotes);
	bitStream.Write<int64_t>(ownerReputation);
	bitStream.Write<int32_t>(responseCode);
	bitStream.Write<LWOOBJID>(voterId);
	bitStream.Write<int32_t>(votesSpent);
	SEND_PACKET;
}

void GameMessages::SendAdjustVotesLeft(LWOOBJID playerId, int32_t delta, const SystemAddress& sysAddr) {
	// Alpha AdjustVotesLeft (687): i32 delta. The client keeps the result between 0 and character_votes_per_day.
	CBITSTREAM;
	CMSGHEADER;
	bitStream.Write(playerId);
	bitStream.Write(static_cast<uint16_t>(GAME_MSG::GAME_MSG_ADJUST_VOTES_LEFT));
	bitStream.Write<int32_t>(delta);
	SEND_PACKET;
}

void GameMessages::SendUpdateReputation(LWOOBJID playerId, uint64_t total, const SystemAddress& sysAddr) {
	// Alpha UpdateReputation (678): u64, the new total. 0x00c6be00 stores it at LWOCharacterComponent +0x158, which the
	// passport reads when it opens.
	CBITSTREAM;
	CMSGHEADER;
	bitStream.Write(playerId);
	bitStream.Write(static_cast<uint16_t>(GAME_MSG::GAME_MSG_UPDATE_REPUTATION));
	bitStream.Write<uint64_t>(total);
	SEND_PACKET;
}

void GameMessages::HandleMoveInventoryBatch(RakNet::BitStream* inStream, Entity* entity, const SystemAddress& sysAddr) {
	// Alpha MoveInventoryBatch (868, Serialize 0x00b8ac40, field names from ToString 0x00b89b40), wire order:
	// bit bAllowPartial, bit bOutSuccess, u32 count, u32 dstBag, u32 moveLOT, u64 moveSubkey, u32 srcBag, u64 startObjectID.
	bool bAllowPartial = false;
	bool bOutSuccess = false;
	uint32_t count = 0;
	uint32_t dstBag = 0;
	uint32_t srcBag = 0;
	LWOOBJID moveSubkey = LWOOBJID_EMPTY;
	uint32_t moveLOT = LOT_NULL;
	LWOOBJID iObjID = LWOOBJID_EMPTY;

	inStream->Read(bAllowPartial);
	inStream->Read(bOutSuccess);
	inStream->Read(count);
	inStream->Read(dstBag);
	inStream->Read(moveLOT);
	inStream->Read(moveSubkey);
	inStream->Read(srcBag);
	inStream->Read(iObjID);

	Game::logger->Log("GameMessages", "MoveInventoryBatch: LOT %u x%u, bag %u -> %u, item %llu\n", moveLOT, count, srcBag, dstBag, iObjID);

	auto* inv = entity != nullptr ? entity->GetComponent<InventoryComponent>() : nullptr;
	if (inv == nullptr) return;

	// Bag 9 is the client's brick-by-brick table. Bricks go there while building and come back afterwards, so the server's
	// bag stays as it is.
	constexpr uint32_t tableBag = 9;
	if (srcBag == tableBag || dstBag == tableBag) {
		if (srcBag != dstBag) BuildAreas::OnTableMove(entity->GetObjectID(), moveLOT, count, dstBag == tableBag);
		return;
	}
	// Not the player's own bricks.
	if (srcBag == eInventoryType::BRICKS && BuildAreas::HidesBricks(entity->GetObjectID())) return;

	auto* item = inv->FindItemById(iObjID);
	if (item == nullptr && IsClientBag(srcBag)) item = inv->FindItemByLot(moveLOT, static_cast<eInventoryType>(srcBag));
	if (item == nullptr) item = inv->FindItemByLot(moveLOT);
	if (item == nullptr) {
		Game::logger->Log("GameMessages", "MoveInventoryBatch: no item %llu / LOT %u found\n", iObjID, moveLOT);
		return;
	}

	if (!IsClientBag(dstBag) || IsInBuyback(item)) {
		Game::logger->Log("GameMessages", "MoveInventoryBatch: refused move to bag %u\n", dstBag);
		return;
	}

	inv->MoveItemToInventory(item, static_cast<eInventoryType>(dstBag), count, false, false);
	EntityManager::Instance()->SerializeEntity(entity);
}

void GameMessages::HandleDownloadBlueprintMetadataRequest(RakNet::BitStream* inStream, const SystemAddress& sysAddr, LWOOBJID targetObjectID) {
	// Alpha DownloadBlueprintMetadataRequest (575, Serialize 0x00b2c5d0, names from ToString 0x00b2c0b0):
	// bit fromDB, then u64 id (Serialize writes both unconditionally). Sent with the model item's object id as
	// the GM target, so it never resolves to an entity; the item's subkey is the blueprint id.
	bool fromDB = false;
	LWOOBJID requestedId = LWOOBJID_EMPTY;
	inStream->Read(fromDB);
	inStream->Read(requestedId);

	auto* player = Player::GetPlayer(sysAddr);
	auto* inv = player != nullptr ? player->GetComponent<InventoryComponent>() : nullptr;
	auto* item = inv != nullptr ? inv->FindItemById(targetObjectID) : nullptr;

	// While a brick-built model is carried, the client asks on behalf of the display objects it made itself (ids only it
	// knows, payload id 0). Those show the equipped model, so answer with that item's blueprint. Without the metadata
	// LWOPropertyEditorComponent::RequestHKX (0x00d25af0) never loads the model's hkx and it cannot be placed.
	if (item == nullptr && requestedId == LWOOBJID_EMPTY && inv != nullptr) {
		auto* models = inv->GetInventory(eInventoryType::MODELS);
		if (models != nullptr) {
			for (const auto& pair : models->GetItems()) {
				if (pair.second == nullptr || pair.second->GetLot() != 6662 || !pair.second->IsEquipped()) continue;
				item = pair.second;
				break;
			}
		}
	}

	// The blueprint id: the payload's id when the client knows it, else the item's subkey.
	LWOOBJID blueprintSubKey = requestedId != LWOOBJID_EMPTY ? requestedId : (item != nullptr ? item->GetSubKey() : LWOOBJID_EMPTY);

	Game::logger->Log("GameMessages", "DownloadBlueprintMetadataRequest: target %llu, fromDB %i, id %llu (item subkey %llu)\n",
		targetObjectID, fromDB, requestedId, item != nullptr ? item->GetSubKey() : LWOOBJID_EMPTY);

	if (blueprintSubKey == LWOOBJID_EMPTY) {
		GameMessages::SendDownloadBlueprintMetadataResponse(targetObjectID, sysAddr, false, LWOOBJID_EMPTY, 0, 0, 0, u"");
		return;
	}

	// ugc.id is stored without the OBJECT_BIT_PERSISTENT (32) / OBJECT_BIT_CHARACTER (60) flag bits.
	const uint64_t ugcId = blueprintSubKey & ~((1ULL << 32) | (1ULL << 60));

	uint32_t accountId = 0;
	uint32_t characterId = 0;
	std::string name;
	bool found = false;
	try {
		auto* stmt = Database::CreatePreppedStmt("SELECT `account_id`, `character_id`, `filename` FROM `ugc` WHERE `id` = ? LIMIT 1;");
		stmt->setUInt64(1, ugcId);
		auto* res = stmt->executeQuery();
		if (res->next()) {
			accountId = res->getUInt(1);
			characterId = res->getUInt(2);
			name = res->getString(3);
			found = true;
		}
		delete res;
		delete stmt;
	} catch (sql::SQLException& e) {
		Game::logger->Log("GameMessages", "DownloadBlueprintMetadataRequest: DB error: %s\n", e.what());
	}

	if (!found) {
		Game::logger->Log("GameMessages", "DownloadBlueprintMetadataRequest: no ugc row for %llu\n", ugcId);
		GameMessages::SendDownloadBlueprintMetadataResponse(targetObjectID, sysAddr, false, blueprintSubKey, ugcId, 0, 0, u"");
		return;
	}

	GameMessages::SendDownloadBlueprintMetadataResponse(targetObjectID, sysAddr, true, blueprintSubKey, ugcId, accountId, characterId, Wtf8ToUtf16(name));
}

void GameMessages::SendDownloadBlueprintMetadataResponse(LWOOBJID targetObjectID, const SystemAddress& sysAddr, bool success, LWOOBJID blueprintSubKey, uint64_t ugcId, uint32_t accountId, uint32_t characterId, const std::u16string& name) {
	// Alpha DownloadBlueprintMetadataResponse (576, Serialize 0x00b2e660; wire order binary-verified in
	// reference_only/gamemessages/serialization/0500-0749.md). LWOBlueprintComponent::msgDownloadBlueprintMetadataResponse
	// (0x00c5ce20) populates the component's metadata block only when the +0x20 bit is set.
	const auto writeWString = [](RakNet::BitStream& bs, const std::u16string& s) {
		bs.Write(static_cast<uint32_t>(s.size()));
		for (size_t i = 0; i < s.size(); ++i) bs.Write(static_cast<uint16_t>(s[i]));
	};

	CBITSTREAM;
	CMSGHEADER;
	bitStream.Write(targetObjectID);
	bitStream.Write(static_cast<uint16_t>(GAME_MSG::GAME_MSG_DOWNLOAD_BLUEPRINT_METADATA_RESPONSE));
	bitStream.Write<LWOOBJID>(LWOOBJID_EMPTY);   // +0x70
	bitStream.Write<LWOOBJID>(accountId);         // +0x40 -> component metadataValA
	bitStream.Write<LWOOBJID>(LWOOBJID_EMPTY);   // +0xe8
	bitStream.Write<LWOOBJID>(LWOOBJID_EMPTY);   // +0xb8 -> component metadataValE
	bitStream.Write<LWOOBJID>(LWOOBJID_EMPTY);   // +0xb0
	bitStream.Write<LWOOBJID>(ugcId);             // +0x80 -> component metadataValD
	bitStream.Write(false);                       // +0x1d0 bit -> component metadataBoolD
	bitStream.Write(false);                       // +0xf1 bit -> component metadataBoolB
	bitStream.Write(false);                       // +0xf0 bit -> component metadataBoolA
	bitStream.Write(false);                       // +0x17c bit -> component metadataBoolC
	bitStream.Write<LWOOBJID>(characterId);       // +0x78 -> component metadataValC
	bitStream.Write<LWOOBJID>(LWOOBJID_EMPTY);   // +0xf8 -> component objId1
	bitStream.Write<LWOOBJID>(LWOOBJID_EMPTY);   // +0x100
	bitStream.Write<uint8_t>(0);                  // +0x3b -> component metadata_flagsC
	bitStream.Write<uint8_t>(0);                  // +0x3a -> component metadata_flagsB
	bitStream.Write<uint8_t>(0);                  // +0x39 -> component metadata_flagsA
	bitStream.Write<uint8_t>(0);                  // +0x10c
	bitStream.Write(false);                       // +0x38 bit (gates the next three u32 on client Deserialize)
	bitStream.Write<uint32_t>(0);                 // +0x1d4 -> component metadataIntA
	bitStream.Write<uint32_t>(0);                 // +0x108
	bitStream.Write<uint32_t>(0);                 // +0x110
	bitStream.Write<LWOOBJID>(blueprintSubKey);   // +0x28 -> component subkey
	writeWString(bitStream, u"");                 // +0x1a8 -> component metadataStringF
	writeWString(bitStream, u"");                 // +0x180 -> component metadataStringE
	writeWString(bitStream, u"");                 // +0x48
	writeWString(bitStream, u"");                 // +0x13c -> component metadataStringB (description)
	writeWString(bitStream, name);                // +0x114 -> component metadataStringA (name)
	writeWString(bitStream, u"");                 // +0xc0
	writeWString(bitStream, u"");                 // +0x88
	bitStream.Write(success);                     // +0x20 bit: success gate for the metadata block
	bitStream.Write<LWOOBJID>(LWOOBJID_EMPTY);   // +0x30 (read on client Deserialize only when +0x20 set)
	bitStream.Write<uint32_t>(0);                 // +0x170 (vec3B.z)
	bitStream.Write<uint32_t>(0);                 // +0x174
	bitStream.Write<uint32_t>(0);                 // +0x178
	bitStream.Write<uint32_t>(0);                 // +0x164 (vec3A.x)
	bitStream.Write<uint32_t>(0);                 // +0x168
	bitStream.Write<uint32_t>(0);                 // +0x16c
	SEND_PACKET;
}

void GameMessages::HandleUnequipItem(RakNet::BitStream* inStream, Entity* entity) {
	// Alpha UnEquipInventory (204, Serialize 0x00abbed0): only the item's u64 object id.
	LWOOBJID objectID;
	inStream->Read(objectID);

	InventoryComponent* inv = static_cast<InventoryComponent*>(entity->GetComponent(COMPONENT_TYPE_INVENTORY));
	if (!inv) return;

	auto* item = inv->FindItemById(objectID);

	if (!item) return;

	item->UnEquip();

	// The build panel's X (CancelModBuild 0x00ce9510) only resets the parts client-side and sends nothing; the alpha
	// client stays in build mode until the server sends SetBuildMode(false). Taking off the Thinking Hat ends the build.
	if (ModularBuildComponent::IsThinkingHat(item->GetLot())) {
		ModularBuildComponent::EndBuild(entity);

		// The property editor's Exit button (onPropertyEditorExitFromUI 0x00d24eb0) only takes off the item in the
		// "hair" slot; the server has to end Property Edit Mode (PropertyEditorEnd) in response.
		auto* propertyManager = PropertyManagementComponent::Instance();
		if (propertyManager != nullptr && propertyManager->GetOwnerId() == entity->GetObjectID()) {
			propertyManager->EndPropertyEdit(entity);
		}
	}

	EntityManager::Instance()->SerializeEntity(entity);
}

void GameMessages::HandleRemoveItemFromInventory(RakNet::BitStream* inStream, Entity* entity, const SystemAddress& sysAddr) {
	// this is used for a lot more than just inventory trashing (trades, vendors, etc.) but for now since it's just used for that, that's all im going to implement
	bool bConfirmed = false;
	bool bDeleteItem = true;
	bool bOutSuccess = false;
	bool eInvTypeIsDefault = false;
	int eInvType = INVENTORY_MAX;
	bool eLootTypeSourceIsDefault = false;
	int eLootTypeSource = LOOTTYPE_NONE;
	LWONameValue extraInfo;
	bool forceDeletion = true;
	bool iLootTypeSourceIsDefault = false;
	LWOOBJID iLootTypeSource = LWOOBJID_EMPTY;
	bool iObjIDIsDefault = false;
	LWOOBJID iObjID;
	bool iObjTemplateIsDefault = false;
	LOT iObjTemplate = LOT_NULL;
	bool iRequestingObjIDIsDefault = false;
	LWOOBJID iRequestingObjID = LWOOBJID_EMPTY;
	bool iStackCountIsDefault = false;
	uint32_t iStackCount = 1;
	bool iStackRemainingIsDefault = false;
	uint32_t iStackRemaining = 0;
	bool iSubkeyIsDefault = false;
	LWOOBJID iSubkey = LWOOBJID_EMPTY;
	bool iTradeIDIsDefault = false;
	LWOOBJID iTradeID = LWOOBJID_EMPTY;

	// Alpha RemoveItemFromInventory (202, Deserialize mirrors Serialize 0x00abb420): see SendRemoveItemFromInventory.
	inStream->Read(bConfirmed);
	inStream->Read(bDeleteItem);
	inStream->Read(bOutSuccess);
	inStream->Read(eInvType);
	inStream->Read(eLootTypeSource);
	inStream->Read(forceDeletion);
	inStream->Read(iLootTypeSource);
	inStream->Read(iObjID);
	inStream->Read(iObjTemplate);
	inStream->Read(iRequestingObjID);
	inStream->Read(iStackCount);
	inStream->Read(iSubkey);
	(void)eInvTypeIsDefault; (void)eLootTypeSourceIsDefault; (void)extraInfo; (void)iLootTypeSourceIsDefault;
	(void)iObjIDIsDefault; (void)iObjTemplateIsDefault; (void)iRequestingObjIDIsDefault; (void)iStackCountIsDefault;
	(void)iStackRemainingIsDefault; (void)iSubkeyIsDefault; (void)iTradeIDIsDefault;

	Game::logger->Log("GameMessages", "RemoveItemFromInventory: confirmed %i delete %i out %i invType %i lootSrc %i forceDel %i iObjID %llu template %i reqObj %llu stack %u subkey %llu\n",
		int(bConfirmed), int(bDeleteItem), int(bOutSuccess), eInvType, eLootTypeSource, int(forceDeletion),
		iObjID, int(iObjTemplate), iRequestingObjID, iStackCount, iSubkey);

	InventoryComponent* inv = static_cast<InventoryComponent*>(entity->GetComponent(COMPONENT_TYPE_INVENTORY));
	if (!inv) return;

	// A challenge's brick, which only the client has. Below, its LOT would find the player's own brick.
	const bool lent = BuildAreas::HidesBricks(entity->GetObjectID()) &&
		(eInvType == eInventoryType::BRICKS || BuildAreas::IsLent(entity->GetObjectID(), iObjID));

	// Resolve the item robustly: the trash flow may carry only the subkey (blueprint id) or only the LOT.
	auto* item = lent ? nullptr : inv->FindItemById(iObjID);
	if (!lent && item == nullptr && iSubkey != LWOOBJID_EMPTY) item = inv->FindItemBySubKey(iSubkey);
	if (!lent && item == nullptr && iObjTemplate != LOT_NULL && IsClientBag(eInvType)) item = inv->FindItemByLot(iObjTemplate, static_cast<eInventoryType>(eInvType));
	if (!lent && item == nullptr && iObjTemplate != LOT_NULL) item = inv->FindItemByLot(iObjTemplate);

	// The alpha client's trash sends bConfirmed = 0 and iStackCount = 0 (seen in logs), so bDeleteItem alone means
	// "delete", and a stack count of 0 means the whole item.
	if (item != nullptr && (iStackCount == 0 || iStackCount > item->GetCount())) iStackCount = item->GetCount();

	bool removed = false;
	if (lent && bDeleteItem) {
		iStackCount = BuildAreas::OnLentRemoved(entity->GetObjectID(), iObjID, iObjTemplate, iStackCount);
		removed = iStackCount > 0;
	}
	if (item != nullptr && bDeleteItem) {
		const bool isModel = (item->GetLot() == 6662) || (item->GetSubKey() != LWOOBJID_EMPTY);
		if (isModel) {
			item->DisassembleModel();
			// Drop the blueprint itself and any exhibit references to it.
			if (item->GetSubKey() != LWOOBJID_EMPTY) {
				const uint64_t ugcId = item->GetSubKey() & ~((1ULL << 32) | (1ULL << 60));
				try {
					auto* del = Database::CreatePreppedStmt("DELETE FROM `ugc` WHERE `id` = ?;");
					del->setUInt64(1, ugcId);
					del->execute();
					delete del;
					ExhibitModeration::OnBlueprintDeleted(ugcId);
					Game::logger->Log("GameMessages", "RemoveItemFromInventory: deleted ugc row %llu + exhibit refs\n", ugcId);
				} catch (sql::SQLException& e) {
					Game::logger->Log("GameMessages", "RemoveItemFromInventory: DB error: %s\n", e.what());
				}
			}
		}

		const auto itemLot = item->GetLot(); // SetCount deletes the item when nothing is left
		item->SetCount(item->GetCount() - iStackCount, true);
		EntityManager::Instance()->SerializeEntity(entity);

		auto* missionComponent = entity->GetComponent<MissionComponent>();

		if (missionComponent != nullptr)
		{
			missionComponent->Progress(MissionTaskType::MISSION_TASK_TYPE_ITEM_COLLECTION, itemLot, LWOOBJID_EMPTY, "", -static_cast<int32_t>(iStackCount));
		}
		removed = true;
	}

	// 202 is bidirectional (svcId 0x7e03): answer so the client drops the item from its UI.
	// Wire order (Deserialize 0x00abb170): 3 bits, u32, u32, bit, u64, u64, u32, u64, u32, u64.
	{
		CBITSTREAM;
		CMSGHEADER;
		bitStream.Write(entity->GetObjectID());
		bitStream.Write(GAME_MSG::GAME_MSG_REMOVE_ITEM_FROM_INVENTORY);
		bitStream.Write(true);            // bConfirmed
		bitStream.Write(bDeleteItem);
		bitStream.Write(removed);         // bOutSuccess
		bitStream.Write(static_cast<uint32_t>(eInvType));
		bitStream.Write(static_cast<uint32_t>(eLootTypeSource));
		bitStream.Write(forceDeletion);
		bitStream.Write(iLootTypeSource);
		bitStream.Write(iObjID);
		bitStream.Write(static_cast<uint32_t>(iObjTemplate));
		bitStream.Write(iRequestingObjID);
		bitStream.Write(iStackCount);
		bitStream.Write(iSubkey);
		SEND_PACKET;
	}
}

void GameMessages::HandleMoveItemInInventory(RakNet::BitStream* inStream, Entity* entity) {
	bool destInvTypeIsDefault = false;
	int32_t destInvType = eInventoryType::INVALID;
	LWOOBJID iObjID = LWOOBJID_EMPTY;
	int inventoryType = 0;
	int responseCode = 0;
	int slot = -1;
	inStream->Read(destInvTypeIsDefault);
	if (destInvTypeIsDefault) { inStream->Read(destInvType); }
	inStream->Read(iObjID);
	inStream->Read(inventoryType);
	inStream->Read(responseCode);
	inStream->Read(slot);

	InventoryComponent* inv = static_cast<InventoryComponent*>(entity->GetComponent(COMPONENT_TYPE_INVENTORY));
	if (!inv) return;

	auto* item = inv->FindItemById(iObjID);

	if (!item)
	{
		return;
	}

	if (slot < 0 || IsInBuyback(item) || destInvType == eInventoryType::VENDOR_BUYBACK) return;

	// Not a real bag (the alpha's own "no bag" is 31): stay in the same one.
	if (!IsClientBag(destInvType)) destInvType = eInventoryType::INVALID;

	inv->MoveStack(item, static_cast<eInventoryType>(destInvType), slot);
	EntityManager::Instance()->SerializeEntity(entity);
}

void GameMessages::HandleMoveItemBetweenInventoryTypes(RakNet::BitStream* inStream, Entity* entity, const SystemAddress& sysAddr) {
	// Alpha MoveItemBetweenInventoryTypes (965, Deserialize 0x00ba74b0, names from ToString 0x00ba72c0):
	// u32 inventoryTypeA, u32 inventoryTypeB, bit showFlyingLoot, u32 templateID -- all always present, no object id
	// and no stack count, so one item of templateID moves from bag A to bag B.
	uint32_t inventoryTypeA = 0;
	uint32_t inventoryTypeB = 0;
	bool showFlyingLoot = true;
	LOT templateID = LOT_NULL;
	const uint32_t stackCount = 1;

	inStream->Read(inventoryTypeA);
	inStream->Read(inventoryTypeB);
	inStream->Read(showFlyingLoot);
	inStream->Read(templateID);

	InventoryComponent* inv = static_cast<InventoryComponent*>(entity->GetComponent(COMPONENT_TYPE_INVENTORY));
	if (!inv) return;

	if (!IsClientBag(inventoryTypeB)) return;

	// Those are a challenge's bricks, not the player's own.
	if (inventoryTypeA == eInventoryType::BRICKS && BuildAreas::HidesBricks(entity->GetObjectID())) return;

	auto* item = IsClientBag(inventoryTypeA) ? inv->FindItemByLot(templateID, static_cast<eInventoryType>(inventoryTypeA)) : nullptr;
	if (item == nullptr) item = inv->FindItemByLot(templateID);

	if (item == nullptr || IsInBuyback(item))
	{
		Game::logger->Log("GameMessages", "MoveItemBetweenInventoryTypes: no LOT %i in bag %u\n", templateID, inventoryTypeA);
		return;
	}
	
	if (entity->GetCharacter()) {
		if (entity->GetCharacter()->GetBuildMode()) {
			showFlyingLoot = false;
		}
	}

	inv->MoveItemToInventory(item, static_cast<eInventoryType>(inventoryTypeB), stackCount, showFlyingLoot, false);
	EntityManager::Instance()->SerializeEntity(entity);
}

void GameMessages::HandleBuildModeSet(RakNet::BitStream* inStream, Entity* entity) {
	bool bStart = false;

	inStream->Read(bStart);
	// there's more here but we don't need it (for now?)

	Game::logger->Log("GameMessages", "Set build mode to (%d) for (%llu)\n", bStart, entity->GetObjectID());
	
	if (entity->GetCharacter()) {
		entity->GetCharacter()->SetBuildMode(bStart);
	}
}

void GameMessages::HandleModularBuildFinish(RakNet::BitStream* inStream, Entity* entity, const SystemAddress& sysAddr) {
	User* user = UserManager::Instance()->GetUser(sysAddr);
	if (!user) return;
	Entity* character = EntityManager::Instance()->GetEntity(user->GetLoggedInChar());
	if (!character) return;
	InventoryComponent* inv = static_cast<InventoryComponent*>(character->GetComponent(COMPONENT_TYPE_INVENTORY));
	if (!inv) return;

	Game::logger->Log("GameMessages", "Build finished\n");

	// Alpha: the client leaves build mode (ExitModBuild 0x00ceaf10, which also drops the build border) only when the
	// modular build object receives SetBuildMode with bStart = false. The 1.10 FinishArrangingWithItem/ModularBuildEnd
	// do nothing here. ModularBuildFinish (969, Deserialize 0x00ba7c40) is sent to the build object: u8 count + count x u32.
	if (!ModularBuildComponent::EndBuild(character)) {
		if (character->GetCharacter() != nullptr) character->GetCharacter()->SetBuildMode(false);
		GameMessages::SendSetBuildMode(entity->GetObjectID(), sysAddr, false, character->GetObjectID(), character->GetPosition());
	}

	//inv->UnequipItem(inv->GetItemStackByLOT(6086, eInventoryType::ITEMS)); // take off the thinking cap
	//EntityManager::Instance()->SerializeEntity(entity);

	uint8_t count = 0; // 3 for rockets, 7 for cars

	inStream->Read(count);

	auto* temp = inv->GetInventory(TEMP_MODELS);
	std::vector<LOT> modList;
	std::unordered_map<LOT, uint32_t> needed;

	for (uint32_t k = 0; k < count; k++) {
		uint32_t mod = 0;
		if (!inStream->Read(mod)) break;
		modList.push_back(mod);
		++needed[mod];
	}

	// The client names the parts. Taking the rocket apart gives them back, so a part the player doesn't have would turn
	// any LOT into a free item.
	bool built = count >= 3 && modList.size() == count;
	for (const auto& part : needed) {
		const auto* buyback = inv->GetInventory(VENDOR_BUYBACK);
		if (inv->GetLotCount(part.first) - buyback->GetLotCount(part.first) >= part.second) continue;

		Game::logger->Log("GameMessages", "ModularBuildFinish: %llu does not have part LOT %i x%u\n", character->GetObjectID(), part.first, part.second);
		built = false;
	}

	if (built) {
		std::u16string modules;

		for (const auto mod : modList) {
			// Alpha form "1:a;1:b;1:c;" (the client's own default is L"1:4713;1:4714;1:4715;", CreateTempRocket 0x00d44e50).
			modules += u"1:" + (GeneralUtils::to_u16string(mod)) + u";";

			if (temp->GetLotCount(mod) > 0)
			{
				inv->RemoveItem(mod, 1, TEMP_MODELS);
			}
			else
			{
				// Normally the part's own bag, else whichever bag the player moved it to.
				auto bag = Inventory::FindInventoryTypeForLot(mod);
				if (inv->GetInventory(bag)->GetLotCount(mod) == 0) {
					for (const auto& pair : inv->GetInventories()) {
						if (pair.first == VENDOR_BUYBACK || pair.second->GetLotCount(mod) == 0) continue;
						bag = pair.first;
						break;
					}
				}
				inv->RemoveItem(mod, 1, bag);
			}
		}

		const auto moduleAssembly = new LDFData<std::u16string>(u"assemblyPartLOTs", modules);

		std::vector<LDFBaseData*> config;
		config.push_back(moduleAssembly);

		if (count == 3)
		{
			inv->AddItem(6416, 1, MODELS, config);
		}
		else if (count == 7)
		{
			inv->AddItem(8092, 1, MODELS, config);
		}

		auto* missionComponent = character->GetComponent<MissionComponent>();
		
		if (entity->GetLOT() != 9980 || Game::server->GetZoneID() != 1200)
		{
			if (missionComponent != nullptr)
			{
				missionComponent->Progress(MissionTaskType::MISSION_TASK_TYPE_SCRIPT, entity->GetLOT(), entity->GetObjectID());
			}
		}
	}

	ScriptComponent* script = static_cast<ScriptComponent*>(entity->GetComponent(COMPONENT_TYPE_SCRIPT));

	for (CppScripts::Script* script : CppScripts::GetEntityScripts(entity)) {
		script->OnModularBuildExit(entity, character, built, modList);
	}

	// Move remaining temp models back to models
	std::vector<Item*> items;

	for (const auto& pair : temp->GetItems())
	{
		items.push_back(pair.second);
	}

	for (auto* item : items)
	{
		inv->MoveItemToInventory(item, MODELS, item->GetCount(), false);
	}
}

void GameMessages::HandleDoneArrangingWithItem(RakNet::BitStream* inStream, Entity* entity, const SystemAddress& sysAddr) {
	User* user = UserManager::Instance()->GetUser(sysAddr);
	if (!user) return;
	Entity* character = EntityManager::Instance()->GetEntity(user->GetLoggedInChar());
	if (!character) return;
	InventoryComponent* inv = static_cast<InventoryComponent*>(character->GetComponent(COMPONENT_TYPE_INVENTORY));
	if (!inv) return;

	/**
		[int] - newSourceBAG
		[LWOOBJID] - newSourceID
		[LOT] - newSourceLOT
		[int] - newSourceTYPE
		[LWOOBJID] - newTargetID
		[LOT] - newTargetLOT
		[int] - newTargetTYPE
		[NiPoint3] - newTtargetPOS
		[int] - oldItemBAG
		[LWOOBJID] - oldItemID
		[LOT] - oldItemLOT
		[int] - oldItemTYPE
	 */
	int newSourceBAG = 0;
	LWOOBJID newSourceID = 0;
	LOT newSourceLOT = 0;
	int newSourceTYPE = 0;
	LWOOBJID newTargetID = 0;
	LOT newTargetLOT = 0;
	int newTargetTYPE = 0;
	NiPoint3 newTargetPOS;
	int oldItemBAG = 0;
	LWOOBJID oldItemID = 0;
	LOT oldItemLOT = 0;
	int oldItemTYPE = 0;

	inStream->Read(newSourceBAG);
	inStream->Read(newSourceID);
	inStream->Read(newSourceLOT);
	inStream->Read(newSourceTYPE);
	inStream->Read(newTargetID);
	inStream->Read(newTargetLOT);
	inStream->Read(newTargetTYPE);
	inStream->Read(newTargetPOS);
	inStream->Read(oldItemBAG);
	inStream->Read(oldItemID);
	inStream->Read(oldItemLOT);
	inStream->Read(oldItemTYPE);

	/*
	Game::logger->Log("GameMessages", 
		"\nnewSourceBAG: %d\nnewSourceID: %llu\nnewSourceLOT: %d\nnewSourceTYPE: %d\nnewTargetID: %llu\nnewTargetLOT: %d\nnewTargetTYPE: %d\nnewTargetPOS: %f, %f, %f\noldItemBAG: %d\noldItemID: %llu\noldItemLOT: %d\noldItemTYPE: %d\n",
		newSourceBAG, newSourceID, newSourceLOT, newSourceTYPE, newTargetID, newTargetLOT, newTargetTYPE, newTargetPOS.x, newTargetPOS.y, newTargetPOS.z, oldItemBAG, oldItemID, oldItemLOT, oldItemTYPE
	);
	*/

	if (PropertyManagementComponent::Instance() != nullptr) {
		const auto& buildAreas = EntityManager::Instance()->GetEntitiesByComponent(COMPONENT_TYPE_BUILD_BORDER);
		
		const auto& entities = EntityManager::Instance()->GetEntitiesInGroup("PropertyPlaque");

		Entity* buildArea;

		if (!buildAreas.empty()) {
			buildArea = buildAreas[0];
		}
		else if (!entities.empty()) {
			buildArea = entities[0];
			
			Game::logger->Log("BuildBorderComponent", "Using PropertyPlaque\n");
		}
		else {
			Game::logger->Log("BuildBorderComponent", "No build area found\n");

			return;
		}

		Game::logger->Log("GameMessages", "Build area found: %llu\n", buildArea->GetObjectID());

		GameMessages::SendStartArrangingWithItem(
			character,
			character->GetSystemAddress(),
			false,
			buildArea->GetObjectID(),
			character->GetPosition(),
			newSourceBAG,
			newSourceID,
			newSourceLOT,
			newSourceTYPE,
			newTargetID,
			newTargetLOT,
			newTargetPOS,
			newTargetTYPE
		);
	}

	Game::logger->Log("GameMessages", "Done Arranging\n");

	//GenericInventory* models = inv->GetGenericInventory(MODELS);
	//GenericInventory* tempModels = inv->GetGenericInventory(TEMP_MODELS);

	auto* inventory = inv->GetInventory(TEMP_MODELS);

	std::vector<Item*> items;

	for (const auto& pair : inventory->GetItems())
	{
		items.push_back(pair.second);
	}

	for (auto* item : items)
	{
		inv->MoveItemToInventory(item, MODELS, item->GetCount(), false, false);
	}
}

void GameMessages::HandleModularBuildMoveAndEquip(RakNet::BitStream* inStream, Entity* entity, const SystemAddress& sysAddr) {
	User* user = UserManager::Instance()->GetUser(sysAddr);
	if (!user) return;
	Entity* character = EntityManager::Instance()->GetEntity(user->GetLoggedInChar());
	if (!character) return;

	Game::logger->Log("GameMessages", "Build and move\n");

	LOT templateID;

	inStream->Read(templateID);

	InventoryComponent* inv = static_cast<InventoryComponent*>(character->GetComponent(COMPONENT_TYPE_INVENTORY));
	if (!inv) return;

	auto* item = inv->FindItemByLot(templateID, TEMP_MODELS);

	if (item == nullptr)
	{
		return;
	}

	inv->MoveItemToInventory(item, MODELS, 1, false, true);
}

void GameMessages::HandlePickupItem(RakNet::BitStream* inStream, Entity* entity) {
	LWOOBJID lootObjectID;
	LWOOBJID playerID;
	inStream->Read(lootObjectID);
	inStream->Read(playerID);

	entity->PickupItem(lootObjectID);

	auto* team = TeamManager::Instance()->GetTeam(entity->GetObjectID());

	if (team != nullptr)
	{
		for (const auto memberId : team->members)
		{
			auto* member = EntityManager::Instance()->GetEntity(memberId);

			if (member == nullptr || memberId == playerID) continue;

			SendTeamPickupItem(lootObjectID, lootObjectID, playerID, member->GetSystemAddress());
		}
	}
}

void GameMessages::HandleResurrect(RakNet::BitStream* inStream, Entity* entity) {
    bool immediate = ReadBit(inStream);

    Entity* zoneControl = EntityManager::Instance()->GetZoneControlEntity();
    for (CppScripts::Script* script : CppScripts::GetEntityScripts(zoneControl)) {
        script->OnPlayerResurrected(zoneControl, entity);
    }

    std::vector<Entity*> scriptedActs = EntityManager::Instance()->GetEntitiesByComponent(COMPONENT_TYPE_SCRIPTED_ACTIVITY);
    for (Entity* scriptEntity : scriptedActs) {
        if (scriptEntity->GetObjectID() != zoneControl->GetObjectID()) { // Don't want to trigger twice on instance worlds
            for (CppScripts::Script* script : CppScripts::GetEntityScripts(scriptEntity)) {
                script->OnPlayerResurrected(scriptEntity, entity);
            }
        }
    }
}

void GameMessages::HandlePushEquippedItemsState(RakNet::BitStream* inStream, Entity* entity) {
	InventoryComponent* inv = static_cast<InventoryComponent*>(entity->GetComponent(COMPONENT_TYPE_INVENTORY));
	if (!inv) return;
	inv->PushEquippedItems();
}

void GameMessages::HandlePopEquippedItemsState(RakNet::BitStream* inStream, Entity* entity) {
	InventoryComponent* inv = static_cast<InventoryComponent*>(entity->GetComponent(COMPONENT_TYPE_INVENTORY));
	if (!inv) return;
	inv->PopEquippedItems();
	EntityManager::Instance()->SerializeEntity(entity); // so it updates on client side
}


void GameMessages::HandleClientItemConsumed(RakNet::BitStream* inStream, Entity* entity)
{
	LWOOBJID itemConsumed = LWOOBJID_EMPTY;

	inStream->Read(itemConsumed);

	auto* inventory = static_cast<InventoryComponent*>(entity->GetComponent(COMPONENT_TYPE_INVENTORY));
	
	if (inventory == nullptr)
	{
		return;
	}

	auto* item = inventory->FindItemById(itemConsumed);

	if (item == nullptr)
	{
		return;
	}

	item->Consume();

	auto* missions = static_cast<MissionComponent*>(entity->GetComponent(COMPONENT_TYPE_MISSION));
	if (missions != nullptr)
	{
	    missions->Progress(MissionTaskType::MISSION_TASK_TYPE_FOOD, item->GetLot());
	}
}


void GameMessages::HandleUseNonEquipmentItem(RakNet::BitStream* inStream, Entity* entity) {
	LWOOBJID itemConsumed = LWOOBJID_EMPTY;

	inStream->Read(itemConsumed);
	
	auto* inv = static_cast<InventoryComponent*>(entity->GetComponent(COMPONENT_TYPE_INVENTORY));
	
	if (!inv) return;

	auto* item = inv->FindItemById(itemConsumed);
	if (item == nullptr && TryOpenBrickMode(entity, nullptr, itemConsumed)) return;

	// Using something takes it from its normal bag, so a sold package would never run out.
	if (item == nullptr || IsInBuyback(item))
	{
		return;
	}

	// Dropping a brick on the ground ends up here (NDUIScene::UseItemOn found no target object).
	if (TryOpenBrickMode(entity, item, itemConsumed)) return;

	item->UseNonEquip();
}

void GameMessages::HandleMatchRequest(RakNet::BitStream* inStream, Entity* entity) {
	// Alpha MatchRequest (Deser 0x00bdb270) is just two u32: type (0 = join/leave, 1 = ready) then value. The retail
	// layout (activator, playerChoices string, type, value) is not used.
	uint32_t type = 0;
	uint32_t value = 0;

	inStream->Read(type);
	inStream->Read(value);

	Game::logger->Log("GameMessages", "MatchRequest from %llu: type %u, value %u\n", entity->GetObjectID(), type, value);

	std::vector<Entity*> scriptedActs = EntityManager::Instance()->GetEntitiesByComponent(COMPONENT_TYPE_SCRIPTED_ACTIVITY);
	if (type == 0) { // join
		if (value != 0) {
			for (Entity* scriptedAct : scriptedActs) {
				ScriptedActivityComponent* comp = static_cast<ScriptedActivityComponent*>(scriptedAct->GetComponent(COMPONENT_TYPE_SCRIPTED_ACTIVITY));
				if (!comp) continue;
				if (comp->GetActivityID() == value) {
					comp->PlayerJoin(entity);
				}
			}
		}
		else { // leave the lobby (LeaveLobby sends type 0, value 0)
			for (Entity* scriptedAct : scriptedActs) {
				ScriptedActivityComponent* comp = static_cast<ScriptedActivityComponent*>(scriptedAct->GetComponent(COMPONENT_TYPE_SCRIPTED_ACTIVITY));
				if (!comp || !comp->PlayerIsInQueue(entity)) continue;
				comp->PlayerLeave(entity->GetObjectID());
			}
		}
	}
	else if (type == 1) { // ready/unready
		for (Entity* scriptedAct : scriptedActs) {
			ScriptedActivityComponent* comp = static_cast<ScriptedActivityComponent*>(scriptedAct->GetComponent(COMPONENT_TYPE_SCRIPTED_ACTIVITY));
			if (!comp) continue;
			if (comp->PlayerIsInQueue(entity)) {
				comp->PlayerReady(entity, value);
			}
		}
	}
}

void GameMessages::HandleReportBug(RakNet::BitStream* inStream, Entity* entity) {
	//Definitely not stolen from autogenerated code, no sir:
	std::u16string body;
	std::string clientVersion;
	std::string nOtherPlayerID;
	std::string selection;
	uint32_t messageLength{};

	//Reading:
	inStream->Read(messageLength);

	for (uint32_t i = 0; i < (messageLength); ++i) {
		uint16_t character;
		if (!inStream->Read(character)) break;
		body.push_back(character);
	}

	uint32_t clientVersionLength{};
	inStream->Read(clientVersionLength);
	for (unsigned int k = 0; k < clientVersionLength; k++) {
		unsigned char character;
		if (!inStream->Read(character)) break;
		clientVersion.push_back(character);
	}

	uint32_t nOtherPlayerIDLength{};
	inStream->Read(nOtherPlayerIDLength);
	for (unsigned int k = 0; k < nOtherPlayerIDLength; k++) {
		unsigned char character;
		if (!inStream->Read(character)) break;
		nOtherPlayerID.push_back(character);
	}

	uint32_t selectionLength{};
	inStream->Read(selectionLength);
	for (unsigned int k = 0; k < selectionLength; k++) {
		unsigned char character;
		if (!inStream->Read(character)) break;
		selection.push_back(character);
	}

	try {
		sql::PreparedStatement* insertBug = Database::CreatePreppedStmt("INSERT INTO `bug_reports`(body, client_version, other_player_id, selection) VALUES (?, ?, ?, ?)");
		insertBug->setString(1, GeneralUtils::UTF16ToWTF8(body));
		insertBug->setString(2, clientVersion);
		insertBug->setString(3, nOtherPlayerID);
		insertBug->setString(4, selection);
		insertBug->execute();
		delete insertBug;
	}
	catch (sql::SQLException& e) {
		Game::logger->Log("HandleReportBug", "Couldn't save bug report!\n");
	}
}

void
GameMessages::HandleClientRailMovementReady(RakNet::BitStream *inStream, Entity *entity, const SystemAddress &sysAddr) {
    const auto possibleRails = EntityManager::Instance()->GetEntitiesByComponent(COMPONENT_TYPE_RAIL_ACTIVATOR);
    for (const auto* possibleRail : possibleRails) {
        const auto* rail = possibleRail->GetComponent<RailActivatorComponent>();
        if (rail != nullptr) {
            rail->OnRailMovementReady(entity);
        }
    }
}

void GameMessages::HandleCancelRailMovement(RakNet::BitStream *inStream, Entity *entity, const SystemAddress &sysAddr) {
    const auto immediate = ReadBit(inStream);

    const auto possibleRails = EntityManager::Instance()->GetEntitiesByComponent(COMPONENT_TYPE_RAIL_ACTIVATOR);
    for (const auto* possibleRail : possibleRails) {
        auto* rail = possibleRail->GetComponent<RailActivatorComponent>();
        if (rail != nullptr) {
            rail->OnCancelRailMovement(entity);
        }
    }
}

void GameMessages::HandlePlayerRailArrivedNotification(RakNet::BitStream *inStream, Entity *entity,
													   const SystemAddress &sysAddr) {
	uint32_t pathNameLength{};
	inStream->Read(pathNameLength);

	std::u16string pathName;
	for (auto k = 0; k < pathNameLength; k++) {
		uint16_t c;
		if (!inStream->Read(c)) break;
		pathName.push_back(c);
	}

	int32_t waypointNumber;
	inStream->Read(waypointNumber);

	const auto possibleRails = EntityManager::Instance()->GetEntitiesByComponent(COMPONENT_TYPE_RAIL_ACTIVATOR);
	for (auto* possibleRail : possibleRails) {
		for (CppScripts::Script* script : CppScripts::GetEntityScripts(possibleRail)) {
			script->OnPlayerRailArrived(possibleRail, entity, pathName, waypointNumber);
		}
	}
}

void GameMessages::HandleModifyPlayerZoneStatistic(RakNet::BitStream *inStream, Entity *entity) {
    const auto set = ReadBit(inStream);
    const auto statisticsName = GeneralUtils::ReadWString(inStream);

    // Alpha ModifyPlayerZoneStatistic (937, Deserialize 0x00b9c140): bSet bit, wstring statName,
    // u32 value, u16 zone. Every field is always present (no 1.10.64 default flags).
    int32_t value = 0;
    inStream->Read<int32_t>(value);

    LWOMAPID zone = LWOMAPID_INVALID;
    inStream->Read<LWOMAPID>(zone);

    // Notify the character component that something's changed
    auto* characterComponent = entity->GetComponent<CharacterComponent>();
    if (characterComponent != nullptr) {
        characterComponent->HandleZoneStatisticsUpdate(zone, statisticsName, value);
    }
}

void GameMessages::HandleUpdatePlayerStatistic(RakNet::BitStream* inStream, Entity* entity) {
    int32_t updateID;
    inStream->Read<int32_t>(updateID);

    int64_t updateValue;
    if (ReadBit(inStream)) {
        inStream->Read<int64_t>(updateValue);
    } else {
        updateValue = 1;
    }

    auto* characterComponent = entity->GetComponent<CharacterComponent>();
    if (characterComponent != nullptr) {
        characterComponent->UpdatePlayerStatistic((StatisticID) updateID, (uint64_t) std::max(updateValue, int64_t(0)));
    }
}
