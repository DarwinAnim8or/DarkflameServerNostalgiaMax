/*
 * Darkflame Universe
 * Copyright 2018
 */

#include "GameMessageHandler.h"
#include "MissionComponent.h"
#include "PacketUtils.h"
#include "dServer.h"
#include "../thirdparty/raknet/Source/RakNetworkFactory.h"
#include <future>
#include "User.h"
#include "UserManager.h"
#include "BitStream.h"
#include "RakPeer.h"
#include "DestroyableComponent.h"
#include "InventoryComponent.h"
#include "Item.h"
#include "Character.h"
#include "ControllablePhysicsComponent.h"
#include "dZoneManager.h"
#include "Player.h"
#include "ChoiceBuildComponent.h"
#include "ChestComponent.h"
#include "RebuildComponent.h"
#include "CharacterComponent.h"
#include <algorithm>
#include "CppScripts.h"

#include "CDClientDatabase.h"
#include "CDClientManager.h"
#include "CDSkillBehaviorTable.h"
#include "SkillComponent.h"
#include "RacingControlComponent.h"
#include "dConfig.h"
#include "ChatPackets.h"
#include "GeneralUtils.h"

using namespace std;

// The race manager, if the player is driving this loaner car
static RacingControlComponent* GetRaceOfDriver(Entity* player, Entity* vehicle) {
	if (player == nullptr || !vehicle->HasComponent(COMPONENT_TYPE_VEHICLE_PHYSICS)) return nullptr;

	for (auto* racingController : EntityManager::Instance()->GetEntitiesByComponent(COMPONENT_TYPE_RACING_CONTROL)) {
		auto* racingControlComponent = racingController->GetComponent<RacingControlComponent>();

		if (racingControlComponent != nullptr && racingControlComponent->IsDrivingLoanerCar(player, vehicle)) return racingControlComponent;
	}

	return nullptr;
}

// The client picks which object a message is for. NPCs, vendors, pets and builds are normal targets, but a player may
// only act as their own player. The messages below are always for the player itself (checked against our logs).
static bool MaySend(const GAME_MSG messageID, Entity* entity, Entity* sender) {
	if (entity == sender) return true;

	switch (messageID) {
		// Sent about other players too, and these change nothing.
		case GAME_MSG_READY_FOR_UPDATES:
		case GAME_MSG_MODULE_ASSEMBLY_QUERY_DATA:
			return true;

		case GAME_MSG_GET_ANGULAR_VELOCITY: // handled as chat
		case GAME_MSG_PARSE_CHAT_MESSAGE:
		case GAME_MSG_PLAYER_LOADED:
		case GAME_MSG_REQUEST_SMASH_PLAYER:
		case GAME_MSG_RESURRECT:
		case GAME_MSG_REQUEST_RESURRECT:
		case GAME_MSG_PICKUP_CURRENCY:
		case GAME_MSG_PICKUP_ITEM:
		case GAME_MSG_REQUEST_INVENTORY_SYNCH:
		case GAME_MSG_MOVE_ITEM_IN_INVENTORY:
		case GAME_MSG_MOVE_INVENTORY_BATCH:
		case GAME_MSG_MOVE_ITEM_BETWEEN_INVENTORY_TYPES:
		case GAME_MSG_REMOVE_ITEM_FROM_INVENTORY:
		case GAME_MSG_EQUIP_INVENTORY:
		case GAME_MSG_UN_EQUIP_INVENTORY:
		case GAME_MSG_USE_NON_EQUIPMENT_ITEM:
		case GAME_MSG_REQUEST_USE_ITEM_ON_TARGET:
		case GAME_MSG_REQUEST_USE:
		case GAME_MSG_SET_FLAG:
		case GAME_MSG_SET_TOOLTIP_FLAG:
		case GAME_MSG_MATCH_REQUEST:
		case GAME_MSG_MODIFY_PLAYER_ZONE_STATISTIC:
		case GAME_MSG_DESPAWN_PET:
		case GAME_MSG_CLIENT_EXIT_TAMING_MINIGAME:
		case GAME_MSG_NOTIFY_TAMING_BUILD_SUCCESS:
		case GAME_MSG_REQUEST_SET_PET_NAME:
		case GAME_MSG_PET_TAMING_TRY_BUILD:
		case GAME_MSG_TOGGLE_GHOST_REFERENCE_OVERRIDE:
		case GAME_MSG_SET_GHOST_REFERENCE_POSITION:
		case GAME_MSG_CLIENT_TRADE_REQUEST:
		case GAME_MSG_CLIENT_TRADE_REPLY:
		case GAME_MSG_CLIENT_TRADE_CANCEL:
		case GAME_MSG_CLIENT_TRADE_ACCEPT:
		case GAME_MSG_CLIENT_TRADE_UPDATE:
			return false;

		// While driving, the car casts the skills.
		case GAME_MSG_START_SKILL:
		case GAME_MSG_SYNC_SKILL:
		case GAME_MSG_REQUEST_SERVER_PROJECTILE_IMPACT:
			return GetRaceOfDriver(sender, entity) != nullptr;

		default:
			return !entity->IsPlayer();
	}
}

