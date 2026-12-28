#include "dCommonVars.h"
#include "Entity.h"
#include "CDClientManager.h"
#include "Game.h"
#include "dLogger.h"
#include <PacketUtils.h>
#include <functional>
#include "CDDestructibleComponentTable.h"
#include "CDClientDatabase.h"
#include <sstream>
#include "dServer.h"
#include "GameMessages.h"
#include "EntityManager.h"
#include "dZoneManager.h"
#include "Zone.h"
#include "Spawner.h"
#include "UserManager.h"
#include "dpWorld.h"
#include "dpEntity.h"
#include "dpShapeBox.h"
#include <cmath>
#include "Player.h"

//Component includes:
#include "Component.h"
#include "ControllablePhysicsComponent.h"
#include "RenderComponent.h"
#include "CharacterComponent.h"
#include "DestroyableComponent.h"
#include "BuffComponent.h"
#include "BouncerComponent.h"
#include "InventoryComponent.h"
#include "ScriptComponent.h"
#include "SkillComponent.h"
#include "SimplePhysicsComponent.h"
#include "SwitchComponent.h"
#include "PhantomPhysicsComponent.h"
#include "RigidbodyPhantomPhysicsComponent.h"
#include "MovingPlatformComponent.h"
#include "MissionComponent.h"
#include "MissionOfferComponent.h"
#include "RebuildComponent.h"
#include "BuildBorderComponent.h"
#include "MovementAIComponent.h"
#include "VendorComponent.h"
#include "RocketLaunchpadControlComponent.h"
#include "PropertyComponent.h"
#include "BaseCombatAIComponent.h"
#include "PropertyManagementComponent.h"
#include "PropertyVendorComponent.h"
#include "ProximityMonitorComponent.h"
#include "PropertyEntranceComponent.h"
#include "ModelComponent.h"
#include "ZCompression.h"
#include "PetComponent.h"
#include "VehiclePhysicsComponent.h"
#include "PossessableComponent.h"
#include "PossessorComponent.h"
#include "ModuleAssemblyComponent.h"
#include "RacingControlComponent.h"
#include "SoundTriggerComponent.h"
#include "ShootingGalleryComponent.h"
#include "RailActivatorComponent.h"
#include "LUPExhibitComponent.h"
// Alpha 0.179.12 components (see reference_only/components):
#include "GhostComponent.h"
#include "SpawnerComponent.h"
#include "ItemComponent.h"
#include "ModularBuildComponent.h"
#include "ProjectilePhysicsComponent.h"
#include "DropEffectComponent.h"
#include "ChestComponent.h"
#include "CollectibleComponent.h"
#include "BlueprintComponent.h"
#include "PlatformBoundaryComponent.h"
#include "ModuleComponent.h"
#include "ArcadeComponent.h"
#include "ExhibitComponent.h"
#include "OverheadIconComponent.h"
#include "PetControlComponent.h"
#include "MinifigComponent.h"
#include "PetCreatorComponent.h"
#include "ModelBuilderComponent.h"
#include "SpringPadComponent.h"
#include "FXComponent.h"
#include "VehiclePhysicsAltComponent.h"
#include "PhysicsSystemComponent.h"
#include "MinigameComponent.h"
#include "ChangelingBuildComponent.h"
#include "ChoiceBuildComponent.h"
#include "PackageComponent.h"
#include "SoundRepeaterComponent.h"
#include "SoundAmbient2DComponent.h"
#include "PreconditionComponent.h"
#include "CustomBuildAssemblyComponent.h"
#include "ShowcaseModelHandlerComponent.h"
#include "GenericActivatorComponent.h"
#include "HFLightGadgetComponent.h"
#include "RocketLandingComponent.h"
#include "DroppedLootComponent.h"
#include "FactionTriggerComponent.h"
#include "ChatBubbleComponent.h"
#include "FriendsListComponent.h"
#include "GuildComponent.h"
#include "PathfindingControlComponent.h"
#include "PetTamingComponent.h"
#include "PropertyEditorComponent.h"
#include "SkinnedRenderComponent.h"
#include "SlashCommandComponent.h"
#include "TeamsComponent.h"
#include "TextEffectComponent.h"
#include "TradeComponent.h"
#include "UserControlComponent.h"
#include "IgnoreListComponent.h"
#include "PicoComponent.h"

Entity::Entity(const LWOOBJID& objectID, EntityInfo info, Entity* parentEntity) {
	m_ObjectID = objectID;
	m_TemplateID = info.lot;
	m_ParentEntity = parentEntity;
	m_Character = nullptr;
	m_GMLevel = 0;
	m_CollectibleID = 0;
	m_Trigger = nullptr; //new LUTriggers::Trigger();
	m_NetworkID = 0;
	m_Groups = {};
	m_OwnerOverride = LWOOBJID_EMPTY;
	m_Timers = {};
	m_ChildEntities = {};
	m_ScheduleKiller = nullptr;
	m_TargetsInPhantom = {};
	m_Components = {};
	m_DieCallbacks = {};
	m_PhantomCollisionCallbacks = {};

	m_Settings = info.settings;
	m_NetworkSettings = info.networkSettings;
	m_DefaultPosition = info.pos;
	m_DefaultRotation = info.rot;
	m_Scale = info.scale;
	m_Spawner = info.spawner;
	m_SpawnerID = info.spawnerID;
	m_HasSpawnerNodeID = info.hasSpawnerNodeID;
	m_SpawnerNodeID = info.spawnerNodeID;

	if (info.lot != 1) m_PlayerIsReadyForUpdates = true;
}

Entity::~Entity() {
	if (m_Character) {
		m_Character->SaveXMLToDatabase();
	}

	if (IsPlayer()) {
		Entity* zoneControl = EntityManager::Instance()->GetZoneControlEntity();
		for (CppScripts::Script* script : CppScripts::GetEntityScripts(zoneControl)) {
			script->OnPlayerExit(zoneControl, this);
		}

		std::vector<Entity*> scriptedActs = EntityManager::Instance()->GetEntitiesByComponent(COMPONENT_TYPE_SCRIPTED_ACTIVITY);
		for (Entity* scriptEntity : scriptedActs) {
			if (scriptEntity->GetObjectID() != zoneControl->GetObjectID()) { // Don't want to trigger twice on instance worlds
				for (CppScripts::Script* script : CppScripts::GetEntityScripts(scriptEntity)) {
					script->OnPlayerExit(scriptEntity, this);
				}
			}
		}
	}

	CancelAllTimers();
	CancelCallbackTimers();

	const auto components = m_Components;

	for (const auto& pair : components) {
		delete pair.second;

		m_Components.erase(pair.first);
	}

	// The character can outlive its entity; don't leave it pointing here.
	if (m_Character && m_Character->GetEntity() == this) m_Character->SetEntity(nullptr);
}

