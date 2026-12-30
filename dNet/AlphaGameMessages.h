// Generated from reference_only/gamemessages/id-map.md + serialization/*.md (0.179.12 alpha).
// GameMessage ids whose alpha Serialize/Deserialize carries a real BitStream payload. Every other
// registered id uses an empty (de)serializer, so the client reads nothing after the id.
#pragma once
#include <cstdint>

namespace AlphaGameMessages {
	inline bool HasPayload(uint32_t id) {
		switch (id) {
		case 15: // Teleport
		case 22: // SetPlayerControlScheme
		case 26: // DropLoot
		case 31: // Die
		case 32: // RequestDie
		case 36: // PlayEmote
		case 37: // PreloadAnimation
		case 38: // PlayAnimation
		case 39: // AnimationComplete
		case 43: // SendPicoMessageToServer
		case 44: // ControlBehaviors
		case 55: // GetAttr
		case 56: // OnHit
		case 58: // ShowAttack
		case 63: // SetName
		case 87: // QueueAISkill
		case 88: // AddThreatRating
		case 89: // GetThreatRating
		case 99: // EchoStartSkill
		case 100: // StartSkill
		case 101: // CasterDead
		case 102: // VerifyAck
		case 104: // MapSkill
		case 105: // SelectSkill
		case 107: // StartSkillCooldown
		case 108: // ModifySkillCooldown
		case 109: // AddSkill
		case 110: // RemoveSkill
		case 111: // Log
		case 112: // LogChat
		case 113: // SetMaxCurrency
		case 115: // SetCurrency
		case 119: // PickupCurrency
		case 120: // PickupItem
		case 130: // PlayFXEffect
		case 131: // StopFXEffect
		case 136: // Resurrect
		case 148: // SetImagination
		case 150: // SetMaxImagination
		case 152: // ModifyImagination
		case 153: // ModifyMaxImagination
		case 154: // SetHealth
		case 156: // SetMaxHealth
		case 158: // ModifyHealth
		case 159: // ModifyMaxHealth
		case 160: // SetArmor
		case 162: // SetMaxArmor
		case 164: // ModifyArmor
		case 165: // ModifyMaxArmor
		case 166: // SetGMLevel
		case 168: // SlashSpawnLoot
		case 171: // SetStunned
		case 173: // SetStunImmunity
		case 175: // Knockback
		case 183: // RebuildCancel
		case 185: // RebuildStart
		case 187: // EnableRebuild
		case 188: // SkillFailure
		case 196: // MoveItemInInventory
		case 197: // AddItemToInventory
		case 199: // AddItemToInventoryClientSync
		case 202: // RemoveItemFromInventory
		case 203: // EquipInventory
		case 204: // UnEquipInventory
		case 219: // OfferMission
		case 220: // RespondToMission
		case 223: // NotifyMission
		case 224: // NotifyMissionTask
		case 238: // UpdateCollisionGroup
		case 264: // RequestInventorySynch
		case 265: // InventorySynch
		case 310: // RebuildNotifyState
		case 312: // RequestUse
		case 321: // EmotePlayed
		case 323: // BuyFromVendor
		case 324: // SellToVendor
		case 336: // ProjectileImpact
		case 338: // SetInventorySize
		case 339: // TerminateInteraction
		case 340: // ServerTerminateInteraction
		case 341: // PrepareForPossession
		case 342: // ReadyToPossess
		case 343: // SetPossessedObject
		case 345: // EnableActivity
		case 347: // OpenActivityStartDialog
		case 348: // RequestActivityStartStop
		case 349: // RequestActivityEnter
		case 350: // RequestActivityExit
		case 354: // ActivityStop
		case 357: // ShootingGalleryFire
		case 362: // VendorStatusUpdate
		case 363: // CancelMission
		case 364: // ResetMissions
		case 369: // NotifyClientShootingGalleryScore
		case 370: // ConsumeItem
		case 373: // MissionFailure
		case 390: // UpdateShootingGalleryRotation
		case 403: // SetUserCtrlCompPause
		case 410: // SetTooltipFlag
		case 412: // SetFlag
		case 413: // NotifyClientFlagChange
		case 416: // Help
		case 417: // VendorTransactionResult
		case 419: // PerformSpecialDeath
		case 427: // SetCollectibleStatus
		case 428: // HasBeenCollected
		case 440: // SpawnPet
		case 448: // PlayerLoaded
		case 455: // LootSelectionUpdate
		case 456: // TakeLootChestItem
		case 457: // RequestLinkedMission
		case 458: // DisplayFloatyText
		case 459: // TransferToZone
		case 460: // InvalidZoneTransferList
		case 461: // MissionDialogueOK
		case 469: // TransferToLastNonInstance
		case 471: // DisplayMessageBox
		case 472: // MessageBoxRespond
		case 473: // ServerSetUserCtrlCompPause
		case 477: // Smash
		case 478: // UnSmash
		case 480: // SetGravityScale
		case 483: // SetShielded
		case 484: // SetShootingGalleryReticuleEffect
		case 485: // PlaceModelResponse
		case 486: // SetDodgeInfo
		case 488: // SetSkillAttackSpeed
		case 491: // SetSkillRunSpeed
		case 492: // SetLootBuff
		case 497: // SetPortalExitXXX
		case 502: // ArcadeScoreEvent
		case 503: // RegisterPetID
		case 506: // ShowActivityCountdown
		case 507: // DisplayTooltip
		case 508: // SetPhantomBase
		case 511: // ShowBigHelp
		case 516: // StartActivityTime
		case 517: // AddActivityTime
		case 541: // ActivityPause
		case 543: // UseNonEquipmentItem
		case 545: // RequestUseItemOnTarget
		case 546: // UseItemOn
		case 548: // SetParentObj
		case 556: // ZoneTransferFinished
		case 561: // DisplayGuildCreateBox
		case 566: // SetLastPropModDisplayTime
		case 567: // ShowActivitySummary
		case 568: // ShowFlashingText
		case 575: // DownloadBlueprintMetadataRequest
		case 576: // DownloadBlueprintMetadataResponse
		case 577: // CommandPet
		case 578: // SetTameness
		case 579: // ModifyTameness
		case 581: // PetResponse
		case 584: // AddPetState
		case 585: // RemovePetState
		case 586: // SetPetState
		case 587: // RequestActivitySummaryLeaderboardData
		case 588: // SendActivitySummaryLeaderboardData
		case 592: // SetPetMovementState
		case 593: // GetItemType
		case 597: // SetPetsTamableState
		case 598: // ClientNotifyPet
		case 599: // NotifyPet
		case 600: // NotifyPetTamingMinigame
		case 603: // PetTamingObjectPicked
		case 604: // PetTamingMinigameResult
		case 610: // NotifyTamingBuildSuccess
		case 614: // ActivateBubbleBuff
		case 616: // ExhibitVote
		case 617: // AddPetToPlayer
		case 618: // RemovePetFromPlayer
		case 619: // RequestSetPetName
		case 621: // SetPetName
		case 624: // GetPetAtIndex
		case 627: // SetPetDBIDOnClient
		case 629: // ShowPetActionButton
		case 630: // SetEmoteLockState
		case 635: // UseItemOnClient
		case 638: // UseRequirementsResponse
		case 639: // UseItemRequirementsResponse
		case 641: // BouncerTriggered
		case 643: // ExhibitModelQueryResponse
		case 645: // ExhibitVoteResponse
		case 649: // PlayEmbeddedEffectOnAllClientsNearObject
		case 652: // DownloadPropertyData
		case 655: // ModerationNotifyClient
		case 656: // OldUseItemOn
		case 658: // PropertyEditorBegin
		case 671: // NotifyClientZoneObject
		case 678: // UpdateReputation
		case 682: // PropertyRentalResponse
		case 684: // ExhibitPlacementResponse
		case 687: // AdjustVotesLeft
		case 694: // PlatformResync
		case 695: // PlayCinematic
		case 696: // EndCinematic
		case 698: // ToggleGhostReferenceOverride
		case 699: // SetGhostReferencePosition
		case 701: // FireEventServerSide
		case 704: // AddCameraEffect
		case 705: // RemoveCameraEffect
		case 722: // DeleteProperty
		case 724: // CreateModelFromClient
		case 725: // UpdateModelFromClient
		case 726: // DeleteModelFromClient
		case 729: // PlayFaceDecalAnimation
		case 730: // AddActivityUser
		case 751: // PlayNDAudioEmitter
		case 752: // StopNDAudioEmitter
		case 753: // StopNDAudioEmitterAll
		case 756: // ActivateNDAudioMusicCue
		case 757: // DeactivateNDAudioMusicCue
		case 758: // FlashNDAudioMusicCue
		case 759: // SetNDAudioMusicParameter
		case 760: // Play2DAmbientSound
		case 761: // Stop2DAmbientSound
		case 765: // ActivateNDAudioMixerProgram
		case 766: // DeactivateNDAudioMixerProgram
		case 768: // EnterProperty
		case 769: // PropertyEntranceSync
		case 770: // SendPropertyPopulationToClient
		case 771: // SendPropertyPlaqueVisUpdate
		case 772: // PropertySelectQuery
		case 777: // ParseChatMessage
		case 778: // SetMissionTypeState
		case 782: // SetMissionViewed
		case 785: // SlashCommandFeedbackText
		case 788: // VoteOnProperty
		case 789: // UpdateProperty
		case 791: // ToggleBBB
		case 792: // ClientTradeRequest
		case 794: // ServerTradeInvite
		case 795: // ClientTradeReply
		case 797: // ServerTradeInitialReply
		case 798: // ServerTradeFinalReply
		case 799: // ClientTradeUpdate
		case 801: // ServerTradeUpdate
		case 811: // ReadyForUpdates
		case 813: // SetLastCustomBuild
		case 814: // GetLastCustomBuild
		case 818: // NotifyAppearanceChangedMsg
		case 824: // ForceMovement
		case 826: // OrientToObject
		case 827: // OrientToPosition
		case 828: // OrientToAngle
		case 830: // NotifyClientB3ModelReady
		case 831: // PropertyModerationAction
		case 832: // PropertyModerationActionResponse
		case 833: // PropertyModerationStatusUpdate
		case 834: // PropertyModerationLogRequest
		case 835: // PropertyModerationLogResponse
		case 837: // PropertyNeedsGMAttention
		case 841: // InventoryRefreshItemDetails
		case 847: // LockCameraNetworked
		case 848: // MoveCameraNetworked
		case 849: // RebuildActivated
		case 850: // BounceNotification
		case 852: // RequestClientBounce
		case 857: // BouncerActiveStatus
		case 868: // MoveInventoryBatch
		case 887: // MiniGameUpdateClient
		case 905: // SetPVPStatus
		case 915: // ChoiceBuildSelectionConfirmed
		case 925: // RequestServerObjectInfo
		case 929: // ApplyLinearImpulse
		case 930: // ApplyAngularImpulse
		case 933: // NotifyClientObject
		case 934: // DisplayZoneSummary
		case 935: // ZoneSummaryDismissed
		case 936: // GetPlayerZoneStatistic
		case 937: // ModifyPlayerZoneStatistic
		case 946: // ActivityStateChangeRequest
		case 948: // SetBuildMode
		case 950: // SetModelToBuild
		case 951: // SpawnModelBricks
		case 954: // NotifyClientFailedPrecondition
		case 962: // ModuleDropped
		case 963: // ModulePickedUp
		case 965: // MoveItemBetweenInventoryTypes
		case 966: // ModularBuildBegin
		case 968: // ModularBuildMoveAndEquip
		case 969: // ModularBuildFinish
		case 987: // AttachToBuildAssembly
		case 988: // SetBuildAssembly
		case 996: // MissionDialogueCancelled
		case 998: // ModuleAssemblyDBDataForClient
		case 1011: // EchoSyncSkill
		case 1012: // SyncSkill
		case 1015: // RequestServerProjectileImpact
		case 1018: // DoClientProjectileImpact
		case 1022: // ModularBuildConvertModel
		case 1025: // SetShowcaseMissionNPCVals
		case 1029: // ActivatorToggle
		case 1031: // SetRespawnGroup
		case 1032: // SetPlayerAllowedRespawn
		case 1033: // IgnorePositionUpdates
		case 1037: // PlacePropertyModel
		case 1038: // OpenExhibitReplaceModelUI
		case 1039: // ReplaceShowcaseModel
		case 1050: // UIMessageServerToSingleClient
		case 1051: // UIMessageServerToAllClients
		case 1052: // SetLoseCoinsOnDeath
		case 1064: // ReportBug
		case 1068: // ResponseSmashPlayer
		case 1070: // UncastSkill
		case 1074: // VehicleImaginationSetMax
		case 1076: // VehicleImaginationSetCurrent
		case 1079: // VehicleImaginationAdjust
		case 1083: // FireEventClientSide
		case 1087: // SetRequiresNameResubmission
		case 1088: // ToggleGMInvis
		case 1093: // ChangeObjectWorldState
		case 1097: // ToggleFreezeMode
		case 1101: // VehicleLockInput
		case 1102: // VehicleUnlockInput
		case 1113: // FreezeInventory
		case 1122: // RacingResetPlayerToLastReset
		case 1123: // RacingSetPlayerResetInfo
		case 1125: // RacingSyncInfo
		case 1126: // LockNodeRotation
		case 1137: // VehicleSetWheelLockState
		case 1139: // NotifyVehicleOfRacingObject
		case 1141: // EnableClientEquipMode
		case 1142: // ClientEquipModeWasChanged
		case 1165: // HandleUGCEquipPostDeleteBasedOnEditMode
		case 1166: // HandleUGCEquipPreCreateBasedOnEditMode
		case 1169: // WordCheckResponse
		case 1173: // GetModelsOnProperty
		case 1175: // MatchRequest
		case 1176: // MatchResponse
		case 1177: // MatchUpdate
		case 1182: // SetItemEquipTransform
		case 1183: // GetItemEquipTransform
		case 1192: // RacingPlayerClientEvent
		case 1193: // GetPropertyEditValid
		case 1195: // VehicleApplyStatChange
		case 1197: // B3InterfaceAction
		case 1200: // GetRacingStatModifiers
		case 1203: // BuybackFromVendor
		case 1204: // SetInventoryFilter
		case 1205: // GetInventoryFilter
		case 1207: // UpdateInventoryGroup
		case 1208: // UpdateInventoryGroupContents
		case 1209: // UpdateChatMode
			return true;
		default:
			return false;
		}
	}
}

