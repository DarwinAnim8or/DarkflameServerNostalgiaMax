#include "TradeComponent.h"
#include "Entity.h"

TradeComponent::TradeComponent(Entity* parent) : Component(parent) {
}

TradeComponent::~TradeComponent() {
}

void TradeComponent::Serialize(RakNet::BitStream* outBitStream, bool bIsInitialUpdate, unsigned int& flags) {
    // Alpha slot-5 Unserialize is the empty stub (0x009b00c0): this component contributes 0 replica bits.
}