void Entity::Initialize() {
	/**
	 * Setup trigger
	 */

	const auto triggerName = GetVarAsString(u"trigger_id");

	if (!triggerName.empty()) {
		std::stringstream ss(triggerName);
		std::vector<std::string> tokens;
		std::string token;
		while (std::getline(ss, token, ':')) {
			tokens.push_back(token);
		}

		uint32_t sceneID = std::stoi(tokens[0]);
		uint32_t triggerID = std::stoi(tokens[1]);

		if (m_Trigger != nullptr) {
			delete m_Trigger;
			m_Trigger = nullptr;
		}

		m_Trigger = dZoneManager::Instance()->GetZone()->GetTrigger(sceneID, triggerID);

		if (m_Trigger == nullptr) {
			m_Trigger = new LUTriggers::Trigger();
		}

		m_TriggerEnabled = m_Trigger->enabled;
	}

	/**
	 * Setup groups
	 */

	const auto groupIDs = GetVarAsString(u"groupID");

	if (!groupIDs.empty()) {
		m_Groups = GeneralUtils::SplitString(groupIDs, ';');
		m_Groups.erase(m_Groups.end() - 1);
	}

	/**
	 * Set ourselves as a child of our parent
	 */

	if (m_ParentEntity != nullptr) {
		m_ParentEntity->AddChild(this);
	}

	// Get the registry table
	CDComponentsRegistryTable* compRegistryTable = CDClientManager::Instance()->GetTable<CDComponentsRegistryTable>("ComponentsRegistry");

	/**
	 * Special case for BBB models. They have components not corresponding to the registry.
	 */

	// Special case for BBB models (LOT 14): guarantee the model (B3 behaviors, id 42) component exists.
	if (m_TemplateID == 14 && !HasComponent(COMPONENT_TYPE_MODEL)) {
		const auto modelComponentID = compRegistryTable->GetByIDAndType(m_TemplateID, COMPONENT_TYPE_MODEL, 0);
		m_Components.insert(std::make_pair(COMPONENT_TYPE_MODEL, new ModelComponent(modelComponentID, this)));
	}

	/**
	 * Go through all the components and check if this entity has them.
	 *
	 * Not all components are implemented. Some are represented by a nullptr, as they hold no data.
	 */

	if (GetParentUser()) {
		auto missions = new MissionComponent(this);
		m_Components.insert(std::make_pair(COMPONENT_TYPE_MISSION, missions));
		missions->LoadFromXml(m_Character->GetXMLDoc());
	}

	uint32_t petComponentId = compRegistryTable->GetByIDAndType(m_TemplateID, COMPONENT_TYPE_PET);
	if (petComponentId > 0) {
		m_Components.insert(std::make_pair(COMPONENT_TYPE_PET, new PetComponent(this, petComponentId)));
	}

	if (compRegistryTable->GetByIDAndType(m_TemplateID, COMPONENT_TYPE_MINIGAME_CONTROL, -1) != -1) {
		// Includes the zone control object (LOT 2365): the alpha registry has (50, 0) for it, so the client
		// builds an LWOMinigameComponent and reads the activity-user block.
		m_Components.insert(std::make_pair(COMPONENT_TYPE_MINIGAME_CONTROL, new MinigameComponent(this)));
	}

	if (compRegistryTable->GetByIDAndType(m_TemplateID, COMPONENT_TYPE_POSSESSABLE) > 0) {
		m_Components.insert(std::make_pair(COMPONENT_TYPE_POSSESSABLE, new PossessableComponent(this)));
	}

	if (compRegistryTable->GetByIDAndType(m_TemplateID, COMPONENT_TYPE_MODULE_ASSEMBLY) > 0) {
		m_Components.insert(std::make_pair(COMPONENT_TYPE_MODULE_ASSEMBLY, new ModuleAssemblyComponent(this)));
	}

	if (compRegistryTable->GetByIDAndType(m_TemplateID, COMPONENT_TYPE_RACING_STATS) > 0) {
		m_Components.insert(std::make_pair(COMPONENT_TYPE_RACING_STATS, nullptr));
	}

	if (compRegistryTable->GetByIDAndType(m_TemplateID, COMPONENT_TYPE_ITEM) > 0) {
		m_Components.insert(std::make_pair(COMPONENT_TYPE_ITEM, new ItemComponent(this)));
	}

	if (compRegistryTable->GetByIDAndType(m_TemplateID, COMPONENT_TYPE_LUP_EXHIBIT, -1) >= 0) {
		m_Components.insert(std::make_pair(COMPONENT_TYPE_LUP_EXHIBIT, new LUPExhibitComponent(this)));
	}

	if (compRegistryTable->GetByIDAndType(m_TemplateID, COMPONENT_TYPE_EXHIBIT, -1) >= 0) {
		m_Components.insert(std::make_pair(COMPONENT_TYPE_EXHIBIT, new ExhibitComponent(this)));
	}

	// All alpha registry rows count (several use component_id 0), since the client builds the component for any row.
	if (compRegistryTable->GetByIDAndType(m_TemplateID, COMPONENT_TYPE_RACING_CONTROL, -1) != -1) {
		m_Components.insert(std::make_pair(COMPONENT_TYPE_RACING_CONTROL, new RacingControlComponent(this)));
	}

	// The alpha registers this component with id 0 (LOT 3998, 4664, 7243).
	if (compRegistryTable->GetByIDAndType(m_TemplateID, COMPONENT_TYPE_PROPERTY_ENTRANCE, -1) != -1) {
		m_Components.insert(std::make_pair(COMPONENT_TYPE_PROPERTY_ENTRANCE,
			new PropertyEntranceComponent(this)));
	}

	if (compRegistryTable->GetByIDAndType(m_TemplateID, COMPONENT_TYPE_CONTROLLABLE_PHYSICS) > 0) {
		ControllablePhysicsComponent* controllablePhysics = new ControllablePhysicsComponent(this);

		if (m_Character) {
			controllablePhysics->LoadFromXML(m_Character->GetXMLDoc());

			//If we came from another zone, put us in the starting loc
			NiPoint3 pos;
			NiQuaternion rot;
			if (m_Character->GetArrivalPoint(pos, rot)) {
				controllablePhysics->SetPosition(pos);
				controllablePhysics->SetRotation(rot);
			}
		} else {
			controllablePhysics->SetPosition(m_DefaultPosition);
			controllablePhysics->SetRotation(m_DefaultRotation);
		}

		m_Components.insert(std::make_pair(COMPONENT_TYPE_CONTROLLABLE_PHYSICS, controllablePhysics));
	}

	// If an entity is marked a phantom, simple physics is made into phantom phyics.
	bool markedAsPhantom = GetVar<bool>(u"markedAsPhantom");

	const auto simplePhysicsComponentID = compRegistryTable->GetByIDAndType(m_TemplateID, COMPONENT_TYPE_SIMPLE_PHYSICS);
	if (!markedAsPhantom && simplePhysicsComponentID > 0) {
		SimplePhysicsComponent* comp = new SimplePhysicsComponent(simplePhysicsComponentID, this);
		m_Components.insert(std::make_pair(COMPONENT_TYPE_SIMPLE_PHYSICS, comp));
	}

	if (compRegistryTable->GetByIDAndType(m_TemplateID, COMPONENT_TYPE_RIGID_BODY_PHANTOM_PHYSICS) > 0) {
		RigidbodyPhantomPhysicsComponent* comp = new RigidbodyPhantomPhysicsComponent(this);
		m_Components.insert(std::make_pair(COMPONENT_TYPE_RIGID_BODY_PHANTOM_PHYSICS, comp));
	}

	if (markedAsPhantom || compRegistryTable->GetByIDAndType(m_TemplateID, COMPONENT_TYPE_PHANTOM_PHYSICS) > 0) {
		PhantomPhysicsComponent* phantomPhysics = new PhantomPhysicsComponent(this);
		phantomPhysics->SetPhysicsEffectActive(false);
		m_Components.insert(std::make_pair(COMPONENT_TYPE_PHANTOM_PHYSICS, phantomPhysics));
	}

	if (compRegistryTable->GetByIDAndType(m_TemplateID, COMPONENT_TYPE_VEHICLE_PHYSICS) > 0) {
		VehiclePhysicsComponent* vehiclePhysicsComponent = new VehiclePhysicsComponent(this);
		m_Components.insert(std::make_pair(COMPONENT_TYPE_VEHICLE_PHYSICS, vehiclePhysicsComponent));
		vehiclePhysicsComponent->SetPosition(m_DefaultPosition);
		vehiclePhysicsComponent->SetRotation(m_DefaultRotation);
	}

	if (compRegistryTable->GetByIDAndType(m_TemplateID, COMPONENT_TYPE_SOUND_TRIGGER, -1) != -1) {
		auto* comp = new SoundTriggerComponent(this);
		m_Components.insert(std::make_pair(COMPONENT_TYPE_SOUND_TRIGGER, comp));
	}

	//Check to see if we have a moving platform component:
	//Which, for some reason didn't get added to the ComponentsRegistry so we have to check for a path manually here.
	std::string attachedPath = GetVarAsString(u"attached_path");

	// Walking NPCs (e.g. the ZP residents, LOT 3268-3272, on the NS property) also carry attached_path, but the alpha
	// ObjectLoader (FUN_0081c400) only builds LWOPlatformComponent for registry component 25. For an attached_path it
	// adds a MovementAI component (31, no replica bits) instead (FUN_00821f90). A platform here would write platform
	// bits the client never reads, right before RENDER, so path followers with ControllablePhysics get none; their
	// script walks them with a MovementAIComponent.
	const bool registryPlatform = compRegistryTable->GetByIDAndType(m_TemplateID, COMPONENT_TYPE_MOVING_PLATFORM, -1) != -1;
	const bool pathFollower = !registryPlatform && HasComponent(COMPONENT_TYPE_CONTROLLABLE_PHYSICS);

	if ((!attachedPath.empty() && !pathFollower) || registryPlatform) {
		MovingPlatformComponent* plat = new MovingPlatformComponent(this, attachedPath);
		if (compRegistryTable->GetByIDAndType(m_TemplateID, COMPONENT_TYPE_REBUILD, -1) != -1) {
			plat->SetStoppedInitial();
		}
		m_Components.insert(std::make_pair(COMPONENT_TYPE_MOVING_PLATFORM, plat));
	}

	//Also check for the collectible id:
	m_CollectibleID = GetVarAs<int32_t>(u"collectible_id");

	if (compRegistryTable->GetByIDAndType(m_TemplateID, COMPONENT_TYPE_BUFF) > 0) {
		BuffComponent* comp = new BuffComponent(this);
		m_Components.insert(std::make_pair(COMPONENT_TYPE_BUFF, comp));
	}

	int collectibleComponentID = compRegistryTable->GetByIDAndType(m_TemplateID, COMPONENT_TYPE_COLLECTIBLE);

	if (collectibleComponentID > 0) {
		m_Components.insert(std::make_pair(COMPONENT_TYPE_COLLECTIBLE, new CollectibleComponent(this, m_CollectibleID)));
	}

	/**
	 * Multiple components require the destructible component.
	 */

	int buffComponentID = compRegistryTable->GetByIDAndType(m_TemplateID, COMPONENT_TYPE_BUFF);
	int rebuildComponentID = compRegistryTable->GetByIDAndType(m_TemplateID, COMPONENT_TYPE_REBUILD);

	int componentID = 0;
	if (collectibleComponentID > 0) componentID = collectibleComponentID;
	if (rebuildComponentID > 0) componentID = rebuildComponentID;
	if (buffComponentID > 0) componentID = buffComponentID;

	CDDestructibleComponentTable* destCompTable = CDClientManager::Instance()->GetTable<CDDestructibleComponentTable>("DestructibleComponent");
	std::vector<CDDestructibleComponent> destCompData = destCompTable->Query([=](CDDestructibleComponent entry) { return (entry.id == componentID); });

	if (buffComponentID > 0 || collectibleComponentID > 0) {
		DestroyableComponent* comp = new DestroyableComponent(this);
		if (m_Character) {
			comp->LoadFromXML(m_Character->GetXMLDoc());
		} else {
			if (componentID > 0) {
				std::vector<CDDestructibleComponent> destCompData = destCompTable->Query([=](CDDestructibleComponent entry) { return (entry.id == componentID); });

				if (destCompData.size() > 0) {
					if (HasComponent(COMPONENT_TYPE_RACING_STATS)) {
						destCompData[0].imagination = 60;
					}

					comp->SetHealth(destCompData[0].life);
					comp->SetImagination(destCompData[0].imagination);
					comp->SetArmor(destCompData[0].armor);

					comp->SetMaxHealth(destCompData[0].life);
					comp->SetMaxImagination(destCompData[0].imagination);
					comp->SetMaxArmor(destCompData[0].armor);

					comp->SetIsSmashable(destCompData[0].isSmashable);

					comp->SetLootMatrixID(destCompData[0].LootMatrixIndex);

					// Now get currency information
					uint32_t npcMinLevel = destCompData[0].level;
					uint32_t currencyIndex = destCompData[0].CurrencyIndex;

					CDCurrencyTableTable* currencyTable = CDClientManager::Instance()->GetTable<CDCurrencyTableTable>("CurrencyTable");
					std::vector<CDCurrencyTable> currencyValues = currencyTable->Query([=](CDCurrencyTable entry) { return (entry.currencyIndex == currencyIndex && entry.npcminlevel == npcMinLevel); });

					if (currencyValues.size() > 0) {
						// Set the coins
						comp->SetMinCoins(currencyValues[0].minvalue);
						comp->SetMaxCoins(currencyValues[0].maxvalue);
					}

					// extraInfo overrides
					comp->SetIsSmashable(GetVarAs<int32_t>(u"is_smashable") != 0);
				}
			} else {
				comp->SetHealth(1);
				comp->SetArmor(0);

				comp->SetMaxHealth(1);
				comp->SetMaxArmor(0);

				comp->SetIsSmashable(true);
				comp->AddFaction(-1);
				comp->AddFaction(6); //Smashables

				// A race car has 60 imagination, other entities defaults to 0.
				comp->SetImagination(HasComponent(COMPONENT_TYPE_RACING_STATS) ? 60 : 0);
				comp->SetMaxImagination(HasComponent(COMPONENT_TYPE_RACING_STATS) ? 60 : 0);
			}
		}

		if (destCompData.size() > 0) {
			comp->AddFaction(destCompData[0].faction);
		}

		// The darkling mechs have faction -1 in the CDClient. Their scripts set darkling (4) a frame after the client
		// has already constructed them, so set it here too and the construction packet carries it.
		if (m_TemplateID == 6253 || m_TemplateID == 6563 || m_TemplateID == 6668 || m_TemplateID == 8090
			|| m_TemplateID == 8091 || m_TemplateID == 8222) {
			comp->SetFaction(4);
		}

		// The race barricade, crates, chest and barrel have no is_smashable setting in the level, so the override above
		// turned them off. The client plays the smash itself when a car hits them, but only if they are smashable.
		if (m_TemplateID >= 8163 && m_TemplateID <= 8167) {
			comp->SetIsSmashable(true);
		}

		m_Components.insert(std::make_pair(COMPONENT_TYPE_DESTROYABLE, comp));
	}

	/*if (compRegistryTable->GetByIDAndType(m_TemplateID, COMPONENT_TYPE_DESTROYABLE) > 0 || m_Character) {
		DestroyableComponent* comp = new DestroyableComponent();
		if (m_Character) comp->LoadFromXML(m_Character->GetXMLDoc());
		m_Components.push_back(std::make_pair(COMPONENT_TYPE_DESTROYABLE, comp));
	}*/

	if (compRegistryTable->GetByIDAndType(m_TemplateID, COMPONENT_TYPE_CHARACTER) > 0 || m_Character) {
		CharacterComponent* comp = new CharacterComponent(this, m_Character);
		m_Components.insert(std::make_pair(COMPONENT_TYPE_CHARACTER, comp));
	}

	if (compRegistryTable->GetByIDAndType(m_TemplateID, COMPONENT_TYPE_INVENTORY) > 0 || m_Character) {
		InventoryComponent* comp = nullptr;
		if (m_Character) comp = new InventoryComponent(this, m_Character->GetXMLDoc());
		else comp = new InventoryComponent(this);
		m_Components.insert(std::make_pair(COMPONENT_TYPE_INVENTORY, comp));
	}

	if (compRegistryTable->GetByIDAndType(m_TemplateID, COMPONENT_TYPE_ROCKET_LAUNCH_LUP) > 0) {
		m_Components.insert(std::make_pair(COMPONENT_TYPE_ROCKET_LAUNCH_LUP, nullptr));
	}

	/**
	 * This is a bit of a mess
	 */

	CDScriptComponentTable* scriptCompTable = CDClientManager::Instance()->GetTable<CDScriptComponentTable>("ScriptComponent");
	int scriptComponentID = compRegistryTable->GetByIDAndType(m_TemplateID, COMPONENT_TYPE_SCRIPT);

	// The alpha client (ObjectLoader FUN_00821e90) builds an LWOScriptComponent when the LOT has a SCRIPT registry
	// row or the object's LDF has custom_script_server/custom_script_client (LOT 176 excluded). The client has the
	// LDF itself: level objects from the level file, spawned objects copied from their spawner.
	m_ClientHasScriptComponent = compRegistryTable->GetByIDAndType(m_TemplateID, COMPONENT_TYPE_SCRIPT, -1) != -1
		|| (m_TemplateID != 176 && (HasVar(u"custom_script_server") || HasVar(u"custom_script_client")));

	// Registry id 7 is the alpha destroyable (COMPONENT_TYPE_BUFF here; COMPONENT_TYPE_DESTROYABLE = 1000 is server-only).
	m_ClientHasDestroyableInLoop = compRegistryTable->GetByIDAndType(m_TemplateID, COMPONENT_TYPE_BUFF, -1) != -1;
	m_ClientSmashable = HasVar(u"is_smashable")
		? GetVar<bool>(u"is_smashable")
		: compRegistryTable->GetByIDAndType(m_TemplateID, COMPONENT_TYPE_REBUILD, -1) != -1;
	m_ClientHasTrigger = m_TemplateID != 176 && HasVar(u"trigger_id");
	{
		// Render loader FUN_00820a00: no FX/render for renderDisabled, Objects.type "BlockingVolume" or LOTs 5937/5938.
		const auto& objectInfo = CDClientManager::Instance()->GetTable<CDObjectsTable>("Objects")->GetByID(m_TemplateID);
		m_ClientHasFX = compRegistryTable->GetByIDAndType(m_TemplateID, COMPONENT_TYPE_RENDER, -1) != -1
			&& !HasVar(u"renderDisabled") && objectInfo.type != "BlockingVolume"
			&& m_TemplateID != 5937 && m_TemplateID != 5938;
	}

	std::string scriptName = "";
	bool client = false;
	if (scriptComponentID > 0 || m_Character) {
		std::string clientScriptName;
		if (!m_Character) {
			CDScriptComponent scriptCompData = scriptCompTable->GetByID(scriptComponentID);
			scriptName = scriptCompData.script_name;
			clientScriptName = scriptCompData.client_script_name;
		} else {
			scriptName = "";
		}

		if (scriptName != "" || (scriptName == "" && m_Character)) {

		} else if (clientScriptName != "") {
			client = true;
		} else if (!m_Character) {
			client = true;
		}
	}

	std::string customScriptServer;
	bool hasCustomServerScript = false;

	// Custom script for the LUP teleporter
	if (m_TemplateID == 14333) {
		hasCustomServerScript = true;
		customScriptServer = "scripts\\02_server\\DLU\\L_SB_LUP_TELEPORT.lua";
	}

	// NS Duck Showcaser: the alpha level gives it only a client script (L_NS_SG_DUCK_INSTANCE_START.lua), which in
	// the shipped alpha just says the gallery is unavailable. With the patched client script it works like the GF entry
	// cannon: a use is answered with "Clicked", the client opens the how-to-play prompt and the zone script sends
	// "PlaySG" on to zone 1202.
	if (m_TemplateID == 6637) {
		hasCustomServerScript = true;
		customScriptServer = "scripts\\02_server\\DLU\\L_NS_DUCK_SG_ENTRY.lua";
	}

	const auto customScriptServerName = GetVarAsString(u"custom_script_server");
	const auto customScriptClientName = GetVarAsString(u"custom_script_client");

	if (!customScriptServerName.empty()) {
		customScriptServer = customScriptServerName;
		hasCustomServerScript = true;
	}

	if (!customScriptClientName.empty()) {
		client = true;
	}

	// The campfire (LOT 2248) has a script of its own, so the custom one in the restored tiki village would be ignored.
	if (customScriptServerName == "scripts\\TestAndExample\\L_FIREPUZZLE.lua") {
		scriptName = customScriptServerName;
	}

	if (hasCustomServerScript && scriptName.empty()) {
		scriptName = customScriptServer;
	}

	if (!scriptName.empty() || client || m_Character) {
		m_Components.insert(std::make_pair(COMPONENT_TYPE_SCRIPT, new ScriptComponent(this, scriptName, true, client && scriptName.empty())));
	}

	// ZoneControl script
	if (m_TemplateID == 2365) {
		CDZoneTableTable* zoneTable = CDClientManager::Instance()->GetTable<CDZoneTableTable>("ZoneTable");
		const auto zoneID = dZoneManager::Instance()->GetZoneID();
		const CDZoneTable* zoneData = zoneTable->Query(zoneID.GetMapID());

		if (zoneData != nullptr) {
			int zoneScriptID = zoneData->scriptID;
			CDScriptComponent zoneScriptData = scriptCompTable->GetByID(zoneScriptID);

			ScriptComponent* comp = new ScriptComponent(this, zoneScriptData.script_name, true);
			m_Components.insert(std::make_pair(COMPONENT_TYPE_SCRIPT, comp));
		}
	}

	if (compRegistryTable->GetByIDAndType(m_TemplateID, COMPONENT_TYPE_SKILL, -1) != -1 || m_Character) {
		SkillComponent* comp = new SkillComponent(this);
		m_Components.insert(std::make_pair(COMPONENT_TYPE_SKILL, comp));
	}

	const auto combatAiId = compRegistryTable->GetByIDAndType(m_TemplateID, COMPONENT_TYPE_BASE_COMBAT_AI);
	if (combatAiId > 0) {
		BaseCombatAIComponent* comp = new BaseCombatAIComponent(this, combatAiId);
		m_Components.insert(std::make_pair(COMPONENT_TYPE_BASE_COMBAT_AI, comp));
	}

	if (int componentID = compRegistryTable->GetByIDAndType(m_TemplateID, COMPONENT_TYPE_REBUILD) > 0) {
		RebuildComponent* comp = new RebuildComponent(this);
		m_Components.insert(std::make_pair(COMPONENT_TYPE_REBUILD, comp));

		CDRebuildComponentTable* rebCompTable = CDClientManager::Instance()->GetTable<CDRebuildComponentTable>("RebuildComponent");
		std::vector<CDRebuildComponent> rebCompData = rebCompTable->Query([=](CDRebuildComponent entry) { return (entry.id == rebuildComponentID); });

		if (rebCompData.size() > 0) {
			comp->SetResetTime(rebCompData[0].reset_time);
			comp->SetCompleteTime(rebCompData[0].complete_time);
			comp->SetTakeImagination(rebCompData[0].take_imagination);
			comp->SetInterruptible(rebCompData[0].interruptible);
			comp->SetSelfActivator(rebCompData[0].self_activator);
			comp->SetActivityId(rebCompData[0].activityID);
			comp->SetPostImaginationCost(0); //ALPHA: not present.
			comp->SetTimeBeforeSmash(rebCompData[0].reset_time); //ALPHA: Not present, guessed

			const auto rebuildActivatorValue = GetVarAsString(u"rebuild_activators");

			if (!rebuildActivatorValue.empty()) {
				std::vector<std::string> split = GeneralUtils::SplitString(rebuildActivatorValue, 0x1f);
				NiPoint3 pos;

				pos.x = std::stof(split[0]);
				pos.y = std::stof(split[1]);
				pos.z = std::stof(split[2]);

				comp->SetActivatorPosition(pos);
			}

			const auto rebuildResetTime = GetVar<float>(u"rebuild_reset_time");

			if (rebuildResetTime != 0.0f) {
				comp->SetResetTime(rebuildResetTime);

				if (m_TemplateID == 9483) // Look away!
				{
					comp->SetResetTime(comp->GetResetTime() + 25);
				}
			}

			const auto activityID = GetVar<int32_t>(u"activityID");

			if (activityID > 0) {
				comp->SetActivityId(activityID);
			}

			const auto compTime = GetVar<float>(u"compTime");

			if (compTime > 0) {
				comp->SetCompleteTime(compTime);
			}
		}
	}

	if (compRegistryTable->GetByIDAndType(m_TemplateID, COMPONENT_TYPE_SWITCH, -1) != -1) {
		SwitchComponent* comp = new SwitchComponent(this);
		m_Components.insert(std::make_pair(COMPONENT_TYPE_SWITCH, comp));
	}

	if ((compRegistryTable->GetByIDAndType(m_TemplateID, COMPONENT_TYPE_VENDOR) > 0)) {
		VendorComponent* comp = new VendorComponent(this);
		m_Components.insert(std::make_pair(COMPONENT_TYPE_VENDOR, comp));
	}

	if (compRegistryTable->GetByIDAndType(m_TemplateID, COMPONENT_TYPE_PROPERTY_VENDOR, -1) != -1) {
		auto* component = new PropertyVendorComponent(this);
		m_Components.insert_or_assign(COMPONENT_TYPE_PROPERTY_VENDOR, component);
	}

	if (compRegistryTable->GetByIDAndType(m_TemplateID, COMPONENT_TYPE_PROPERTY_MANAGEMENT, -1) != -1) {
		auto* component = new PropertyManagementComponent(this);
		m_Components.insert_or_assign(COMPONENT_TYPE_PROPERTY_MANAGEMENT, component);
	}

	if (compRegistryTable->GetByIDAndType(m_TemplateID, COMPONENT_TYPE_BOUNCER, -1) != -1) { // you have to determine it like this because all bouncers have a componentID of 0
		BouncerComponent* comp = new BouncerComponent(this);
		m_Components.insert(std::make_pair(COMPONENT_TYPE_BOUNCER, comp));
	}

	if ((compRegistryTable->GetByIDAndType(m_TemplateID, COMPONENT_TYPE_RENDER, -1) != -1 && m_TemplateID != 2365) || m_Character) {
		RenderComponent* render = new RenderComponent(this);
		m_Components.insert(std::make_pair(COMPONENT_TYPE_RENDER, render));
	}

	if ((compRegistryTable->GetByIDAndType(m_TemplateID, COMPONENT_TYPE_POSSESSOR) > 0) || m_Character) {
		m_Components.insert(std::make_pair(COMPONENT_TYPE_POSSESSOR, new PossessorComponent(this)));
	}

	// Alpha: mission offer has no registry row; the client adds it to any object with a mission row.
	if (MissionOfferComponent::HasMissionsFor(m_TemplateID) || m_Character) {
		m_Components.insert(std::make_pair(COMPONENT_TYPE_MISSION_OFFER, new MissionOfferComponent(this, m_TemplateID)));
	}

	if (compRegistryTable->GetByIDAndType(m_TemplateID, COMPONENT_TYPE_BUILD_BORDER, -1) != -1) {
		m_Components.insert(std::make_pair(COMPONENT_TYPE_BUILD_BORDER, new BuildBorderComponent(this)));
	}

	// Scripted activity component
	int scriptedActivityID = compRegistryTable->GetByIDAndType(m_TemplateID, COMPONENT_TYPE_SCRIPTED_ACTIVITY, -1);
	if (scriptedActivityID != -1) {
		m_Components.insert(std::make_pair(COMPONENT_TYPE_SCRIPTED_ACTIVITY, new ScriptedActivityComponent(this, scriptedActivityID)));
	}

	// Shooting gallery component
	if (compRegistryTable->GetByIDAndType(m_TemplateID, COMPONENT_TYPE_SHOOTING_GALLERY, -1) != -1) {
		m_Components.insert(std::make_pair(COMPONENT_TYPE_SHOOTING_GALLERY, new ShootingGalleryComponent(this)));
	}

	if (compRegistryTable->GetByIDAndType(m_TemplateID, COMPONENT_TYPE_PROPERTY, -1) != -1) {
		m_Components.insert(std::make_pair(COMPONENT_TYPE_PROPERTY, new PropertyComponent(this)));
	}

	// The alpha property launchers (LOT 7243, "UGG - Property Rocket Launcher") register component 67 with id 0, and
	// the client builds the component for any row. The settings come from the object's LDF (targetZone=1250 for the
	// NS property), not a table, so id 0 is fine. Requiring > 0 left them without one: rockets used on them did nothing.
	const int rocketId = compRegistryTable->GetByIDAndType(m_TemplateID, COMPONENT_TYPE_ROCKET_LAUNCH, -1);
	if (rocketId >= 0) {
		m_Components.insert(std::make_pair(COMPONENT_TYPE_ROCKET_LAUNCH, new RocketLaunchpadControlComponent(this, rocketId)));
	}

	const int32_t railComponentID = compRegistryTable->GetByIDAndType(m_TemplateID, COMPONENT_TYPE_RAIL_ACTIVATOR);
	if (railComponentID > 0) {
		m_Components.insert(std::make_pair(COMPONENT_TYPE_RAIL_ACTIVATOR, new RailActivatorComponent(this, railComponentID)));
	}

	/*int movementAIID = compRegistryTable->GetByIDAndType(m_TemplateID, COMPONENT_TYPE_MOVEMENT_AI);
	if (movementAIID > 0) {
		CDMovementAIComponentTable* moveAITable = CDClientManager::Instance()->GetTable<CDMovementAIComponentTable>("MovementAIComponent");
		std::vector<CDMovementAIComponent> moveAIComp = moveAITable->Query([=](CDMovementAIComponent entry) {return (entry.id == movementAIID); });

		if (moveAIComp.size() > 0) {
			MovementAIInfo moveInfo = MovementAIInfo();

			moveInfo.movementType = moveAIComp[0].MovementType;
			moveInfo.wanderChance = moveAIComp[0].WanderChance;
			moveInfo.wanderRadius = moveAIComp[0].WanderRadius;
			moveInfo.wanderSpeed = moveAIComp[0].WanderSpeed;
			moveInfo.wanderDelayMax = moveAIComp[0].WanderDelayMax;
			moveInfo.wanderDelayMin = moveAIComp[0].WanderDelayMin;

			bool useWanderDB = GetVar<bool>(u"usewanderdb");

			if (!useWanderDB) {
				const auto wanderOverride = GetVarAs<float>(u"wanderRadius");

				if (wanderOverride != 0.0f) {
					moveInfo.wanderRadius = wanderOverride;
				}
			}

			m_Components.insert(std::make_pair(COMPONENT_TYPE_MOVEMENT_AI, new MovementAIComponent(this, moveInfo)));
		}
	}
	else if (petComponentId > 0 || combatAiId > 0 && GetComponent<BaseCombatAIComponent>()->GetTetherSpeed() > 0)
	{
		MovementAIInfo moveInfo = MovementAIInfo();
		moveInfo.movementType = "";
		moveInfo.wanderChance = 0;
		moveInfo.wanderRadius = 16;
		moveInfo.wanderSpeed = 2.5f;
		moveInfo.wanderDelayMax = 5;
		moveInfo.wanderDelayMin = 2;

		m_Components.insert(std::make_pair(COMPONENT_TYPE_MOVEMENT_AI, new MovementAIComponent(this, moveInfo)));
	}*/

	//because alpha LU relied entirely on LUA to do it's ai, I'm just gonna bodge this in. 
	if (petComponentId > 0 || combatAiId > 0 && GetComponent<BaseCombatAIComponent>()->GetTetherSpeed() > 0) {
		MovementAIInfo moveInfo = MovementAIInfo();
		moveInfo.movementType = "";
		moveInfo.wanderChance = 1;
		moveInfo.wanderRadius = 16;
		moveInfo.wanderSpeed = 2.5f;
		moveInfo.wanderDelayMax = 5;
		moveInfo.wanderDelayMin = 2;

		m_Components.insert(std::make_pair(COMPONENT_TYPE_MOVEMENT_AI, new MovementAIComponent(this, moveInfo)));
	}

	//int proximityMonitorID = compRegistryTable->GetByIDAndType(m_TemplateID, COMPONENT_TYPE_PROXIMITY_MONITOR);
	//if (proximityMonitorID > 0) {
	//	CDProximityMonitorComponentTable* proxCompTable = CDClientManager::Instance()->GetTable<CDProximityMonitorComponentTable>("ProximityMonitorComponent");
	//	std::vector<CDProximityMonitorComponent> proxCompData = proxCompTable->Query([=](CDProximityMonitorComponent entry) { return (entry.id == proximityMonitorID); });
	//	if (proxCompData.size() > 0) {
	//		std::vector<std::string> proximityStr = GeneralUtils::SplitString(proxCompData[0].Proximities, ',');
	//		ProximityMonitorComponent* comp = new ProximityMonitorComponent(this, std::stoi(proximityStr[0]), std::stoi(proximityStr[1]));
	//		m_Components.insert(std::make_pair(COMPONENT_TYPE_PROXIMITY_MONITOR, comp));
	//	}
	//}

	/**
	 * Remaining alpha 0.179.12 components (reference_only/components), created from the ComponentsRegistry.
	 * Most have an empty slot-5 Unserialize in the alpha and contribute 0 replica bits; the ones that carry
	 * replica data (18, 22, 23, 24, 42, 46, 47, 50, 52, 54) are serialized in Entity::WriteComponents.
	 */

	if (compRegistryTable->GetByIDAndType(m_TemplateID, COMPONENT_TYPE_SPAWNER, -1) != -1) {
		m_Components.insert(std::make_pair(COMPONENT_TYPE_SPAWNER, new SpawnerComponent(this)));
	}

	if (compRegistryTable->GetByIDAndType(m_TemplateID, COMPONENT_TYPE_MODULAR_BUILD, -1) != -1) {
		m_Components.insert(std::make_pair(COMPONENT_TYPE_MODULAR_BUILD, new ModularBuildComponent(this)));
	}

	if (compRegistryTable->GetByIDAndType(m_TemplateID, COMPONENT_TYPE_PROJECTILE_PHYSICS, -1) != -1) {
		m_Components.insert(std::make_pair(COMPONENT_TYPE_PROJECTILE_PHYSICS, new ProjectilePhysicsComponent(this)));
	}

	if (compRegistryTable->GetByIDAndType(m_TemplateID, COMPONENT_TYPE_CHEST, -1) != -1) {
		m_Components.insert(std::make_pair(COMPONENT_TYPE_CHEST, new ChestComponent(this)));
	}

	if (compRegistryTable->GetByIDAndType(m_TemplateID, COMPONENT_TYPE_BLUEPRINT, -1) != -1) {
		m_Components.insert(std::make_pair(COMPONENT_TYPE_BLUEPRINT, new BlueprintComponent(this)));
	}

	if (compRegistryTable->GetByIDAndType(m_TemplateID, COMPONENT_TYPE_PLATFORM_BOUNDARY, -1) != -1) {
		m_Components.insert(std::make_pair(COMPONENT_TYPE_PLATFORM_BOUNDARY, new PlatformBoundaryComponent(this)));
	}

	if (compRegistryTable->GetByIDAndType(m_TemplateID, COMPONENT_TYPE_MODULE, -1) != -1) {
		m_Components.insert(std::make_pair(COMPONENT_TYPE_MODULE, new ModuleComponent(this)));
	}

	if (compRegistryTable->GetByIDAndType(m_TemplateID, COMPONENT_TYPE_ARCADE, -1) != -1) {
		m_Components.insert(std::make_pair(COMPONENT_TYPE_ARCADE, new ArcadeComponent(this)));
	}

	if (compRegistryTable->GetByIDAndType(m_TemplateID, COMPONENT_TYPE_MINIFIG, -1) != -1) {
		m_Components.insert(std::make_pair(COMPONENT_TYPE_MINIFIG, new MinifigComponent(this)));
	}

	if (compRegistryTable->GetByIDAndType(m_TemplateID, COMPONENT_TYPE_PET_CREATOR, -1) != -1) {
		m_Components.insert(std::make_pair(COMPONENT_TYPE_PET_CREATOR, new PetCreatorComponent(this)));
	}

	if (compRegistryTable->GetByIDAndType(m_TemplateID, COMPONENT_TYPE_MODEL_BUILDER, -1) != -1) {
		m_Components.insert(std::make_pair(COMPONENT_TYPE_MODEL_BUILDER, new ModelBuilderComponent(this)));
	}

	if (compRegistryTable->GetByIDAndType(m_TemplateID, COMPONENT_TYPE_SPRING_PAD, -1) != -1) {
		m_Components.insert(std::make_pair(COMPONENT_TYPE_SPRING_PAD, new SpringPadComponent(this)));
	}

	if (!HasComponent(COMPONENT_TYPE_MODEL) && compRegistryTable->GetByIDAndType(m_TemplateID, COMPONENT_TYPE_MODEL, -1) != -1) {
		const auto modelComponentID = compRegistryTable->GetByIDAndType(m_TemplateID, COMPONENT_TYPE_MODEL);
		m_Components.insert(std::make_pair(COMPONENT_TYPE_MODEL, new ModelComponent(modelComponentID, this)));
	}

	if (compRegistryTable->GetByIDAndType(m_TemplateID, COMPONENT_TYPE_VEHICLE_PHYSICS_ALT, -1) != -1) {
		auto* comp = new VehiclePhysicsAltComponent(this);
		comp->SetPosition(m_DefaultPosition);
		comp->SetRotation(m_DefaultRotation);
		m_Components.insert(std::make_pair(COMPONENT_TYPE_VEHICLE_PHYSICS_ALT, comp));
	}

	if (compRegistryTable->GetByIDAndType(m_TemplateID, COMPONENT_TYPE_PHYSICS_SYSTEM, -1) != -1) {
		m_Components.insert(std::make_pair(COMPONENT_TYPE_PHYSICS_SYSTEM, new PhysicsSystemComponent(this)));
	}

	if (compRegistryTable->GetByIDAndType(m_TemplateID, COMPONENT_TYPE_CHANGELING_BUILD, -1) != -1) {
		m_Components.insert(std::make_pair(COMPONENT_TYPE_CHANGELING_BUILD, new ChangelingBuildComponent(this)));
	}

	if (const auto choiceBuildComponentID = compRegistryTable->GetByIDAndType(m_TemplateID, COMPONENT_TYPE_CHOICE_BUILD, -1); choiceBuildComponentID != -1) {
		m_Components.insert(std::make_pair(COMPONENT_TYPE_CHOICE_BUILD, new ChoiceBuildComponent(this, choiceBuildComponentID)));
	}

	if (compRegistryTable->GetByIDAndType(m_TemplateID, COMPONENT_TYPE_PACKAGE, -1) != -1) {
		m_Components.insert(std::make_pair(COMPONENT_TYPE_PACKAGE, new PackageComponent(this)));
	}

	if (compRegistryTable->GetByIDAndType(m_TemplateID, COMPONENT_TYPE_SOUND_REPEATER, -1) != -1) {
		m_Components.insert(std::make_pair(COMPONENT_TYPE_SOUND_REPEATER, new SoundRepeaterComponent(this)));
	}

	if (compRegistryTable->GetByIDAndType(m_TemplateID, COMPONENT_TYPE_SOUND_AMBIENT_2D, -1) != -1) {
		m_Components.insert(std::make_pair(COMPONENT_TYPE_SOUND_AMBIENT_2D, new SoundAmbient2DComponent(this)));
	}

	if (compRegistryTable->GetByIDAndType(m_TemplateID, COMPONENT_TYPE_PRECONDITION, -1) != -1) {
		m_Components.insert(std::make_pair(COMPONENT_TYPE_PRECONDITION, new PreconditionComponent(this)));
	}

	if (compRegistryTable->GetByIDAndType(m_TemplateID, COMPONENT_TYPE_CUSTOM_BUILD_ASSEMBLY, -1) != -1) {
		m_Components.insert(std::make_pair(COMPONENT_TYPE_CUSTOM_BUILD_ASSEMBLY, new CustomBuildAssemblyComponent(this)));
	}

	if (compRegistryTable->GetByIDAndType(m_TemplateID, COMPONENT_TYPE_SHOWCASE_MODEL_HANDLER, -1) != -1) {
		m_Components.insert(std::make_pair(COMPONENT_TYPE_SHOWCASE_MODEL_HANDLER, new ShowcaseModelHandlerComponent(this)));
	}

	if (compRegistryTable->GetByIDAndType(m_TemplateID, COMPONENT_TYPE_GENERIC_ACTIVATOR, -1) != -1) {
		m_Components.insert(std::make_pair(COMPONENT_TYPE_GENERIC_ACTIVATOR, new GenericActivatorComponent(this)));
	}

	if (compRegistryTable->GetByIDAndType(m_TemplateID, COMPONENT_TYPE_HF_LIGHT_DIRECTION_GADGET, -1) != -1) {
		m_Components.insert(std::make_pair(COMPONENT_TYPE_HF_LIGHT_DIRECTION_GADGET, new HFLightGadgetComponent(this)));
	}

	if (compRegistryTable->GetByIDAndType(m_TemplateID, COMPONENT_TYPE_ROCKET_LANDING, -1) != -1) {
		m_Components.insert(std::make_pair(COMPONENT_TYPE_ROCKET_LANDING, new RocketLandingComponent(this)));
	}

	if (compRegistryTable->GetByIDAndType(m_TemplateID, COMPONENT_TYPE_FACTION_TRIGGER, -1) != -1) {
		m_Components.insert(std::make_pair(COMPONENT_TYPE_FACTION_TRIGGER, new FactionTriggerComponent(this)));
	}

	// Player-local components (alpha adds these to the local player object in HandleLocalPlayer; 0 replica bits).
	if (GetParentUser()) {
		m_Components.insert(std::make_pair(COMPONENT_TYPE_PET_CONTROL, new PetControlComponent(this)));
		m_Components.insert(std::make_pair(COMPONENT_TYPE_CHAT_BUBBLE, new ChatBubbleComponent(this)));
		m_Components.insert(std::make_pair(COMPONENT_TYPE_FRIENDS_LIST, new FriendsListComponent(this)));
		m_Components.insert(std::make_pair(COMPONENT_TYPE_GUILD, new GuildComponent(this)));
		m_Components.insert(std::make_pair(COMPONENT_TYPE_PATHFINDING_CONTROL, new PathfindingControlComponent(this)));
		m_Components.insert(std::make_pair(COMPONENT_TYPE_PLAYER_PET_TAMING, new PetTamingComponent(this)));
		m_Components.insert(std::make_pair(COMPONENT_TYPE_PROPERTY_EDITOR, new PropertyEditorComponent(this)));
		m_Components.insert(std::make_pair(COMPONENT_TYPE_SKINNED_RENDER, new SkinnedRenderComponent(this)));
		m_Components.insert(std::make_pair(COMPONENT_TYPE_SLASH_COMMAND, new SlashCommandComponent(this)));
		m_Components.insert(std::make_pair(COMPONENT_TYPE_TEAMS, new TeamsComponent(this)));
		m_Components.insert(std::make_pair(COMPONENT_TYPE_TEXT_EFFECT, new TextEffectComponent(this)));
		m_Components.insert(std::make_pair(COMPONENT_TYPE_TRADE, new TradeComponent(this)));
		m_Components.insert(std::make_pair(COMPONENT_TYPE_USER_CONTROL, new UserControlComponent(this)));
		m_Components.insert(std::make_pair(COMPONENT_TYPE_IGNORE_LIST, new IgnoreListComponent(this)));
		m_Components.insert(std::make_pair(COMPONENT_TYPE_PICO, new PicoComponent(this)));
	}

	// Hacky way to trigger these when the object has had a chance to get constructed
	AddCallbackTimer(0, [this]() {
		for (CppScripts::Script* script : CppScripts::GetEntityScripts(this)) {
			script->OnStartup(this);
		}
		});

	if (!m_Character && EntityManager::Instance()->GetGhostingEnabled()) {
		// Don't ghost what is likely large scene elements
		if (m_Components.size() == 2 && HasComponent(COMPONENT_TYPE_SIMPLE_PHYSICS) && HasComponent(COMPONENT_TYPE_RENDER)) {
			goto no_ghosting;
		}

		/* Filter for ghosting candidates.
		 *
		 * Don't ghost moving platforms, until we've got proper syncing for those.
		 * Don't ghost big phantom physics triggers, as putting those to sleep might prevent interactions.
		 * Don't ghost property related objects, as the client expects those to always be loaded.
		 */
		if (
			!EntityManager::IsExcludedFromGhosting(GetLOT()) &&
			!HasComponent(COMPONENT_TYPE_SCRIPTED_ACTIVITY) &&
			!HasComponent(COMPONENT_TYPE_MOVING_PLATFORM) &&
			!HasComponent(COMPONENT_TYPE_PHANTOM_PHYSICS) &&
			!HasComponent(COMPONENT_TYPE_PROPERTY) &&
			!HasComponent(COMPONENT_TYPE_RACING_CONTROL) &&
			!HasComponent(COMPONENT_TYPE_VEHICLE_PHYSICS)
			)
			//if (HasComponent(COMPONENT_TYPE_BASE_COMBAT_AI))
		{
			m_IsGhostingCandidate = true;
		}

		// Spawned objects that must stay constructed however far they are from the player, e.g. the shooting gallery
		// targets, which cross the bay well outside ghosting range of the cannon.
		if (GetVar<bool>(u"exclude_from_ghosting")) {
			m_IsGhostingCandidate = false;
		}

		// 6708 (GF survival skull/totem in the battle trench) is a scripted-activity level object, which would never be
		// constructed: the alpha client only builds such scene objects itself when a scene is repopulated (re-entering
		// it), not on the first populate after a zone load, so players arriving in the trench didn't see it.
		if (GetLOT() == 6368 || GetLOT() == 6708) {
			m_IsGhostingCandidate = true;
		}

		// Special case for collectibles in Ninjago
		if (HasComponent(COMPONENT_TYPE_COLLECTIBLE) && Game::server->GetZoneID() == 2000) {
			m_IsGhostingCandidate = true;
		}
	}

no_ghosting:

	TriggerEvent("OnCreate");

	if (m_Character) {
		auto* controllablePhysicsComponent = GetComponent<ControllablePhysicsComponent>();
		auto* characterComponent = GetComponent<CharacterComponent>();

		if (controllablePhysicsComponent != nullptr && characterComponent->GetLevel() >= 20) {
			controllablePhysicsComponent->SetSpeedMultiplier(525.0f / 500.0f);
		}
	}
}

