#include "FXComponent.h"
#include "Entity.h"
#include "RenderComponent.h"

FXComponent::FXComponent(Entity* parent) : Component(parent) {
}

FXComponent::~FXComponent() {
}

void FXComponent::Serialize(RakNet::BitStream* outBitStream, bool bIsInitialUpdate, unsigned int& flags) {
    // LWOFXComponent slot-5 (delegates to slot 22): construction-only, no leading flag bit.
    if (!bIsInitialUpdate) return;

    auto* render = m_Parent->GetComponent<RenderComponent>();

    if (!render) {
        outBitStream->Write(static_cast<uint32_t>(0));
        return;
    }

    auto& effects = render->GetEffects();

    uint32_t count = 0;
    for (Effect* eff : effects) {
        if (eff) count++;
    }

    outBitStream->Write(count);
    for (Effect* eff : effects) {
        if (!eff) continue;

        // The reader (0x00c9f4a0) reads nothing more for an entry whose nameLen is 0.
        outBitStream->Write(static_cast<uint8_t>(eff->name.size()));
        if (eff->name.empty()) continue;

        for (const auto value : eff->name) {
            outBitStream->Write(static_cast<uint8_t>(value));
        }

        outBitStream->Write(eff->effectID);

        outBitStream->Write(static_cast<uint8_t>(eff->type.size()));
        for (const auto value : eff->type) {
            outBitStream->Write(static_cast<uint16_t>(value));
        }

        outBitStream->Write(static_cast<float_t>(eff->scale)); // priority slot
        outBitStream->Write(static_cast<int64_t>(eff->secondary));
    }
}
