#include "MinifigComponent.h"
#include "Entity.h"

MinifigComponent::MinifigComponent(Entity* parent) : Component(parent) {
}

MinifigComponent::~MinifigComponent() {
}

void MinifigComponent::Serialize(RakNet::BitStream* outBitStream, bool bIsInitialUpdate, unsigned int& flags) {
    // Alpha slot-5 Unserialize is the empty stub (0x009b00c0): this component contributes 0 replica bits.
}