bool Entity::operator==(const Entity& other) const {
	return other.m_ObjectID == m_ObjectID;
}

bool Entity::operator!=(const Entity& other) const {
	return other.m_ObjectID != m_ObjectID;
}

User* Entity::GetParentUser() const {
	if (!IsPlayer()) {
		return nullptr;
	}

	return static_cast<const Player*>(this)->GetParentUser();
}

Component* Entity::GetComponent(int32_t componentID) const {
	const auto& index = m_Components.find(componentID);

	if (index == m_Components.end()) {
		return nullptr;
	}

	return index->second;
}

bool Entity::HasComponent(const int32_t componentId) const {
	return m_Components.find(componentId) != m_Components.end();
}

void Entity::AddComponent(const int32_t componentId, Component* component) {
	if (HasComponent(componentId)) {
		return;
	}

	m_Components.insert_or_assign(componentId, component);
}

std::vector<ScriptComponent*> Entity::GetScriptComponents() {
	std::vector<ScriptComponent*> comps;
	for (std::pair<int32_t, void*> p : m_Components) {
		if (p.first == COMPONENT_TYPE_SCRIPT) {
			comps.push_back(static_cast<ScriptComponent*>(p.second));
		}
	}

	return comps;
}

void Entity::SetProximityRadius(float proxRadius, std::string name) {
	ProximityMonitorComponent* proxMon = GetComponent<ProximityMonitorComponent>();
	if (!proxMon) {
		proxMon = new ProximityMonitorComponent(this);
		m_Components.insert_or_assign(COMPONENT_TYPE_PROXIMITY_MONITOR, proxMon);
	}
	proxMon->SetProximityRadius(proxRadius, name);
}

