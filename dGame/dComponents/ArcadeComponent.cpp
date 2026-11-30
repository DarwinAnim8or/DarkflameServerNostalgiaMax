#include "ArcadeComponent.h"
#include "Entity.h"

ArcadeComponent::ArcadeComponent(Entity* parent) : Component(parent) {
}

ArcadeComponent::~ArcadeComponent() {
}

void ArcadeComponent::Serialize(RakNet::BitStream* outBitStream, bool bIsInitialUpdate, unsigned int& flags) {
    // Alpha slot-5 Unserialize is the empty stub (0x009b00c0): this component contributes 0 replica bits.
}
