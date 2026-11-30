#include "ChestComponent.h"
#include "Entity.h"

ChestComponent::ChestComponent(Entity* parent) : Component(parent) {
}

ChestComponent::~ChestComponent() {
}

void ChestComponent::Serialize(RakNet::BitStream* outBitStream, bool bIsInitialUpdate, unsigned int& flags) {
    // LWOChestComponent::Unserialize (0x00c73000): construction-only, no leading flag.
    if (bIsInitialUpdate) {
        outBitStream->Write(m_OwnerObjId);
        outBitStream->Write(m_LootSourceObjId);
    }
}
