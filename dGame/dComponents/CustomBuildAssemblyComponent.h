#ifndef CUSTOMBUILDASSEMBLYCOMPONENT_H
#define CUSTOMBUILDASSEMBLYCOMPONENT_H

#include "BitStream.h"
#include "dCommonVars.h"
#include "RakNetTypes.h"
#include "Component.h"

class Entity;

/**
 * Alpha id 59 (LWOCustomBuildAssemblyComponent). Custom build assembly; empty slot-5 (0 replica bits).
 */
class CustomBuildAssemblyComponent : public Component {
public:
    static const uint32_t ComponentType = COMPONENT_TYPE_CUSTOM_BUILD_ASSEMBLY;

    CustomBuildAssemblyComponent(Entity* parent);
    ~CustomBuildAssemblyComponent() override;

    void Serialize(RakNet::BitStream* outBitStream, bool bIsInitialUpdate, unsigned int& flags);

    int32_t GetExpectedPieceCount() const { return m_ExpectedPieceCount; }
    void SetExpectedPieceCount(int32_t value) { m_ExpectedPieceCount = value; }

    int32_t GetAttachedCount() const { return m_AttachedCount; }
    void SetAttachedCount(int32_t value) { m_AttachedCount = value; }
private:
    int32_t m_ExpectedPieceCount = 0;
    int32_t m_AttachedCount = 0;
};

#endif // CUSTOMBUILDASSEMBLYCOMPONENT_H
