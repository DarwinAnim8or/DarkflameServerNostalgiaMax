#include "FriendsListComponent.h"
#include "Entity.h"

FriendsListComponent::FriendsListComponent(Entity* parent) : Component(parent) {
}

FriendsListComponent::~FriendsListComponent() {
}

void FriendsListComponent::Serialize(RakNet::BitStream* outBitStream, bool bIsInitialUpdate, unsigned int& flags) {
    // Alpha slot-5 Unserialize is the empty stub (0x009b00c0): this component contributes 0 replica bits.
}
