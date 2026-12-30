
#ifndef GAMEMESSAGES_H
#define GAMEMESSAGES_H

#include "dCommonVars.h"
#include "RakNetTypes.h"
#include <string>
#include <vector>
#include <utility>
#include "InventoryComponent.h"
#include "dMessageIdentifiers.h"
#include "AMFFormat.h"
#include "AMFFormat_BitStream.h"
#include "NiQuaternion.h"
#include "PropertySelectQueryProperty.h"
#include "TradingManager.h"
#include "LeaderboardManager.h"
#include "MovingPlatformComponent.h"

class NiQuaternion;
class User;
class Entity;
class NiPoint3;

namespace GameMessages {
	class PropertyDataMessage;
	void SendFireEventClientSide(const LWOOBJID& objectID, const SystemAddress& sysAddr, std::u16string args, const LWOOBJID& object, int64_t param1, int param2, const LWOOBJID& sender);
	void SendTeleport(const LWOOBJID& objectID, const NiPoint3& pos, const NiQuaternion& rot, const SystemAddress& sysAddr, bool bSetRotation = false, bool noGravTeleport = true);
    void SendPlayAnimation(Entity* entity, const std::u16string& animationName, float fPriority = 0.0f, float fScale = 1.0f);
	void SendPlayerReady(Entity * entity, const SystemAddress& sysAddr);
	void SendPlayerAllowedRespawn(LWOOBJID entityID, bool doNotPromptRespawn, const SystemAddress& systemAddress);
	void SendInvalidZoneTransferList(Entity * entity, const SystemAddress& sysAddr, const std::u16string& feedbackURL, const std::u16string& invalidMapTransferList, bool feedbackOnExit, bool feedbackOnInvalidTransfer);
	void SendKnockback(const LWOOBJID& objectID, const LWOOBJID& caster, const LWOOBJID& originator, int knockBackTimeMS, const NiPoint3& vector);

	void SendStartArrangingWithItem(
		Entity* entity,
		const SystemAddress& sysAddr,
		bool bFirstTime = true,
		const LWOOBJID& buildAreaID = LWOOBJID_EMPTY,
		NiPoint3 buildStartPOS = NiPoint3::ZERO,
		int sourceBAG = 0,
		const LWOOBJID& sourceID = LWOOBJID_EMPTY,
		LOT sourceLOT = 0,
		int sourceTYPE = 8,
		const LWOOBJID& targetID = 0,
		LOT targetLOT = 0,
		NiPoint3 targetPOS = NiPoint3::ZERO,
		int targetTYPE = 0
	);

	void SendPlayerSetCameraCyclingMode(const LWOOBJID& objectID, const SystemAddress& sysAddr,
                                     bool bAllowCyclingWhileDeadOnly = true, eCyclingMode cyclingMode = ALLOW_CYCLE_TEAMMATES);

	void SendPlayNDAudioEmitter(Entity* entity, const SystemAddress& sysAddr, std::string audioGUID);

	// Music cues are looked up by name in the client's NDAudio music file. A boredom time of -1 means none.
	void SendActivateNDAudioMusicCue(Entity* entity, const SystemAddress& sysAddr, const std::string& cueName, float boredomTime = -1.0f);
	void SendDeactivateNDAudioMusicCue(Entity* entity, const SystemAddress& sysAddr, const std::string& cueName, bool force = false);
	void SendFlashNDAudioMusicCue(Entity* entity, const SystemAddress& sysAddr, const std::string& cueName);

	void SendStartPathing(Entity* entity);
	void SendAlphaPlatformResync(Entity* entity, const SystemAddress& sysAddr);
	void SendPlatformResync(Entity* entity, const SystemAddress& sysAddr, bool bStopAtDesiredWaypoint = false,
                         int iIndex = 0, int iDesiredWaypointIndex = 1, int nextIndex = 1,
                         MovementPlatformState movementState = MovementPlatformState::Moving);
    	
	void SendRestoreToPostLoadStats(Entity * entity, const SystemAddress& sysAddr);
	void SendServerDoneLoadingAllObjects(Entity * entity, const SystemAddress& sysAddr);
    void SendGMLevelBroadcast(const LWOOBJID& objectID, uint8_t level);
    void SendChatModeUpdate(const LWOOBJID& objectID, uint8_t level, const SystemAddress& sysAddr);
    
	void SendAddItemToInventoryClientSync(Entity* entity, const SystemAddress& sysAddr, LOT lot, uint32_t inventoryType, uint32_t slot, const LWOOBJID& objectID, bool showFlyingLoot, int itemCount, LWOOBJID subKey = LWOOBJID_EMPTY);
	void SendAddItemToInventoryClientSync(Entity* entity, const SystemAddress& sysAddr, Item* item, const LWOOBJID& objectID, bool showFlyingLoot, int itemCount, LWOOBJID subKey = LWOOBJID_EMPTY);
    void SendNotifyClientFlagChange(const LWOOBJID& objectID, int iFlagID, bool bFlag, const SystemAddress& sysAddr);
	void SendChangeObjectWorldState(const LWOOBJID& objectID, int state, const SystemAddress& sysAddr);
	
    void SendOfferMission(const LWOOBJID& entity, const SystemAddress& sysAddr, int32_t missionID, const LWOOBJID& offererID);
    void SendNotifyMission(Entity * entity, const SystemAddress& sysAddr, int missionID, int missionState, bool sendingRewards);
    void SendResetMissions(Entity* entity, const SystemAddress& sysAddr, int missionID);
    void SendNotifyMissionTask(Entity * entity, const SystemAddress& sysAddr, int missionID, int taskMask, std::vector<float> updates);
	void NotifyLevelRewards(LWOOBJID objectID, const SystemAddress& sysAddr, int level, bool sending_rewards);

	void SendModifyLEGOScore(Entity* entity, const SystemAddress& sysAddr, int64_t score, eLootSourceType sourceType);
	void SendUIMessageServerToSingleClient(Entity* entity, const SystemAddress& sysAddr, const std::string& message, NDGFxValue args);
	void SendUIMessageServerToAllClients(const std::string& message, NDGFxValue args);

	void SendPlayEmbeddedEffectOnAllClientsNearObject(Entity* entity, std::u16string effectName, const LWOOBJID& fromObjectID, float radius);
	void SendPlayFXEffect(Entity* entity, int32_t effectID, const std::u16string& effectType, const std::string& name, LWOOBJID secondary, float priority = 1, float scale = 1, bool serialize = true);
	void SendPlayFXEffect(const LWOOBJID& entity, int32_t effectID, const std::u16string& effectType, const std::string& name, LWOOBJID secondary = LWOOBJID_EMPTY, float priority = 1, float scale = 1, bool serialize = true);
	void SendStopFXEffect(Entity* entity, bool killImmediate, std::string name);
	void SendSetSkillRunSpeed(LWOOBJID objectId, int32_t speed, LWOOBJID caster);
	void SendBroadcastTextToChatbox(Entity* entity, const SystemAddress& sysAddr, const std::u16string& attrs, const std::u16string& wsText);
	void SendSetCurrency(Entity* entity, int64_t currency, int lootType, const LWOOBJID& sourceID, const LOT& sourceLOT, int sourceTradeID, bool overrideCurrent, eLootSourceType sourceType);

	void SendRebuildNotifyState(Entity* entity, int prevState, int state, const LWOOBJID& playerID);
	void SendEnableRebuild(Entity* entity, bool enable, bool fail, bool success, int failReason, float duration, const LWOOBJID& playerID);
	void AddActivityOwner(Entity* entity, LWOOBJID& ownerID);
	void SendTerminateInteraction(const LWOOBJID& objectID, eTerminateType type, const LWOOBJID& terminator);
	// Alpha EnableActivity (345): opens/closes a choice build's window on that player's client.
	void SendEnableActivity(const LWOOBJID& objectID, bool enable, bool flag2, const SystemAddress& sysAddr);

