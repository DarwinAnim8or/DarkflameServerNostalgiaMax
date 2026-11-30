#ifndef FACTIONTRIGGERCOMPONENT_H
#define FACTIONTRIGGERCOMPONENT_H

#include "BitStream.h"
#include "dCommonVars.h"
#include "RakNetTypes.h"
#include "Component.h"

class Entity;

/**
 * Alpha id 72 (LWOFactionTriggerComponent). Faction trigger volumes; empty slot-5 (0 replica bits).
 */
class FactionTriggerComponent : public Component {
public:
    static const uint32_t ComponentType = COMPONENT_TYPE_FACTION_TRIGGER;

    FactionTriggerComponent(Entity* parent);
    ~FactionTriggerComponent() override;

    void Serialize(RakNet::BitStream* outBitStream, bool bIsInitialUpdate, unsigned int& flags);


private:

};

#endif // FACTIONTRIGGERCOMPONENT_H
