#ifndef VEHICLEPHYSICSALTCOMPONENT_H
#define VEHICLEPHYSICSALTCOMPONENT_H

#include "BitStream.h"
#include "dCommonVars.h"
#include "NiPoint3.h"
#include "NiQuaternion.h"
#include "Component.h"

class Entity;

/**
 * Alpha component id 46 (LWOVehiclePhysicsComponent) — the plain vehicle physics variant.
 * (Id 30 is LWOHavokVehiclePhysicsComponent, handled by VehiclePhysicsComponent.)
 * Replica: base phys transform only (pos/rot/onGround + flag-gated velocities/platform).
 */
class VehiclePhysicsAltComponent : public Component {
public:
    static const uint32_t ComponentType = COMPONENT_TYPE_VEHICLE_PHYSICS_ALT;

    VehiclePhysicsAltComponent(Entity* parent);
    ~VehiclePhysicsAltComponent() override;

    void Serialize(RakNet::BitStream* outBitStream, bool bIsInitialUpdate, unsigned int& flags);

    NiPoint3& GetPosition() { return m_Position; }
    void SetPosition(const NiPoint3& pos) { m_Position = pos; m_DirtyPosition = true; }

    NiQuaternion& GetRotation() { return m_Rotation; }
    void SetRotation(const NiQuaternion& rot) { m_Rotation = rot; m_DirtyPosition = true; }

    NiPoint3& GetVelocity() { return m_Velocity; }
    void SetVelocity(const NiPoint3& vel) { m_Velocity = vel; m_DirtyVelocity = true; }

    bool IsOnGround() const { return m_IsOnGround; }
    void SetOnGround(bool onGround) { m_IsOnGround = onGround; }

private:
    NiPoint3 m_Position;
    NiQuaternion m_Rotation;
    NiPoint3 m_Velocity;
    NiPoint3 m_AngularVelocity;
    bool m_IsOnGround = true;
    bool m_DirtyPosition = false;
    bool m_DirtyVelocity = false;
};

#endif // VEHICLEPHYSICSALTCOMPONENT_H
