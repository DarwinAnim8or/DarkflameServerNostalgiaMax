#include "ChatBubbleComponent.h"
#include "Entity.h"

ChatBubbleComponent::ChatBubbleComponent(Entity* parent) : Component(parent) {
}

ChatBubbleComponent::~ChatBubbleComponent() {
}

void ChatBubbleComponent::Serialize(RakNet::BitStream* outBitStream, bool bIsInitialUpdate, unsigned int& flags) {
    // Alpha slot-5 Unserialize is the empty stub (0x009b00c0): this component contributes 0 replica bits.
}
