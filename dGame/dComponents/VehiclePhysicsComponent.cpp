#include "VehiclePhysicsComponent.h"
#include "EntityManager.h"

VehiclePhysicsComponent::VehiclePhysicsComponent(Entity* parent) : Component(parent)
{
	m_Position = NiPoint3::ZERO;
	m_Rotation = NiQuaternion::IDENTITY;
	m_Velocity = NiPoint3::ZERO;
	m_AngularVelocity = NiPoint3::ZERO;
	m_IsOnGround = true;
	m_IsOnRail = false;
	m_DirtyPosition = true;
	m_DirtyVelocity = true;
	m_DirtyAngularVelocity = true;
}

VehiclePhysicsComponent::~VehiclePhysicsComponent() 
{
    
}

void VehiclePhysicsComponent::SetPosition(const NiPoint3& pos) 
{
    m_Position = pos;
}

void VehiclePhysicsComponent::SetRotation(const NiQuaternion& rot) 
{
	m_DirtyPosition = true;
    m_Rotation = rot;
}

void VehiclePhysicsComponent::SetVelocity(const NiPoint3& vel) 
{
	m_DirtyPosition = true;
    m_Velocity = vel;
}

void VehiclePhysicsComponent::SetAngularVelocity(const NiPoint3& vel) 
{
	m_DirtyPosition = true;
    m_AngularVelocity = vel;
}

void VehiclePhysicsComponent::SetIsOnGround(bool val) 
{
	m_DirtyPosition = true;
    m_IsOnGround = val;
}

void VehiclePhysicsComponent::SetIsOnRail(bool val) 
{
	m_DirtyPosition = true;
    m_IsOnRail = val;
}

void VehiclePhysicsComponent::SetDirtyPosition(bool val) 
{
    m_DirtyPosition = val;
}

void VehiclePhysicsComponent::SetDirtyVelocity(bool val) 
{
    m_DirtyVelocity = val;
}

void VehiclePhysicsComponent::SetDirtyAngularVelocity(bool val) 
{
    m_DirtyAngularVelocity = val;
}

void VehiclePhysicsComponent::Serialize(RakNet::BitStream* outBitStream, bool bIsInitialUpdate, unsigned int& flags)
{
    // Alpha LWOHavokVehiclePhysicsComponent::Unserialize (0x00caa760):
    //   LWOBasePhysComponent::Unserialize (0x00c451f0): dirty bit, then the virtual construction read, which for
    //   this class is 0x00caa6b0 = base transform (0x00c459b0) + time408:32 + time40c:32 + flag411:1 + flag410:1;
    //   then a wheel-lock bit, plus a second bit only when the first is set.
    // Dirty flags are left as the 1.10.64 code had them (not cleared here).
    const bool dirty = bIsInitialUpdate || m_DirtyPosition || m_DirtyVelocity || m_DirtyAngularVelocity;
    outBitStream->Write(dirty);

    if (dirty)
    {
        outBitStream->Write(m_Position.x);
        outBitStream->Write(m_Position.y);
        outBitStream->Write(m_Position.z);

        // Quaternion is read x, y, z, w (NiQuaternion stores w first, so write the members explicitly).
        outBitStream->Write(m_Rotation.x);
        outBitStream->Write(m_Rotation.y);
        outBitStream->Write(m_Rotation.z);
        outBitStream->Write(m_Rotation.w);

        outBitStream->Write(m_IsOnGround);

        const bool hasVelocity = m_Velocity.x != 0.0f || m_Velocity.y != 0.0f || m_Velocity.z != 0.0f;
        outBitStream->Write(hasVelocity);
        if (hasVelocity)
        {
            outBitStream->Write(m_Velocity.x);
            outBitStream->Write(m_Velocity.y);
            outBitStream->Write(m_Velocity.z);
        }

        const bool hasAngularVelocity = m_AngularVelocity.x != 0.0f || m_AngularVelocity.y != 0.0f || m_AngularVelocity.z != 0.0f;
        outBitStream->Write(hasAngularVelocity);
        if (hasAngularVelocity)
        {
            outBitStream->Write(m_AngularVelocity.x);
            outBitStream->Write(m_AngularVelocity.y);
            outBitStream->Write(m_AngularVelocity.z);
        }

        outBitStream->Write0(); // hasPlatform

        // Havok vehicle construction tail
        outBitStream->Write<uint32_t>(0); // time408
        outBitStream->Write<uint32_t>(0); // time40c
        outBitStream->Write0();           // flag411
        outBitStream->Write0();           // flag410

    }

    outBitStream->Write0(); // wheel-lock bit (0 => no second bit)
}


void VehiclePhysicsComponent::Update(float deltaTime) 
{
    if (m_SoftUpdate > 5)
    {
        EntityManager::Instance()->SerializeEntity(m_Parent);

        m_SoftUpdate = 0;
    }
    else
    {
        m_SoftUpdate += deltaTime;
    }
}