namespace AlphaGameMessages {
	/**
	 * Payload-carrying messages whose server-side writer has been checked against
	 * reference_only/gamemessages/serialization. Anything with a payload that is not listed here is
	 * dropped in dServer::Send, because the alpha client crashes on payloads it cannot parse.
	 * Add an id here when its sender has been converted.
	 */
	inline bool IsVerified(uint32_t id) {
		switch (id) {
		case 15:  // Teleport                 GameMessages::SendTeleport
		case 22:  // SetPlayerControlScheme   GameMessages::SendSetPlayerControlScheme
		case 26:  // DropLoot                 GameMessages::SendDropClientLoot
		case 31:  // Die                      GameMessages::SendDie / SendDieNoImplCode
		case 187: // EnableRebuild            GameMessages::SendEnableRebuild
		case 202: // RemoveItemFromInventory   GameMessages::SendRemoveItemFromInventory
		case 310: // RebuildNotifyState       GameMessages::SendRebuildNotifyState
		case 265: // InventorySynch           GameMessages::SendInventorySynch (u32 type, u32 count, {u64 id, 0x48 record})
		case 362: // VendorStatusUpdate       GameMessages::SendVendorStatusUpdate
		case 341: // PrepareForPossession     GameMessages::SendPrepareForPossession (u64 objToPossess; Ser 0x00ae0650)
		case 343: // SetPossessedObject       GameMessages::SendSetPossessedObject (u64 possessedObject; handler 0x00c65ad3)
		case 1101: // VehicleLockInput       GameMessages::SendVehicleLockInput (bit bLockWheels; Ser 0x00bc6d60)
		case 1102: // VehicleUnlockInput     GameMessages::SendVehicleUnlockInput (bit bLockWheels; Ser 0x00bc70e0)
		case 345: // EnableActivity           GameMessages::SendEnableActivity (bit fEnable, bit fFlag2; Ser 0x00ae1850)
		case 455: // LootSelectionUpdate      GameMessages::SendLootSelectionUpdate (u32 count, {u64 key, 0x48 record}; Ser 0x00b02750)
		case 416: // Help                     NpcAgCourseStarter SendCourseHelp (single u32 dwHelpId; Ser 0x00af7b30)
		case 417: // VendorTransactionResult  GameMessages::SendVendorTransactionResult
		case 756: // ActivateNDAudioMusicCue  GameMessages::SendActivateNDAudioMusicCue
		case 757: // DeactivateNDAudioMusicCue GameMessages::SendDeactivateNDAudioMusicCue
		case 758: // FlashNDAudioMusicCue     GameMessages::SendFlashNDAudioMusicCue
		case 760: // Play2DAmbientSound       GameMessages::SendPlay2DAmbientSound
		case 761: // Stop2DAmbientSound       GameMessages::SendStop2DAmbientSound
		case 36:  // PlayEmote                GameMessages::SendPlayEmote
		case 38:  // PlayAnimation            GameMessages::SendPlayAnimation
		case 63:  // SetName                  GameMessages::SendSetName
		case 588: // SendActivitySummaryLeaderboardData GameMessages::SendActivitySummaryLeaderboardData (u32 gameID, u32 infoType, u32 len, wchar LDF text + NUL; Ser 0x00b349d0)
		case 99:  // EchoStartSkill           GameMessages::EchoStartSkill
		case 100: // StartSkill               GameMessages::StartSkill
		case 1011: // EchoSyncSkill           GameMessages::EchoSyncSkill
		case 1012: // SyncSkill               GameMessages::SyncSkill
		case 115: // SetCurrency              GameMessages::SendSetCurrency
		case 130: // PlayFXEffect             GameMessages::SendPlayFXEffect
		case 131: // StopFXEffect             GameMessages::SendStopFXEffect
		case 491: // SetSkillRunSpeed         GameMessages::SendSetSkillRunSpeed (u64 caster, i32 absolute speed; Ser 0x00b12560)
		case 561: // DisplayGuildCreateBox    GameMessages::SendDisplayGuildCreateBox (bit bShow; Ser 0x00b26970)
		case 166: // SetGMLevel               GameMessages::SendGMLevelBroadcast
		case 175: // Knockback                GameMessages::SendKnockback (u64 caster, u64 originator, 3 f32 dir; Ser 0x00ab0040)
		case 199: // AddItemToInventoryClientSync
		case 219: // OfferMission             GameMessages::SendOfferMission (u32 missionID, LWOOBJID offerer)
		case 338: // SetInventorySize         GameMessages::SendSetInventorySize (u32 type, u32 size)
		case 1088: // ToggleGMInvis           GameMessages::SendToggleGMInvis (one bit)
		case 223: // NotifyMission            GameMessages::SendNotifyMission
		case 224: // NotifyMissionTask        GameMessages::SendNotifyMissionTask
		case 339: // TerminateInteraction     GameMessages::SendTerminateInteraction
		case 413: // NotifyClientFlagChange   GameMessages::SendNotifyClientFlagChange
		case 109: // AddSkill                 GameMessages::SendAddSkill (u32 AICombatWeight, u32 castType, u32 skillID, 2 bits)
		case 110: // RemoveSkill              GameMessages::SendRemoveSkill (u32 skillID)
		case 136: // Resurrect                GameMessages::SendResurrect (bit bRezImmediately)
		case 630: // SetEmoteLockState        GameMessages::SendSetEmoteLockState (bit bLock, u32 emoteID; Ser 0x00b40f10)
		case 1093: // ChangeObjectWorldState  GameMessages::SendChangeObjectWorldState (u32 state; Ser 0x00bc5180)
		case 948: // SetBuildMode             GameMessages::SendSetBuildMode (bit start, u64 playerID, 3 floats startPos)
		case 485: // PlaceModelResponse       GameMessages::SendPlaceModelResponse (3 f32 pos, u64 plaque, u32 response, 4 f32 rot; Ser 0x00b10480)
		case 652: // DownloadPropertyData     GameMessages::SendDownloadPropertyData (40-field PropertyDataMessage matching Deser FUN_00d1cdf0)
		case 658: // PropertyEditorBegin      GameMessages::SendPropertyEditorBegin (u64 propertyID; Ser 0x00b4c810)
		case 682: // PropertyRentalResponse   GameMessages::SendPropertyRentalResponse (u32 cloneId, u32 code, u64 propertyId, u64 rentDue; Ser 0x00b52700)
		case 772: // PropertySelectQuery      GameMessages::SendPropertySelectQuery (i32 navOffset, i32 total, bit, i32 sort, i32 myCloneID, u32 count + entries; Deser 0x00b6eae0)
		case 791: // ToggleBBB                GameMessages::SendToggleBBB (u32 mode, bit enable; Ser 0x00b74630)
		case 832: // PropertyModerationActionResponse GameMessages::SendPropertyModerationActionResponse (wstring, u64, u64, u32, u32; Ser 0x00b7ff60)
		case 833: // PropertyModerationStatusUpdate   GameMessages::SendPropertyModerationStatusUpdate (wstring, u32; Ser 0x00b803b0)
		case 576: // DownloadBlueprintMetadataResponse GameMessages::SendDownloadBlueprintMetadataResponse (37 fields; Ser 0x00b2e660, wire order in reference_only/gamemessages/serialization/0500-0749.md)
		case 643: // ExhibitModelQueryResponse   GameMessages::SendExhibitModelQueryResponse (5 u32 + count + 0x1a8-stride elements; Ser 0x00b471f0)
		case 645: // ExhibitVoteResponse        GameMessages::SendExhibitVoteResponse (i32 votes, i64 owner reputation, i32 code, u64 voter, i32 spent; Ser 0x00b48890)
		case 678: // UpdateReputation           GameMessages::SendUpdateReputation (u64 total; Ser 0x00b515e0)
		case 687: // AdjustVotesLeft            GameMessages::SendAdjustVotesLeft (i32 delta; Ser 0x00b53f60)
		case 684: // ExhibitPlacementResponse   GameMessages::SendExhibitPlacementResponse (u32 result; Ser 0x00b534b0)
		case 694: // PlatformResync             GameMessages::SendAlphaPlatformResync (3 bits, 4 f32, u32, wstring, f32; Ser 0x00b56820)
		case 998: // ModuleAssemblyDBDataForClient  SendModuleAssemblyDBDataForClient (u64 objectID, u32 len + wstring)
		case 1037: // PlacePropertyModel        GameMessages::SendPlacePropertyModel (u64 modelItemId; Ser 0x00bb5ee0)
		case 1070: // UncastSkill              GameMessages::SendUncastSkill (u32 skillID; Ser 0x00bbfcc0)
		case 1083: // FireEventClientSide     GameMessages::SendFireEventClientSide (u32 len + wstring, u64 object, u64 param, u64 sender)
		case 1165: // HandleUGCEquipPostDeleteBasedOnEditMode GameMessages::SendUGCEquipPostDeleteBasedOnEditMode (u64 item; Ser 0x00bd9420)
		case 1166: // HandleUGCEquipPreCreateBasedOnEditMode  GameMessages::SendUGCEquipPreCreateBasedOnEditMode (u64 model; Ser 0x00bd9620)
		case 1173: // GetModelsOnProperty     GameMessages::SendGetModelsOnProperty (u32 count + count x u64; Ser 0x00bda9a0)
		case 503: // RegisterPetID           GameMessages::SendRegisterPetID (u64 pet object; Ser 0x00b15e30)
		case 581: // PetResponse             GameMessages::SendPetResponse (u64 pet, u32 command type, u32 response, u32 type ID; Ser 0x00b318d0)
		case 617: // AddPetToPlayer          GameMessages::SendAddPetToPlayer (u32 elemental type, wstring name, u64 pet DB ID, u32 LOT; Ser 0x00b3d4a0)
		case 852: // RequestClientBounce     GameMessages::SendRequestClientBounce (u64 target, 3 f32, u64 source, bit; Ser 0x00b85dc0)
		case 857: // BouncerActiveStatus     GameMessages::SendBouncerActiveStatus (bit; Ser 0x00b874f0)
		case 618: // RemovePetFromPlayer     GameMessages::SendRemovePetFromPlayer (u64 pet DB ID; Ser 0x00b3d880)
		case 621: // SetPetName              GameMessages::SendSetPetName (wstring name only; Ser 0x00b3e260)
		case 600: // NotifyPetTamingMinigame  GameMessages::SendNotifyPetTamingMinigame (u64 pet, u64 tamer, bit, u32 type, 3 f32 dest, 3 f32 pos, 4 f32 rot w/x/y/z; Ser 0x00b39610)
		case 1209: // UpdateChatMode          GameMessages::SendChatModeUpdate (u8 chat mode; Ser 0x00be51d0)
		case 1176: // MatchResponse           GameMessages::SendMatchResponse (u32; Ser 0x00bdb700)
		case 1177: // MatchUpdate             GameMessages::SendMatchUpdate (wstring incl. NUL, u32 type; Ser 0x00bdbc30)
		case 671:  // NotifyClientZoneObject  GameMessages::SendNotifyClientZoneObject (wstring, u32, u32, u64, string; Ser 0x00b4fd90)
		case 933:  // NotifyClientObject      GameMessages::SendNotifyClientObject (wstring, u32, u32, u64, string; Ser 0x00b9a1f0)
		case 354:  // ActivityStop            GameMessages::SendActivityStop (bit bExit, bit bUserCancel; Ser 0x00ae4e00)
		case 364:  // ResetMissions           GameMessages::SendResetMissions (u32 mission ID, -1 = all; Deser 0x00ae9f40)
		case 369:  // NotifyClientShootingGalleryScore GameMessages::SendNotifyClientShootingGalleryScore (f32 addTime, s32 score, u64 target, 3 f32 targetPos; field names from ToString 0x00aea710)
		case 471:  // DisplayMessageBox       GameMessages::SendDisplayMessageBox (bit show, u64 callback, wstring identifier, u32 imageID, wstring text; Ser 0x00b0a810)
		case 516:  // StartActivityTime       GameMessages::SendStartActivityTime (f32 startTime; ToString 0x00b19cd0)
		case 751:  // PlayNDAudioEmitter      GameMessages::SendPlayNDAudioEmitter (u64, u32, str GUID, str meta, bit, u64; Ser 0x00b684c0, ToString 0x00b67b90)
		case 541:  // ActivityPause           GameMessages::SendActivityPause (bit pause; Ser 0x00b20920)
		case 794:  // ServerTradeInvite       GameMessages::SendServerTradeInvite (bit popup, u64 requestor, u32 len + wstring; Ser 0x00b75db0)
		case 797:  // ServerTradeInitialReply GameMessages::SendServerTradeInitialReply (u64 invitee, u32 result, u32 len + wstring; Ser 0x00b77b40)
		case 798:  // ServerTradeFinalReply   GameMessages::SendServerTradeFinalReply (bit result, u64 invitee, u32 len + wstring; Ser 0x00b78520)
		case 801:  // ServerTradeUpdate       GameMessages::SendServerTradeUpdate (u64 coins, u32 count, {u64 id, 0x48 record}; Ser 0x00b79230)
		case 1050: // UIMessageServerToSingleClient GameMessages::SendUIMessageServerToSingleClient (AMF3 args, u32 len + name; Deser 0x00bbbc20)
		case 1051: // UIMessageServerToAllClients   GameMessages::SendUIMessageServerToAllClients (same layout; Deser 0x00bbc0a0)
			// Args go through FUN_009ba230: a standard AMF3 reader (marker byte; U29 0x009ba4a0; string 0x009ba5b0 =
			// U29 len<<1|1 + bytes; array 0x009ba660 = U29 dense<<1|1, key/value pairs until the empty key 0x01, then
			// dense values). That is what dCommon/AMFFormat_BitStream.cpp writes. That writer has no double case, and
			// no game code sends a double/date/xml value.
			return true;
		default:
			return false;
		}
	}
}
