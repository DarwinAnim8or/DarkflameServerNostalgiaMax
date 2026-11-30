#include "PropertyEditorComponent.h"
#include "Entity.h"

PropertyEditorComponent::PropertyEditorComponent(Entity* parent) : Component(parent) {
}

PropertyEditorComponent::~PropertyEditorComponent() {
}

void PropertyEditorComponent::Serialize(RakNet::BitStream* outBitStream, bool bIsInitialUpdate, unsigned int& flags) {
    // Alpha slot-5 Unserialize is the empty stub (0x009b00c0): this component contributes 0 replica bits.
}
