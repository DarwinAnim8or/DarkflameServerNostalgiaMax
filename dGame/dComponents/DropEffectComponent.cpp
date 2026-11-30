#include "DropEffectComponent.h"
#include "Entity.h"

DropEffectComponent::DropEffectComponent(Entity* parent) : Component(parent) {
}

DropEffectComponent::~DropEffectComponent() {
}

void DropEffectComponent::Serialize(RakNet::BitStream* outBitStream, bool bIsInitialUpdate, unsigned int& flags) {
    // Alpha slot-5 Unserialize is the empty stub (0x009b00c0): this component contributes 0 replica bits.
}
