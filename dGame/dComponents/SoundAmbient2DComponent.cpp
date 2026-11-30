#include "SoundAmbient2DComponent.h"
#include "Entity.h"

SoundAmbient2DComponent::SoundAmbient2DComponent(Entity* parent) : Component(parent) {
}

SoundAmbient2DComponent::~SoundAmbient2DComponent() {
}

void SoundAmbient2DComponent::Serialize(RakNet::BitStream* outBitStream, bool bIsInitialUpdate, unsigned int& flags) {
    // Alpha slot-5 Unserialize is the empty stub (0x009b00c0): this component contributes 0 replica bits.
}
