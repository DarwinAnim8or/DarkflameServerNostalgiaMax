#ifndef FXCOMPONENT_H
#define FXCOMPONENT_H

#include "BitStream.h"
#include "dCommonVars.h"
#include "Component.h"

class Entity;

/**
 * Alpha component id 44 (LWOFXComponent). Client-side auto-added to every object (post-loop), so its
 * block is serialized after the 60 ordered components. Construction-only effect list:
 * effectCount u32; per effect: nameLen u8 + name ascii, effectId i32, typeLen u8 + type wchar, priority f32, secondary i64.
 * The effect list itself is owned by the entity's RenderComponent.
 */
class FXComponent : public Component {
public:
    static const uint32_t ComponentType = COMPONENT_TYPE_FX;

    FXComponent(Entity* parent);
    ~FXComponent() override;

    void Serialize(RakNet::BitStream* outBitStream, bool bIsInitialUpdate, unsigned int& flags);
};

#endif // FXCOMPONENT_H