	// Alpha loot chests (LWOChestComponent).
	struct LootSelectionItem {
		LWOOBJID key;
		LOT lot;
		int32_t count;
	};
	void SendLootSelectionUpdate(const LWOOBJID& chestID, const std::vector<LootSelectionItem>& items, const SystemAddress& sysAddr);
	void SendLootOpenWindow(const LWOOBJID& chestID, const SystemAddress& sysAddr);
	void SendLootCloseWindow(const LWOOBJID& chestID, const SystemAddress& sysAddr);
	void SendDisplayGuildCreateBox(Entity* player, bool show = true);

	void SendDieNoImplCode(Entity* entity, const LWOOBJID& killerID, const LWOOBJID& lootOwnerID, eKillType killType, std::u16string deathType, float directionRelative_AngleY, float directionRelative_AngleXZ, float directionRelative_Force, bool bClientDeath, bool bSpawnLoot);
	void SendDie(Entity* entity, const LWOOBJID& killerID, const LWOOBJID& lootOwnerID, bool bDieAccepted, eKillType killType, std::u16string deathType, float directionRelative_AngleY, float directionRelative_AngleXZ, float directionRelative_Force, bool bClientDeath, bool bSpawnLoot, float coinSpawnTime);

	void SendSetInventorySize(Entity* entity, int invType, int size);
	
	void SendSetEmoteLockState(Entity* entity, bool bLock, int emoteID);
    void SendSetJetPackMode(Entity* entity, bool use, bool bypassChecks = false, bool doHover = false, int effectID = -1, float airspeed = 10, float maxAirspeed = 15, float verticalVelocity = 1, int warningEffectID = -1);
	void SendResurrect(Entity* entity);
	void SendStop2DAmbientSound(Entity* entity, bool force, std::string audioGUID, bool result = false);
	void SendPlay2DAmbientSound(Entity* entity, std::string audioGUID, bool result = false);
	// Force-stops every 2D ambient sound this player was told to play (call before a world transfer).
	void StopAll2DAmbientSounds(Entity* entity);
	// Drops the play tracking for a player that is leaving the world.
	void Forget2DAmbientSounds(LWOOBJID playerID);
	std::string GetZoneMusicGUID();
	void StartZoneMusic(Entity* player);
	void OnZoneMusicCue(Entity* player, const std::string& cueName, bool active);
	void SendSetNetworkScriptVar(Entity* entity, const SystemAddress& sysAddr, std::string data);
	void SendDropClientLoot(Entity* entity, const LWOOBJID& sourceID, LOT item, int currency, NiPoint3 spawnPos = NiPoint3::ZERO, int count = 1);

	void SendSetPlayerControlScheme(Entity* entity, eControlSceme controlScheme);
	void SendPlayerToPreviousControlScheme(Entity* entity);
	void SendResetPlayerControlScheme(Entity* entity);
	void SendUncastSkill(Entity* entity, TSkillID skillID);
	void SendPlayerReachedRespawnCheckpoint(Entity* entity, const NiPoint3& position, const NiQuaternion& rotation);

	// sysAddr: who to tell, for objects that aren't a player themselves, such as a car
	void SendAddSkill(Entity* entity, TSkillID skillID, int slotID, const SystemAddress& sysAddr = UNASSIGNED_SYSTEM_ADDRESS);
	void SendRemoveSkill(Entity* entity, TSkillID skillID, const SystemAddress& sysAddr = UNASSIGNED_SYSTEM_ADDRESS);

	void SendFinishArrangingWithItem(Entity* entity, const LWOOBJID& buildAreaID);
	void SendModularBuildEnd(Entity* entity);

	void SendVendorOpenWindow(Entity* entity, const SystemAddress& sysAddr);
	void SendVendorStatusUpdate(Entity* entity, const SystemAddress& sysAddr);
	void SendInventorySynch(Entity* entity, const SystemAddress& sysAddr, uint32_t inventoryType, Inventory* inventory);
	void SendVendorTransactionResult(Entity* entity, const SystemAddress& sysAddr);

	void SendRemoveItemFromInventory(Entity* entity, const SystemAddress& sysAddr, LWOOBJID iObjID, LOT templateID, int inventoryType, uint32_t stackCount, uint32_t stackRemaining);
	void SendConsumeClientItem(Entity* entity, bool bSuccess, LWOOBJID item);
	void SendUseItemResult(Entity* entity, LOT templateID, bool useItemResult);
	void SendMoveInventoryBatch(Entity* entity, uint32_t stackCount, int srcInv, int dstInv, const LWOOBJID& iObjID);

	void SendMatchResponse(Entity* entity, const SystemAddress& sysAddr, int response);
	void SendMatchUpdate(Entity* entity, const SystemAddress& sysAddr, std::string data, int type);

	void SendStartCelebrationEffect(Entity* entity, const SystemAddress& sysAddr, int celebrationID);

	// Rails stuff
	void SendSetRailMovement(const LWOOBJID& objectID, bool pathGoForward, std::u16string pathName, uint32_t pathStart,
                             const SystemAddress& sysAddr = UNASSIGNED_SYSTEM_ADDRESS,
                             int32_t railActivatorComponentID = -1, LWOOBJID railActivatorObjectID = LWOOBJID_EMPTY);

	void SendStartRailMovement(const LWOOBJID& objectID, std::u16string pathName, std::u16string startSound,
                               std::u16string loopSound, std::u16string stopSound, const SystemAddress& sysAddr = UNASSIGNED_SYSTEM_ADDRESS,
                               uint32_t pathStart = 0, bool goForward = true, bool damageImmune = true, bool noAggro = true,
                               bool notifyActor = false, bool showNameBillboard = true, bool cameraLocked = true,
                               bool collisionEnabled = true, bool useDB = true, int32_t railComponentID = -1,
                               LWOOBJID railActivatorObjectID = LWOOBJID_EMPTY);

	void HandleClientRailMovementReady(RakNet::BitStream* inStream, Entity* entity, const SystemAddress& sysAddr);
	void HandleCancelRailMovement(RakNet::BitStream* inStream, Entity* entity, const SystemAddress& sysAddr);
	void HandlePlayerRailArrivedNotification(RakNet::BitStream* inStream, Entity* entity, const SystemAddress& sysAddr);

	void SendNotifyClientObject(const LWOOBJID& objectID, std::u16string name, int param1 = 0, int param2 = 0, const LWOOBJID& paramObj = LWOOBJID_EMPTY, std::string paramStr = "", const SystemAddress& sysAddr = UNASSIGNED_SYSTEM_ADDRESS);
	void SendNotifyClientZoneObject(const LWOOBJID& objectID, const std::u16string& name, int param1, int param2, const LWOOBJID& paramObj, const std::string& paramStr, const SystemAddress& sysAddr);

	void SendNotifyClientFailedPrecondition(LWOOBJID objectId, const SystemAddress& sysAddr, const std::u16string& failedReason, int preconditionID);
	
	// The success or failure response sent back to the client will preserve the same value for localID.
	void SendBBBSaveResponse(const LWOOBJID& objectId, const LWOOBJID& localID, unsigned char* buffer, uint32_t bufferSize, const SystemAddress& sysAddr);

	void SendAddBuff(LWOOBJID& objectID, const LWOOBJID& casterID, uint32_t buffID, uint32_t msDuration,
                  bool addImmunity = false, bool cancelOnDamaged = false, bool cancelOnDeath = true,
                  bool cancelOnLogout = false, bool cancelOnRemoveBuff = true, bool cancelOnUi =  false,
                  bool cancelOnUnequip = false, bool cancelOnZone = false, const SystemAddress& sysAddr = UNASSIGNED_SYSTEM_ADDRESS);

	void SendToggleGMInvis(LWOOBJID objectId, bool enabled, const SystemAddress& sysAddr);

	void SendSetName(LWOOBJID objectID, std::u16string name, const SystemAddress& sysAddr);

	// Property messages

