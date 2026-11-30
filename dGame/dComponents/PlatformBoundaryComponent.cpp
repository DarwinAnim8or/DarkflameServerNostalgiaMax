#include "PlatformBoundaryComponent.h"
#include "Entity.h"

PlatformBoundaryComponent::PlatformBoundaryComponent(Entity* parent) : Component(parent) {
}

PlatformBoundaryComponent::~PlatformBoundaryComponent() {
}

void PlatformBoundaryComponent::Serialize(RakNet::BitStream* outBitStream, bool bIsInitialUpdate, unsigned int& flags) {
    // Alpha slot-5 Unserialize is the empty stub (0x009b00c0): this component contributes 0 replica bits.
}
