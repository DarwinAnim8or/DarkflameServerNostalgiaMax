#ifndef ROCKETLANDINGCOMPONENT_H
#define ROCKETLANDINGCOMPONENT_H

#include "BitStream.h"
#include "dCommonVars.h"
#include "RakNetTypes.h"
#include "Component.h"

class Entity;

/**
 * Alpha id 68 (LWORocketLandingComponent). Rocket landing pad; empty slot-5 (0 replica bits).
 */
class RocketLandingComponent : public Component {
public:
    static const uint32_t ComponentType = COMPONENT_TYPE_ROCKET_LANDING;

    RocketLandingComponent(Entity* parent);
    ~RocketLandingComponent() override;

    void Serialize(RakNet::BitStream* outBitStream, bool bIsInitialUpdate, unsigned int& flags);

    float GetLandingTimer() const { return m_LandingTimer; }
    void SetLandingTimer(float value) { m_LandingTimer = value; }
private:
    float m_LandingTimer = -1.0f;
};

#endif // ROCKETLANDINGCOMPONENT_H
