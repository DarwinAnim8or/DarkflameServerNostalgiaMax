#include "RocketLaunchpadControlComponent.h"

#include <sstream>

#include "GameMessages.h"
#include "CharacterComponent.h"
#include "dZoneManager.h"
#include "EntityManager.h"
#include "Item.h"
#include "Game.h"
#include "dLogger.h"
#include "CDClientDatabase.h"
#include "ChatPackets.h"
#include "MissionComponent.h"
#include "PropertyEntranceComponent.h"
#include "dServer.h"
#include "dMessageIdentifiers.h"
#include "PacketUtils.h"

RocketLaunchpadControlComponent::RocketLaunchpadControlComponent(Entity* parent, int rocketId) : Component(parent) {
	// The alpha has no RocketLaunchpadControlComponent table: the launchpad's settings are its own level-object LDF,
	// the same keys LWORocketLaunchComponent::LoadConfigData (0x00d40510) reads (targetZone, targetScene, ...).
	m_TargetZone = static_cast<LWOMAPID>(parent->GetVarAs<int32_t>(u"targetZone"));
	m_DefaultZone = m_TargetZone;
	m_TargetScene = parent->GetVarAsString(u"targetScene");
	// LWORocketLaunchComponent reads "GMLevel" (0..9) too: the client refuses the pad below it, the server must as well.
	m_RequiredGMLevel = parent->GetVarAs<int32_t>(u"GMLevel");
	m_AltPrecondition = nullptr;
}

RocketLaunchpadControlComponent::~RocketLaunchpadControlComponent() {
	delete m_AltPrecondition;
}

void RocketLaunchpadControlComponent::RocketEquip(Entity* entity, LWOOBJID rocketID) {
	if (m_PlayersInRadius.find(entity->GetObjectID()) != m_PlayersInRadius.end()) {
		Launch(entity, rocketID);

		//Go ahead and save the player
		//This causes a double-save, but it should prevent players from not being saved
		//before the next world server starts loading their data.
		if (entity->GetCharacter())
			entity->GetCharacter()->SaveXMLToDatabase();
	}
}