	void SendOpenPropertyVendor(LWOOBJID objectId, const SystemAddress& sysAddr);

	void SendOpenPropertyManagment(LWOOBJID objectId, const SystemAddress& sysAddr);

	void SendDownloadPropertyData(LWOOBJID objectId, const PropertyDataMessage& data, const SystemAddress& sysAddr);

	void SendPropertyRentalResponse(LWOOBJID objectId, LWOCLONEID cloneId, uint32_t code, LWOOBJID propertyId, int64_t rentDue, const SystemAddress& sysAddr);

	void SendPropertyModerationStatusUpdate(LWOOBJID objectId, uint32_t status, const std::string& reason, const SystemAddress& sysAddr);
	void SendPropertyModerationActionResponse(LWOOBJID objectId, LWOOBJID actorId, LWOOBJID propertyId, uint32_t result, uint32_t actionType, const std::string& reason, const SystemAddress& sysAddr);

	void SendLockNodeRotation(Entity* entity, std::string nodeName);

	void SendSetBuildMode(LWOOBJID objectId, const SystemAddress& sysAddr, bool start, LWOOBJID playerId, const NiPoint3& startPos);
	void SendSetBuildModeConfirmed(LWOOBJID objectId, const SystemAddress& sysAddr, bool start, bool warnVisitors, bool modePaused, int32_t modeValue, LWOOBJID playerId, NiPoint3 startPos = NiPoint3::ZERO);
	void SendPropertyEditorBegin(LWOOBJID playerId, LWOOBJID propertyId, const SystemAddress& sysAddr);
	void SendPropertyEditorEnd(LWOOBJID playerId, const SystemAddress& sysAddr);

	/**
	 * Alpha showcase build areas: if position lies inside a "buildarea" zone path (type 5), returns the exhibit
	 * pedestal whose exhibit_instance_name matches the path name, else nullptr.
	 */
	Entity* FindBuildAreaExhibit(const NiPoint3& position);

	/**
	 * Opens brick-by-brick on the player's client (alpha ToggleBBB, 791).
	 */
	void SendToggleBBB(LWOOBJID playerId, const SystemAddress& sysAddr, uint32_t mode, bool enable);

	void SendGetModelsOnProperty(LWOOBJID objectId, std::map<LWOOBJID, LWOOBJID> models, const SystemAddress& sysAddr);

	void SendZonePropertyModelEquipped(LWOOBJID objectId, LWOOBJID playerId, LWOOBJID propertyId, const SystemAddress& sysAddr);

	void SendPlaceModelResponse(LWOOBJID objectId, const SystemAddress& sysAddr, NiPoint3 position, LWOOBJID plaque, int32_t response, NiQuaternion rotation);

	void SendPlacePropertyModel(LWOOBJID playerId, LWOOBJID modelItemId, const SystemAddress& sysAddr);

	void SendUGCEquipPreCreateBasedOnEditMode(LWOOBJID objectId, const SystemAddress& sysAddr, int modelCount, LWOOBJID model);
	
	void SendUGCEquipPostDeleteBasedOnEditMode(LWOOBJID objectId, const SystemAddress& sysAddr, LWOOBJID inventoryItem, int itemTotal);

	void HandleSetPropertyAccess(RakNet::BitStream* inStream, Entity* entity, const SystemAddress& sysAddr);

	void HandleUpdatePropertyOrModelForFilterCheck(RakNet::BitStream* inStream, Entity* entity, const SystemAddress& sysAddr);
	void HandleUpdateProperty(RakNet::BitStream* inStream, Entity* entity, const SystemAddress& sysAddr);
	void HandlePropertyModerationAction(RakNet::BitStream* inStream, Entity* entity, const SystemAddress& sysAddr);
	void HandleGetPropertyEditValid(RakNet::BitStream* inStream, Entity* entity, const SystemAddress& sysAddr);

	void HandleQueryPropertyData(RakNet::BitStream* inStream, Entity* entity, const SystemAddress& sysAddr);

	void HandleRequestUseItemOnTarget(RakNet::BitStream* inStream, Entity* entity, const SystemAddress& sysAddr);
	void HandleExhibitQueryCurrentModel(Entity* exhibit, const SystemAddress& sysAddr);
	void HandleExhibitPlacement(Entity* player, Entity* exhibit, LWOOBJID itemToUse, const SystemAddress& sysAddr);
	void HandleOldUseItemOn(RakNet::BitStream* inStream, Entity* entity, const SystemAddress& sysAddr);
	/// Every model the pedestal may show; the client picks one at random on each showcaseRefresh. Empty list clears it.
	/// releaseIfEmpty: with an empty list, also let other pedestals of the same instance show the model it had.
	void SendExhibitModelList(LWOOBJID exhibitId, const std::vector<std::pair<uint64_t, std::u16string>>& models, const SystemAddress& sysAddr, bool broadcast, bool releaseIfEmpty = false);
	void SendExhibitPlacementResponse(LWOOBJID exhibitId, uint32_t result, const SystemAddress& sysAddr);
	void HandleExhibitVote(RakNet::BitStream* inStream, Entity* exhibit, const SystemAddress& sysAddr);
	void SendExhibitVoteResponse(LWOOBJID exhibitId, int32_t responseCode, int32_t blueprintVotes, int64_t ownerReputation, LWOOBJID voterId, int32_t votesSpent, const SystemAddress& sysAddr);
	void SendAdjustVotesLeft(LWOOBJID playerId, int32_t delta, const SystemAddress& sysAddr);
	void SendUpdateReputation(LWOOBJID playerId, uint64_t total, const SystemAddress& sysAddr);
	void HandleDownloadBlueprintMetadataRequest(RakNet::BitStream* inStream, const SystemAddress& sysAddr, LWOOBJID targetObjectID);
	void SendDownloadBlueprintMetadataResponse(LWOOBJID targetObjectID, const SystemAddress& sysAddr, bool success, LWOOBJID blueprintSubKey, uint64_t ugcId, uint32_t accountId, uint32_t characterId, const std::u16string& name);
	void HandleMoveInventoryBatch(RakNet::BitStream* inStream, Entity* entity, const SystemAddress& sysAddr);
	void HandleSetBuildMode(RakNet::BitStream* inStream, Entity* entity, const SystemAddress& sysAddr);
	
	void HandleStartBuildingWithItem(RakNet::BitStream* inStream, Entity* entity, const SystemAddress& sysAddr);

	void HandlePropertyEditorBegin(RakNet::BitStream* inStream, Entity* entity, const SystemAddress& sysAddr);
	
	void HandlePropertyEditorEnd(RakNet::BitStream* inStream, Entity* entity, const SystemAddress& sysAddr);

	void HandlePropertyContentsFromClient(RakNet::BitStream* inStream, Entity* entity, const SystemAddress& sysAddr);

	void HandlePropertyModelEquipped(RakNet::BitStream* inStream, Entity* entity, const SystemAddress& sysAddr);

	void HandlePlacePropertyModel(RakNet::BitStream* inStream, Entity* entity, const SystemAddress& sysAddr);

	void HandleUpdatePropertyModel(RakNet::BitStream* inStream, Entity* entity, const SystemAddress& sysAddr);

	void HandleDeletePropertyModel(RakNet::BitStream* inStream, Entity* entity, const SystemAddress& sysAddr);

	void HandleBBBLoadItemRequest(RakNet::BitStream* inStream, Entity* entity, const SystemAddress& sysAddr);

	void HandleBBBSaveRequest(RakNet::BitStream* inStream, Entity* entity, const SystemAddress& sysAddr);

	void HandlePropertyEntranceSync(RakNet::BitStream* inStream, Entity* entity, const SystemAddress& sysAddr);

	void HandleEnterProperty(RakNet::BitStream* inStream, Entity* entity, const SystemAddress& sysAddr);

	void HandleSetConsumableItem(RakNet::BitStream* inStream, Entity* entity, const SystemAddress& sysAddr);

