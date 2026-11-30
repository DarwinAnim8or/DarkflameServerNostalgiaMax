#ifndef CHESTCOMPONENT_H
#define CHESTCOMPONENT_H

#include "BitStream.h"
#include "dCommonVars.h"
#include "RakNetTypes.h"
#include "Component.h"

class Entity;

/**
 * Alpha component id 22 (LWOChestComponent). Loot chests.
 * Replica (construction only, no flag bit): owner objId (64) + lootSourceId (32).
 */
class ChestComponent : public Component {
public:
    static const uint32_t ComponentType = COMPONENT_TYPE_CHEST;

    ChestComponent(Entity* parent);
    ~ChestComponent() override;

    void Serialize(RakNet::BitStream* outBitStream, bool bIsInitialUpdate, unsigned int& flags);

    LWOOBJID GetOwner() const { return m_OwnerObjId; }
    void SetOwner(const LWOOBJID& owner) { m_OwnerObjId = owner; }

    int32_t GetLootSourceId() const { return m_LootSourceObjId; }
    void SetLootSourceId(int32_t id) { m_LootSourceObjId = id; }

    bool IsOpened() const { return m_Opened; }
    void SetOpened(bool opened) { m_Opened = opened; }

private:
    LWOOBJID m_OwnerObjId = LWOOBJID_EMPTY;
    int32_t m_LootSourceObjId = -1;
    bool m_Opened = false;
};

#endif // CHESTCOMPONENT_H
