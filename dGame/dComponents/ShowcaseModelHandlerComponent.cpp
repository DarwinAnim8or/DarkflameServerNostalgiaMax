#include "ShowcaseModelHandlerComponent.h"
#include "Entity.h"

ShowcaseModelHandlerComponent::ShowcaseModelHandlerComponent(Entity* parent) : Component(parent) {
}

ShowcaseModelHandlerComponent::~ShowcaseModelHandlerComponent() {
}

void ShowcaseModelHandlerComponent::Serialize(RakNet::BitStream* outBitStream, bool bIsInitialUpdate, unsigned int& flags) {
    // Alpha slot-5 Unserialize is the empty stub (0x009b00c0): this component contributes 0 replica bits.
}