	void SendPlayCinematic(LWOOBJID objectId, std::u16string pathName, const SystemAddress& sysAddr, 
		bool allowGhostUpdates = true, bool bCloseMultiInteract = true, bool bSendServerNotify = false, bool bUseControlledObjectForAudioListener = false,
		int endBehavior = 0, bool hidePlayerDuringCine = false, float leadIn = -1, bool leavePlayerLockedWhenFinished = false,
		bool lockPlayer = true, bool result = false, bool skipIfSamePath = false, float startTimeAdvance = 0);

	void SendEndCinematic(LWOOBJID objectID, std::u16string pathName, const SystemAddress& sysAddr = UNASSIGNED_SYSTEM_ADDRESS,
                       float leadOut = -1.0f, bool leavePlayerLocked = false);
	void HandleCinematicUpdate(RakNet::BitStream* inStream, Entity* entity, const SystemAddress& sysAddr);

	void SendSetStunned(LWOOBJID objectId, eStunState stateChangeType, const SystemAddress& sysAddr,
		LWOOBJID originator = LWOOBJID_EMPTY, bool bCantAttack = false, bool bCantEquip = false,
		bool bCantInteract = false, bool bCantJump = false, bool bCantMove = false, bool bCantTurn = false,
		bool bCantUseItem = false, bool bDontTerminateInteract = false, bool bIgnoreImmunity = true,
		bool bCantAttackOutChangeWasApplied = false, bool bCantEquipOutChangeWasApplied = false,
		bool bCantInteractOutChangeWasApplied = false, bool bCantJumpOutChangeWasApplied = false,
		bool bCantMoveOutChangeWasApplied = false, bool bCantTurnOutChangeWasApplied = false,
		bool bCantUseItemOutChangeWasApplied = false);

	void SendOrientToAngle(LWOOBJID objectId, bool bRelativeToCurrent, float fAngle, const SystemAddress& sysAddr);

	void SendAddRunSpeedModifier(LWOOBJID objectId, LWOOBJID caster, uint32_t modifier, const SystemAddress& sysAddr);

	void SendRemoveRunSpeedModifier(LWOOBJID objectId, uint32_t modifier, const SystemAddress& sysAddr);

	void SendPropertySelectQuery(LWOOBJID objectId, int32_t navOffset, int32_t totalProperties, bool isUISortRequest, int32_t currentSortType, LWOCLONEID myCloneId, const std::vector<PropertySelectQueryProperty>& entries, const SystemAddress& sysAddr);

	void SendNotifyObject(LWOOBJID objectId, LWOOBJID objIDSender, std::u16string name, const SystemAddress& sysAddr, int param1 = 0, int param2 = 0);

	void HandleVerifyAck(RakNet::BitStream* inStream, Entity* entity, const SystemAddress& sysAddr);

	void SendTeamPickupItem(LWOOBJID objectId, LWOOBJID lootID, LWOOBJID lootOwnerID, const SystemAddress& sysAddr);

	//Trading:
	void SendServerTradeInvite(LWOOBJID objectId, bool bNeedInvitePopUp, LWOOBJID i64Requestor, std::u16string wsName, const SystemAddress& sysAddr);

	void SendServerTradeInitialReply(LWOOBJID objectId, LWOOBJID i64Invitee, int32_t resultType, std::u16string wsName, const SystemAddress& sysAddr);

	void SendServerTradeFinalReply(LWOOBJID objectId, bool bResult, LWOOBJID i64Invitee, std::u16string wsName, const SystemAddress& sysAddr);

	void SendServerTradeAccept(LWOOBJID objectId, bool bFirst, const SystemAddress& sysAddr);

	void SendServerTradeCancel(LWOOBJID objectId, const SystemAddress& sysAddr);

	void SendServerTradeUpdate(LWOOBJID objectId, uint64_t coins, const std::vector<TradeItem>& items, const SystemAddress& sysAddr);

	void HandleClientTradeRequest(RakNet::BitStream* inStream, Entity* entity, const SystemAddress& sysAddr);

	void HandleClientTradeReply(RakNet::BitStream* inStream, Entity* entity, const SystemAddress& sysAddr);

	void HandleClientTradeCancel(RakNet::BitStream* inStream, Entity* entity, const SystemAddress& sysAddr);

	void HandleClientTradeAccept(RakNet::BitStream* inStream, Entity* entity, const SystemAddress& sysAddr);

	void HandleClientTradeUpdate(RakNet::BitStream* inStream, Entity* entity, const SystemAddress& sysAddr);

	//Pets:
	void SendNotifyPetTamingMinigame(LWOOBJID objectId, LWOOBJID petId, LWOOBJID playerTamingId, bool bForceTeleport, uint32_t notifyType, NiPoint3 petsDestPos, NiPoint3 telePos, NiQuaternion teleRot, const SystemAddress& sysAddr);

	void SendNotifyPetTamingPuzzleSelected(LWOOBJID objectId, std::vector<Brick>& bricks, const SystemAddress& sysAddr);

	void SendNotifyTamingModelLoadedOnServer(LWOOBJID objectId, const SystemAddress& sysAddr);

	void SendPetTamingTryBuildResult(LWOOBJID objectId, bool bSuccess, int32_t iNumCorrect, const SystemAddress& sysAddr);

	void SendPetResponse(LWOOBJID objectId, LWOOBJID objIDPet, int32_t iPetCommandType, int32_t iResponse, int32_t iTypeID, const SystemAddress& sysAddr);

	void SendAddPetToPlayer(LWOOBJID objectId, int32_t iElementalType, std::u16string name, LWOOBJID petDBID, LOT petLOT, const SystemAddress& sysAddr);

	void SendRemovePetFromPlayer(LWOOBJID objectId, LWOOBJID petDBID, const SystemAddress& sysAddr);

	void SendRegisterPetID(LWOOBJID objectId, LWOOBJID objID, const SystemAddress& sysAddr);

	void SendRegisterPetDBID(LWOOBJID objectId, LWOOBJID petDBID, const SystemAddress& sysAddr);

	void SendMarkInventoryItemAsActive(LWOOBJID objectId, bool bActive, int32_t iType, LWOOBJID itemID, const SystemAddress& sysAddr);

	void SendClientExitTamingMinigame(LWOOBJID objectId, bool bVoluntaryExit, const SystemAddress& sysAddr);

	void SendShowPetActionButton(LWOOBJID objectId, int32_t buttonLabel, bool bShow, const SystemAddress& sysAddr);

	void SendPlayEmote(LWOOBJID objectId, int32_t emoteID, LWOOBJID target, const SystemAddress& sysAddr);

	void SendBouncerActiveStatus(LWOOBJID objectId, bool bActive, const SystemAddress& sysAddr);

	void SendRequestClientBounce(LWOOBJID bouncerId, LWOOBJID bounceTargetId, const NiPoint3& targetPos, bool bAllBounced, const SystemAddress& sysAddr);

	void SendSetPetName(LWOOBJID objectId, std::u16string name, LWOOBJID petDBID, const SystemAddress& sysAddr);

	void SendPetNameRejected(LWOOBJID objectId, const SystemAddress& sysAddr);

	void SendSetPetNameModerated(LWOOBJID objectId, LWOOBJID petDBID, int32_t nModerationStatus, const SystemAddress& sysAddr);

	void SendPetNameChanged(LWOOBJID objectId, int32_t moderationStatus, std::u16string name, std::u16string ownerName, const SystemAddress& sysAddr);

	void HandleClientExitTamingMinigame(RakNet::BitStream* inStream, Entity* entity, const SystemAddress& sysAddr);

	void HandleStartServerPetMinigameTimer(RakNet::BitStream* inStream, Entity* entity, const SystemAddress& sysAddr);

	void HandlePetTamingTryBuild(RakNet::BitStream* inStream, Entity* entity, const SystemAddress& sysAddr);

	void HandleNotifyTamingBuildSuccess(RakNet::BitStream* inStream, Entity* entity, const SystemAddress& sysAddr);