void RocketLaunchpadControlComponent::Launch(Entity* originator, LWOOBJID optionalRocketID, LWOMAPID mapId, LWOCLONEID cloneId) {
	auto zone = mapId == LWOMAPID_INVALID ? m_TargetZone : mapId;

	if (zone == 0)
	{
		return;
	}
	
	// Only honor the pad's GMLevel for 1400, whose level is broken; every other GM-gated pad is open to all.
	if (zone == m_TargetZone && zone == 1400 && m_RequiredGMLevel > 0 && originator->GetGMLevel() < m_RequiredGMLevel)
	{
		Game::logger->Log("RocketLaunchpadControlComponent", "Refusing launch to %i for %llu: needs GM level %i\n", zone, originator->GetObjectID(), m_RequiredGMLevel);

		return;
	}

	TellMasterToPrepZone(zone);

	// This also gets triggered by a proximity monitor + item equip, I will set that up when havok is ready
	auto* inventoryComponent = originator->GetComponent<InventoryComponent>();
	auto* characterComponent = originator->GetComponent<CharacterComponent>();

	auto* character = originator->GetCharacter();

	if (inventoryComponent == nullptr || characterComponent == nullptr || character == nullptr) {
		return;
	}

	// Select the rocket

	Item* rocket = nullptr;

	if (optionalRocketID != LWOOBJID_EMPTY)
	{
		rocket = inventoryComponent->FindItemById(optionalRocketID);
	}
	
	if (rocket == nullptr)
	{
		rocket = inventoryComponent->FindItemById(characterComponent->GetLastRocketItemID());
	}

	if (rocket == nullptr)
	{
		rocket = inventoryComponent->FindItemByLot(6416);
	}

	if (rocket == nullptr)
	{
		Game::logger->Log("RocketLaunchpadControlComponent", "Unable to find rocket (%llu)!\n", optionalRocketID);

		return;
	}

	if (rocket->GetConfig().empty()) // Sanity check: a rocket without its module list can't be launched
	{
		// (Used to delete the rocket outright; keep it so a missing config never costs the player their build.)
		Game::logger->Log("RocketLaunchpadControlComponent", "Rocket %llu has no assemblyPartLOTs config, not launching\n", rocket->GetId());

		return;
	}

	// Achievement unlocked: "All zones unlocked"

	if (!m_AltLandingScene.empty() && m_AltPrecondition->Check(originator)) {
		character->SetTargetScene(m_AltLandingScene);
	}
	else {
		character->SetTargetScene(m_TargetScene);
	}

	if (characterComponent) {
		for (LDFBaseData* data : rocket->GetConfig()) {
			if (data->GetKey() == u"assemblyPartLOTs") {
				characterComponent->SetLastRocketConfig(GeneralUtils::ASCIIToUTF16(Item::AlphaAssemblyParts(data->GetValueAsString())));
			}
		}
	}
	
	// Store the last used rocket item's ID
	characterComponent->SetLastRocketItemID(rocket->GetId());

	characterComponent->UpdatePlayerStatistic(RocketsUsed);

	character->SaveXMLToDatabase();

	SetSelectedMapId(originator->GetObjectID(), zone);

	// Pick the clone this launch lands in (ZonePlayer reads it back). A property entrance passes an explicit clone;
	// a plain launchpad into a property map (alpha AG pad -> 1250) must send the player to their own property clone,
	// otherwise everyone shares clone 0 and the first claimer owns it for good, so nobody else can claim.
	auto selectedClone = cloneId;
	if (selectedClone == LWOCLONEID_INVALID)
	{
		selectedClone = 0;

		auto propertyTemplate = CDClientDatabase::ExecuteQuery("SELECT id FROM PropertyTemplate WHERE mapID = " + std::to_string(zone) + ";");

		if (!propertyTemplate.eof())
		{
			selectedClone = character->GetPropertyCloneID();

			Game::logger->Log("RocketLaunchpadControlComponent", "Launch to property map %i: using property clone %u of %llu\n", zone, selectedClone, originator->GetObjectID());
		}

		propertyTemplate.finalize();
	}

	SetSelectedCloneId(originator->GetObjectID(), selectedClone);

	GameMessages::SendFireEventClientSide(m_Parent->GetObjectID(), originator->GetSystemAddress(), u"RocketEquipped", rocket->GetId(), cloneId, -1, originator->GetObjectID());

	rocket->Equip(true);
	
	GameMessages::SendChangeObjectWorldState(rocket->GetId(), WORLDSTATE_ATTACHED, UNASSIGNED_SYSTEM_ADDRESS);
	
	EntityManager::Instance()->SerializeEntity(originator);
}

void RocketLaunchpadControlComponent::OnUse(Entity* originator) {
	auto* propertyEntrance = m_Parent->GetComponent<PropertyEntranceComponent>();

	if (propertyEntrance != nullptr)
	{
		propertyEntrance->OnUse(originator);

		return;
	}

	Launch(originator);
}

void RocketLaunchpadControlComponent::OnProximityUpdate(Entity* entering, std::string name, std::string status) {
	// Proximity rockets are handled by item equipment
}

void RocketLaunchpadControlComponent::SetSelectedMapId(LWOOBJID player, LWOMAPID mapID) 
{
	m_SelectedMapIds[player] = mapID;
}

LWOMAPID RocketLaunchpadControlComponent::GetSelectedMapId(LWOOBJID player) const
{
	const auto index = m_SelectedMapIds.find(player);

	if (index == m_SelectedMapIds.end()) return 0;

	return index->second;
}

void RocketLaunchpadControlComponent::SetSelectedCloneId(LWOOBJID player, LWOCLONEID cloneId) 
{
	m_SelectedCloneIds[player] = cloneId;
}

LWOCLONEID RocketLaunchpadControlComponent::GetSelectedCloneId(LWOOBJID player) const
{
	const auto index = m_SelectedCloneIds.find(player);

	if (index == m_SelectedCloneIds.end()) return 0;

	return index->second;
}

void RocketLaunchpadControlComponent::TellMasterToPrepZone(int zoneID) {
	CBITSTREAM;
	PacketUtils::WriteHeader(bitStream, MASTER, MSG_MASTER_PREP_ZONE);
	bitStream.Write(zoneID);
	Game::server->SendToMaster(&bitStream);
}


LWOMAPID RocketLaunchpadControlComponent::GetTargetZone() const
{
	return m_TargetZone;
}

LWOMAPID RocketLaunchpadControlComponent::GetDefaultZone() const
{
	return m_DefaultZone;
}
