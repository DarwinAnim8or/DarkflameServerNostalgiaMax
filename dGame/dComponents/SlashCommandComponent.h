#ifndef SLASHCOMMANDCOMPONENT_H
#define SLASHCOMMANDCOMPONENT_H

#include "BitStream.h"
#include "dCommonVars.h"
#include "RakNetTypes.h"
#include "Component.h"

class Entity;

/**
 * Alpha id 90 (LWOSlashCommandComponent). Player-local slash commands; empty slot-5 (0 replica bits).
 */
class SlashCommandComponent : public Component {
public:
    static const uint32_t ComponentType = COMPONENT_TYPE_SLASH_COMMAND;

    SlashCommandComponent(Entity* parent);
    ~SlashCommandComponent() override;

    void Serialize(RakNet::BitStream* outBitStream, bool bIsInitialUpdate, unsigned int& flags);


private:

};

#endif // SLASHCOMMANDCOMPONENT_H
