#include "HFLightGadgetComponent.h"
#include "Entity.h"

HFLightGadgetComponent::HFLightGadgetComponent(Entity* parent) : Component(parent) {
}

HFLightGadgetComponent::~HFLightGadgetComponent() {
}

void HFLightGadgetComponent::Serialize(RakNet::BitStream* outBitStream, bool bIsInitialUpdate, unsigned int& flags) {
    // Alpha slot-5 Unserialize is the empty stub (0x009b00c0): this component contributes 0 replica bits.
}
