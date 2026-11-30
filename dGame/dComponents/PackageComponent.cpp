#include "PackageComponent.h"
#include "Entity.h"

PackageComponent::PackageComponent(Entity* parent) : Component(parent) {
}

PackageComponent::~PackageComponent() {
}

void PackageComponent::Serialize(RakNet::BitStream* outBitStream, bool bIsInitialUpdate, unsigned int& flags) {
    // Alpha slot-5 Unserialize is the empty stub (0x009b00c0): this component contributes 0 replica bits.
}
