#ifndef PHYSICSSYSTEMCOMPONENT_H
#define PHYSICSSYSTEMCOMPONENT_H

#include "BitStream.h"
#include "dCommonVars.h"
#include "NiPoint3.h"
#include "NiQuaternion.h"
#include "Component.h"

class Entity;

/**
 * Alpha component id 47 (LWOPhysicsSystemComponent). Physics system volumes.
 * Replica: single flag-gated transform block (pos 3x f32, rot 4x f32), applied only on net-id change client-side.
 */
class PhysicsSystemComponent : public Component {
public:
    static const uint32_t ComponentType = COMPONENT_TYPE_PHYSICS_SYSTEM;

    PhysicsSystemComponent(Entity* parent);
    ~PhysicsSystemComponent() override;

    void Serialize(RakNet::BitStream* outBitStream, bool bIsInitialUpdate, unsigned int& flags);

    NiPoint3& GetPosition() { return m_Position; }
    void SetPosition(const NiPoint3& pos) { m_Position = pos; m_IsDirty = true; }

    NiQuaternion& GetRotation() { return m_Rotation; }
    void SetRotation(const NiQuaternion& rot) { m_Rotation = rot; m_IsDirty = true; }

    int32_t GetCollisionGroup() const { return m_CollisionGroup; }
    void SetCollisionGroup(int32_t group) { m_CollisionGroup = group; }

private:
    NiPoint3 m_Position;
    NiQuaternion m_Rotation;
    int32_t m_CollisionGroup = 1;
    bool m_IsDirty = false;
};

#endif // PHYSICSSYSTEMCOMPONENT_H