void Entity::SetProximityRadius(dpEntity* entity, std::string name) {
	ProximityMonitorComponent* proxMon = GetComponent<ProximityMonitorComponent>();
	if (!proxMon) {
		proxMon = new ProximityMonitorComponent(this);
		m_Components.insert_or_assign(COMPONENT_TYPE_PROXIMITY_MONITOR, proxMon);
	}
	proxMon->SetProximityRadius(entity, name);
}

void Entity::SetGMLevel(uint8_t value) {
	m_GMLevel = value;
	if (GetParentUser()) {
		Character* character = GetParentUser()->GetLastUsedChar();

		if (character) {
			character->SetGMLevel(value);
		}
	}

	CharacterComponent* character = GetComponent<CharacterComponent>();
	if (character) character->SetGMLevel(value);

	GameMessages::SendGMLevelBroadcast(m_ObjectID, value);
}

void Entity::WriteBaseReplicaData(RakNet::BitStream* outBitStream, eReplicaPacketType packetType) {
    if (packetType == PACKET_TYPE_CONSTRUCTION) {
        outBitStream->Write(m_ObjectID);   // field 1: uint64
        outBitStream->Write(m_TemplateID); // field 2: int32

        // field 3+4: name (uint8 len + wchar_t[])
        if (IsPlayer()) {
            std::string name = m_Character ? m_Character->GetName() : "Invalid";
            outBitStream->Write<uint8_t>(uint8_t(name.size()));
            for (size_t i = 0; i < name.size(); ++i)
                outBitStream->Write<uint16_t>(name[i]);
        } else {
            const auto& name = GetVar<std::string>(u"npcName");
            outBitStream->Write<uint8_t>(uint8_t(name.size()));
            for (size_t i = 0; i < name.size(); ++i)
                outBitStream->Write<uint16_t>(name[i]);
        }

        outBitStream->Write<uint32_t>(0); // field 5: timeSinceCreated
        // field 6: first optional object id. LwoClientGhostManager::OnReceiveConstruction (0x0099c7e0) stores it in
        // the load record (+0x20) that becomes the game object's +0x60; LWOGenericActivatorComponent's use handler
        // (0x00ca4040) forwards a use to that object. So a quick build activator must name its quick build here.
        outBitStream->Write(m_ParentEntity != nullptr);
        if (m_ParentEntity != nullptr) outBitStream->Write(m_ParentEntity->GetObjectID());
        // field 7: subkey (flag + u64). It becomes the object's LDF "subkey", from which LWOBlueprintComponent
        // (PrepareConfigData 0x00c5be00) derives the nif/hkx of a brick-built model. Its replica data comes too late.
        auto* blueprintComponent = GetComponent<BlueprintComponent>();
        const LWOOBJID blueprintId = blueprintComponent != nullptr ? blueprintComponent->GetSubkey() : LWOOBJID_EMPTY;
        outBitStream->Write(blueprintId != LWOOBJID_EMPTY);
        if (blueprintId != LWOOBJID_EMPTY) outBitStream->Write(blueprintId);
        outBitStream->Write0();           // field 8: trigger_id (just a bool)

        // field 9: spawnerid (flag + opt uint64)
        if (m_ParentEntity != nullptr || m_SpawnerID != 0) {
            outBitStream->Write1();
            if (m_ParentEntity != nullptr)
                outBitStream->Write(GeneralUtils::SetBit(m_ParentEntity->GetObjectID(), OBJECT_BIT_CLIENT));
            else if (m_Spawner != nullptr && m_Spawner->m_Info.isNetwork)
                outBitStream->Write(m_SpawnerID);
            else
                outBitStream->Write(GeneralUtils::SetBit(m_SpawnerID, OBJECT_BIT_CLIENT));
        } else {
            outBitStream->Write0();
        }

        // field 10: spawner_node_id (flag + opt uint32)
        outBitStream->Write(m_HasSpawnerNodeID);
        if (m_HasSpawnerNodeID)
            outBitStream->Write(m_SpawnerNodeID);

        // field 11: optional float (scale)
        if (m_Scale == 1.0f || m_Scale == 0.0f)
            outBitStream->Write0();
        else {
            outBitStream->Write1();
            outBitStream->Write(m_Scale);
        }

        // field 12: objectWorldState - 32 bits UNCONDITIONAL (NOT a flag bit!)
        outBitStream->Write<uint32_t>(0);

        // NO GM level - alpha doesn't read it here

        // Trailing id (LWOGameObject::Unserialize 0x009d4040, construction only): handed to SetPossessedObject (343,
        // message built by 0x00a44e80), i.e. the object this one possesses - not a parent. Nothing possesses yet.
        outBitStream->Write0();
    }
}

