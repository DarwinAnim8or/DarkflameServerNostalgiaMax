#ifndef PACKAGECOMPONENT_H
#define PACKAGECOMPONENT_H

#include "BitStream.h"
#include "dCommonVars.h"
#include "RakNetTypes.h"
#include "Component.h"

class Entity;

/**
 * Alpha id 53 (package component). Empty slot-5 (0 replica bits).
 */
class PackageComponent : public Component {
public:
    static const uint32_t ComponentType = COMPONENT_TYPE_PACKAGE;

    PackageComponent(Entity* parent);
    ~PackageComponent() override;

    void Serialize(RakNet::BitStream* outBitStream, bool bIsInitialUpdate, unsigned int& flags);


private:

};

#endif // PACKAGECOMPONENT_H
