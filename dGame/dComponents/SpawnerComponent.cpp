#include "SpawnerComponent.h"
#include "Entity.h"

SpawnerComponent::SpawnerComponent(Entity* parent) : Component(parent) {
    m_SpawnTemplate = parent->GetVarAs<int32_t>(u"spawntemplate");
	m_RespawnTime = parent->GetVarAs<float>(u"respawn");
	m_IsActive = parent->GetVarAs<int32_t>(u"spawner_active_on_load") != 0;
	m_NoAutoSpawn = parent->GetVarAs<int32_t>(u"no_auto_spawn") != 0;
	m_NumberToMaintain = parent->GetVarAs<int32_t>(u"number_to_maintain");
	m_MaxToSpawn = parent->GetVarAs<int32_t>(u"max_to_spawn");
}

SpawnerComponent::~SpawnerComponent() {
}

void SpawnerComponent::Serialize(RakNet::BitStream* outBitStream, bool bIsInitialUpdate, unsigned int& flags) {
    // Alpha slot-5 Unserialize is the empty stub (0x009b00c0): this component contributes 0 replica bits.
}
