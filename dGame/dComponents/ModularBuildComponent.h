#ifndef MODULARBUILDCOMPONENT_H
#define MODULARBUILDCOMPONENT_H

#include "BitStream.h"
#include "dCommonVars.h"
#include "RakNetTypes.h"
#include "Component.h"

class Entity;

/**
 * Alpha id 12 (LWOModularBuildComponent). Modular build (rebuild) state; own slot-5 override with empty body (0 replica bits).
 */
class ModularBuildComponent : public Component {
public:
    static const uint32_t ComponentType = COMPONENT_TYPE_MODULAR_BUILD;

    ModularBuildComponent(Entity* parent);
    ~ModularBuildComponent() override;

    void Serialize(RakNet::BitStream* outBitStream, bool bIsInitialUpdate, unsigned int& flags);

    void OnUse(Entity* originator) override;

    /**
     * Ends the player's modular build, if any: sends SetBuildMode(false) to the build object they entered through,
     * which is the only thing that makes the alpha client leave build mode (ExitModBuild 0x00ceaf10).
     * @return true when the player was building
     */
    static bool EndBuild(Entity* player);

    static bool IsThinkingHat(LOT lot) { return lot == 6086 || lot == 7009 || lot == 7010; }

    int32_t GetBuildType() const { return m_BuildType; }
    void SetBuildType(int32_t value) { m_BuildType = value; }

    int32_t GetCreatedLOT() const { return m_CreatedLOT; }
    void SetCreatedLOT(int32_t value) { m_CreatedLOT = value; }
private:
    int32_t m_BuildType = 3;
    int32_t m_CreatedLOT = 0;
};

#endif // MODULARBUILDCOMPONENT_H