void GameMessageHandler::HandleMessage(RakNet::BitStream* inStream, const SystemAddress& sysAddr, LWOOBJID objectID, GAME_MSG messageID) {
    
	CBITSTREAM

	// Get the entity
	Entity* entity = EntityManager::Instance()->GetEntity(objectID);

	User * usr = UserManager::Instance()->GetUser(sysAddr);
	if (usr == nullptr || usr->GetLastUsedChar() == nullptr) return; // not logged in

	// Alpha DownloadBlueprintMetadataRequest (575): sent with the model item's object id as the target, which is
	// not a world entity, so it must be routed to the player before the entity lookup aborts it.
	if (messageID == GAME_MSG_DOWNLOAD_BLUEPRINT_METADATA_REQUEST) {
		GameMessages::HandleDownloadBlueprintMetadataRequest(inStream, sysAddr, objectID);
		return;
	}

    if (!entity)
    {
		// Alpha: a built rocket is an inventory item the client renders itself, and its LWOModuleAssemblyComponent asks
		// for its parts with ModuleAssemblyQueryData (999, no payload) addressed to the item's id. Without the answer
		// (ModuleAssemblyDBDataForClient 998 with "1:LOT+1:LOT+...", parsed by 0x00cf0e40) the rocket stays invisible.
		if (messageID == GAME_MSG_MODULE_ASSEMBLY_QUERY_DATA) {
			auto* player = Player::GetPlayer(sysAddr);
			auto* inventory = player != nullptr ? player->GetComponent<InventoryComponent>() : nullptr;
			auto* item = inventory != nullptr ? inventory->FindItemById(objectID) : nullptr;

			const auto partsOf = [](Item* candidate) -> std::string {
				if (candidate == nullptr) return "";
				for (auto* config : candidate->GetConfig()) {
					if (config != nullptr && config->GetKey() == u"assemblyPartLOTs") return Item::AlphaAssemblyParts(config->GetValueAsString());
				}
				return "";
			};

			std::string parts = partsOf(item);

			// The launch and landing rockets are client-local objects (ids with bit 58 set, e.g. 288230376151717719)
			// that the server never created. They ask the same way, so answer with the rocket being flown: the
			// last launched one, else the player's last build.
			if (parts.empty() && player != nullptr && (objectID & (1ULL << 58)) != 0) {
				auto* characterComponent = player->GetComponent<CharacterComponent>();
				if (characterComponent != nullptr && inventory != nullptr) parts = partsOf(inventory->FindItemById(characterComponent->GetLastRocketItemID()));
				if (parts.empty() && characterComponent != nullptr) parts = GeneralUtils::UTF16ToWTF8(characterComponent->GetLastRocketConfig());
			}

			if (!parts.empty()) {
				GameMessages::SendModuleAssemblyDBDataForClient(objectID, objectID, GeneralUtils::ASCIIToUTF16(parts), sysAddr);
				Game::logger->Log("GameMessageHandler", "Answered ModuleAssemblyQueryData for %llu: %s\n", objectID, parts.c_str());
				return;
			}
		}

		Game::logger->Log("GameMessageHandler", "Failed to find associated entity (%llu), aborting GM (%X)!\n", objectID, messageID);

    	return;
    }

	Game::logger->Log("GameMessageHandler", "entity (%llu), GM (%X)!\n", objectID, messageID);

	if (!MaySend(messageID, entity, Player::GetPlayer(sysAddr))) {
		Game::logger->Log("GameMessageHandler", "Refused GM (%X) for %llu: it is not the sender's player\n", messageID, objectID);
		return;
	}

    switch (messageID) {

        case GAME_MSG_PLAY_EMOTE: {
            GameMessages::HandlePlayEmote(inStream, entity);
            break;
        }

		case GAME_MSG_GET_ANGULAR_VELOCITY:
            GameMessages::HandleParseChatMessage(inStream, entity, sysAddr);
             break;

		case GAME_MSG_MOVE_ITEM_IN_INVENTORY: {
			GameMessages::HandleMoveItemInInventory(inStream, entity);
			break;
		}

		case GAME_MSG_REMOVE_ITEM_FROM_INVENTORY: {
			GameMessages::HandleRemoveItemFromInventory(inStream, entity, sysAddr);
			break;
		}

		case GAME_MSG_EQUIP_INVENTORY: // alpha client sends 203 (205 EquipItem is local-only)
			GameMessages::HandleEquipItem(inStream, entity);
			break;

		case GAME_MSG_UN_EQUIP_INVENTORY: // alpha client sends 204 (206 UnEquipItem is local-only)
			GameMessages::HandleUnequipItem(inStream, entity);
			break;

		case GAME_MSG_REQUEST_USE_ITEM_ON_TARGET: // alpha 545: e.g. the rocket used on a launchpad
			GameMessages::HandleRequestUseItemOnTarget(inStream, entity, sysAddr);
			break;

		case GAME_MSG_MOVE_INVENTORY_BATCH: // alpha 868: e.g. bricks consumed by a BBB save
			GameMessages::HandleMoveInventoryBatch(inStream, entity, sysAddr);
			break;

		case GAME_MSG_EXHIBIT_QUERY_CURRENT_MODEL: // alpha 642, payload-less: which model is on this exhibit?
			GameMessages::HandleExhibitQueryCurrentModel(entity, sysAddr);
			break;

		case GAME_MSG_EXHIBIT_VOTE: // alpha 616: the Vote button of a pedestal's voting window
			GameMessages::HandleExhibitVote(inStream, entity, sysAddr);
			break;

		case GAME_MSG_OLD_USE_ITEM_ON: // alpha 656: OldUseItemOn{ itemToUse, targetObject, targetPosition } — the pedestal drop
			GameMessages::HandleOldUseItemOn(inStream, entity, sysAddr);
			break;
        
        case GAME_MSG_RESPOND_TO_MISSION: {
            GameMessages::HandleRespondToMission(inStream, entity, sysAddr);
            break;
        }
        
        case GAME_MSG_REQUEST_INVENTORY_SYNCH: {
            // Alpha (264, Deserialize 0x00ac9d20): u32 inventory type. The client asks for types 0..11 after
            // loading (and whenever the UI opens a bag that is not "ready"). The client marks a bag ready only in
            // OnInventorySynch (0x00cc0010, msg 265); until then GetInventoryItems (0x00cc2700) shows no slots.
            uint32_t inventoryType = 0;
            inStream->Read(inventoryType);

            auto* inventoryComponent = entity->GetComponent<InventoryComponent>();
            auto* inventory = inventoryComponent != nullptr && inventoryType <= eInventoryType::VAULT_MODELS ? inventoryComponent->GetInventory(static_cast<eInventoryType>(inventoryType)) : nullptr;

            // Always answer, even for an empty or unknown bag, so the client stops waiting on it.
            GameMessages::SendInventorySynch(entity, sysAddr, inventoryType, inventory);
            break;
        }

        case GAME_MSG_REQUEST_USE: {
            GameMessages::HandleRequestUse(inStream, entity, sysAddr);
            break;
        }

		case GAME_MSG_CHOICE_BUILD_SELECTION_CONFIRMED: {
			// Alpha ChoiceBuildSelectionConfirmed (915, Deserialize 0x00b96540): u32 index (0-based), u64 builder.
			// Sent to the choice build object by LWOChoiceBuildComponent (0x00c74790).
			uint32_t index = 0;
			LWOOBJID builderId = LWOOBJID_EMPTY;
			inStream->Read(index);
			inStream->Read(builderId);

			auto* player = Player::GetPlayer(sysAddr);
			auto* choiceBuild = entity->GetComponent<ChoiceBuildComponent>();
			if (choiceBuild != nullptr) choiceBuild->HandleSelectionConfirmed(player, index);
			break;
		}

		case GAME_MSG_TERMINATE_INTERACTION: {
			// Alpha TerminateInteraction (339, Deserialize 0x00adf890): u64 obj, u32 terminator type. The choice build
			// window sends it when it closes (DisplayChoiceWindow 0x00c74c10).
			LWOOBJID obj = LWOOBJID_EMPTY;
			uint32_t type = 0;
			inStream->Read(obj);
			inStream->Read(type);

			auto* player = Player::GetPlayer(sysAddr);
			auto* choiceBuild = entity->GetComponent<ChoiceBuildComponent>();
			if (choiceBuild == nullptr) {
				auto* other = EntityManager::Instance()->GetEntity(obj);
				if (other != nullptr) choiceBuild = other->GetComponent<ChoiceBuildComponent>();
			}
			if (choiceBuild != nullptr) choiceBuild->HandleTerminateInteraction(player);

			if (player != nullptr) {
				auto* chest = entity->GetComponent<ChestComponent>();
				if (chest == nullptr) chest = ChestComponent::GetOpenChest(player->GetObjectID());
				if (chest != nullptr) chest->HandleWindowClosed(player);
			}
			break;
		}

		case GAME_MSG_TAKE_LOOT_CHEST_ITEM: {
			// Alpha TakeLootChestItem (456, Deserialize 0x00b02b70): u32 position in the chest's list. Sent by
			// NS_UIScene_LootSelection::SelectLootItem (0x00931890) to the object the player is interacting with.
			uint32_t index = 0;
			inStream->Read(index);

			auto* player = Player::GetPlayer(sysAddr);
			if (player == nullptr) break;
			auto* chest = entity->GetComponent<ChestComponent>();
			if (chest == nullptr) chest = ChestComponent::GetOpenChest(player->GetObjectID());
			if (chest != nullptr) chest->HandleTakeItem(player, index);
			break;
		}

		case GAME_MSG_LOOT_TAKE_ALL: {
			// Alpha LootTakeAll (559), no payload: the window's "take all".
			auto* player = Player::GetPlayer(sysAddr);
			if (player == nullptr) break;
			auto* chest = entity->GetComponent<ChestComponent>();
			if (chest == nullptr) chest = ChestComponent::GetOpenChest(player->GetObjectID());
			if (chest != nullptr) chest->HandleTakeAll(player);
			break;
		}

		case GAME_MSG_REBUILD_START: {
			// Alpha RebuildStart (185, Deserialize 0x00ab1a60): f32, u64 user. A choice build's client sends it to the
			// build it chose once that renders (msgChildRenderReady 0x00c74960); the build has no activator to use.
			float unknown = 0.0f;
			LWOOBJID userId = LWOOBJID_EMPTY;
			inStream->Read(unknown);
			inStream->Read(userId);

			auto* player = Player::GetPlayer(sysAddr);
			auto* rebuild = entity->GetComponent<RebuildComponent>();
			if (player != nullptr && rebuild != nullptr && player->GetObjectID() == userId) rebuild->OnUse(player);
			break;
		}
        
        case GAME_MSG_SET_FLAG: {
            GameMessages::HandleSetFlag(inStream, entity);
            break;
        }
        
        case GAME_MSG_SET_TOOLTIP_FLAG: {
            GameMessages::HandleSetTooltipFlag(inStream, entity);
            break;
        }

        case GAME_MSG_HAS_BEEN_COLLECTED: {
            GameMessages::HandleHasBeenCollected(inStream, entity, sysAddr);
            break;
        }
        
		case GAME_MSG_PLAYER_LOADED: {
			GameMessages::SendRestoreToPostLoadStats(entity, sysAddr);
			entity->SetPlayerReadyForUpdates();

			// The alpha client doesn't restore player flags from its save data; replay them (factions, tutorials, ...).
			if (auto* character = entity->GetCharacter()) character->SendFlagsToClient();

			// Repair missions stuck active with every task done (old double accept of repeatables), so they can be handed in.
			if (auto* missionComponent = entity->GetComponent<MissionComponent>()) missionComponent->FixStuckReadyMissions();

			// Message of the day (worldconfig "motd", empty = off), as a system chat message. Delayed so the HUD's chat
			// box exists.
			{
				const auto motd = Game::config->GetValue("motd");
				if (!motd.empty()) {
					const auto addr = sysAddr;
					entity->AddCallbackTimer(3.0f, [addr, motd]() {
						ChatPackets::SendSystemMessage(addr, GeneralUtils::ASCIIToUTF16(motd));
					});
				}
			}

			// The alpha client reads "guildid" from its save data but never asks for the roster itself. Ask the chat
			// server on its behalf: GUILD_DATA makes the client post POPULATE_GUILD, which shows the chatbox's guild
			// button. Delayed like the motd so the chat box exists.
			if (auto* charComp = entity->GetComponent<CharacterComponent>()) {
				if (charComp->GetGuildID() != LWOOBJID_EMPTY) {
					const auto playerID = entity->GetObjectID();
					entity->AddCallbackTimer(3.0f, [playerID]() {
						CBITSTREAM;
						PacketUtils::WriteHeader(bitStream, CHAT, MSG_CHAT_GUILD_GET_ALL);
						bitStream.Write(playerID);
						Game::chatServer->Send(&bitStream, SYSTEM_PRIORITY, RELIABLE_ORDERED, 0, Game::chatSysAddr, false);
					});
				}
			}

			// Alpha completes a faction's three rank 1 achievements when it is joined (NsGetFactionMissionServer).
			// Characters that joined before the server did that get them here. Delayed so the HUD exists for the
			// achievement popups.
			if (auto* character = entity->GetCharacter()) {
				std::vector<uint32_t> rankMissions;
				if (character->GetPlayerFlag(ePlayerFlags::VENTURE_FACTION)) rankMissions = { 557, 560, 563 };
				else if (character->GetPlayerFlag(ePlayerFlags::ASSEMBLY_FACTION)) rankMissions = { 546, 549, 552 };
				else if (character->GetPlayerFlag(ePlayerFlags::PARADOX_FACTION)) rankMissions = { 579, 582, 585 };
				else if (character->GetPlayerFlag(ePlayerFlags::SENTINEL_FACTION)) rankMissions = { 568, 571, 574 };

				if (!rankMissions.empty()) {
					const auto playerID = entity->GetObjectID();
					entity->AddCallbackTimer(3.0f, [playerID, rankMissions]() {
						auto* player = EntityManager::Instance()->GetEntity(playerID);
						if (player == nullptr) return;

						auto* missionComponent = player->GetComponent<MissionComponent>();
						if (missionComponent == nullptr) return;

						for (const auto missionID : rankMissions) {
							if (missionComponent->GetMissionState(missionID) == MissionState::MISSION_STATE_COMPLETE) continue;

							missionComponent->AcceptMission(missionID);
							missionComponent->CompleteMission(missionID);
						}
					});
				}
			}

			// Per-zone background music from a custom FMOD bank (worldconfig "zone_music_<mapID>" = event GUID, e.g.
			// zone_music_1200 for Nimbus Station), after a short delay so the client's audio system is up.
			if (!GameMessages::GetZoneMusicGUID().empty()) {
				const auto playerID = entity->GetObjectID();
				entity->AddCallbackTimer(1.0f, [playerID]() {
					GameMessages::StartZoneMusic(EntityManager::Instance()->GetEntity(playerID));
				});
			}

			auto* player = dynamic_cast<Player*>(entity);
			if (player != nullptr)
			{
				player->ConstructLimboEntities();
			}

			InventoryComponent* inv = entity->GetComponent<InventoryComponent>();
			if (inv) {
				auto items = inv->GetEquippedItems();
				for (auto pair : items) {
					const auto item = pair.second;

					inv->AddItemSkills(item.lot);
					if (item.lot == 1727 || item.lot == 3735 || item.lot == 7292) {
						inv->ApplyBuff(item.lot);
					}
				}
			}

			auto* destroyable = entity->GetComponent<DestroyableComponent>();
			if (destroyable != nullptr) destroyable->SetImagination(destroyable->GetImagination());
			EntityManager::Instance()->SerializeEntity(entity);

			std::vector<Entity*> racingControllers = EntityManager::Instance()->GetEntitiesByComponent(COMPONENT_TYPE_RACING_CONTROL);
			for (Entity* racingController : racingControllers) {
				auto* racingComponent = racingController->GetComponent<RacingControlComponent>();
				if (racingComponent != nullptr)
				{
					racingComponent->OnPlayerLoaded(entity);
				}
			}

			Entity* zoneControl = EntityManager::Instance()->GetZoneControlEntity();
			for (CppScripts::Script* script : CppScripts::GetEntityScripts(zoneControl)) {
				script->OnPlayerLoaded(zoneControl, player);
			}

			std::vector<Entity*> scriptedActs = EntityManager::Instance()->GetEntitiesByComponent(COMPONENT_TYPE_SCRIPT);
			for (Entity* scriptEntity : scriptedActs) {
				if (scriptEntity->GetObjectID() != zoneControl->GetObjectID()) { // Don't want to trigger twice on instance worlds
					for (CppScripts::Script* script : CppScripts::GetEntityScripts(scriptEntity)) {
						script->OnPlayerLoaded(scriptEntity, player);
					}
				}
			}

			//Kill player if health == 0
			if (entity->GetIsDead()) {
				entity->Smash(entity->GetObjectID());
			}

			//if the player has moved significantly, move them back:
			if ((entity->GetPosition().y - entity->GetCharacter()->GetOriginalPos().y) > 2.0f) {
				// Disabled until fixed
				//GameMessages::SendTeleport(entity->GetObjectID(), entity->GetCharacter()->GetOriginalPos(), entity->GetCharacter()->GetOriginalRot(), entity->GetSystemAddress(), true, true);
			}

			/**
			 * Invoke the OnZoneLoad event on the player character
			 */
			auto* character = entity->GetCharacter();

			if (character != nullptr) {
				character->OnZoneLoad();

				// Remember the last world (map ID ending in 00) for /back and the instance exit scripts.
				const auto mapID = dZoneManager::Instance()->GetZone()->GetZoneID().GetMapID();
				if (mapID % 100 == 0) character->SetLastNonInstanceZoneID(mapID);
			}

			Game::logger->Log("GameMessageHandler", "Player %s (%llu) loaded.\n", entity->GetCharacter()->GetName().c_str(), entity->GetObjectID());

			// After we've done our thing, tell the client they're ready
            GameMessages::SendPlayerReady(dZoneManager::Instance()->GetZoneControlObject(), sysAddr);
            GameMessages::SendPlayerReady(entity, sysAddr);
			
            break;
        }
        
        case GAME_MSG_REQUEST_LINKED_MISSION: {
            GameMessages::HandleRequestLinkedMission(inStream, entity, sysAddr);
            break;
        }
        
        case GAME_MSG_MISSION_DIALOGUE_OK: {
            GameMessages::HandleMissionDialogOK(inStream, entity, sysAddr);
            break;
        }

		case GAME_MSG_MISSION_DIALOGUE_CANCELLED: {
			//This message is pointless for our implementation, as the client just carries on after
			//rejecting a mission offer. We dont need to do anything. This is just here to remove a warning in our logs :)
			break;
		}
        
        case GAME_MSG_REQUEST_PLATFORM_RESYNC: {
            GameMessages::HandleRequestPlatformResync(inStream, entity, sysAddr);
            break;
        }
        
        case GAME_MSG_FIRE_EVENT_SERVER_SIDE: {
			GameMessages::HandleFireEventServerSide(inStream, entity, sysAddr);
            break;
        }

        case GAME_MSG_SEND_ACTIVITY_SUMMARY_LEADERBOARD_DATA: {
            GameMessages::HandleActivitySummaryLeaderboardData(inStream, entity, sysAddr);
            break;
        }

        case GAME_MSG_REQUEST_ACTIVITY_SUMMARY_LEADERBOARD_DATA: {
            GameMessages::HandleRequestActivitySummaryLeaderboardData(inStream, entity, sysAddr);
            break;
        }

        case GAME_MSG_ACTIVITY_STATE_CHANGE_REQUEST: {
            GameMessages::HandleActivityStateChangeRequest(inStream, entity);
            break;
        }
         
        case 0x309: { // GAME_MSG_PARSE_CHAT_MESSAGE: {
            GameMessages::HandleParseChatMessage(inStream, entity, sysAddr);
            break;
        }

		/* case GAME_MSG_NOTIFY_SERVER_LEVEL_PROCESSING_COMPLETE: {
			GameMessages::HandleNotifyServerLevelProcessingComplete(inStream, entity);
			break;
		}*/

		case GAME_MSG_PICKUP_CURRENCY: {
			GameMessages::HandlePickupCurrency(inStream, entity);
			break;
		}

		case GAME_MSG_PICKUP_ITEM: {
			GameMessages::HandlePickupItem(inStream, entity);
			break;
		}

		case GAME_MSG_RESURRECT: {
		    GameMessages::HandleResurrect(inStream, entity);
		    break;
		}

		case GAME_MSG_REQUEST_RESURRECT: {
			GameMessages::SendResurrect(entity);
			/*auto* dest = static_cast<DestroyableComponent*>(entity->GetComponent(COMPONENT_TYPE_DESTROYABLE));
			if (dest) {
				dest->SetHealth(4);
				dest->SetArmor(0);
				dest->SetImagination(6);
				EntityManager::Instance()->SerializeEntity(entity);
			}*/
			break;
		}

    	case GAME_MSG_REQUEST_SERVER_PROJECTILE_IMPACT:
    	{
	        auto message = GameMessages::RequestServerProjectileImpact();

			message.Deserialize(inStream);

			{
				std::string hex;
				char buf[4];
				for (unsigned char ch : message.sBitStream) { snprintf(buf, sizeof(buf), "%02x ", ch); hex += buf; }
				Game::logger->Log("GameMessageHandler", "ProjectileImpact: local %llu, target %llu, blob %u bytes: %s\n",
					message.i64LocalID, message.i64TargetID, (uint32_t)message.sBitStream.size(), hex.c_str());
			}

			auto* skill_component = entity->GetComponent<SkillComponent>();

			if (skill_component != nullptr)
			{
				// A hit on another car is up to the race; without data, the projectile is only cleared.
				auto* race = GetRaceOfDriver(Player::GetPlayer(sysAddr), entity);
				if (race != nullptr && race->OnLoanerCarProjectileImpact(entity, message.i64TargetID)) message.sBitStream.clear();

				auto* bs = new RakNet::BitStream((unsigned char*) message.sBitStream.c_str(), message.sBitStream.size(), false);
				
				skill_component->SyncPlayerProjectile(message.i64LocalID, bs, message.i64TargetID);

				delete bs;
			}
        	
        	break;
    	}
    	
		case GAME_MSG_START_SKILL: {
			GameMessages::StartSkill startSkill = GameMessages::StartSkill();
			startSkill.Deserialize(inStream); // inStream replaces &bitStream
			
			if (startSkill.skillID == 1561 || startSkill.skillID == 1562 || startSkill.skillID == 1541) return;

			MissionComponent* comp = entity->GetComponent<MissionComponent>();
			if (comp) {
				comp->Progress(MissionTaskType::MISSION_TASK_TYPE_SKILL, startSkill.skillID);
			}
			
			CDSkillBehaviorTable* skillTable = CDClientManager::Instance()->GetTable<CDSkillBehaviorTable>("SkillBehavior");
			unsigned int behaviorId = skillTable->GetSkillByID(startSkill.skillID).behaviorID;
			Game::logger->Log("GameMessageHandler", "StartSkill: skill %u -> behavior %u, handle %u, target %llu, blob %u bytes\n",
				startSkill.skillID, behaviorId, startSkill.uiSkillHandle, startSkill.optionalTargetID, (uint32_t)startSkill.sBitStream.size());
			{
				std::string hex;
				char buf[4];
				for (unsigned char ch : startSkill.sBitStream) { snprintf(buf, sizeof(buf), "%02x ", ch); hex += buf; }
				Game::logger->Log("GameMessageHandler", "StartSkill blob: %s\n", hex.c_str());
			}

			bool success = false;
        	
			if (behaviorId > 0) {
				RakNet::BitStream * bs = new RakNet::BitStream((unsigned char *)startSkill.sBitStream.c_str(), startSkill.sBitStream.size(), false);

				auto* skillComponent = entity->GetComponent<SkillComponent>();

				success = skillComponent != nullptr && skillComponent->CastPlayerSkill(behaviorId, startSkill.uiSkillHandle, bs, startSkill.optionalTargetID);

				if (success && entity->GetCharacter()) {
					DestroyableComponent* destComp = entity->GetComponent<DestroyableComponent>();
					if (destComp != nullptr) destComp->SetImagination(destComp->GetImagination() - skillTable->GetSkillByID(startSkill.skillID).imaginationcost);
				}
				
				delete bs;
			}
			
			if (Game::server->GetZoneID() == 1302) {
				break;
			}

			if (success) {
				//Broadcast our startSkill:
				RakNet::BitStream bitStreamLocal;
				PacketUtils::WriteHeader(bitStreamLocal, CLIENT, MSG_CLIENT_GAME_MSG);
				bitStreamLocal.Write(entity->GetObjectID());

				GameMessages::EchoStartSkill echoStartSkill;
				echoStartSkill.bUsedMouse = startSkill.bUsedMouse;
				echoStartSkill.fCasterLatency = startSkill.fCasterLatency;
				echoStartSkill.iCastType = startSkill.iCastType;
				echoStartSkill.lastClickedPosit = startSkill.lastClickedPosit;
				echoStartSkill.optionalOriginatorID = startSkill.optionalOriginatorID;
				echoStartSkill.optionalTargetID = startSkill.optionalTargetID;
				echoStartSkill.originatorRot = startSkill.originatorRot;
				echoStartSkill.sBitStream = startSkill.sBitStream;
				echoStartSkill.skillID = startSkill.skillID;
				echoStartSkill.uiSkillHandle = startSkill.uiSkillHandle;
				echoStartSkill.succeeded = startSkill.succeeded;
				echoStartSkill.timeToRecast = startSkill.timeToRecast;
				echoStartSkill.Serialize(&bitStreamLocal);

				// Not the caster's address: a car has none, and then its driver would cast twice.
				Game::server->Send(&bitStreamLocal, sysAddr, true);

				auto* race = GetRaceOfDriver(Player::GetPlayer(sysAddr), entity);
				if (race != nullptr) race->OnLoanerCarSkill(entity, startSkill.skillID);
			}
		} break;

		case GAME_MSG_SYNC_SKILL: {
			RakNet::BitStream bitStreamLocal;
			PacketUtils::WriteHeader(bitStreamLocal, CLIENT, MSG_CLIENT_GAME_MSG);
			bitStreamLocal.Write(entity->GetObjectID());
			//bitStreamLocal.Write((unsigned short)GAME_MSG_ECHO_SYNC_SKILL);
			//bitStreamLocal.Write(inStream);

			GameMessages::SyncSkill sync = GameMessages::SyncSkill(inStream); // inStream replaced &bitStream
			//sync.Serialize(&bitStreamLocal);

			ostringstream buffer;

			for (unsigned int k = 0; k < sync.sBitStream.size(); k++){
				char s;
				s = sync.sBitStream.at(k);
				buffer << setw(2) << hex << setfill('0') << (int) s << " ";
			}

			Game::logger->Log("GameMessageHandler", "SyncSkill: skill handle %u, behavior handle %u, blob %u bytes: %s\n",
				sync.uiSkillHandle, sync.uiBehaviorHandle, (uint32_t)sync.sBitStream.size(), buffer.str().c_str());

			if(usr != nullptr) {
				RakNet::BitStream * bs = new RakNet::BitStream((unsigned char *)sync.sBitStream.c_str(), sync.sBitStream.size(), false);

				auto* skillComponent = entity->GetComponent<SkillComponent>();

				if (skillComponent != nullptr) skillComponent->SyncPlayerSkill(sync.uiSkillHandle, sync.uiBehaviorHandle, bs);

				delete bs;
			}

			GameMessages::EchoSyncSkill echo = GameMessages::EchoSyncSkill();
			echo.bDone = sync.bDone;
			echo.sBitStream = sync.sBitStream;
			echo.uiBehaviorHandle = sync.uiBehaviorHandle;
			echo.uiSkillHandle = sync.uiSkillHandle;

			echo.Serialize(&bitStreamLocal);

			Game::server->Send(&bitStreamLocal, sysAddr, true);
		} break;

		case GAME_MSG_REQUEST_SMASH_PLAYER:
			entity->Smash(entity->GetObjectID());
			break;

		case GAME_MSG_MOVE_ITEM_BETWEEN_INVENTORY_TYPES:
			GameMessages::HandleMoveItemBetweenInventoryTypes(inStream, entity, sysAddr);
			break;

		case GAME_MSG_MODULAR_BUILD_FINISH:
			GameMessages::HandleModularBuildFinish(inStream, entity, sysAddr);
			break;
        
		case GAME_MSG_ITEM_EQUIPPED:
			GameMessages::HandlePushEquippedItemsState(inStream, entity);
			break;

		/* case GAME_MSG_POP_EQUIPPED_ITEMS_STATE:
			GameMessages::HandlePopEquippedItemsState(inStream, entity);
			break;*/
		
		case GAME_MSG_BUY_FROM_VENDOR:
			GameMessages::HandleBuyFromVendor(inStream, entity, sysAddr);
			break;

		case GAME_MSG_SELL_TO_VENDOR:
			GameMessages::HandleSellToVendor(inStream, entity, sysAddr);
			break;

		case GAME_MSG_BUYBACK_FROM_VENDOR:
			GameMessages::HandleBuybackFromVendor(inStream, entity, sysAddr);
			break;

		case GAME_MSG_MODULAR_BUILD_MOVE_AND_EQUIP:
			GameMessages::HandleModularBuildMoveAndEquip(inStream, entity, sysAddr);
			break;

		case GAME_MSG_MODULAR_BUILD_CONVERT_MODEL:
			GameMessages::HandleModularBuildConvertModel(inStream, entity, sysAddr);
			break;

		case GAME_MSG_REBUILD_CANCEL:
			GameMessages::HandleRebuildCancel(inStream, entity, sysAddr);
			break;

		case GAME_MSG_MATCH_REQUEST:
			GameMessages::HandleMatchRequest(inStream, entity);
			break;

		case GAME_MSG_USE_NON_EQUIPMENT_ITEM:
			GameMessages::HandleUseNonEquipmentItem(inStream, entity);
			break;

		/*case GAME_MSG_CLIENT_ITEM_CONSUMED:
			GameMessages::HandleClientItemConsumed(inStream, entity);
			break;

		case GAME_MSG_SET_CONSUMABLE_ITEM:
			GameMessages::HandleSetConsumableItem(inStream, entity, sysAddr);
			break;*/

		case GAME_MSG_VERIFY_ACK:
			GameMessages::HandleVerifyAck(inStream, entity, sysAddr);
			break;

		// Trading
		case GAME_MSG_CLIENT_TRADE_REQUEST:
			GameMessages::HandleClientTradeRequest(inStream, entity, sysAddr);
			break;
		case GAME_MSG_CLIENT_TRADE_REPLY:
			GameMessages::HandleClientTradeReply(inStream, entity, sysAddr);
			break;
		case GAME_MSG_CLIENT_TRADE_CANCEL:
			GameMessages::HandleClientTradeCancel(inStream, entity, sysAddr);
			break;
		case GAME_MSG_CLIENT_TRADE_ACCEPT:
			GameMessages::HandleClientTradeAccept(inStream, entity, sysAddr);
			break;
		case GAME_MSG_CLIENT_TRADE_UPDATE:
			GameMessages::HandleClientTradeUpdate(inStream, entity, sysAddr);
			break;

		// Pets
		case GAME_MSG_PET_TAMING_TRY_BUILD:
			GameMessages::HandlePetTamingTryBuild(inStream, entity, sysAddr);
			break;

		case GAME_MSG_NOTIFY_TAMING_BUILD_SUCCESS:
			GameMessages::HandleNotifyTamingBuildSuccess(inStream, entity, sysAddr);
			break;

		case GAME_MSG_REQUEST_SET_PET_NAME:
			GameMessages::HandleRequestSetPetName(inStream, entity, sysAddr);
			break;

		/*case GAME_MSG_START_SERVER_PET_MINIGAME_TIMER:
			GameMessages::HandleStartServerPetMinigameTimer(inStream, entity, sysAddr);
			break;*/

		case GAME_MSG_CLIENT_EXIT_TAMING_MINIGAME:
			GameMessages::HandleClientExitTamingMinigame(inStream, entity, sysAddr);
			break;

		case GAME_MSG_COMMAND_PET:
			GameMessages::HandleCommandPet(inStream, entity, sysAddr);
			break;
		
		case GAME_MSG_DESPAWN_PET:
			GameMessages::HandleDespawnPet(inStream, entity, sysAddr);
			break;

		case GAME_MSG_MESSAGE_BOX_RESPOND:
			GameMessages::HandleMessageBoxResponse(inStream, entity, sysAddr);
			break;

		/*case GAME_MSG_CHOICE_BOX_RESPOND:
			GameMessages::HandleChoiceBoxRespond(inStream, entity, sysAddr);
			break;*/

    	// Property
		case GAME_MSG_QUERY_PROPERTY_DATA:
			GameMessages::HandleQueryPropertyData(inStream, entity, sysAddr);
			break;

		/*case GAME_MSG_START_BUILDING_WITH_ITEM:
			GameMessages::HandleStartBuildingWithItem(inStream, entity, sysAddr);
			break;*/

		case GAME_MSG_SET_BUILD_MODE:
			GameMessages::HandleSetBuildMode(inStream, entity, sysAddr);
			break;

		case GAME_MSG_PROPERTY_EDITOR_BEGIN:
			GameMessages::HandlePropertyEditorBegin(inStream, entity, sysAddr);
			break;

		case GAME_MSG_PROPERTY_EDITOR_END:
			GameMessages::HandlePropertyEditorEnd(inStream, entity, sysAddr);
			break;

		case GAME_MSG_PROPERTY_CONTENTS_FROM_CLIENT:
			GameMessages::HandlePropertyContentsFromClient(inStream, entity, sysAddr);
			break;

		/*case GAME_MSG_ZONE_PROPERTY_MODEL_EQUIPPED:
			GameMessages::HandlePropertyModelEquipped(inStream, entity, sysAddr);
			break;*/

		case GAME_MSG_PLACE_PROPERTY_MODEL:
			GameMessages::HandlePlacePropertyModel(inStream, entity, sysAddr);
			break;

		case GAME_MSG_CREATE_MODEL_FROM_CLIENT:
		case GAME_MSG_UPDATE_MODEL_FROM_CLIENT:
			GameMessages::HandleUpdatePropertyModel(inStream, entity, sysAddr);
			break;

		case GAME_MSG_DELETE_MODEL_FROM_CLIENT:
			GameMessages::HandleDeletePropertyModel(inStream, entity, sysAddr);
			break;

		case GAME_MSG_UPDATE_PROPERTY:
			GameMessages::HandleUpdateProperty(inStream, entity, sysAddr);
			break;

		case GAME_MSG_PROPERTY_MODERATION_ACTION:
			GameMessages::HandlePropertyModerationAction(inStream, entity, sysAddr);
			break;

		case GAME_MSG_GET_PROPERTY_EDIT_VALID:
			GameMessages::HandleGetPropertyEditValid(inStream, entity, sysAddr);
			break;

		//case GAME_MSG_BBB_LOAD_ITEM_REQUEST:
		//	GameMessages::HandleBBBLoadItemRequest(inStream, entity, sysAddr);
		//	break;

  //  	case GAME_MSG_BBB_SAVE_REQUEST:
		//	GameMessages::HandleBBBSaveRequest(inStream, entity, sysAddr);
		//	break;

		case GAME_MSG_PROPERTY_ENTRANCE_SYNC:
			GameMessages::HandlePropertyEntranceSync(inStream, entity, sysAddr);
			break;

		case GAME_MSG_ENTER_PROPERTY:
			GameMessages::HandleEnterProperty(inStream, entity, sysAddr);
			break;

		/*case GAME_MSG_ZONE_PROPERTY_MODEL_ROTATED:
			EntityManager::Instance()->GetZoneControlEntity()->OnZonePropertyModelRotated(usr->GetLastUsedChar()->GetEntity());
			break;

		case GAME_MSG_UPDATE_PROPERTY_OR_MODEL_FOR_FILTER_CHECK:
			GameMessages::HandleUpdatePropertyOrModelForFilterCheck(inStream, entity, sysAddr);
			break;
    	
		case GAME_MSG_SET_PROPERTY_ACCESS:
			GameMessages::HandleSetPropertyAccess(inStream, entity, sysAddr);
			break;*/

		// Racing
		case GAME_MSG_MODULE_ASSEMBLY_QUERY_DATA:
			GameMessages::HandleModuleAssemblyQueryData(inStream, entity, sysAddr);
			break;

		case GAME_MSG_READY_TO_POSSESS:
			GameMessages::HandleReadyToPossess(inStream, entity, sysAddr);
			break;

		case GAME_MSG_RACING_PLAYER_CLIENT_EVENT:
			GameMessages::HandleRacingPlayerClientEvent(inStream, entity, sysAddr);
			break;

		//case GAME_MSG_ACKNOWLEDGE_POSSESSION:
		//	GameMessages::HandleAcknowledgePossession(inStream, entity, sysAddr);
		//	break;

		case GAME_MSG_VEHICLE_SET_WHEEL_LOCK_STATE:
			GameMessages::HandleVehicleSetWheelLockState(inStream, entity, sysAddr);
			break;

		//case GAME_MSG_MODULAR_ASSEMBLY_NIF_COMPLETED:
		//	GameMessages::HandleModularAssemblyNIFCompleted(inStream, entity, sysAddr);
		//	break;

		//case GAME_MSG_RACING_CLIENT_READY:
		//	GameMessages::HandleRacingClientReady(inStream, entity, sysAddr);
		//	break;

		case GAME_MSG_REQUEST_DIE:
			GameMessages::HandleRequestDie(inStream, entity, sysAddr);
			break;

		//case GAME_MSG_VEHICLE_NOTIFY_SERVER_ADD_PASSIVE_BOOST_ACTION:
		//	GameMessages::HandleVehicleNotifyServerAddPassiveBoostAction(inStream, entity, sysAddr);
		//	break;

		//case GAME_MSG_VEHICLE_NOTIFY_SERVER_REMOVE_PASSIVE_BOOST_ACTION:
		//	GameMessages::HandleVehicleNotifyServerRemovePassiveBoostAction(inStream, entity, sysAddr);
		//	break;

		//case GAME_MSG_RACING_PLAYER_INFO_RESET_FINISHED:
		//	GameMessages::HandleRacingPlayerInfoResetFinished(inStream, entity, sysAddr);
		//	break;

		//case GAME_MSG_VEHICLE_NOTIFY_HIT_IMAGINATION_SERVER:
		//	GameMessages::HandleVehicleNotifyHitImaginationServer(inStream, entity, sysAddr);
		//	break;
		
		// SG
		case GAME_MSG_UPDATE_SHOOTING_GALLERY_ROTATION:
			GameMessages::HandleUpdateShootingGalleryRotation(inStream, entity, sysAddr);
			break;

		case GAME_MSG_SHOOTING_GALLERY_FIRE:
			GameMessages::HandleShootingGalleryFire(inStream, entity, sysAddr);
			break;

		case GAME_MSG_TOGGLE_GHOST_REFERENCE_OVERRIDE:
			GameMessages::HandleToggleGhostReferenceOverride(inStream, entity, sysAddr);
			break;

		case GAME_MSG_SET_GHOST_REFERENCE_POSITION:
			GameMessages::HandleSetGhostReferencePosition(inStream, entity, sysAddr);
			break;

        case GAME_MSG_READY_FOR_UPDATES:
            //We don't really care about this message, as it's simply here to inform us that the client is done loading an object.
            //In the event we _do_ send an update to an object that hasn't finished loading, the client will handle it anyway.
            break;

		case GAME_MSG_REPORT_BUG:
			GameMessages::HandleReportBug(inStream, entity);
			break;

        case GAME_MSG_CINEMATIC_UPDATE:
            GameMessages::HandleCinematicUpdate(inStream, entity, sysAddr);
            break;

        case GAME_MSG_MODIFY_PLAYER_ZONE_STATISTIC:
            GameMessages::HandleModifyPlayerZoneStatistic(inStream, entity);
            break;

       /* case GAME_MSG_UPDATE_PLAYER_STATISTIC:
            GameMessages::HandleUpdatePlayerStatistic(inStream, entity);
            break;*/

        default: 
            //Game::logger->Log("GameMessageHandler", "Unknown game message ID: %X\n", messageID);
			break;
    }
}