	void HandleRequestSetPetName(RakNet::BitStream* inStream, Entity* entity, const SystemAddress& sysAddr);

	void HandleCommandPet(RakNet::BitStream* inStream, Entity* entity, const SystemAddress& sysAddr);

	void HandleDespawnPet(RakNet::BitStream* inStream, Entity* entity, const SystemAddress& sysAddr);

	void HandleMessageBoxResponse(RakNet::BitStream* inStream, Entity* entity, const SystemAddress& sysAddr);

	void HandleChoiceBoxRespond(RakNet::BitStream* inStream, Entity* entity, const SystemAddress& sysAddr);

	void SendDisplayZoneSummary(LWOOBJID objectId, const SystemAddress& sysAddr, bool isPropertyMap = false, bool isZoneStart = false, LWOOBJID sender = LWOOBJID_EMPTY);

	//UI:
	void SendNotifyNotEnoughInvSpace(LWOOBJID objectId, uint32_t freeSlotsNeeded, eInventoryType inventoryType, const SystemAddress& sysAddr);

	void SendDisplayMessageBox(LWOOBJID objectId, bool bShow, LWOOBJID callbackClient, const std::u16string& identifier, int32_t imageID, const std::u16string& text, const std::u16string& userData, const SystemAddress& sysAddr);

	void SendDisplayChatBubble(LWOOBJID objectId, const std::u16string& text, const SystemAddress& sysAddr);

	//Racing:
	void HandleModuleAssemblyQueryData(RakNet::BitStream* inStream, Entity* entity, const SystemAddress& sysAddr);

	void HandleModularAssemblyNIFCompleted(RakNet::BitStream* inStream, Entity* entity, const SystemAddress& sysAddr);

	void HandleVehicleSetWheelLockState(RakNet::BitStream* inStream, Entity* entity, const SystemAddress& sysAddr);

	void HandleRacingClientReady(RakNet::BitStream* inStream, Entity* entity, const SystemAddress& sysAddr);

	void HandleAcknowledgePossession(RakNet::BitStream* inStream, Entity* entity, const SystemAddress& sysAddr);

	void HandleRequestDie(RakNet::BitStream* inStream, Entity* entity, const SystemAddress& sysAddr);

	void HandleVehicleNotifyServerAddPassiveBoostAction(RakNet::BitStream* inStream, Entity* entity, const SystemAddress& sysAddr);

	void HandleVehicleNotifyServerRemovePassiveBoostAction(RakNet::BitStream* inStream, Entity* entity, const SystemAddress& sysAddr);

	void HandleRacingPlayerInfoResetFinished(RakNet::BitStream* inStream, Entity* entity, const SystemAddress& sysAddr);

	void HandleVehicleNotifyHitImaginationServer(RakNet::BitStream* inStream, Entity* entity, const SystemAddress& sysAddr);

	void SendModuleAssemblyDBDataForClient(LWOOBJID objectId, LWOOBJID assemblyID, const std::u16string& data, const SystemAddress& sysAddr);

	void SendPrepareForPossession(LWOOBJID objectId, LWOOBJID objToPossess, const SystemAddress& sysAddr);

	void HandleReadyToPossess(RakNet::BitStream* inStream, Entity* entity, const SystemAddress& sysAddr);

	void SendSetPossessedObject(LWOOBJID objectId, LWOOBJID possessedObject, const SystemAddress& sysAddr);

	void SendNotifyVehicleOfRacingObject(LWOOBJID objectId, LWOOBJID racingObjectID, const SystemAddress& sysAddr);

	void SendRacingPlayerLoaded(LWOOBJID objectId, LWOOBJID playerID, LWOOBJID vehicleID, const SystemAddress& sysAddr);

	void SendVehicleLockInput(LWOOBJID objectId, bool bLockWheels, const SystemAddress& sysAddr);
	void HandleRacingPlayerClientEvent(RakNet::BitStream* inStream, Entity* entity, const SystemAddress& sysAddr);
	void SendVehicleUnlockInput(LWOOBJID objectId, bool bLockWheels, const SystemAddress& sysAddr);

	void SendVehicleSetWheelLockState(LWOOBJID objectId, bool bExtraFriction, bool bLocked, const SystemAddress& sysAddr);

	void SendRacingSetPlayerResetInfo(LWOOBJID objectId, int32_t currentLap, uint32_t furthestResetPlane, LWOOBJID playerID, NiPoint3 respawnPos, uint32_t upcomingPlane, const SystemAddress& sysAddr);

	void SendRacingResetPlayerToLastReset(LWOOBJID objectId, LWOOBJID playerID, const SystemAddress& sysAddr);

	void SendNotifyRacingClient(LWOOBJID objectId, int32_t eventType, int32_t param1, LWOOBJID paramObj, std::u16string paramStr, LWOOBJID singleClient, const SystemAddress& sysAddr);

	void SendActivityEnter(LWOOBJID objectId, const SystemAddress& sysAddr);
	void SendActivityStart(LWOOBJID objectId, const SystemAddress& sysAddr);
	void SendActivityExit(LWOOBJID objectId, const SystemAddress& sysAddr);
	void SendActivityStop(LWOOBJID objectId, bool bExit, bool bUserCancel, const SystemAddress& sysAddr);
	void SendActivityPause(LWOOBJID objectId, bool pause = false, const SystemAddress& sysAddr = UNASSIGNED_SYSTEM_ADDRESS);
	void SendStartActivityTime(LWOOBJID objectId, float_t startTime, const SystemAddress& sysAddr = UNASSIGNED_SYSTEM_ADDRESS);
	void SendRequestActivityEnter(LWOOBJID objectId, const SystemAddress& sysAddr, bool bStart, LWOOBJID userID);

	// SG:

	void SendSetShootingGalleryParams(LWOOBJID objectId, const SystemAddress& sysAddr,
		float cameraFOV,
		float cooldown,
		float minDistance,
		NiPoint3 muzzlePosOffset,
		NiPoint3 playerPosOffset,
		float projectileVelocity,
		float timeLimit,
		bool bUseLeaderboards
	);

	void SendNotifyClientShootingGalleryScore(LWOOBJID objectId, const SystemAddress& sysAddr,
		float addTime,
		int32_t score,
		LWOOBJID target,
		NiPoint3 targetPos
	);

	void HandleUpdateShootingGalleryRotation(RakNet::BitStream* inStream, Entity* entity, const SystemAddress& sysAddr);
	void HandleShootingGalleryFire(RakNet::BitStream* inStream, Entity* entity, const SystemAddress& sysAddr);

    // Leaderboards
    void SendActivitySummaryLeaderboardData(const LWOOBJID& objectID, const Leaderboard* leaderboard,
                                            const SystemAddress& sysAddr = UNASSIGNED_SYSTEM_ADDRESS);
    void HandleActivitySummaryLeaderboardData(RakNet::BitStream* instream, Entity* entity, const SystemAddress& sysAddr);
    void SendRequestActivitySummaryLeaderboardData(const LWOOBJID& objectID, const LWOOBJID& targetID,
                                                   const SystemAddress& sysAddr, const int32_t& gameID = 0,
                                                   const int32_t& queryType = 1, const int32_t& resultsEnd = 10,
                                                   const int32_t& resultsStart = 0, bool weekly = false);
    void HandleRequestActivitySummaryLeaderboardData(RakNet::BitStream* inStream, Entity* entity, const SystemAddress& sysAddr);
    void HandleActivityStateChangeRequest(RakNet::BitStream* inStream, Entity* entity);

	void SendVehicleAddPassiveBoostAction(LWOOBJID objectId, const SystemAddress& sysAddr);

	void SendVehicleRemovePassiveBoostAction(LWOOBJID objectId, const SystemAddress& sysAddr);

	void SendVehicleNotifyFinishedRace(LWOOBJID objectId, const SystemAddress& sysAddr);

	//NT:
	
