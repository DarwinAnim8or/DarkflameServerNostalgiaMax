#include "ChangelingBuildComponent.h"
#include "Entity.h"

ChangelingBuildComponent::ChangelingBuildComponent(Entity* parent) : Component(parent) {
}

ChangelingBuildComponent::~ChangelingBuildComponent() {
}

void ChangelingBuildComponent::Serialize(RakNet::BitStream* outBitStream, bool bIsInitialUpdate, unsigned int& flags) {
    // Alpha slot-5 Unserialize is the empty stub (0x009b00c0): this component contributes 0 replica bits.
}
