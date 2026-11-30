#include "ItemComponent.h"
#include "Entity.h"

ItemComponent::ItemComponent(Entity* parent) : Component(parent) {
}

ItemComponent::~ItemComponent() {
}

void ItemComponent::Serialize(RakNet::BitStream* outBitStream, bool bIsInitialUpdate, unsigned int& flags) {
    // Alpha slot-5 Unserialize is the empty stub (0x009b00c0): this component contributes 0 replica bits.
}
