#ifndef SOUNDAMBIENT2DCOMPONENT_H
#define SOUNDAMBIENT2DCOMPONENT_H

#include "BitStream.h"
#include "dCommonVars.h"
#include "RakNetTypes.h"
#include "Component.h"

class Entity;

/**
 * Alpha id 55 (LWOSoundAmbient2DComponent). 2D ambient sounds; empty slot-5 (0 replica bits).
 */
class SoundAmbient2DComponent : public Component {
public:
    static const uint32_t ComponentType = COMPONENT_TYPE_SOUND_AMBIENT_2D;

    SoundAmbient2DComponent(Entity* parent);
    ~SoundAmbient2DComponent() override;

    void Serialize(RakNet::BitStream* outBitStream, bool bIsInitialUpdate, unsigned int& flags);


private:

};

#endif // SOUNDAMBIENT2DCOMPONENT_H
