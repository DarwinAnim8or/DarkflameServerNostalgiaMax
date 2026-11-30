#include "VehiclePhysicsAltComponent.h"
#include "Entity.h"

VehiclePhysicsAltComponent::VehiclePhysicsAltComponent(Entity* parent) : Component(parent) {
    m_Position = parent->GetDefaultPosition();
    m_Rotation = parent->GetDefaultRotation();
}

VehiclePhysicsAltComponent::~VehiclePhysicsAltComponent() {
}

void VehiclePhysicsAltComponent::Serialize(RakNet::BitStream* outBitStream, bool bIsInitialUpdate, unsigned int& flags) {
    // LWOBasePhysComponent transform: leading dirty bit, then pos/rot/onGround + flag-gated velocities/platform.
    outBitStream->Write(bIsInitialUpdate || m_DirtyPosition);
    if (bIsInitialUpdate || m_DirtyPosition) {
        outBitStream->Write(m_Position.x);
        outBitStream->Write(m_Position.y);
        outBitStream->Write(m_Position.z);

        outBitStream->Write(m_Rotation.x);
        outBitStream->Write(m_Rotation.y);
        outBitStream->Write(m_Rotation.z);
        outBitStream->Write(m_Rotation.w);

        outBitStream->Write(m_IsOnGround);

        outBitStream->Write(bIsInitialUpdate || m_DirtyVelocity);
        if (bIsInitialUpdate || m_DirtyVelocity) {
            outBitStream->Write(m_Velocity.x);
            outBitStream->Write(m_Velocity.y);
            outBitStream->Write(m_Velocity.z);
        }

        outBitStream->Write0(); // angular velocity
        outBitStream->Write0(); // platform

        m_DirtyPosition = false;
        m_DirtyVelocity = false;
    }
}
