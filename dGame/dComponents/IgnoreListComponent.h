#ifndef IGNORELISTCOMPONENT_H
#define IGNORELISTCOMPONENT_H

#include "BitStream.h"
#include "dCommonVars.h"
#include "RakNetTypes.h"
#include "Component.h"

class Entity;

/**
 * Alpha id 96 (LWOIgnoreListComponent). Player-local ignore list; empty slot-5 (0 replica bits).
 */
class IgnoreListComponent : public Component {
public:
    static const uint32_t ComponentType = COMPONENT_TYPE_IGNORE_LIST;

    IgnoreListComponent(Entity* parent);
    ~IgnoreListComponent() override;

    void Serialize(RakNet::BitStream* outBitStream, bool bIsInitialUpdate, unsigned int& flags);


private:

};

#endif // IGNORELISTCOMPONENT_H
