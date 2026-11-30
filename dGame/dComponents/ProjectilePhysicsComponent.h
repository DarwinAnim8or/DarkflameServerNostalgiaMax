#ifndef PROJECTILEPHYSICSCOMPONENT_H
#define PROJECTILEPHYSICSCOMPONENT_H

#include "BitStream.h"
#include "dCommonVars.h"
#include "NiPoint3.h"
#include "NiQuaternion.h"
#include "RakNetTypes.h"
#include "Component.h"

class Entity;

/**
 * Alpha component id 18 (LWOProjectilePhysComponent). Physics for skill projectiles.
 * Serializes its own pos/rot/owner/type/velocity/target block (does not chain to the base phys transform).
 */
class ProjectilePhysicsComponent : public Component {
public:
    static const uint32_t ComponentType = COMPONENT_TYPE_PROJECTILE_PHYSICS;

    ProjectilePhysicsComponent(Entity* parent);
    ~ProjectilePhysicsComponent() override;

    void Serialize(RakNet::BitStream* outBitStream, bool bIsInitialUpdate, unsigned int& flags);

    NiPoint3& GetPosition() { return m_Position; }
    void SetPosition(const NiPoint3& pos) { m_Position = pos; m_IsDirty = true; }

    NiQuaternion& GetRotation() { return m_Rotation; }
    void SetRotation(const NiQuaternion& rot) { m_Rotation = rot; m_IsDirty = true; }

    NiPoint3& GetVelocity() { return m_Velocity; }
    void SetVelocity(const NiPoint3& vel) { m_Velocity = vel; }

    LWOOBJID GetOwner() const { return m_Owner; }
    void SetOwner(const LWOOBJID& owner) { m_Owner = owner; }

    int32_t GetProjectileType() const { return m_ProjectileType; }
    void SetProjectileType(int32_t type) { m_ProjectileType = type; }

    LWOOBJID GetTarget() const { return m_Target; }
    void SetTarget(const LWOOBJID& target) { m_Target = target; }

    float GetTrackingRadius() const { return m_TrackingRadius; }
    void SetTrackingRadius(float radius) { m_TrackingRadius = radius; }

    float GetLifetime() const { return m_Lifetime; }
    void SetLifetime(float lifetime) { m_Lifetime = lifetime; }

private:
    NiPoint3 m_Position;
    NiQuaternion m_Rotation;
    NiPoint3 m_Velocity;
    LWOOBJID m_Owner = LWOOBJID_EMPTY;
    LWOOBJID m_Target = LWOOBJID_EMPTY;
    int32_t m_ProjectileType = 0;
    float m_TrackingRadius = 0.0f;
    float m_Lifetime = 0.0f;
    bool m_IsDirty = false;
};

#endif // PROJECTILEPHYSICSCOMPONENT_H