	void HandleRequestMoveItemBetweenInventoryTypes(RakNet::BitStream* inStream, Entity* entity, const SystemAddress& sysAddr);

	void SendShowActivityCountdown(LWOOBJID objectId, bool bPlayAdditionalSound, bool bPlayCountdownSound, std::u16string sndName, int32_t stateToPlaySoundOn, const SystemAddress& sysAddr);

    //Handlers:
    
	void HandleToggleGhostReferenceOverride(RakNet::BitStream* inStream, Entity* entity, const SystemAddress& sysAddr);
	void HandleSetGhostReferencePosition(RakNet::BitStream* inStream, Entity* entity, const SystemAddress& sysAddr);

	void HandleBuyFromVendor(RakNet::BitStream* inStream, Entity* entity, const SystemAddress& sysAddr);
	void HandleSellToVendor(RakNet::BitStream* inStream, Entity* entity, const SystemAddress& sysAddr);
	void HandleBuybackFromVendor(RakNet::BitStream* inStream, Entity* entity, const SystemAddress& sysAddr);
	void HandleParseChatMessage(RakNet::BitStream* inStream, Entity* entity, const SystemAddress& sysAddr);
    void HandleToggleGhostReffrenceOverride(RakNet::BitStream* inStream, Entity* entity, const SystemAddress& sysAddr);
    void HandleSetGhostReffrenceOverride(RakNet::BitStream* inStream, Entity* entity, const SystemAddress& sysAddr);
    void HandleFireEventServerSide(RakNet::BitStream* inStream, Entity* entity, const SystemAddress& sysAddr);
    void HandleRequestPlatformResync(RakNet::BitStream* inStream, Entity* entity, const SystemAddress& sysAddr);
	void HandleRebuildCancel(RakNet::BitStream* inStream, Entity* entity, const SystemAddress& sysAddr);
    void HandleRequestUse(RakNet::BitStream* inStream, Entity* entity, const SystemAddress& sysAddr);
    void HandlePlayEmote(RakNet::BitStream* inStream, Entity* entity);
	void HandleModularBuildConvertModel(RakNet::BitStream* inStream, Entity* entity, const SystemAddress& sysAddr);
    void HandleSetFlag(RakNet::BitStream* inStream, Entity* entity);
    void HandleSetTooltipFlag(RakNet::BitStream* inStream, Entity* entity);
    void HandleRespondToMission(RakNet::BitStream* inStream, Entity* entity, const SystemAddress& sysAddr);
    void HandleMissionDialogOK(RakNet::BitStream* inStream, Entity* entity, const SystemAddress& sysAddr);
    void HandleRequestLinkedMission(RakNet::BitStream* inStream, Entity* entity, const SystemAddress& sysAddr);
    void HandleHasBeenCollected(RakNet::BitStream* inStream, Entity* entity, const SystemAddress& sysAddr);
	void HandleNotifyServerLevelProcessingComplete(RakNet::BitStream* inStream, Entity* entity);
	void HandlePickupCurrency(RakNet::BitStream* inStream, Entity* entity);
	void HandleRequestDie(RakNet::BitStream* inStream, Entity* entity);
	void HandleEquipItem(RakNet::BitStream* inStream, Entity* entity);
	void HandleUnequipItem(RakNet::BitStream* inStream, Entity* entity);
	void HandleRemoveItemFromInventory(RakNet::BitStream* inStream, Entity* entity, const SystemAddress& sysAddr);
	void HandleMoveItemInInventory(RakNet::BitStream* inStream, Entity* entity);
	void HandleMoveItemBetweenInventoryTypes(RakNet::BitStream* inStream, Entity* entity, const SystemAddress& sysAddr);
	void HandleBuildModeSet(RakNet::BitStream* inStream, Entity* entity);
	void HandleModularBuildFinish(RakNet::BitStream* inStream, Entity* entity, const SystemAddress& sysAddr);
	void HandleDoneArrangingWithItem(RakNet::BitStream* inStream, Entity* entity, const SystemAddress& sysAddr);
	void HandleModularBuildMoveAndEquip(RakNet::BitStream* inStream, Entity* entity, const SystemAddress& sysAddr);
	void HandlePickupItem(RakNet::BitStream* inStream, Entity* entity);
	void HandleResurrect(RakNet::BitStream* inStream, Entity* entity);
	void HandleModifyPlayerZoneStatistic(RakNet::BitStream* inStream, Entity* entity);
	void HandleUpdatePlayerStatistic(RakNet::BitStream* inStream, Entity* entity);

	void HandlePushEquippedItemsState(RakNet::BitStream* inStream, Entity* entity);

	void HandlePopEquippedItemsState(RakNet::BitStream* inStream, Entity* entity);

	void HandleClientItemConsumed(RakNet::BitStream* inStream, Entity* entity);
	
	void HandleUseNonEquipmentItem(RakNet::BitStream* inStream, Entity* entity);

	void HandleMatchRequest(RakNet::BitStream* inStream, Entity* entity);

	void HandleReportBug(RakNet::BitStream* inStream, Entity* entity);

		/*  Message to synchronize a skill cast */
		class EchoSyncSkill {
			static const GAME_MSG MsgID = GAME_MSG_ECHO_SYNC_SKILL;

    		public:
				EchoSyncSkill() {
					bDone = false;
				}

							EchoSyncSkill(std::string _sBitStream, unsigned int _uiBehaviorHandle, unsigned int _uiSkillHandle, bool _bDone = false) {
					bDone = _bDone;
					sBitStream = _sBitStream;
					uiBehaviorHandle = _uiBehaviorHandle;
					uiSkillHandle = _uiSkillHandle;
				}

				EchoSyncSkill(RakNet::BitStream* stream) {
					bDone = false;

					 Deserialize(stream);
				}

				~EchoSyncSkill() { 
				}
			
				void Serialize(RakNet::BitStream* stream) {
					stream->Write((unsigned short)MsgID);

					// alpha (1011/1012, 0x00bb0720): no bDone bit
					uint32_t sBitStreamLength = sBitStream.length();
					stream->Write(sBitStreamLength);
					for (unsigned int k = 0; k < sBitStreamLength; k++) {
						stream->Write(sBitStream[k]);
					}

					stream->Write(uiBehaviorHandle);
					stream->Write(uiSkillHandle);
				}
			
				bool Deserialize(RakNet::BitStream* stream) {
					// alpha (1011/1012, 0x00bb05f0): no bDone bit
					uint32_t sBitStreamLength{};
					stream->Read(sBitStreamLength);
					for (unsigned int k = 0; k < sBitStreamLength; k++) {
						unsigned char character;
						if (!stream->Read(character)) break;
						sBitStream.push_back(character);
					}

					stream->Read(uiBehaviorHandle);
					stream->Read(uiSkillHandle);

					return true;
				}

				bool bDone{};
				std::string sBitStream{};
				unsigned int uiBehaviorHandle{};
				unsigned int uiSkillHandle{};
		};

	/*  Message to synchronize a skill cast */
		class SyncSkill {
			static const GAME_MSG MsgID = GAME_MSG_SYNC_SKILL;

    		public:
				SyncSkill() {
					bDone = false;
				}

				SyncSkill(std::string _sBitStream, unsigned int _uiBehaviorHandle, unsigned int _uiSkillHandle, bool _bDone = false) {
					bDone = _bDone;
					sBitStream = _sBitStream;
					uiBehaviorHandle = _uiBehaviorHandle;
					uiSkillHandle = _uiSkillHandle;
				}

				SyncSkill(RakNet::BitStream* stream) {
					bDone = false;
					Deserialize(stream);
				}

				~SyncSkill() { 
				}
			
				void Serialize(RakNet::BitStream* stream) {
					stream->Write((unsigned short)MsgID);

					// alpha (1011/1012, 0x00bb0720): no bDone bit
					uint32_t sBitStreamLength = sBitStream.length();
					stream->Write(sBitStreamLength);
					for (unsigned int k = 0; k < sBitStreamLength; k++) {
						stream->Write(sBitStream[k]);
					}

					stream->Write(uiBehaviorHandle);
					stream->Write(uiSkillHandle);
				}
			
