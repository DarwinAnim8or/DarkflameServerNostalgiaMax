#ifndef ITEMCOMPONENT_H
#define ITEMCOMPONENT_H

#include "BitStream.h"
#include "dCommonVars.h"
#include "RakNetTypes.h"
#include "Component.h"

class Entity;

/**
 * Alpha id 11 (LWOItemComponent). Item data; empty slot-5 (0 replica bits).
 */
class ItemComponent : public Component {
public:
    static const uint32_t ComponentType = COMPONENT_TYPE_ITEM;

    ItemComponent(Entity* parent);
    ~ItemComponent() override;

    void Serialize(RakNet::BitStream* outBitStream, bool bIsInitialUpdate, unsigned int& flags);

    bool GetIsPickable() const { return m_IsPickable; }
    void SetIsPickable(bool value) { m_IsPickable = value; }
private:
    bool m_IsPickable = true;
};

#endif // ITEMCOMPONENT_H
