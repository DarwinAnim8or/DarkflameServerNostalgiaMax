#ifndef HFLIGHTGADGETCOMPONENT_H
#define HFLIGHTGADGETCOMPONENT_H

#include "BitStream.h"
#include "dCommonVars.h"
#include "RakNetTypes.h"
#include "Component.h"

class Entity;

/**
 * Alpha id 66 (LWOHFLightDirectionGadgetComponent). Height-field light direction gadget; empty slot-5 (0 replica bits).
 */
class HFLightGadgetComponent : public Component {
public:
    static const uint32_t ComponentType = COMPONENT_TYPE_HF_LIGHT_DIRECTION_GADGET;

    HFLightGadgetComponent(Entity* parent);
    ~HFLightGadgetComponent() override;

    void Serialize(RakNet::BitStream* outBitStream, bool bIsInitialUpdate, unsigned int& flags);


private:

};

#endif // HFLIGHTGADGETCOMPONENT_H
