#ifndef PICOCOMPONENT_H
#define PICOCOMPONENT_H

#include "BitStream.h"
#include "dCommonVars.h"
#include "RakNetTypes.h"
#include "Component.h"

class Entity;

/**
 * Alpha-only LWOPicoComponent (no replica id). Script<->engine bridge (PerformPicoAction);
 * empty slot-5 (0 replica bits).
 */
class PicoComponent : public Component {
public:
    static const uint32_t ComponentType = COMPONENT_TYPE_PICO;

    PicoComponent(Entity* parent);
    ~PicoComponent() override;

    void Serialize(RakNet::BitStream* outBitStream, bool bIsInitialUpdate, unsigned int& flags);

private:
};

#endif // PICOCOMPONENT_H