				bool Deserialize(RakNet::BitStream* stream) {
					// alpha (1011/1012, 0x00bb05f0): no bDone bit
					uint32_t sBitStreamLength{};
					stream->Read(sBitStreamLength);
					for (unsigned int k = 0; k < sBitStreamLength; k++) {
						unsigned char character;
						if (!stream->Read(character)) break;
						sBitStream.push_back(character);
					}

					stream->Read(uiBehaviorHandle);
					stream->Read(uiSkillHandle);

					return true;
				}

				bool bDone{};
				std::string sBitStream{};
				unsigned int uiBehaviorHandle{};
				unsigned int uiSkillHandle{};
		};

	/*  Notifying the server that a locally owned projectil impacted. Sent to the caster of the projectile
		should always be the local char. */
		class RequestServerProjectileImpact {
			static const GAME_MSG MsgID = GAME_MSG_REQUEST_SERVER_PROJECTILE_IMPACT;

    		public:
				RequestServerProjectileImpact() {
					i64LocalID = LWOOBJID_EMPTY;
					i64TargetID = LWOOBJID_EMPTY;
				}

				RequestServerProjectileImpact(std::string _sBitStream, LWOOBJID _i64LocalID = LWOOBJID_EMPTY, LWOOBJID _i64TargetID = LWOOBJID_EMPTY) {
					i64LocalID = _i64LocalID;
					i64TargetID = _i64TargetID;
					sBitStream = _sBitStream;
				}

				RequestServerProjectileImpact(RakNet::BitStream* stream) {
					i64LocalID = LWOOBJID_EMPTY;
					i64TargetID = LWOOBJID_EMPTY;

					 Deserialize(stream);
				}

				~RequestServerProjectileImpact() { 
				}
			
				// Alpha RequestServerProjectileImpact (1015, client reader 0x00bb10a0 / writer 0x00bb11d0): plain
				// u64 local projectile id, u64 target id, u32 length, then the skill bytes. There are no
				// "is default" flag bits; reading them misaligned the length, and the byte loop below then ran
				// for hundreds of millions of iterations and froze the server for seconds.
				void Serialize(RakNet::BitStream* stream) {
					stream->Write((unsigned short)MsgID);

					stream->Write(i64LocalID);
					stream->Write(i64TargetID);

					uint32_t sBitStreamLength = sBitStream.length();
					stream->Write(sBitStreamLength);
					for (unsigned int k = 0; k < sBitStreamLength; k++) {
						stream->Write(sBitStream[k]);
					}

				}

				bool Deserialize(RakNet::BitStream* stream) {
					if (!stream->Read(i64LocalID)) return false;
					if (!stream->Read(i64TargetID)) return false;

					uint32_t sBitStreamLength{};
					if (!stream->Read(sBitStreamLength)) return false;

					// Never trust the length past what is actually in the packet.
					const uint32_t available = BITS_TO_BYTES(stream->GetNumberOfUnreadBits());
					if (sBitStreamLength > available) sBitStreamLength = available;

					sBitStream.reserve(sBitStreamLength);
					for (unsigned int k = 0; k < sBitStreamLength; k++) {
						unsigned char character;
						if (!stream->Read(character)) break;
						sBitStream.push_back(character);
					}

					return true;
				}

				LWOOBJID i64LocalID;
				LWOOBJID i64TargetID;
				std::string sBitStream;
		};

	/*  Tell a client local projectile to impact */
		class DoClientProjectileImpact {
			static const GAME_MSG MsgID = GAME_MSG_DO_CLIENT_PROJECTILE_IMPACT;

    		public:
				DoClientProjectileImpact() {
					i64OrgID = LWOOBJID_EMPTY;
					i64OwnerID = LWOOBJID_EMPTY;
					i64TargetID = LWOOBJID_EMPTY;
				}

							DoClientProjectileImpact(std::string _sBitStream, LWOOBJID _i64OrgID = LWOOBJID_EMPTY, LWOOBJID _i64OwnerID = LWOOBJID_EMPTY, LWOOBJID _i64TargetID = LWOOBJID_EMPTY) {
					i64OrgID = _i64OrgID;
					i64OwnerID = _i64OwnerID;
					i64TargetID = _i64TargetID;
					sBitStream = _sBitStream;
				}

				DoClientProjectileImpact(RakNet::BitStream* stream) {
					i64OrgID = LWOOBJID_EMPTY;
					i64OwnerID = LWOOBJID_EMPTY;
					i64TargetID = LWOOBJID_EMPTY;

					 Deserialize(stream);
				}

				~DoClientProjectileImpact() { 
				}
			
				void Serialize(RakNet::BitStream* stream) {
					stream->Write((unsigned short)MsgID);

					stream->Write(i64OrgID != LWOOBJID_EMPTY);
					if (i64OrgID != LWOOBJID_EMPTY) stream->Write(i64OrgID);

					stream->Write(i64OwnerID != LWOOBJID_EMPTY);
					if (i64OwnerID != LWOOBJID_EMPTY) stream->Write(i64OwnerID);

					stream->Write(i64TargetID != LWOOBJID_EMPTY);
					if (i64TargetID != LWOOBJID_EMPTY) stream->Write(i64TargetID);

					uint32_t sBitStreamLength = sBitStream.length();
					stream->Write(sBitStreamLength);
					for (unsigned int k = 0; k < sBitStreamLength; k++) {
						stream->Write(sBitStream[k]);
					}

				}
			
				bool Deserialize(RakNet::BitStream* stream) {
					bool i64OrgIDIsDefault{};
					stream->Read(i64OrgIDIsDefault);
					if (i64OrgIDIsDefault != 0) stream->Read(i64OrgID);

					bool i64OwnerIDIsDefault{};
					stream->Read(i64OwnerIDIsDefault);
					if (i64OwnerIDIsDefault != 0) stream->Read(i64OwnerID);

					bool i64TargetIDIsDefault{};
					stream->Read(i64TargetIDIsDefault);
					if (i64TargetIDIsDefault != 0) stream->Read(i64TargetID);

					uint32_t sBitStreamLength{};
					stream->Read(sBitStreamLength);
					for (unsigned int k = 0; k < sBitStreamLength; k++) {
						unsigned char character;
						if (!stream->Read(character)) break;
						sBitStream.push_back(character);
					}


					return true;
				}

				LWOOBJID i64OrgID;
				LWOOBJID i64OwnerID;
				LWOOBJID i64TargetID;
				std::string sBitStream;
		};
	
	/*  Same as start skill but with different network options. An echo down to other clients that need to play the skill. */
	class EchoStartSkill {
		static const GAME_MSG MsgID = GAME_MSG_ECHO_START_SKILL;

		public:
			EchoStartSkill() {
				bUsedMouse = false;
				fCasterLatency = 0.0f;
				iCastType = 0;
				lastClickedPosit = NiPoint3::ZERO;
				optionalTargetID = LWOOBJID_EMPTY;
				originatorRot = NiQuaternion::IDENTITY;
				uiSkillHandle = 0;
			}

						EchoStartSkill(LWOOBJID _optionalOriginatorID, std::string _sBitStream, TSkillID _skillID, bool _bUsedMouse = false, float _fCasterLatency = 0.0f, int _iCastType = 0, NiPoint3 _lastClickedPosit = NiPoint3::ZERO, LWOOBJID _optionalTargetID = LWOOBJID_EMPTY, NiQuaternion _originatorRot = NiQuaternion::IDENTITY, unsigned int _uiSkillHandle = 0) {
				bUsedMouse = _bUsedMouse;
				fCasterLatency = _fCasterLatency;
				iCastType = _iCastType;
				lastClickedPosit = _lastClickedPosit;
				optionalOriginatorID = _optionalOriginatorID;
				optionalTargetID = _optionalTargetID;
				originatorRot = _originatorRot;
				sBitStream = _sBitStream;
				skillID = _skillID;
				uiSkillHandle = _uiSkillHandle;
			}