void Entity::WriteComponents(RakNet::BitStream* outBitStream, eReplicaPacketType packetType) {
    bool bIsInitialUpdate = (packetType == PACKET_TYPE_CONSTRUCTION);
    unsigned int flags = 0;

    // Alpha 0.179.12 ComponentOrder (reference_only/packets/replica-serialization.md):
    // 24, 61, 1, 18, 47, 46, 30, 20, 3, 40, 7, 35, 4, 17, 5, 9, 60, 31, 10, 11, 12, 28, 13, 14, 48, 16, 19,
    // 39, 23, 26, 25, 51, 52, 53, 27, 66, 29, 32, 36, 42, 43, 45, 6, 41, 49, 50, 38, 54, 22, 62, 2, 55, 56,
    // 59, 64, 65, 67, 68, 72, 71. FX (44) is read at the RENDER (2) position.
    // Components whose alpha slot-5 Unserialize is the empty stub contribute 0 bits and are skipped below.

    // 24 BLUEPRINT
    BlueprintComponent* blueprintComponent;
    if (TryGetComponent(COMPONENT_TYPE_BLUEPRINT, blueprintComponent) && blueprintComponent != nullptr) {
        blueprintComponent->Serialize(outBitStream, bIsInitialUpdate, flags);
    }

    // 1 CONTROLLABLE_PHYSICS
    ControllablePhysicsComponent* controllablePhysicsComponent;
    if (TryGetComponent(COMPONENT_TYPE_CONTROLLABLE_PHYSICS, controllablePhysicsComponent) && controllablePhysicsComponent != nullptr) {
        controllablePhysicsComponent->Serialize(outBitStream, bIsInitialUpdate, flags);
    }

    // 18 PROJECTILE_PHYSICS
    ProjectilePhysicsComponent* projectilePhysicsComponent;
    if (TryGetComponent(COMPONENT_TYPE_PROJECTILE_PHYSICS, projectilePhysicsComponent) && projectilePhysicsComponent != nullptr) {
        projectilePhysicsComponent->Serialize(outBitStream, bIsInitialUpdate, flags);
    }

    // 47 PHYSICS_SYSTEM
    PhysicsSystemComponent* physicsSystemComponent;
    if (TryGetComponent(COMPONENT_TYPE_PHYSICS_SYSTEM, physicsSystemComponent) && physicsSystemComponent != nullptr) {
        physicsSystemComponent->Serialize(outBitStream, bIsInitialUpdate, flags);
    }

    // 46 VEHICLE_PHYSICS (plain vehicle physics variant)
    VehiclePhysicsAltComponent* vehiclePhysicsAltComponent;
    if (TryGetComponent(COMPONENT_TYPE_VEHICLE_PHYSICS_ALT, vehiclePhysicsAltComponent) && vehiclePhysicsAltComponent != nullptr) {
        vehiclePhysicsAltComponent->Serialize(outBitStream, bIsInitialUpdate, flags);
    }

    // 30 VEHICLE_PHYSICS (havok vehicle physics)
    VehiclePhysicsComponent* vehiclePhysicsComponent;
    if (TryGetComponent(COMPONENT_TYPE_VEHICLE_PHYSICS, vehiclePhysicsComponent) && vehiclePhysicsComponent != nullptr) {
        vehiclePhysicsComponent->Serialize(outBitStream, bIsInitialUpdate, flags);
    }

    // 20 RIGID_BODY_PHANTOM_PHYSICS
    RigidbodyPhantomPhysicsComponent* rigidbodyPhantomPhysics;
    if (TryGetComponent(COMPONENT_TYPE_RIGID_BODY_PHANTOM_PHYSICS, rigidbodyPhantomPhysics) && rigidbodyPhantomPhysics != nullptr) {
        rigidbodyPhantomPhysics->Serialize(outBitStream, bIsInitialUpdate, flags);
    }

    // 3 SIMPLE_PHYSICS
    SimplePhysicsComponent* simplePhysicsComponent;
    if (TryGetComponent(COMPONENT_TYPE_SIMPLE_PHYSICS, simplePhysicsComponent) && simplePhysicsComponent != nullptr) {
        simplePhysicsComponent->Serialize(outBitStream, bIsInitialUpdate, flags);
    }

    // 40 PHANTOM_PHYSICS
    PhantomPhysicsComponent* phantomPhysicsComponent;
    if (TryGetComponent(COMPONENT_TYPE_PHANTOM_PHYSICS, phantomPhysicsComponent) && phantomPhysicsComponent != nullptr) {
        phantomPhysicsComponent->Serialize(outBitStream, bIsInitialUpdate, flags);
    }

    // 7 DESTROYABLE (no Buff wrapper - the alpha has no BuffComponent; stored under the server-side key)
    // Only here when the client builds it in the ordered loop (DESTROYABLE registry row); a smashable object
    // without a row gets its destroyable appended after the loop instead, read at the end (see below).
    DestroyableComponent* destroyableComponent = nullptr;
    TryGetComponent(COMPONENT_TYPE_DESTROYABLE, destroyableComponent);
    if (m_ClientHasDestroyableInLoop) {
        if (destroyableComponent != nullptr) destroyableComponent->Serialize(outBitStream, bIsInitialUpdate, flags);
        else outBitStream->Write0(); // hasStats
    }

    // 35 MINIFIG: 0 replica bits in the alpha (appearance is serialized by CHARACTER)

    // 4 CHARACTER
    CharacterComponent* characterComponent;
    if (TryGetComponent(COMPONENT_TYPE_CHARACTER, characterComponent) && characterComponent != nullptr) {
        characterComponent->Serialize(outBitStream, bIsInitialUpdate, flags);
    }

    // 17 INVENTORY
    InventoryComponent* inventoryComponent;
    if (TryGetComponent(COMPONENT_TYPE_INVENTORY, inventoryComponent) && inventoryComponent != nullptr) {
        inventoryComponent->Serialize(outBitStream, bIsInitialUpdate, flags);
    }

    // 5 SCRIPT (ScriptNetworkVarUpdate table)
    // Only when the client built a script component for this object (see Entity::Initialize).
    if (m_ClientHasScriptComponent) {
        ScriptComponent* scriptComponent;
        if (TryGetComponent(COMPONENT_TYPE_SCRIPT, scriptComponent) && scriptComponent != nullptr) {
            scriptComponent->Serialize(outBitStream, bIsInitialUpdate, flags);
        } else {
            outBitStream->Write0(); // hasNetVars
        }
    }

    // 9 SKILL, 60 BASE_COMBAT_AI, 31 MOVEMENT_AI, 10 SPAWNER, 11 ITEM, 12 MODULAR_BUILD, 28 MODULE: 0 replica bits

    // 48 REBUILD (quick build: activity base + quickbuild state)
    RebuildComponent* rebuildComponent;
    if (TryGetComponent(COMPONENT_TYPE_REBUILD, rebuildComponent) && rebuildComponent != nullptr) {
        rebuildComponent->Serialize(outBitStream, bIsInitialUpdate, flags);
    }

    // 16 VENDOR: 0 replica bits

    // 19 SHOOTING_GALLERY (activity base + camera/firing state)
    ShootingGalleryComponent* shootingGalleryComponent;
    if (TryGetComponent(COMPONENT_TYPE_SHOOTING_GALLERY, shootingGalleryComponent) && shootingGalleryComponent != nullptr) {
        shootingGalleryComponent->Serialize(outBitStream, bIsInitialUpdate, flags);
    }

    // 39 SCRIPTED_ACTIVITY (activity users)
    ScriptedActivityComponent* scriptedActivityComponent;
    if (TryGetComponent(COMPONENT_TYPE_SCRIPTED_ACTIVITY, scriptedActivityComponent) && scriptedActivityComponent != nullptr) {
        scriptedActivityComponent->Serialize(outBitStream, bIsInitialUpdate, flags);
    }

    // 23 COLLECTIBLE (construction-only u16)
    CollectibleComponent* collectibleComponent;
    if (TryGetComponent(COMPONENT_TYPE_COLLECTIBLE, collectibleComponent) && collectibleComponent != nullptr) {
        collectibleComponent->Serialize(outBitStream, bIsInitialUpdate, flags);
    }

    // 26 PET (state block)
    PetComponent* petComponent;
    if (TryGetComponent(COMPONENT_TYPE_PET, petComponent) && petComponent != nullptr) {
        petComponent->Serialize(outBitStream, bIsInitialUpdate, flags);
    }

    // 25 MOVING_PLATFORM
    MovingPlatformComponent* movingPlatformComponent;
    if (TryGetComponent(COMPONENT_TYPE_MOVING_PLATFORM, movingPlatformComponent) && movingPlatformComponent != nullptr) {
        movingPlatformComponent->Serialize(outBitStream, bIsInitialUpdate, flags);
    }

    // 51 CHANGELING, 53 PACKAGE, 27 PLATFORM_BOUNDARY, 66 HF_LIGHT, 29 ARCADE, 32 EXHIBIT, 36 PROPERTY: 0 replica bits

    // 52 CHOICE_BUILD
    ChoiceBuildComponent* choiceBuildComponent;
    if (TryGetComponent(COMPONENT_TYPE_CHOICE_BUILD, choiceBuildComponent) && choiceBuildComponent != nullptr) {
        choiceBuildComponent->Serialize(outBitStream, bIsInitialUpdate, flags);
    }

    // 42 MODEL (B3 behaviors: hasState flag + state)
    ModelComponent* modelComponent;
    if (TryGetComponent(COMPONENT_TYPE_MODEL, modelComponent) && modelComponent != nullptr) {
        modelComponent->Serialize(outBitStream, bIsInitialUpdate, flags);
    }

    // 43 PROPERTY_ENTRANCE, 45 PROPERTY_MANAGEMENT: 0 replica bits

    // 6 BOUNCER (flag + collisionEnabled bit)
    BouncerComponent* bouncerComponent;
    if (TryGetComponent(COMPONENT_TYPE_BOUNCER, bouncerComponent) && bouncerComponent != nullptr) {
        bouncerComponent->Serialize(outBitStream, bIsInitialUpdate, flags);
    }

    // 41 SPRING_PAD, 49 SWITCH: 0 replica bits in the alpha

    // 50 MINIGAME_CONTROL (activity users)
    MinigameComponent* minigameComponent;
    if (TryGetComponent(COMPONENT_TYPE_MINIGAME_CONTROL, minigameComponent) && minigameComponent != nullptr) {
        minigameComponent->Serialize(outBitStream, bIsInitialUpdate, flags);
    }

    // 38 MODEL_BUILDER: 0 replica bits

    // 54 SOUND_REPEATER (construction-only audio lists)
    SoundRepeaterComponent* soundRepeaterComponent;
    if (TryGetComponent(COMPONENT_TYPE_SOUND_REPEATER, soundRepeaterComponent) && soundRepeaterComponent != nullptr) {
        soundRepeaterComponent->Serialize(outBitStream, bIsInitialUpdate, flags);
    }

    // 22 CHEST (construction-only owner + loot source)
    ChestComponent* chestComponent;
    if (TryGetComponent(COMPONENT_TYPE_CHEST, chestComponent) && chestComponent != nullptr) {
        chestComponent->Serialize(outBitStream, bIsInitialUpdate, flags);
    }

    // 62 SHOWCASE: 0 replica bits
    // 2 RENDER: the render loader (ObjectLoader FUN_00820a00) adds LWOFXComponent (44) right before the render
    // component, so the FX construction effect list is read here; render itself has 0 bits. No render -> no FX.
    // Only when the client's render loader builds FX (no renderDisabled, not a BlockingVolume, see Initialize).
    RenderComponent* renderComponent;
    if (m_ClientHasFX && TryGetComponent(COMPONENT_TYPE_RENDER, renderComponent) && renderComponent != nullptr) {
        FXComponent fxComponent(this);
        fxComponent.Serialize(outBitStream, bIsInitialUpdate, flags);
    }

    // 55/56/59/64/65/67/68/72: 0 replica bits in the alpha

    // 71 RACING_CONTROL (activity users)
    RacingControlComponent* racingControlComponent;
    if (TryGetComponent(COMPONENT_TYPE_RACING_CONTROL, racingControlComponent) && racingControlComponent != nullptr) {
        racingControlComponent->Serialize(outBitStream, bIsInitialUpdate, flags);
    }

    // Components DoObjectComponentLoad appends after the ordered loop, in its order: destroyable (FUN_00821d90),
    // ghost / mission offer / proximity monitor / overhead icon (no replica bits), then trigger (FUN_00822f90).
    if (!m_ClientHasDestroyableInLoop && m_ClientSmashable) {
        if (destroyableComponent != nullptr) destroyableComponent->Serialize(outBitStream, bIsInitialUpdate, flags);
        else outBitStream->Write0(); // hasStats
    }

    if (m_ClientHasTrigger) {
        outBitStream->Write0(); // LWOTriggerComponent (0x00d780b0): has-trigger-data flag
    }

}

