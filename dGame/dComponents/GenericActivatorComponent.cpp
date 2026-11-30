#include "GenericActivatorComponent.h"
#include "Entity.h"

GenericActivatorComponent::GenericActivatorComponent(Entity* parent) : Component(parent) {
}

GenericActivatorComponent::~GenericActivatorComponent() {
}

void GenericActivatorComponent::Serialize(RakNet::BitStream* outBitStream, bool bIsInitialUpdate, unsigned int& flags) {
    // Alpha slot-5 Unserialize is the empty stub (0x009b00c0): this component contributes 0 replica bits.
}
