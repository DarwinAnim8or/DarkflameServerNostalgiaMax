#include "SlashCommandComponent.h"
#include "Entity.h"

SlashCommandComponent::SlashCommandComponent(Entity* parent) : Component(parent) {
}

SlashCommandComponent::~SlashCommandComponent() {
}

void SlashCommandComponent::Serialize(RakNet::BitStream* outBitStream, bool bIsInitialUpdate, unsigned int& flags) {
    // Alpha slot-5 Unserialize is the empty stub (0x009b00c0): this component contributes 0 replica bits.
}
