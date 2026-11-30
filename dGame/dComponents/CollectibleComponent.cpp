#include "CollectibleComponent.h"
#include "Entity.h"

CollectibleComponent::CollectibleComponent(Entity* parent) : Component(parent) {
    m_CollectibleId = parent->GetVarAs<int32_t>(u"collectible_id");
}

CollectibleComponent::CollectibleComponent(Entity* parent, uint16_t collectibleId) : Component(parent) {
    m_CollectibleId = collectibleId;
}

CollectibleComponent::~CollectibleComponent() {
}

void CollectibleComponent::Serialize(RakNet::BitStream* outBitStream, bool bIsInitialUpdate, unsigned int& flags) {
    // LWOCollectibleComponent::Unserialize (0x00c75ba0): construction-only u16, no flag bit.
    if (bIsInitialUpdate) {
        outBitStream->Write(m_CollectibleId);
    }
}
