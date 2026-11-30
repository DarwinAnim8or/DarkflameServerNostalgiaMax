#ifndef DROPPEDLOOTCOMPONENT_H
#define DROPPEDLOOTCOMPONENT_H

#include "BitStream.h"
#include "dCommonVars.h"
#include "RakNetTypes.h"
#include "Component.h"

class Entity;

/**
 * Alpha id 70 (LWODroppedLootComponent). Dropped loot; empty slot-5 (0 replica bits).
 */
class DroppedLootComponent : public Component {
public:
    static const uint32_t ComponentType = COMPONENT_TYPE_DROPPED_LOOT;

    DroppedLootComponent(Entity* parent);
    ~DroppedLootComponent() override;

    void Serialize(RakNet::BitStream* outBitStream, bool bIsInitialUpdate, unsigned int& flags);

    uint32_t GetCurrency() const { return m_Currency; }
    void SetCurrency(uint32_t value) { m_Currency = value; }

    const LWOOBJID& GetOwner() const { return m_Owner; }
    void SetOwner(LWOOBJID value) { m_Owner = value; }

    float GetDeleteTime() const { return m_DeleteTime; }
    void SetDeleteTime(float value) { m_DeleteTime = value; }
private:
    uint32_t m_Currency = 0;
    LWOOBJID m_Owner = LWOOBJID_EMPTY;
    float m_DeleteTime = -1.0f;
};

#endif // DROPPEDLOOTCOMPONENT_H
