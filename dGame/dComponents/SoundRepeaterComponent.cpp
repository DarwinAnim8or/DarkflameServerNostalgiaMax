#include "SoundRepeaterComponent.h"
#include "Entity.h"

SoundRepeaterComponent::SoundRepeaterComponent(Entity* parent) : Component(parent) {
}

SoundRepeaterComponent::~SoundRepeaterComponent() {
}

void SoundRepeaterComponent::Serialize(RakNet::BitStream* outBitStream, bool bIsInitialUpdate, unsigned int& flags) {
    // LWOSoundRepeaterComponent slot-5: construction-only, no leading flag bit.
    if (!bIsInitialUpdate) return;

    // Music cues
    outBitStream->Write(static_cast<uint8_t>(m_MusicCues.size()));
    for (const auto& cue : m_MusicCues) {
        outBitStream->Write(static_cast<uint8_t>(cue.name.size()));
        for (const auto c : cue.name) {
            outBitStream->Write<uint8_t>(static_cast<uint8_t>(c));
        }
        outBitStream->Write(cue.refCountA);
        outBitStream->Write(cue.refCountB);
    }

    // Music parameters
    outBitStream->Write(static_cast<uint8_t>(m_MusicParameters.size()));
    for (const auto& param : m_MusicParameters) {
        outBitStream->Write(static_cast<uint8_t>(param.name.size()));
        for (const auto c : param.name) {
            outBitStream->Write<uint8_t>(static_cast<uint8_t>(c));
        }
        outBitStream->Write(param.value);
    }

    // 2D ambient sounds
    outBitStream->Write(static_cast<uint8_t>(m_Ambient2D.size()));
    for (const auto& ambient : m_Ambient2D) {
        outBitStream->Write(ambient.soundId);
        outBitStream->Write(ambient.flagA);
        outBitStream->Write(ambient.flagB);
        outBitStream->Write(ambient.objId);
        outBitStream->Write(ambient.extra);
    }
}
