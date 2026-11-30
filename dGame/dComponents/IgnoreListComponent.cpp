#include "IgnoreListComponent.h"
#include "Entity.h"

IgnoreListComponent::IgnoreListComponent(Entity* parent) : Component(parent) {
}

IgnoreListComponent::~IgnoreListComponent() {
}

void IgnoreListComponent::Serialize(RakNet::BitStream* outBitStream, bool bIsInitialUpdate, unsigned int& flags) {
    // Alpha slot-5 Unserialize is the empty stub (0x009b00c0): this component contributes 0 replica bits.
}
