#include "PathfindingControlComponent.h"
#include "Entity.h"

PathfindingControlComponent::PathfindingControlComponent(Entity* parent) : Component(parent) {
}

PathfindingControlComponent::~PathfindingControlComponent() {
}

void PathfindingControlComponent::Serialize(RakNet::BitStream* outBitStream, bool bIsInitialUpdate, unsigned int& flags) {
    // Alpha slot-5 Unserialize is the empty stub (0x009b00c0): this component contributes 0 replica bits.
}
