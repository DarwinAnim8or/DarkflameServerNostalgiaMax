#include "DroppedLootComponent.h"
#include "Entity.h"

DroppedLootComponent::DroppedLootComponent(Entity* parent) : Component(parent) {
}

DroppedLootComponent::~DroppedLootComponent() {
}

void DroppedLootComponent::Serialize(RakNet::BitStream* outBitStream, bool bIsInitialUpdate, unsigned int& flags) {
    // Alpha slot-5 Unserialize is the empty stub (0x009b00c0): this component contributes 0 replica bits.
}
