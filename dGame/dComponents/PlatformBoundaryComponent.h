#ifndef PLATFORMBOUNDARYCOMPONENT_H
#define PLATFORMBOUNDARYCOMPONENT_H

#include "BitStream.h"
#include "dCommonVars.h"
#include "RakNetTypes.h"
#include "Component.h"

class Entity;

/**
 * Alpha id 27 (LWOPlatformBoundaryComponent). Platform boundary volumes; empty slot-5 (0 replica bits).
 */
class PlatformBoundaryComponent : public Component {
public:
    static const uint32_t ComponentType = COMPONENT_TYPE_PLATFORM_BOUNDARY;

    PlatformBoundaryComponent(Entity* parent);
    ~PlatformBoundaryComponent() override;

    void Serialize(RakNet::BitStream* outBitStream, bool bIsInitialUpdate, unsigned int& flags);


private:

};

#endif // PLATFORMBOUNDARYCOMPONENT_H
