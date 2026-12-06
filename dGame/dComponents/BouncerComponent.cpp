#include "BouncerComponent.h"

#include "EntityManager.h"
#include "dZoneManager.h"
#include "SwitchComponent.h"
#include "Game.h"
#include "dLogger.h"
#include "GameMessages.h"
#include <BitStream.h>
#include <set>
#include "PhantomPhysicsComponent.h"
#include "Player.h"
#include "dpEntity.h"

BouncerComponent::BouncerComponent(Entity* parent) : Component(parent) {
	m_PetEnabled = false;
	m_PetBouncerEnabled = false;
	m_PetSwitchLoaded = false;
	
	if (parent->GetLOT() == 7625)
	{
		LookupPetSwitch();
	}
}

BouncerComponent::~BouncerComponent() {
}

void BouncerComponent::Serialize(RakNet::BitStream* outBitStream, bool bIsInitialUpdate, unsigned int& flags){
	outBitStream->Write(m_PetEnabled);
	if (m_PetEnabled) {
		outBitStream->Write(m_PetBouncerEnabled);
	}
}

Entity* BouncerComponent::GetParentEntity() const
{
	return m_Parent;
}

void BouncerComponent::SetPetEnabled(bool value) 
{
	m_PetEnabled = value;

	EntityManager::Instance()->SerializeEntity(m_Parent);
}

void BouncerComponent::SetPetBouncerEnabled(bool value) 
{
	m_PetBouncerEnabled = value;

	GameMessages::SendBouncerActiveStatus(m_Parent->GetObjectID(), value, UNASSIGNED_SYSTEM_ADDRESS);

	EntityManager::Instance()->SerializeEntity(m_Parent);

	if (value)
	{
		GameMessages::SendPlayFXEffect(m_Parent->GetObjectID(), 1513, u"create", "PetOnSwitch", LWOOBJID_EMPTY, 1, 1, true);

		BouncePlayersOnPad();
	}
	else
	{
		GameMessages::SendStopFXEffect(m_Parent, true, "PetOnSwitch");
	}
	
}

void BouncerComponent::BouncePlayersOnPad()
{
	// The client's LWOBouncerComponent only bounces on phantom *enter* while active (0x00c5e210); activating it
	// (BouncerActiveStatus) just sets a flag. A player already standing on the pad when the pet steps on the switch
	// never re-enters, so they had to jump. Ask each such player's client to bounce (RequestClientBounce), as the
	// server did on live.
	const auto& padPosition = m_Parent->GetPosition();

	std::set<LWOOBJID> inside;

	auto* phantom = m_Parent->GetComponent<PhantomPhysicsComponent>();
	if (phantom != nullptr && phantom->GetdpEntity() != nullptr)
	{
		for (const auto& pair : phantom->GetdpEntity()->GetCurrentlyCollidingObjects())
		{
			inside.insert(pair.first);
		}
	}

	for (auto* player : Player::GetAllPlayers())
	{
		const auto& position = player->GetPosition();
		const auto dx = position.x - padPosition.x;
		const auto dz = position.z - padPosition.z;
		const auto dy = position.y - padPosition.y;

		// The pad's phantom asset is not loaded server-side (it gets a 2x2x2 placeholder), so also take anyone
		// standing on or just above the pad.
		if (dx * dx + dz * dz <= 3.5f * 3.5f && dy >= -1.0f && dy <= 4.0f)
		{
			inside.insert(player->GetObjectID());
		}
	}

	for (const auto id : inside)
	{
		auto* entity = EntityManager::Instance()->GetEntity(id);

		if (entity == nullptr || !entity->IsPlayer()) continue;

		GameMessages::SendRequestClientBounce(m_Parent->GetObjectID(), id, entity->GetPosition(), false, entity->GetSystemAddress());
	}
}

bool BouncerComponent::GetPetEnabled() const
{
	return m_PetEnabled;
}

bool BouncerComponent::GetPetBouncerEnabled() const
{
	return m_PetBouncerEnabled;
}

void BouncerComponent::LookupPetSwitch() 
{
	const auto& groups = m_Parent->GetGroups();

	for (const auto& group : groups)
	{
		const auto& entities = EntityManager::Instance()->GetEntitiesInGroup(group);

		for (auto* entity : entities)
		{
			auto* switchComponent = entity->GetComponent<SwitchComponent>();

			if (switchComponent != nullptr)
			{
				switchComponent->SetPetBouncer(this);
				
				m_PetSwitchLoaded = true;
				m_PetEnabled = true;

				EntityManager::Instance()->SerializeEntity(m_Parent);

				Game::logger->Log("BouncerComponent", "Loaded pet bouncer\n");
			}
		}
	}

	if (!m_PetSwitchLoaded)
	{
		Game::logger->Log("BouncerComponent", "Failed to load pet bouncer\n");
		
		m_Parent->AddCallbackTimer(0.5f, [this]() {
			LookupPetSwitch();
		});
	}
}
