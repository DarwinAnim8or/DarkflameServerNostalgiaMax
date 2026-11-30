#include "ModuleComponent.h"
#include "Entity.h"

ModuleComponent::ModuleComponent(Entity* parent) : Component(parent) {
}

ModuleComponent::~ModuleComponent() {
}

void ModuleComponent::Serialize(RakNet::BitStream* outBitStream, bool bIsInitialUpdate, unsigned int& flags) {
    // Alpha slot-5 Unserialize is the empty stub (0x009b00c0): this component contributes 0 replica bits.
}
