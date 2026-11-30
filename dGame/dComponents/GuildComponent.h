#ifndef GUILDCOMPONENT_H
#define GUILDCOMPONENT_H

#include "BitStream.h"
#include "dCommonVars.h"
#include "RakNetTypes.h"
#include "Component.h"

class Entity;

/**
 * Alpha id 82 (LWOGuildComponent). Player-local guild; empty slot-5 (0 replica bits).
 */
class GuildComponent : public Component {
public:
    static const uint32_t ComponentType = COMPONENT_TYPE_GUILD;

    GuildComponent(Entity* parent);
    ~GuildComponent() override;

    void Serialize(RakNet::BitStream* outBitStream, bool bIsInitialUpdate, unsigned int& flags);


private:

};

#endif // GUILDCOMPONENT_H
