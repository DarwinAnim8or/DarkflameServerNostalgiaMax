#include "RocketLandingComponent.h"
#include "Entity.h"

RocketLandingComponent::RocketLandingComponent(Entity* parent) : Component(parent) {
}

RocketLandingComponent::~RocketLandingComponent() {
}

void RocketLandingComponent::Serialize(RakNet::BitStream* outBitStream, bool bIsInitialUpdate, unsigned int& flags) {
    // Alpha slot-5 Unserialize is the empty stub (0x009b00c0): this component contributes 0 replica bits.
}
