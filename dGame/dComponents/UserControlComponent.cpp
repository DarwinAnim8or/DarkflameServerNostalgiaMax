#include "UserControlComponent.h"
#include "Entity.h"

UserControlComponent::UserControlComponent(Entity* parent) : Component(parent) {
}

UserControlComponent::~UserControlComponent() {
}

void UserControlComponent::Serialize(RakNet::BitStream* outBitStream, bool bIsInitialUpdate, unsigned int& flags) {
    // Alpha slot-5 Unserialize is the empty stub (0x009b00c0): this component contributes 0 replica bits.
}