//void Entity::WriteComponents(RakNet::BitStream* outBitStream, eReplicaPacketType packetType) {
//
//	/**
//	 * This has to be done in a specific order.
//	 */
//
//	bool destroyableSerialized = false;
//	bool bIsInitialUpdate = false;
//	if (packetType == PACKET_TYPE_CONSTRUCTION) bIsInitialUpdate = true;
//	unsigned int flags = 0;
//
//	PossessableComponent* possessableComponent;
//	if (TryGetComponent(COMPONENT_TYPE_POSSESSABLE, possessableComponent)) {
//		possessableComponent->Serialize(outBitStream, bIsInitialUpdate, flags);
//	}
//
//	ModuleAssemblyComponent* moduleAssemblyComponent;
//	if (TryGetComponent(COMPONENT_TYPE_MODULE_ASSEMBLY, moduleAssemblyComponent)) {
//		moduleAssemblyComponent->Serialize(outBitStream, bIsInitialUpdate, flags);
//	}
//
//	ControllablePhysicsComponent* controllablePhysicsComponent;
//	if (TryGetComponent(COMPONENT_TYPE_CONTROLLABLE_PHYSICS, controllablePhysicsComponent)) {
//		controllablePhysicsComponent->Serialize(outBitStream, bIsInitialUpdate, flags);
//	}
//
//	SimplePhysicsComponent* simplePhysicsComponent;
//	if (TryGetComponent(COMPONENT_TYPE_SIMPLE_PHYSICS, simplePhysicsComponent)) {
//		simplePhysicsComponent->Serialize(outBitStream, bIsInitialUpdate, flags);
//	}
//
//	RigidbodyPhantomPhysicsComponent* rigidbodyPhantomPhysics;
//	if (TryGetComponent(COMPONENT_TYPE_RIGID_BODY_PHANTOM_PHYSICS, rigidbodyPhantomPhysics)) {
//		rigidbodyPhantomPhysics->Serialize(outBitStream, bIsInitialUpdate, flags);
//	}
//
//	VehiclePhysicsComponent* vehiclePhysicsComponent;
//	if (TryGetComponent(COMPONENT_TYPE_VEHICLE_PHYSICS, vehiclePhysicsComponent)) {
//		vehiclePhysicsComponent->Serialize(outBitStream, bIsInitialUpdate, flags);
//	}
//
//	PhantomPhysicsComponent* phantomPhysicsComponent;
//	if (TryGetComponent(COMPONENT_TYPE_PHANTOM_PHYSICS, phantomPhysicsComponent)) {
//		phantomPhysicsComponent->Serialize(outBitStream, bIsInitialUpdate, flags);
//	}
//
//	SoundTriggerComponent* soundTriggerComponent;
//	if (TryGetComponent(COMPONENT_TYPE_SOUND_TRIGGER, soundTriggerComponent)) {
//		soundTriggerComponent->Serialize(outBitStream, bIsInitialUpdate, flags);
//	}
//
//	BuffComponent* buffComponent;
//	if (TryGetComponent(COMPONENT_TYPE_BUFF, buffComponent)) {
//		buffComponent->Serialize(outBitStream, bIsInitialUpdate, flags);
//
//		DestroyableComponent* destroyableComponent;
//		if (TryGetComponent(COMPONENT_TYPE_DESTROYABLE, destroyableComponent)) {
//			destroyableComponent->Serialize(outBitStream, bIsInitialUpdate, flags);
//		}
//		destroyableSerialized = true;
//	}
//
//	if (HasComponent(COMPONENT_TYPE_COLLECTIBLE)) {
//		DestroyableComponent* destroyableComponent;
//		if (TryGetComponent(COMPONENT_TYPE_DESTROYABLE, destroyableComponent) && !destroyableSerialized) {
//			destroyableComponent->Serialize(outBitStream, bIsInitialUpdate, flags);
//		}
//		destroyableSerialized = true;
//		outBitStream->Write(m_CollectibleID); // Collectable component
//	}
//
//	PetComponent* petComponent;
//	if (TryGetComponent(COMPONENT_TYPE_PET, petComponent)) {
//		petComponent->Serialize(outBitStream, bIsInitialUpdate, flags);
//	}
//
//	CharacterComponent* characterComponent;
//	if (TryGetComponent(COMPONENT_TYPE_CHARACTER, characterComponent)) {
//		characterComponent->Serialize(outBitStream, bIsInitialUpdate, flags);
//	}
//
//	if (HasComponent(COMPONENT_TYPE_ITEM)) {
//		outBitStream->Write0();
//	}
//
//	InventoryComponent* inventoryComponent;
//	if (TryGetComponent(COMPONENT_TYPE_INVENTORY, inventoryComponent)) {
//		inventoryComponent->Serialize(outBitStream, bIsInitialUpdate, flags);
//	}
//
//	ScriptComponent* scriptComponent;
//	if (TryGetComponent(COMPONENT_TYPE_SCRIPT, scriptComponent)) {
//		scriptComponent->Serialize(outBitStream, bIsInitialUpdate, flags);
//	}
//
//	SkillComponent* skillComponent;
//	if (TryGetComponent(COMPONENT_TYPE_SKILL, skillComponent)) {
//		skillComponent->Serialize(outBitStream, bIsInitialUpdate, flags);
//	}
//
//	BaseCombatAIComponent* baseCombatAiComponent;
//	if (TryGetComponent(COMPONENT_TYPE_BASE_COMBAT_AI, baseCombatAiComponent)) {
//		baseCombatAiComponent->Serialize(outBitStream, bIsInitialUpdate, flags);
//	}
//
//	RebuildComponent* rebuildComponent;
//	if (TryGetComponent(COMPONENT_TYPE_REBUILD, rebuildComponent)) {
//		DestroyableComponent* destroyableComponent;
//		if (TryGetComponent(COMPONENT_TYPE_DESTROYABLE, destroyableComponent) && !destroyableSerialized) {
//			destroyableComponent->Serialize(outBitStream, bIsInitialUpdate, flags);
//		}
//		destroyableSerialized = true;
//		rebuildComponent->Serialize(outBitStream, bIsInitialUpdate, flags);
//	}
//
//	MovingPlatformComponent* movingPlatformComponent;
//	if (TryGetComponent(COMPONENT_TYPE_MOVING_PLATFORM, movingPlatformComponent)) {
//		movingPlatformComponent->Serialize(outBitStream, bIsInitialUpdate, flags);
//	}
//
//	SwitchComponent* switchComponent;
//	if (TryGetComponent(COMPONENT_TYPE_SWITCH, switchComponent)) {
//		switchComponent->Serialize(outBitStream, bIsInitialUpdate, flags);
//	}
//
//	VendorComponent* vendorComponent;
//	if (TryGetComponent(COMPONENT_TYPE_VENDOR, vendorComponent)) {
//		vendorComponent->Serialize(outBitStream, bIsInitialUpdate, flags);
//	}
//
//	BouncerComponent* bouncerComponent;
//	if (TryGetComponent(COMPONENT_TYPE_BOUNCER, bouncerComponent)) {
//		bouncerComponent->Serialize(outBitStream, bIsInitialUpdate, flags);
//	}
//
//	ScriptedActivityComponent* scriptedActivityComponent;
//	if (TryGetComponent(COMPONENT_TYPE_SCRIPTED_ACTIVITY, scriptedActivityComponent)) {
//		scriptedActivityComponent->Serialize(outBitStream, bIsInitialUpdate, flags);
//	}
//
//	ShootingGalleryComponent* shootingGalleryComponent;
//	if (TryGetComponent(COMPONENT_TYPE_SHOOTING_GALLERY, shootingGalleryComponent)) {
//		shootingGalleryComponent->Serialize(outBitStream, bIsInitialUpdate, flags);
//	}
//
//	RacingControlComponent* racingControlComponent;
//	if (TryGetComponent(COMPONENT_TYPE_RACING_CONTROL, racingControlComponent)) {
//		racingControlComponent->Serialize(outBitStream, bIsInitialUpdate, flags);
//	}
//
//	LUPExhibitComponent* lupExhibitComponent;
//	if (TryGetComponent(COMPONENT_TYPE_EXHIBIT, lupExhibitComponent)) {
//		lupExhibitComponent->Serialize(outBitStream, bIsInitialUpdate, flags);
//	}
//
//	ModelComponent* modelComponent;
//	if (TryGetComponent(COMPONENT_TYPE_MODEL, modelComponent)) {
//		modelComponent->Serialize(outBitStream, bIsInitialUpdate, flags);
//	}
//
//	RenderComponent* renderComponent;
//	if (TryGetComponent(COMPONENT_TYPE_RENDER, renderComponent)) {
//		renderComponent->Serialize(outBitStream, bIsInitialUpdate, flags);
//	}
//
//	if (HasComponent(COMPONENT_TYPE_ZONE_CONTROL)) {
//		outBitStream->Write<uint32_t>(0x40000000);
//	}
//
//	PossessorComponent* possessorComponent;
//	if (TryGetComponent(COMPONENT_TYPE_POSSESSOR, possessorComponent)) {
//		possessorComponent->Serialize(outBitStream, bIsInitialUpdate, flags);
//	}
//
//	/*
//	if (m_Trigger != nullptr)
//	{
//		outBitStream->Write1();
//		outBitStream->Write(m_Trigger->id);
//	}
//	*/
//}

void Entity::ResetFlags() {
	// Unused
}

void Entity::UpdateXMLDoc(tinyxml2::XMLDocument* doc) {
	//This function should only ever be called from within Character, meaning doc should always exist when this is called.
	//Naturally, we don't include any non-player components in this update function.

	for (const auto& pair : m_Components) {
		if (pair.second == nullptr) continue;

		pair.second->UpdateXml(doc);
	}
}

void Entity::Update(const float deltaTime) {
	for (int i = 0; i < m_Timers.size(); i++) {
		m_Timers[i]->Update(deltaTime);
		if (m_Timers[i]->GetTime() <= 0) {
			const auto timerName = m_Timers[i]->GetName();

			delete m_Timers[i];
			m_Timers.erase(m_Timers.begin() + i);

			for (CppScripts::Script* script : CppScripts::GetEntityScripts(this)) {
				script->OnTimerDone(this, timerName);
			}
		}
	}

	for (int i = 0; i < m_CallbackTimers.size(); i++) {
		m_CallbackTimers[i]->Update(deltaTime);
		if (m_CallbackTimers[i]->GetTime() <= 0) {
			m_CallbackTimers[i]->GetCallback()();
			delete m_CallbackTimers[i];
			m_CallbackTimers.erase(m_CallbackTimers.begin() + i);
		}
	}

	if (IsSleeping()) {
		Sleep();

		return;
	} else {
		Wake();
	}

	for (CppScripts::Script* script : CppScripts::GetEntityScripts(this)) {
		script->OnUpdate(this);
	}

	for (const auto& pair : m_Components) {
		if (pair.second == nullptr) continue;

		pair.second->Update(deltaTime);
	}

	if (m_ShouldDestroyAfterUpdate) {
		EntityManager::Instance()->DestroyEntity(this->GetObjectID());
	}
}

void Entity::OnCollisionProximity(LWOOBJID otherEntity, const std::string& proxName, const std::string& status) {
	Entity* other = EntityManager::Instance()->GetEntity(otherEntity);
	if (!other) return;

	for (CppScripts::Script* script : CppScripts::GetEntityScripts(this)) {
		script->OnProximityUpdate(this, other, proxName, status);
	}

	RocketLaunchpadControlComponent* rocketComp = GetComponent<RocketLaunchpadControlComponent>();
	if (!rocketComp) return;

	rocketComp->OnProximityUpdate(other, proxName, status);
}

void Entity::OnCollisionPhantom(const LWOOBJID otherEntity) {
	auto* other = EntityManager::Instance()->GetEntity(otherEntity);
	if (!other) return;

	for (CppScripts::Script* script : CppScripts::GetEntityScripts(this)) {
		script->OnCollisionPhantom(this, other);
	}

	for (const auto& callback : m_PhantomCollisionCallbacks) {
		callback(other);
	}

	SwitchComponent* switchComp = GetComponent<SwitchComponent>();
	if (switchComp) {
		switchComp->EntityEnter(other);
	}

	TriggerEvent("OnEnter", other);

	// POI system
	const auto& poi = GetVar<std::u16string>(u"POI");

	if (!poi.empty()) {
		auto* missionComponent = other->GetComponent<MissionComponent>();

		if (missionComponent != nullptr) {
			missionComponent->Progress(MissionTaskType::MISSION_TASK_TYPE_LOCATION, 0, 0, GeneralUtils::UTF16ToWTF8(poi));
		}
	}

	if (!other->GetIsDead()) {
		auto* combat = GetComponent<BaseCombatAIComponent>();

		if (combat != nullptr) {
			const auto index = std::find(m_TargetsInPhantom.begin(), m_TargetsInPhantom.end(), otherEntity);

			if (index != m_TargetsInPhantom.end()) return;

			const auto valid = combat->IsEnemy(otherEntity);

			if (!valid) return;

			m_TargetsInPhantom.push_back(otherEntity);
		}
	}
}

void Entity::OnCollisionLeavePhantom(const LWOOBJID otherEntity) {
	auto* other = EntityManager::Instance()->GetEntity(otherEntity);
	if (!other) return;

	TriggerEvent("OnExit", other);

	SwitchComponent* switchComp = GetComponent<SwitchComponent>();
	if (switchComp) {
		switchComp->EntityLeave(other);
	}

	const auto index = std::find(m_TargetsInPhantom.begin(), m_TargetsInPhantom.end(), otherEntity);

	if (index == m_TargetsInPhantom.end()) return;

	m_TargetsInPhantom.erase(index);
}

void Entity::OnFireEventServerSide(Entity* sender, std::string args, int32_t param1, int32_t param2, int32_t param3) {
	for (CppScripts::Script* script : CppScripts::GetEntityScripts(this)) {
		script->OnFireEventServerSide(this, sender, args, param1, param2, param3);
	}
}

void Entity::OnActivityStateChangeRequest(LWOOBJID senderID, int32_t value1, int32_t value2, const std::u16string& stringValue) {
	for (CppScripts::Script* script : CppScripts::GetEntityScripts(this)) {
		script->OnActivityStateChangeRequest(this, senderID, value1, value2, stringValue);
	}
}

