#ifndef TEXTEFFECTCOMPONENT_H
#define TEXTEFFECTCOMPONENT_H

#include "BitStream.h"
#include "dCommonVars.h"
#include "RakNetTypes.h"
#include "Component.h"

class Entity;

/**
 * Alpha id 93 (LWOTextEffectComponent). Player-local floating text; empty slot-5 (0 replica bits).
 */
class TextEffectComponent : public Component {
public:
    static const uint32_t ComponentType = COMPONENT_TYPE_TEXT_EFFECT;

    TextEffectComponent(Entity* parent);
    ~TextEffectComponent() override;

    void Serialize(RakNet::BitStream* outBitStream, bool bIsInitialUpdate, unsigned int& flags);


private:

};

#endif // TEXTEFFECTCOMPONENT_H