			EchoStartSkill(RakNet::BitStream* stream) {
				bUsedMouse = false;
				fCasterLatency = 0.0f;
				iCastType = 0;
				lastClickedPosit = NiPoint3::ZERO;
				optionalTargetID = LWOOBJID_EMPTY;
				originatorRot = NiQuaternion::IDENTITY;
				uiSkillHandle = 0;

					Deserialize(stream);
			}

			~EchoStartSkill() { 
			}
			
			void Serialize(RakNet::BitStream* stream) {
				stream->Write((unsigned short)MsgID);

				// Alpha StartSkill/EchoStartSkill (100/99, Serialize 0x00a97e20): every field is always
				// present (no 1.10.64 default flags), in this order.
				stream->Write(bUsedMouse);
				stream->Write(fCasterLatency);
				stream->Write(iCastType);
				stream->Write(lastClickedPosit.x);
				stream->Write(lastClickedPosit.y);
				stream->Write(lastClickedPosit.z);
				stream->Write(optionalOriginatorID);
				stream->Write(optionalTargetID);
				stream->Write(originatorRot.w);
				stream->Write(originatorRot.x);
				stream->Write(originatorRot.y);
				stream->Write(originatorRot.z);
				uint32_t sBitStreamLength = sBitStream.length();
				stream->Write(sBitStreamLength);
				for (unsigned int k = 0; k < sBitStreamLength; k++) {
					stream->Write(sBitStream[k]);
				}
				stream->Write(skillID);
				stream->Write(succeeded);
				stream->Write(timeToRecast);
				stream->Write(uiSkillHandle);
			}
			
			bool Deserialize(RakNet::BitStream* stream) {
				stream->Read(bUsedMouse);
				stream->Read(fCasterLatency);
				stream->Read(iCastType);
				stream->Read(lastClickedPosit.x);
				stream->Read(lastClickedPosit.y);
				stream->Read(lastClickedPosit.z);
				stream->Read(optionalOriginatorID);
				stream->Read(optionalTargetID);
				stream->Read(originatorRot.w);
				stream->Read(originatorRot.x);
				stream->Read(originatorRot.y);
				stream->Read(originatorRot.z);
				uint32_t sBitStreamLength{};
				stream->Read(sBitStreamLength);
				for (unsigned int k = 0; k < sBitStreamLength; k++) {
					unsigned char character;
					if (!stream->Read(character)) return false;
					sBitStream.push_back(character);
				}
				stream->Read(skillID);
				stream->Read(succeeded);
				stream->Read(timeToRecast);
				stream->Read(uiSkillHandle);

				return true;
			}

			bool succeeded = true;
			float timeToRecast = 0.0f;

			bool bUsedMouse;
			float fCasterLatency;
			int iCastType;
			NiPoint3 lastClickedPosit;
			LWOOBJID optionalOriginatorID;
			LWOOBJID optionalTargetID;
			NiQuaternion originatorRot;
			std::string sBitStream;
			TSkillID skillID;
			unsigned int uiSkillHandle;
	};

	/*  Same as sync skill but with different network options. An echo down to other clients that need to play the skill. */
	class StartSkill {
		static const GAME_MSG MsgID = GAME_MSG_START_SKILL;

		public:
			StartSkill() {
				bUsedMouse = false;
				consumableItemID = LWOOBJID_EMPTY;
				fCasterLatency = 0.0f;
				iCastType = 0;
				lastClickedPosit = NiPoint3::ZERO;
				optionalTargetID = LWOOBJID_EMPTY;
				originatorRot = NiQuaternion::IDENTITY;
				uiSkillHandle = 0;
			}

						StartSkill(LWOOBJID _optionalOriginatorID, std::string _sBitStream, TSkillID _skillID, bool _bUsedMouse = false, LWOOBJID _consumableItemID = LWOOBJID_EMPTY, float _fCasterLatency = 0.0f, int _iCastType = 0, NiPoint3 _lastClickedPosit = NiPoint3::ZERO, LWOOBJID _optionalTargetID = LWOOBJID_EMPTY, NiQuaternion _originatorRot = NiQuaternion::IDENTITY, unsigned int _uiSkillHandle = 0) {
				bUsedMouse = _bUsedMouse;
				consumableItemID = _consumableItemID;
				fCasterLatency = _fCasterLatency;
				iCastType = _iCastType;
				lastClickedPosit = _lastClickedPosit;
				optionalOriginatorID = _optionalOriginatorID;
				optionalTargetID = _optionalTargetID;
				originatorRot = _originatorRot;
				sBitStream = _sBitStream;
				skillID = _skillID;
				uiSkillHandle = _uiSkillHandle;
			}

			StartSkill(RakNet::BitStream* stream) {
				bUsedMouse = false;
				consumableItemID = LWOOBJID_EMPTY;
				fCasterLatency = 0.0f;
				iCastType = 0;
				lastClickedPosit = NiPoint3::ZERO;
				optionalTargetID = LWOOBJID_EMPTY;
				originatorRot = NiQuaternion::IDENTITY;
				uiSkillHandle = 0;

					Deserialize(stream);
			}

			~StartSkill() { 
			}
			
			void Serialize(RakNet::BitStream* stream) {
				stream->Write((unsigned short)MsgID);

				// Alpha StartSkill/EchoStartSkill (100/99, Serialize 0x00a97e20): every field is always
				// present (no 1.10.64 default flags), in this order.
				stream->Write(bUsedMouse);
				stream->Write(fCasterLatency);
				stream->Write(iCastType);
				stream->Write(lastClickedPosit.x);
				stream->Write(lastClickedPosit.y);
				stream->Write(lastClickedPosit.z);
				stream->Write(optionalOriginatorID);
				stream->Write(optionalTargetID);
				stream->Write(originatorRot.w);
				stream->Write(originatorRot.x);
				stream->Write(originatorRot.y);
				stream->Write(originatorRot.z);
				uint32_t sBitStreamLength = sBitStream.length();
				stream->Write(sBitStreamLength);
				for (unsigned int k = 0; k < sBitStreamLength; k++) {
					stream->Write(sBitStream[k]);
				}
				stream->Write(skillID);
				stream->Write(succeeded);
				stream->Write(timeToRecast);
				stream->Write(uiSkillHandle);
			}
			
			bool Deserialize(RakNet::BitStream* stream) {
				stream->Read(bUsedMouse);
				stream->Read(fCasterLatency);
				stream->Read(iCastType);
				stream->Read(lastClickedPosit.x);
				stream->Read(lastClickedPosit.y);
				stream->Read(lastClickedPosit.z);
				stream->Read(optionalOriginatorID);
				stream->Read(optionalTargetID);
				stream->Read(originatorRot.w);
				stream->Read(originatorRot.x);
				stream->Read(originatorRot.y);
				stream->Read(originatorRot.z);
				uint32_t sBitStreamLength{};
				stream->Read(sBitStreamLength);
				for (unsigned int k = 0; k < sBitStreamLength; k++) {
					unsigned char character;
					if (!stream->Read(character)) return false;
					sBitStream.push_back(character);
				}
				stream->Read(skillID);
				stream->Read(succeeded);
				stream->Read(timeToRecast);
				stream->Read(uiSkillHandle);

				return true;
			}

			bool succeeded = true;
			float timeToRecast = 0.0f;

			bool bUsedMouse = false;
			LWOOBJID consumableItemID{};
			float fCasterLatency{};
			int iCastType{};
			NiPoint3 lastClickedPosit{};
			LWOOBJID optionalOriginatorID{};
			LWOOBJID optionalTargetID{};
			NiQuaternion originatorRot{};
			std::string sBitStream = "";
			TSkillID skillID = 0;
			unsigned int uiSkillHandle = 0;
	};
};


	

#endif // GAMEMESSAGES_H
