#include "PhysicsSystemComponent.h"
#include "Entity.h"

PhysicsSystemComponent::PhysicsSystemComponent(Entity* parent) : Component(parent) {
    m_Position = parent->GetDefaultPosition();
    m_Rotation = parent->GetDefaultRotation();
}

PhysicsSystemComponent::~PhysicsSystemComponent() {
}

void PhysicsSystemComponent::Serialize(RakNet::BitStream* outBitStream, bool bIsInitialUpdate, unsigned int& flags) {
    // LWOPhysicsSystemComponent slot-5: hasTransform flag gates pos/rot.
    const bool hasTransform = bIsInitialUpdate || m_IsDirty;
    outBitStream->Write(hasTransform);
    if (hasTransform) {
        outBitStream->Write(m_Position.x);
        outBitStream->Write(m_Position.y);
        outBitStream->Write(m_Position.z);

        outBitStream->Write(m_Rotation.x);
        outBitStream->Write(m_Rotation.y);
        outBitStream->Write(m_Rotation.z);
        outBitStream->Write(m_Rotation.w);

        m_IsDirty = false;
    }
}
