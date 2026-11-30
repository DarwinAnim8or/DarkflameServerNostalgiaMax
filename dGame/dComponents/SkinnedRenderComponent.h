#ifndef SKINNEDRENDERCOMPONENT_H
#define SKINNEDRENDERCOMPONENT_H

#include "BitStream.h"
#include "dCommonVars.h"
#include "RakNetTypes.h"
#include "Component.h"

class Entity;

/**
 * Alpha id 89 (LWOSkinnedRenderComponent). Skinned (minifig) render; empty slot-5 (0 replica bits).
 */
class SkinnedRenderComponent : public Component {
public:
    static const uint32_t ComponentType = COMPONENT_TYPE_SKINNED_RENDER;

    SkinnedRenderComponent(Entity* parent);
    ~SkinnedRenderComponent() override;

    void Serialize(RakNet::BitStream* outBitStream, bool bIsInitialUpdate, unsigned int& flags);

    int32_t GetAnimationGroupID() const { return m_AnimationGroupID; }
    void SetAnimationGroupID(int32_t value) { m_AnimationGroupID = value; }
private:
    int32_t m_AnimationGroupID = -1;
};

#endif // SKINNEDRENDERCOMPONENT_H
