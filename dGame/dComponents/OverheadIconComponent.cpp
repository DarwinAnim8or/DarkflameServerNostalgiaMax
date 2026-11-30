#include "OverheadIconComponent.h"
#include "Entity.h"

OverheadIconComponent::OverheadIconComponent(Entity* parent) : Component(parent) {
}

OverheadIconComponent::~OverheadIconComponent() {
}

void OverheadIconComponent::Serialize(RakNet::BitStream* outBitStream, bool bIsInitialUpdate, unsigned int& flags) {
    // Alpha slot-5 Unserialize is the empty stub (0x009b00c0): this component contributes 0 replica bits.
}
