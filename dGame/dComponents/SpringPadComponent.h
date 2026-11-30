#ifndef SPRINGPADCOMPONENT_H
#define SPRINGPADCOMPONENT_H

#include "BitStream.h"
#include "dCommonVars.h"
#include "RakNetTypes.h"
#include "Component.h"

class Entity;

/**
 * Alpha id 41 (LWOSpringPadComponent). Bounce pad; empty slot-5 (0 replica bits).
 */
class SpringPadComponent : public Component {
public:
    static const uint32_t ComponentType = COMPONENT_TYPE_SPRING_PAD;

    SpringPadComponent(Entity* parent);
    ~SpringPadComponent() override;

    void Serialize(RakNet::BitStream* outBitStream, bool bIsInitialUpdate, unsigned int& flags);

    float GetMaxSpeed() const { return m_MaxSpeed; }
    void SetMaxSpeed(float value) { m_MaxSpeed = value; }

    float GetBounceMod() const { return m_BounceMod; }
    void SetBounceMod(float value) { m_BounceMod = value; }
private:
    float m_MaxSpeed = 0.0f;
    float m_BounceMod = 1.0f;
};

#endif // SPRINGPADCOMPONENT_H
