#ifndef COLLECTIBLECOMPONENT_H
#define COLLECTIBLECOMPONENT_H

#include "BitStream.h"
#include "dCommonVars.h"
#include "Component.h"

class Entity;

/**
 * Alpha component id 23 (LWOCollectibleComponent).
 * Replica (construction only, no flag bit): collectibleId as u16.
 */
class CollectibleComponent : public Component {
public:
    static const uint32_t ComponentType = COMPONENT_TYPE_COLLECTIBLE;

    CollectibleComponent(Entity* parent);
    CollectibleComponent(Entity* parent, uint16_t collectibleId);
    ~CollectibleComponent() override;

    void Serialize(RakNet::BitStream* outBitStream, bool bIsInitialUpdate, unsigned int& flags);

    uint16_t GetCollectibleId() const { return m_CollectibleId; }
    void SetCollectibleId(uint16_t id) { m_CollectibleId = id; }

    bool IsEnabled() const { return m_Enabled; }
    void SetEnabled(bool enabled) { m_Enabled = enabled; }

private:
    uint16_t m_CollectibleId = 0;
    bool m_Enabled = true;
};

#endif // COLLECTIBLECOMPONENT_H
