#include "FactionTriggerComponent.h"
#include "Entity.h"

FactionTriggerComponent::FactionTriggerComponent(Entity* parent) : Component(parent) {
}

FactionTriggerComponent::~FactionTriggerComponent() {
}

void FactionTriggerComponent::Serialize(RakNet::BitStream* outBitStream, bool bIsInitialUpdate, unsigned int& flags) {
    // Alpha slot-5 Unserialize is the empty stub (0x009b00c0): this component contributes 0 replica bits.
}
