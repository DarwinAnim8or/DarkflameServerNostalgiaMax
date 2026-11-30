#ifndef SOUNDREPEATERCOMPONENT_H
#define SOUNDREPEATERCOMPONENT_H

#include "BitStream.h"
#include "dCommonVars.h"
#include "RakNetTypes.h"
#include "Component.h"

#include <string>
#include <vector>

class Entity;

/**
 * Alpha component id 54 (LWOSoundRepeaterComponent). Repeats music cues / music parameters / 2D ambient
 * sounds while the local player is inside its phantom.
 * Replica (construction only, no leading flag): cue list, param list, ambient list (see .cpp).
 */
class SoundRepeaterComponent : public Component {
public:
    static const uint32_t ComponentType = COMPONENT_TYPE_SOUND_REPEATER;

    struct MusicCue {
        std::string name;
        int32_t refCountA = 0;
        int32_t refCountB = 0;
    };

    struct MusicParameter {
        std::string name;
        float value = 0.0f;
    };

    struct Ambient2D {
        int32_t soundId = 0;
        uint16_t flagA = 0;
        uint16_t flagB = 0;
        LWOOBJID objId = LWOOBJID_EMPTY;
        int32_t extra = 0;
    };

    SoundRepeaterComponent(Entity* parent);
    ~SoundRepeaterComponent() override;

    void Serialize(RakNet::BitStream* outBitStream, bool bIsInitialUpdate, unsigned int& flags);

    std::vector<MusicCue>& GetMusicCues() { return m_MusicCues; }
    std::vector<MusicParameter>& GetMusicParameters() { return m_MusicParameters; }
    std::vector<Ambient2D>& GetAmbient2D() { return m_Ambient2D; }

private:
    std::vector<MusicCue> m_MusicCues;
    std::vector<MusicParameter> m_MusicParameters;
    std::vector<Ambient2D> m_Ambient2D;
};

#endif // SOUNDREPEATERCOMPONENT_H
