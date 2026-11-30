#include "GhostComponent.h"
#include "Entity.h"

GhostComponent::GhostComponent(Entity* parent) : Component(parent) {
}

GhostComponent::~GhostComponent() {
}

void GhostComponent::Serialize(RakNet::BitStream* outBitStream, bool bIsInitialUpdate, unsigned int& flags) {
    // Alpha slot-5 Unserialize is the empty stub (0x009b00c0): this component contributes 0 replica bits.
}