void Entity::OnCinematicUpdate(Entity* self, Entity* sender, eCinematicEvent event, const std::u16string& pathName,
	float_t pathTime, float_t totalTime, int32_t waypoint) {
	for (CppScripts::Script* script : CppScripts::GetEntityScripts(this)) {
		script->OnCinematicUpdate(self, sender, event, pathName, pathTime, totalTime, waypoint);
	}
}

void Entity::NotifyObject(Entity* sender, const std::string& name, int32_t param1, int32_t param2) {
	GameMessages::SendNotifyObject(GetObjectID(), sender->GetObjectID(), GeneralUtils::ASCIIToUTF16(name), UNASSIGNED_SYSTEM_ADDRESS);

	for (CppScripts::Script* script : CppScripts::GetEntityScripts(this)) {
		script->OnNotifyObject(this, sender, name, param1, param2);
	}
}

void Entity::OnEmoteReceived(const int32_t emote, Entity* target) {
	for (auto* script : CppScripts::GetEntityScripts(this)) {
		script->OnEmoteReceived(this, emote, target);
	}
}

void Entity::OnUse(Entity* originator) {
	TriggerEvent("OnInteract");

	for (CppScripts::Script* script : CppScripts::GetEntityScripts(this)) {
		script->OnUse(this, originator);
	}

	// component base class when

	for (const auto& pair : m_Components) {
		if (pair.second == nullptr) continue;

		pair.second->OnUse(originator);
	}
}

void Entity::OnHitOrHealResult(Entity* attacker, int32_t damage) {
	for (CppScripts::Script* script : CppScripts::GetEntityScripts(this)) {
		script->OnHitOrHealResult(this, attacker, damage);
	}
}

void Entity::OnHit(Entity* attacker) {
	for (CppScripts::Script* script : CppScripts::GetEntityScripts(this)) {
		script->OnHit(this, attacker);
	}
}

void Entity::OnZonePropertyEditBegin() {
	for (CppScripts::Script* script : CppScripts::GetEntityScripts(this)) {
		script->OnZonePropertyEditBegin(this);
	}
}

void Entity::OnZonePropertyEditEnd() {
	for (CppScripts::Script* script : CppScripts::GetEntityScripts(this)) {
		script->OnZonePropertyEditEnd(this);
	}
}

void Entity::OnZonePropertyModelEquipped() {
	for (CppScripts::Script* script : CppScripts::GetEntityScripts(this)) {
		script->OnZonePropertyModelEquipped(this);
	}
}

void Entity::OnZonePropertyModelPlaced(Entity* player) {
	for (CppScripts::Script* script : CppScripts::GetEntityScripts(this)) {
		script->OnZonePropertyModelPlaced(this, player);
	}
}

void Entity::OnZonePropertyModelPickedUp(Entity* player) {
	for (CppScripts::Script* script : CppScripts::GetEntityScripts(this)) {
		script->OnZonePropertyModelPickedUp(this, player);
	}
}

void Entity::OnZonePropertyModelRemoved(Entity* player) {
	for (CppScripts::Script* script : CppScripts::GetEntityScripts(this)) {
		script->OnZonePropertyModelRemoved(this, player);
	}
}

void Entity::OnZonePropertyModelRemovedWhileEquipped(Entity* player) {
	for (CppScripts::Script* script : CppScripts::GetEntityScripts(this)) {
		script->OnZonePropertyModelRemovedWhileEquipped(this, player);
	}
}

void Entity::OnZonePropertyModelRotated(Entity* player) {
	for (CppScripts::Script* script : CppScripts::GetEntityScripts(this)) {
		script->OnZonePropertyModelRotated(this, player);
	}
}

void Entity::OnMessageBoxResponse(Entity* sender, int32_t button, const std::u16string& identifier, const std::u16string& userData) {
	for (CppScripts::Script* script : CppScripts::GetEntityScripts(this)) {
		script->OnMessageBoxResponse(this, sender, button, identifier, userData);
	}
}

void Entity::OnChoiceBoxResponse(Entity* sender, int32_t button, const std::u16string& buttonIdentifier, const std::u16string& identifier) {
	for (CppScripts::Script* script : CppScripts::GetEntityScripts(this)) {
		script->OnChoiceBoxResponse(this, sender, button, buttonIdentifier, identifier);
	}
}

void Entity::Smash(const LWOOBJID source, const eKillType killType, const std::u16string& deathType) {
	if (!m_PlayerIsReadyForUpdates) return;

	auto* destroyableComponent = GetComponent<DestroyableComponent>();
	if (destroyableComponent == nullptr) {
		Kill(EntityManager::Instance()->GetEntity(source));
		return;
	}

	destroyableComponent->Smash(source, killType, deathType);
}

void Entity::Kill(Entity* murderer) {
	if (!m_PlayerIsReadyForUpdates) return;

	for (const auto& cb : m_DieCallbacks) {
		cb();
	}

	m_DieCallbacks.clear();

	//OMAI WA MOU, SHINDERIU

	for (CppScripts::Script* script : CppScripts::GetEntityScripts(this)) {
		script->OnDie(this, murderer);
	}

	TriggerEvent("OnDestroy", murderer);

	if (m_Spawner != nullptr) {
		m_Spawner->NotifyOfEntityDeath(m_ObjectID);
	}

	if (!IsPlayer()) {
		EntityManager::Instance()->DestroyEntity(this);
	}

	const auto& grpNameQBShowBricks = GetVar<std::string>(u"grpNameQBShowBricks");

	if (!grpNameQBShowBricks.empty()) {
		auto spawners = dZoneManager::Instance()->GetSpawnersByName(grpNameQBShowBricks);

		Spawner* spawner = nullptr;

		if (!spawners.empty()) {
			spawner = spawners[0];
		} else {
			spawners = dZoneManager::Instance()->GetSpawnersInGroup(grpNameQBShowBricks);

			if (!spawners.empty()) {
				spawner = spawners[0];
			}
		}

		if (spawner != nullptr) {
			spawner->Spawn();
		}
	}

	// Track a player being smashed
	auto* characterComponent = GetComponent<CharacterComponent>();
	if (characterComponent != nullptr) {
		characterComponent->UpdatePlayerStatistic(TimesSmashed);
	}

	// Track a player smashing something else
	if (murderer != nullptr) {
		auto* murdererCharacterComponent = murderer->GetComponent<CharacterComponent>();
		if (murdererCharacterComponent != nullptr) {
			murdererCharacterComponent->UpdatePlayerStatistic(SmashablesSmashed);
		}
	}
}

void Entity::AddDieCallback(const std::function<void()>& callback) {
	m_DieCallbacks.push_back(callback);
}

void Entity::AddCollisionPhantomCallback(const std::function<void(Entity* target)>& callback) {
	m_PhantomCollisionCallbacks.push_back(callback);
}

void Entity::AddRebuildCompleteCallback(const std::function<void(Entity* user)>& callback) const {
	auto* rebuildComponent = GetComponent<RebuildComponent>();
	if (rebuildComponent != nullptr) {
		rebuildComponent->AddRebuildCompleteCallback(callback);
	}
}

bool Entity::GetIsDead() const {
	DestroyableComponent* dest = GetComponent<DestroyableComponent>();
	if (dest && dest->GetArmor() == 0 && dest->GetHealth() == 0) return true;

	return false;
}

void Entity::AddLootItem(const Loot::Info& info) {
	if (!IsPlayer()) return;
	auto& droppedLoot = static_cast<Player*>(this)->GetDroppedLoot();
	droppedLoot.insert(std::make_pair(info.id, info));
}

void Entity::PickupItem(const LWOOBJID& objectID) {
	if (!IsPlayer()) return;
	InventoryComponent* inv = GetComponent<InventoryComponent>();
	if (!inv) return;

	CDObjectsTable* objectsTable = CDClientManager::Instance()->GetTable<CDObjectsTable>("Objects");

	auto& droppedLoot = static_cast<Player*>(this)->GetDroppedLoot();

	for (const auto& p : droppedLoot) {
		if (p.first == objectID) {
			auto* characterComponent = GetComponent<CharacterComponent>();
			if (characterComponent != nullptr) {
				characterComponent->TrackLOTCollection(p.second.lot);
			}

			const CDObjects& object = objectsTable->GetByID(p.second.lot);
			if (object.id != 0 && object.type == "Powerup") {
				CDObjectSkillsTable* skillsTable = CDClientManager::Instance()->GetTable<CDObjectSkillsTable>("ObjectSkills");
				std::vector<CDObjectSkills> skills = skillsTable->Query([=](CDObjectSkills entry) {return (entry.objectTemplate == p.second.lot); });
				for (CDObjectSkills skill : skills) {
					CDSkillBehaviorTable* skillBehTable = CDClientManager::Instance()->GetTable<CDSkillBehaviorTable>("SkillBehavior");
					const CDSkillBehavior behaviorData = skillBehTable->GetSkillByID(skill.skillID);

					SkillComponent::HandleUnmanaged(behaviorData.behaviorID, GetObjectID());

					auto* missionComponent = GetComponent<MissionComponent>();

					if (missionComponent != nullptr) {
						missionComponent->Progress(MissionTaskType::MISSION_TASK_TYPE_POWERUP, skill.skillID);
					}
				}
			} else {
				inv->AddItem(p.second.lot, p.second.count, INVALID, {}, LWOOBJID_EMPTY, true, false, LWOOBJID_EMPTY, INVALID, 1);
			}
		}
	}

	droppedLoot.erase(objectID);
}

bool Entity::CanPickupCoins(uint64_t count) {
	if (!IsPlayer()) return false;
	auto* player = static_cast<Player*>(this);
	auto droppedCoins = player->GetDroppedCoins();
	if (count > droppedCoins) {
		return false;
	} else {
		player->SetDroppedCoins(droppedCoins - count);
		return true;
	}
}

void Entity::RegisterCoinDrop(uint64_t count) {
	if (!IsPlayer()) return;
	auto* player = static_cast<Player*>(this);
	auto droppedCoins = player->GetDroppedCoins();
	droppedCoins += count;
	player->SetDroppedCoins(droppedCoins);
}

void Entity::AddChild(Entity* child) {
	m_ChildEntities.push_back(child);
}

void Entity::AddTimer(std::string name, float time) {
	EntityTimer* timer = new EntityTimer(name, time);
	m_Timers.push_back(timer);
}

void Entity::AddCallbackTimer(float time, std::function<void()> callback) {
	EntityCallbackTimer* timer = new EntityCallbackTimer(time, callback);
	m_CallbackTimers.push_back(timer);
}

bool Entity::HasTimer(const std::string& name) {
	for (auto* timer : m_Timers) {
		if (timer->GetName() == name) {
			return true;
		}
	}

	return false;
}

void Entity::CancelCallbackTimers() {
	for (auto* callback : m_CallbackTimers) {
		delete callback;
	}

	m_CallbackTimers.clear();
}

void Entity::ScheduleKillAfterUpdate(Entity* murderer) {
	//if (m_Info.spawner) m_Info.spawner->ScheduleKill(this);
	EntityManager::Instance()->ScheduleForKill(this);

	if (murderer) m_ScheduleKiller = murderer;
}

void Entity::CancelTimer(const std::string& name) {
	for (int i = 0; i < m_Timers.size(); i++) {
		if (m_Timers[i]->GetName() == name) {
			delete m_Timers[i];
			m_Timers.erase(m_Timers.begin() + i);
			return;
		}
	}
}

void Entity::CancelAllTimers() {
	/*for (auto timer : m_Timers) {
		if (timer) delete timer;
	}*/

	for (auto* timer : m_Timers) {
		delete timer;
	}

	m_Timers.clear();

	for (auto* callBackTimer : m_CallbackTimers) {
		delete callBackTimer;
	}

	m_CallbackTimers.clear();
}

bool Entity::IsPlayer() const {
	return m_TemplateID == 1 && GetSystemAddress() != UNASSIGNED_SYSTEM_ADDRESS;
}

void Entity::TriggerEvent(std::string eventID, Entity* optionalTarget) {
	if (m_Trigger != nullptr && m_TriggerEnabled) {
		for (LUTriggers::Event* triggerEvent : m_Trigger->events) {
			if (triggerEvent->eventID == eventID) {
				// AG monument: laser 1 (triggers 87/88) only casts the laser damage skill 163, while lasers 2-4
				// also run "repelObject -25". Push the player back from every laser.
				bool hasLaserSkill = false;
				bool hasRepel = false;
				for (LUTriggers::Command* cmd : triggerEvent->commands) {
					if (cmd->id == "CastSkill" && cmd->target == "target" && cmd->args == "163") hasLaserSkill = true;
					if (cmd->id == "repelObject") hasRepel = true;
				}
				if (hasLaserSkill && !hasRepel) {
					HandleTriggerCommand("repelObject", "target", "", "-25", optionalTarget);
				}

				for (LUTriggers::Command* cmd : triggerEvent->commands) {
					HandleTriggerCommand(cmd->id, cmd->target, cmd->targetName, cmd->args, optionalTarget);
				}
			}
		}
	}
}

