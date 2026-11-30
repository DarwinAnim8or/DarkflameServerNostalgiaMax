#include "PetTamingComponent.h"
#include "Entity.h"

PetTamingComponent::PetTamingComponent(Entity* parent) : Component(parent) {
}

PetTamingComponent::~PetTamingComponent() {
}

void PetTamingComponent::Serialize(RakNet::BitStream* outBitStream, bool bIsInitialUpdate, unsigned int& flags) {
    // Alpha slot-5 Unserialize is the empty stub (0x009b00c0): this component contributes 0 replica bits.
}
