#ifndef DROPEFFECTCOMPONENT_H
#define DROPEFFECTCOMPONENT_H

#include "BitStream.h"
#include "dCommonVars.h"
#include "RakNetTypes.h"
#include "Component.h"

class Entity;

/**
 * Alpha id 21 (LWODropEffectComponent). Drop FX for loot; empty slot-5 (0 replica bits).
 */
class DropEffectComponent : public Component {
public:
    static const uint32_t ComponentType = COMPONENT_TYPE_DROP_EFFECT;

    DropEffectComponent(Entity* parent);
    ~DropEffectComponent() override;

    void Serialize(RakNet::BitStream* outBitStream, bool bIsInitialUpdate, unsigned int& flags);

    float GetLifetime() const { return m_Lifetime; }
    void SetLifetime(float value) { m_Lifetime = value; }
private:
    float m_Lifetime = -1.0f;
};

#endif // DROPEFFECTCOMPONENT_H