// This should probably get it's own triggers class at some point...
void Entity::HandleTriggerCommand(std::string id, std::string target, std::string targetName, std::string args, Entity* optionalTarget) {
	std::vector<std::string> argArray;
	// Parse args
	std::stringstream ssData(args);
	std::string token;
	char deliminator = ',';

	while (std::getline(ssData, token, deliminator)) {
		std::string lowerToken;
		for (char character : token) {
			lowerToken.push_back(std::tolower(character)); // make lowercase to ensure it works
		}
		argArray.push_back(lowerToken);
	}

	std::vector<Entity*> targetEntities;
	if (target == "self") {
		targetEntities.push_back(this);
	} else if (target == "objGroup") {
		targetEntities = EntityManager::Instance()->GetEntitiesInGroup(targetName);
	} else if (target == "target") {
		if (optionalTarget) targetEntities.push_back(optionalTarget);
	}
	if (targetEntities.size() == 0) return;
	for (Entity* targetEntity : targetEntities) {
		if (!targetEntity) continue;

		if (id == "activateMusicCue" || id == "deactivateMusicCue" || id == "flashMusicCue" ||
			id == "play2DAmbientSound" || id == "stop2DAmbientSound") {
			// Only the player who set off the trigger hears it. With an objGroup target the message goes to the
			// group's sound objects, otherwise to the player. Cue names are case sensitive, so use the raw args.
			if (!optionalTarget || !optionalTarget->IsPlayer() || args.empty()) continue;
			if (target == "objGroup" && targetEntity == optionalTarget) continue;
			const auto& sysAddr = optionalTarget->GetSystemAddress();

			if (id == "activateMusicCue") {
				GameMessages::OnZoneMusicCue(optionalTarget, args, true); // pause zone background music
				GameMessages::SendActivateNDAudioMusicCue(targetEntity, sysAddr, args);
			} else if (id == "deactivateMusicCue") {
				GameMessages::SendDeactivateNDAudioMusicCue(targetEntity, sysAddr, args);
				GameMessages::OnZoneMusicCue(optionalTarget, args, false); // resume it
			}
			else if (id == "flashMusicCue") GameMessages::SendFlashNDAudioMusicCue(targetEntity, sysAddr, args);
			else if (id == "play2DAmbientSound") GameMessages::SendPlay2DAmbientSound(optionalTarget, args);
			else GameMessages::SendStop2DAmbientSound(optionalTarget, false, args);
		} else if (id == "SetPhysicsVolumeEffect") {
			PhantomPhysicsComponent* phanPhys = GetComponent<PhantomPhysicsComponent>();
			if (!phanPhys) return;

			phanPhys->SetPhysicsEffectActive(true);
			uint32_t effectType = 0;
			if (argArray[0] == "push") effectType = 0;
			else if (argArray[0] == "attract") effectType = 1;
			else if (argArray[0] == "repulse") effectType = 2;
			else if (argArray[0] == "gravity") effectType = 3;
			else if (argArray[0] == "friction") effectType = 4;

			phanPhys->SetEffectType(effectType);
			phanPhys->SetDirectionalMultiplier(std::stof(argArray[1]));
			if (argArray.size() > 4) {
				NiPoint3 direction = NiPoint3::ZERO;
				GeneralUtils::TryParse<float>(argArray[2], direction.x);
				GeneralUtils::TryParse<float>(argArray[3], direction.y);
				GeneralUtils::TryParse<float>(argArray[4], direction.z);
				phanPhys->SetDirection(direction);
			}
			if (argArray.size() > 5) {
				phanPhys->SetMin(std::stoi(argArray[6]));
				phanPhys->SetMax(std::stoi(argArray[7]));
			}

			if (target == "self") {
				EntityManager::Instance()->ConstructEntity(this);
			}
		} else if (id == "updateMission") {
			CDMissionTasksTable* missionTasksTable = CDClientManager::Instance()->GetTable<CDMissionTasksTable>("MissionTasks");
			std::vector<CDMissionTasks> missionTasks = missionTasksTable->Query([=](CDMissionTasks entry) {
				std::string lowerTargetGroup;
				for (char character : entry.targetGroup) {
					lowerTargetGroup.push_back(std::tolower(character)); // make lowercase to ensure it works
				}

				return (lowerTargetGroup == argArray[4]);
				});

			for (const CDMissionTasks& task : missionTasks) {
				MissionComponent* missionComponent = targetEntity->GetComponent<MissionComponent>();
				if (!missionComponent) continue;

				missionComponent->ForceProgress(task.id, task.uid, std::stoi(argArray[2]));
			}
		} else if (id == "fireEvent") {
			for (CppScripts::Script* script : CppScripts::GetEntityScripts(targetEntity)) {
				script->OnFireEventServerSide(targetEntity, this, args, 0, 0, 0);
			}
		} else if (id == "toggleTrigger") {
			if (!argArray.empty()) {
				const bool enabled = (argArray[0] == "1" || argArray[0] == "true");
				targetEntity->SetTriggerEnabled(enabled);
			}
		} else if (id == "ActivatePhysics") {
			if (!argArray.empty()) {
				const bool active = (argArray[0] == "true" || argArray[0] == "1");
				if (auto* phanPhys = targetEntity->GetComponent<PhantomPhysicsComponent>()) {
					phanPhys->SetPhysicsActive(active);
				}
			}
		} else if (id == "CastSkill") {
			uint32_t skillID = 0;
			if (!argArray.empty() && GeneralUtils::TryParse<uint32_t>(argArray[0], skillID) && !targetEntity->GetIsDead()) {
				auto* skillBehTable = CDClientManager::Instance()->GetTable<CDSkillBehaviorTable>("SkillBehavior");
				if (skillBehTable != nullptr) {
					const CDSkillBehavior behaviorData = skillBehTable->GetSkillByID(skillID);
					if (behaviorData.behaviorID != 0) {
						SkillComponent::HandleUnmanaged(behaviorData.behaviorID, targetEntity->GetObjectID(), this->GetObjectID());
					}
				}
			}
		} else if (id == "repelObject") {
			float force = 0.0f;
			if (!argArray.empty() && GeneralUtils::TryParse<float>(argArray[0], force)) {
				const float strength = std::abs(force);
				NiPoint3 delta = targetEntity->GetPosition() - this->GetPosition();
				delta.y = 0.0f;

				NiPoint3 pushDir = NiPoint3::ZERO;
				bool useWallNormal = false;
				if (auto* phanPhys = GetComponent<PhantomPhysicsComponent>()) {
					if (auto* dpEnt = phanPhys->GetdpEntity()) {
						if (dpEnt->GetShape() && dpEnt->GetShape()->GetShapeType() == dpShapeType::Box) {
							auto* box = static_cast<dpShapeBox*>(dpEnt->GetShape());
							if (box->GetDepth() < box->GetWidth() * 0.5f) {
								useWallNormal = true;
							}
						}
					}
				}

				if (useWallNormal) {
					NiPoint3 normal = this->GetRotation().GetForwardVector();
					normal.y = 0.0f;
					const float nLen = std::sqrt(normal.x * normal.x + normal.z * normal.z);
					if (nLen > 0.001f) {
						normal.x /= nLen;
						normal.z /= nLen;
						const float side = (delta.x * normal.x + delta.z * normal.z) >= 0.0f ? 1.0f : -1.0f;
						pushDir.x = normal.x * side * strength;
						pushDir.z = normal.z * side * strength;
					}
				}

				if (pushDir.x == 0.0f && pushDir.z == 0.0f) {
					const float len = std::sqrt(delta.x * delta.x + delta.z * delta.z);
					if (len > 0.001f) {
						pushDir.x = (delta.x / len) * strength;
						pushDir.z = (delta.z / len) * strength;
					} else {
						const NiPoint3 fwd = this->GetRotation().GetForwardVector();
						pushDir.x = fwd.x * strength;
						pushDir.z = fwd.z * strength;
					}
				}

				pushDir.y = 10.0f;
				GameMessages::SendKnockback(targetEntity->GetObjectID(), this->GetObjectID(), this->GetObjectID(), 0, pushDir);
			}
		}
	}
}

Entity* Entity::GetOwner() const {
	if (m_OwnerOverride != LWOOBJID_EMPTY) {
		auto* other = EntityManager::Instance()->GetEntity(m_OwnerOverride);

		if (other != nullptr) {
			return other->GetOwner();
		}
	}

	return const_cast<Entity*>(this);
}

const NiPoint3& Entity::GetDefaultPosition() const {
	return m_DefaultPosition;
}

const NiQuaternion& Entity::GetDefaultRotation() const {
	return m_DefaultRotation;
}

float Entity::GetDefaultScale() const {
	return m_Scale;
}

void Entity::SetOwnerOverride(const LWOOBJID value) {
	m_OwnerOverride = value;
}

bool Entity::GetIsGhostingCandidate() const {
	return m_IsGhostingCandidate;
}

int8_t Entity::GetObservers() const {
	return m_Observers;
}

void Entity::SetObservers(int8_t value) {
	if (value < 0) {
		value = 0;
	}

	m_Observers = value;
}

void Entity::Sleep() {
	auto* baseCombatAIComponent = GetComponent<BaseCombatAIComponent>();

	if (baseCombatAIComponent != nullptr) {
		baseCombatAIComponent->Sleep();
	}
}

void Entity::Wake() {
	auto* baseCombatAIComponent = GetComponent<BaseCombatAIComponent>();

	if (baseCombatAIComponent != nullptr) {
		baseCombatAIComponent->Wake();
	}
}

bool Entity::IsSleeping() const {
	return m_IsGhostingCandidate && m_Observers == 0;
}


const NiPoint3& Entity::GetPosition() const {
	if (!this) return NiPoint3::ZERO;

	auto* controllable = GetComponent<ControllablePhysicsComponent>();

	if (controllable != nullptr) {
		return controllable->GetPosition();
	}

	auto* phantom = GetComponent<PhantomPhysicsComponent>();

	if (phantom != nullptr) {
		return phantom->GetPosition();
	}

	auto* simple = GetComponent<SimplePhysicsComponent>();

	if (simple != nullptr) {
		return simple->GetPosition();
	}

	auto* vehicel = GetComponent<VehiclePhysicsComponent>();

	if (vehicel != nullptr) {
		return vehicel->GetPosition();
	}

	auto* rigidBodyPhantom = GetComponent<RigidbodyPhantomPhysicsComponent>();

	if (rigidBodyPhantom != nullptr) {
		return rigidBodyPhantom->GetPosition();
	}

	return NiPoint3::ZERO;
}

const NiQuaternion& Entity::GetRotation() const {
	auto* controllable = GetComponent<ControllablePhysicsComponent>();

	if (controllable != nullptr) {
		return controllable->GetRotation();
	}

	auto* phantom = GetComponent<PhantomPhysicsComponent>();

	if (phantom != nullptr) {
		return phantom->GetRotation();
	}

	auto* simple = GetComponent<SimplePhysicsComponent>();

	if (simple != nullptr) {
		return simple->GetRotation();
	}

	auto* vehicel = GetComponent<VehiclePhysicsComponent>();

	if (vehicel != nullptr) {
		return vehicel->GetRotation();
	}

	auto* rigidBodyPhantom = GetComponent<RigidbodyPhantomPhysicsComponent>();

	if (rigidBodyPhantom != nullptr) {
		return rigidBodyPhantom->GetRotation();
	}

	return NiQuaternion::IDENTITY;
}

void Entity::SetPosition(NiPoint3 position) {
	auto* controllable = GetComponent<ControllablePhysicsComponent>();

	if (controllable != nullptr) {
		controllable->SetPosition(position);
	}

	auto* phantom = GetComponent<PhantomPhysicsComponent>();

	if (phantom != nullptr) {
		phantom->SetPosition(position);
	}

	auto* simple = GetComponent<SimplePhysicsComponent>();

	if (simple != nullptr) {
		simple->SetPosition(position);
	}

	auto* vehicel = GetComponent<VehiclePhysicsComponent>();

	if (vehicel != nullptr) {
		vehicel->SetPosition(position);
	}

	auto* rigidBodyPhantom = GetComponent<RigidbodyPhantomPhysicsComponent>();

	if (rigidBodyPhantom != nullptr) {
		rigidBodyPhantom->SetPosition(position);
	}

	EntityManager::Instance()->SerializeEntity(this);
}

void Entity::SetRotation(NiQuaternion rotation) {
	auto* controllable = GetComponent<ControllablePhysicsComponent>();

	if (controllable != nullptr) {
		controllable->SetRotation(rotation);
	}

	auto* phantom = GetComponent<PhantomPhysicsComponent>();

	if (phantom != nullptr) {
		phantom->SetRotation(rotation);
	}

	auto* simple = GetComponent<SimplePhysicsComponent>();

	if (simple != nullptr) {
		simple->SetRotation(rotation);
	}

	auto* vehicel = GetComponent<VehiclePhysicsComponent>();

	if (vehicel != nullptr) {
		vehicel->SetRotation(rotation);
	}

	auto* rigidBodyPhantom = GetComponent<RigidbodyPhantomPhysicsComponent>();

	if (rigidBodyPhantom != nullptr) {
		rigidBodyPhantom->SetRotation(rotation);
	}

	EntityManager::Instance()->SerializeEntity(this);
}

bool Entity::GetBoolean(const std::u16string& name) const {
	return GetVar<bool>(name);
}

int32_t Entity::GetI32(const std::u16string& name) const {
	return GetVar<int32_t>(name);
}

int64_t Entity::GetI64(const std::u16string& name) const {
	return GetVar<int64_t>(name);
}

void Entity::SetBoolean(const std::u16string& name, const bool value) {
	SetVar(name, value);
}

void Entity::SetI32(const std::u16string& name, const int32_t value) {
	SetVar(name, value);
}

void Entity::SetI64(const std::u16string& name, const int64_t value) {
	SetVar(name, value);
}

bool Entity::HasVar(const std::u16string& name) const {
	for (auto* data : m_Settings) {
		if (data->GetKey() == name) {
			return true;
		}
	}

	return false;
}

uint16_t Entity::GetNetworkId() const {
	return m_NetworkID;
}

void Entity::SetNetworkId(const uint16_t id) {
	m_NetworkID = id;
}

std::vector<LWOOBJID>& Entity::GetTargetsInPhantom() {
	std::vector<LWOOBJID> valid;

	// Clean up invalid targets, like disconnected players
	for (auto i = 0u; i < m_TargetsInPhantom.size(); ++i) {
		const auto id = m_TargetsInPhantom.at(i);

		auto* entity = EntityManager::Instance()->GetEntity(id);

		if (entity == nullptr) {
			continue;
		}

		valid.push_back(id);
	}

	m_TargetsInPhantom = valid;

	return m_TargetsInPhantom;
}

void Entity::SendNetworkVar(const std::string& data, const SystemAddress& sysAddr) {
	// The 0.179.12 alpha has no networked ScriptNetworkVarUpdate game message (713 is payload-less, and the old
	// writer put no message id on the wire at all). The client reads network vars from the script component's
	// replica block instead (LWOScriptComponent::Unserialize 0x00d49f00), so queue the update and reserialize.
	// Replica updates reach every client that has this object, so a sysAddr-targeted var is not private here.
	if (!m_ClientHasScriptComponent || data.empty()) return;

	if (!m_PendingNetworkVarUpdates.empty()) m_PendingNetworkVarUpdates += "\n";
	m_PendingNetworkVarUpdates += data;

	EntityManager::Instance()->SerializeEntity(this);
}

LDFBaseData* Entity::GetVarData(const std::u16string& name) const {
	for (auto* data : m_Settings) {
		if (data == nullptr) {
			continue;
		}

		if (data->GetKey() != name) {
			continue;
		}

		return data;
	}

	return nullptr;
}

std::string Entity::GetVarAsString(const std::u16string& name) const {
	auto* data = GetVarData(name);

	if (data == nullptr) {
		return "";
	}

	return data->GetValueAsString();
}

void Entity::Resurrect() {
	if (IsPlayer()) {
		GameMessages::SendResurrect(this);
	}
}

void Entity::AddToGroup(const std::string& group) {
	if (std::find(m_Groups.begin(), m_Groups.end(), group) == m_Groups.end()) {
		m_Groups.push_back(group);
	}
}
