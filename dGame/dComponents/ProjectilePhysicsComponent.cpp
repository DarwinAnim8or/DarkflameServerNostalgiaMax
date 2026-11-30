#include "ProjectilePhysicsComponent.h"
#include "Entity.h"

ProjectilePhysicsComponent::ProjectilePhysicsComponent(Entity* parent) : Component(parent) {
    m_Position = parent->GetDefaultPosition();
    m_Rotation = parent->GetDefaultRotation();

    m_Owner = parent->GetVarAs<LWOOBJID>(u"owner");
    m_ProjectileType = parent->GetVarAs<int32_t>(u"projectile_type");
    m_Target = parent->GetVarAs<LWOOBJID>(u"projectile_target");
    m_TrackingRadius = parent->GetVarAs<float>(u"projectile_tracking_radius");
    m_Lifetime = parent->GetVarAs<float>(u"projectile_lifetime");

    const auto velX = parent->GetVarAs<float>(u"projectile_vel_x");
    const auto velY = parent->GetVarAs<float>(u"projectile_vel_y");
    const auto velZ = parent->GetVarAs<float>(u"projectile_vel_z");
    m_Velocity = NiPoint3(velX, velY, velZ);
}

ProjectilePhysicsComponent::~ProjectilePhysicsComponent() {
}

void ProjectilePhysicsComponent::Serialize(RakNet::BitStream* outBitStream, bool bIsInitialUpdate, unsigned int& flags) {
    // LWOProjectilePhysComponent::Unserialize (0x00d19510) — own block, does not chain to base phys.
    const bool hasData = bIsInitialUpdate || m_IsDirty;
    outBitStream->Write(hasData);
    if (hasData) {
        outBitStream->Write(m_Position.x);
        outBitStream->Write(m_Position.y);
        outBitStream->Write(m_Position.z);

        outBitStream->Write(m_Rotation.x);
        outBitStream->Write(m_Rotation.y);
        outBitStream->Write(m_Rotation.z);
        outBitStream->Write(m_Rotation.w);

        outBitStream->Write(m_Owner);
        outBitStream->Write(m_ProjectileType);

        outBitStream->Write(m_Velocity.x);
        outBitStream->Write(m_Velocity.y);
        outBitStream->Write(m_Velocity.z);

        // 0x00d19510 reads position and velocity a second time before the target.
        outBitStream->Write(m_Position.x);
        outBitStream->Write(m_Position.y);
        outBitStream->Write(m_Position.z);

        outBitStream->Write(m_Velocity.x);
        outBitStream->Write(m_Velocity.y);
        outBitStream->Write(m_Velocity.z);

        outBitStream->Write(m_Target);           // 64 bits (FUN_00d92060)
        if (m_Target != LWOOBJID_EMPTY) {
            outBitStream->Write(m_TrackingRadius);
        }

        m_IsDirty = false;
    }
}
