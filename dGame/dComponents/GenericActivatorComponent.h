#ifndef GENERICACTIVATORCOMPONENT_H
#define GENERICACTIVATORCOMPONENT_H

#include "BitStream.h"
#include "dCommonVars.h"
#include "RakNetTypes.h"
#include "Component.h"

class Entity;

/**
 * Alpha id 64 (LWOGenericActivatorComponent). Generic interaction activator; empty slot-5 (0 replica bits).
 */
class GenericActivatorComponent : public Component {
public:
    static const uint32_t ComponentType = COMPONENT_TYPE_GENERIC_ACTIVATOR;

    GenericActivatorComponent(Entity* parent);
    ~GenericActivatorComponent() override;

    void Serialize(RakNet::BitStream* outBitStream, bool bIsInitialUpdate, unsigned int& flags);

    uint32_t GetPickType() const { return m_PickType; }
    void SetPickType(uint32_t value) { m_PickType = value; }

    float GetPickPriority() const { return m_PickPriority; }
    void SetPickPriority(float value) { m_PickPriority = value; }
private:
    uint32_t m_PickType = 0;
    float m_PickPriority = 0.0f;
};

#endif // GENERICACTIVATORCOMPONENT_H
