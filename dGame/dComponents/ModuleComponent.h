#ifndef MODULECOMPONENT_H
#define MODULECOMPONENT_H

#include "BitStream.h"
#include "dCommonVars.h"
#include "RakNetTypes.h"
#include "Component.h"

class Entity;

/**
 * Alpha id 28 (LWOModuleComponent). Build module piece; empty slot-5 (0 replica bits).
 */
class ModuleComponent : public Component {
public:
    static const uint32_t ComponentType = COMPONENT_TYPE_MODULE;

    ModuleComponent(Entity* parent);
    ~ModuleComponent() override;

    void Serialize(RakNet::BitStream* outBitStream, bool bIsInitialUpdate, unsigned int& flags);

    int32_t GetPlacementIntA() const { return m_PlacementIntA; }
    void SetPlacementIntA(int32_t value) { m_PlacementIntA = value; }

    int32_t GetPlacementIntB() const { return m_PlacementIntB; }
    void SetPlacementIntB(int32_t value) { m_PlacementIntB = value; }
private:
    int32_t m_PlacementIntA = -1;
    int32_t m_PlacementIntB = -1;
};

#endif // MODULECOMPONENT_H
