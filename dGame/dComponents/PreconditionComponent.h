#ifndef PRECONDITIONCOMPONENT_H
#define PRECONDITIONCOMPONENT_H

#include "BitStream.h"
#include "dCommonVars.h"
#include "RakNetTypes.h"
#include "Component.h"

class Entity;

/**
 * Alpha id 57 (LWOPreconditionComponent). Preconditions; not in the alpha ComponentOrder (0 replica bits).
 */
class PreconditionComponent : public Component {
public:
    static const uint32_t ComponentType = COMPONENT_TYPE_PRECONDITION;

    PreconditionComponent(Entity* parent);
    ~PreconditionComponent() override;

    void Serialize(RakNet::BitStream* outBitStream, bool bIsInitialUpdate, unsigned int& flags);


private:

};

#endif // PRECONDITIONCOMPONENT_H
