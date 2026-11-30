#include "TextEffectComponent.h"
#include "Entity.h"

TextEffectComponent::TextEffectComponent(Entity* parent) : Component(parent) {
}

TextEffectComponent::~TextEffectComponent() {
}

void TextEffectComponent::Serialize(RakNet::BitStream* outBitStream, bool bIsInitialUpdate, unsigned int& flags) {
    // Alpha slot-5 Unserialize is the empty stub (0x009b00c0): this component contributes 0 replica bits.
}
