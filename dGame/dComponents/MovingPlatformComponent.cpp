/*
 * Darkflame Universe
 * Copyright 2019
 */

#include "MovingPlatformComponent.h"
#include "BitStream.h"
#include "GeneralUtils.h"
#include "dZoneManager.h"
#include "EntityManager.h"
#include "dLogger.h"
#include "GameMessages.h"
#include "CppScripts.h"
#include "SimplePhysicsComponent.h"

MoverSubComponent::MoverSubComponent(const NiPoint3& startPos) {
    mPosition = {};

	mState = MovementPlatformState::Stopped;
    mDesiredWaypointIndex = 0; // -1;
    mInReverse = false;
    mShouldStopAtDesiredWaypoint = false;
    
    mPercentBetweenPoints = 0.0f;
    
    mCurrentWaypointIndex = 0;
    mNextWaypointIndex = 0; //mCurrentWaypointIndex + 1;
    
    mIdleTimeElapsed = 0.0f;
}

MoverSubComponent::~MoverSubComponent() = default;

void MoverSubComponent::Serialize(RakNet::BitStream* outBitStream, bool bIsInitialUpdate, unsigned int& flags) const {
    outBitStream->Write<bool>(true);

    outBitStream->Write<uint32_t>(static_cast<uint32_t>(mState));
    outBitStream->Write<int32_t>(mDesiredWaypointIndex);
    outBitStream->Write(mShouldStopAtDesiredWaypoint);
    outBitStream->Write(mInReverse);
    
    outBitStream->Write<float_t>(mPercentBetweenPoints);

    outBitStream->Write<float_t>(mPosition.x);
    outBitStream->Write<float_t>(mPosition.y);
    outBitStream->Write<float_t>(mPosition.z);
    
    outBitStream->Write<uint32_t>(mCurrentWaypointIndex);
    outBitStream->Write<uint32_t>(mNextWaypointIndex);
    
    outBitStream->Write<float_t>(mIdleTimeElapsed);
    outBitStream->Write<float_t>(0.0f); // Move time elapsed
}

//------------- MovingPlatformComponent below --------------

MovingPlatformComponent::MovingPlatformComponent(Entity* parent, const std::string& pathName) : Component(parent) {
    m_MoverSubComponentType = eMoverSubComponentType::mover;
    m_MoverSubComponent = new MoverSubComponent(m_Parent->GetDefaultPosition());
    m_PathName = GeneralUtils::ASCIIToUTF16(pathName);
    m_Path = dZoneManager::Instance()->GetZone()->GetPath(pathName);
    m_NoAutoStart = false;

    if (m_Path == nullptr) {
        Game::logger->Log("MovingPlatformComponent", "Path not found: %s\n", pathName.c_str());
    }

    // Alpha: the client moves the platform along the path itself, starting from the waypoint the server serializes.
    // Level objects give it as attached_path_start (e.g. the AG bus door, Battle_Bus_Door, starts at waypoint 1).
    auto* mover = static_cast<MoverSubComponent*>(m_MoverSubComponent);
    mover->mDesiredWaypointIndex = -1;
    mover->mShouldStopAtDesiredWaypoint = false;
    if (m_Parent->HasVar(u"attached_path_start")) {
        const auto start = m_Parent->GetVarAs<int32_t>(u"attached_path_start");
        if (start >= 0 && (m_Path == nullptr || static_cast<size_t>(start) < m_Path->pathWaypoints.size())) {
            mover->mCurrentWaypointIndex = static_cast<uint32_t>(start);
            mover->mNextWaypointIndex = static_cast<uint32_t>(start);
        }
    }
}

MovingPlatformComponent::~MovingPlatformComponent() {
    delete static_cast<MoverSubComponent*>(m_MoverSubComponent);
}

void MovingPlatformComponent::Serialize(RakNet::BitStream* outBitStream, bool bIsInitialUpdate, unsigned int& flags) {
    // Alpha LWOPlatformComponent::Unserialize (0x00d080f0):
    //   bit hasPathName -> u8 length, wchar[length]            (+0x9c; the ONLY way the client gets the path:
    //                                                           LoadConfigData 0x00d07640 never reads attached_path,
    //                                                           and SetupPath 0x00d09590 needs this name)
    //   bit hasState    -> u32 waypoint (+0xc4), bit reversed (+0xce), bit stopped (+0xcc, Run/SetupPath do
    //                      nothing while set), f32 percentBetweenPoints (+0xc8), f32 idleTime (+0xd0), bit (+0xd6),
    //                      bit hasDesired -> u32 desiredWaypoint (+0xd8), bit stopAtDesired (+0xdc)
    //                        (checked every Run by 0x00d0ae10: arriving there fires ArrivedAtDesiredWaypoint and,
    //                         if stopAtDesired, sets stopped),
    //                      bit hasIdleRotation -> quaternion
    // The client then moves the platform along the path on its own (PredictValues 0x00d0bd20, waypoint speed and
    // wait from the path). Not sending the path name (the old m_Serialize == false default) left every platform,
    // like the AG bus door, frozen.
    const auto hasPath = m_Path != nullptr && !m_PathName.empty();
    outBitStream->Write(hasPath);
    if (hasPath) {
        const auto length = static_cast<uint8_t>(std::min<size_t>(m_PathName.size(), 255));
        outBitStream->Write(length);
        for (size_t i = 0; i < length; i++) {
            outBitStream->Write(static_cast<uint16_t>(m_PathName[i]));
        }
    }

    auto* mover = static_cast<MoverSubComponent*>(m_MoverSubComponent);
    const auto hasState = hasPath && mover != nullptr;
    outBitStream->Write(hasState);
    if (hasState) {
        outBitStream->Write<uint32_t>(mover->mCurrentWaypointIndex);
        outBitStream->Write(mover->mInReverse);
        outBitStream->Write(m_PathingStopped);                       // stopped
        outBitStream->Write<float_t>(mover->mPercentBetweenPoints);
        outBitStream->Write<float_t>(mover->mIdleTimeElapsed);
        outBitStream->Write0();                                      // +0xd6
        const bool hasDesired = mover->mDesiredWaypointIndex >= 0;
        outBitStream->Write(hasDesired);
        if (hasDesired) {
            outBitStream->Write<uint32_t>(static_cast<uint32_t>(mover->mDesiredWaypointIndex));
            outBitStream->Write(mover->mShouldStopAtDesiredWaypoint);
        }
        outBitStream->Write0();                                      // hasIdleRotation
    }
}


void MovingPlatformComponent::OnRebuildInitilized() {
    StopPathing();
}

void MovingPlatformComponent::OnCompleteRebuild() {
    if (m_NoAutoStart)
        return;

    StartPathing();
}

void MovingPlatformComponent::SetMovementState(MovementPlatformState value) 
{
    auto* subComponent = static_cast<MoverSubComponent*>(m_MoverSubComponent);

    subComponent->mState = value;

    EntityManager::Instance()->SerializeEntity(m_Parent);
}

void MovingPlatformComponent::GotoWaypoint(uint32_t index, bool stopAtWaypoint) 
{
    auto* subComponent = static_cast<MoverSubComponent*>(m_MoverSubComponent);

    // Alpha: the client drives the platform; tell it where to go (serialized desired waypoint, see Serialize).
    subComponent->mDesiredWaypointIndex = static_cast<int32_t>(index);
    subComponent->mShouldStopAtDesiredWaypoint = stopAtWaypoint;

    StartPathing();
}

void MovingPlatformComponent::SetAlphaPathState(uint32_t index, int32_t desiredIndex, bool stopAtDesired)
{
    auto* subComponent = static_cast<MoverSubComponent*>(m_MoverSubComponent);

    if (m_Path != nullptr && index >= m_Path->pathWaypoints.size()) index = 0;

    subComponent->mCurrentWaypointIndex = index;
    subComponent->mNextWaypointIndex = index;
    subComponent->mPercentBetweenPoints = 0.0f;
    subComponent->mIdleTimeElapsed = 0.0f;
    subComponent->mDesiredWaypointIndex = desiredIndex;
    subComponent->mShouldStopAtDesiredWaypoint = stopAtDesired;
    // Head the right way along the path towards the desired waypoint.
    if (desiredIndex >= 0) subComponent->mInReverse = static_cast<uint32_t>(desiredIndex) < index;

    StartPathing();
}

void MovingPlatformComponent::SetCurrentWaypoint(uint32_t index)
{
    auto* subComponent = static_cast<MoverSubComponent*>(m_MoverSubComponent);

    if (m_Path != nullptr && index >= m_Path->pathWaypoints.size()) return;

    subComponent->mCurrentWaypointIndex = index;
    subComponent->mNextWaypointIndex = index;
    subComponent->mPercentBetweenPoints = 0.0f;
    subComponent->mIdleTimeElapsed = 0.0f;

    EntityManager::Instance()->SerializeEntity(m_Parent);
}

float MovingPlatformComponent::GetTravelTime(uint32_t from, uint32_t to) const
{
    if (m_Path == nullptr || from >= m_Path->pathWaypoints.size() || to >= m_Path->pathWaypoints.size()) return 0.0f;

    const auto& a = m_Path->pathWaypoints[from];
    const auto& b = m_Path->pathWaypoints[to];
    const float speed = a.movingPlatform.speed > 0.0f ? a.movingPlatform.speed : 1.0f;

    return Vector3::Distance(a.position, b.position) / speed + a.movingPlatform.wait;
}

void MovingPlatformComponent::StartPathing() 
{
    // Alpha: no server-side simulation. The client advances the platform from the serialized state on its own
    // (LWOPlatformComponent::Run 0x00d08b10); a server that re-sent its own estimate would make it snap.
    m_PathingStopped = false;

    auto* subComponent = static_cast<MoverSubComponent*>(m_MoverSubComponent);
    subComponent->mState = MovementPlatformState::Moving;

    EntityManager::Instance()->SerializeEntity(m_Parent);
}

void MovingPlatformComponent::ContinuePathing()
{
    auto* subComponent = static_cast<MoverSubComponent*>(m_MoverSubComponent);
    
    subComponent->mState = MovementPlatformState::Stationary;

    subComponent->mCurrentWaypointIndex = subComponent->mNextWaypointIndex;

    NiPoint3 targetPosition;
    uint32_t pathSize;
    PathBehavior behavior;

    if (m_Path != nullptr) {
        const auto& currentWaypoint = m_Path->pathWaypoints[subComponent->mCurrentWaypointIndex];
        const auto& nextWaypoint = m_Path->pathWaypoints[subComponent->mNextWaypointIndex];

        subComponent->mPosition = currentWaypoint.position;
        subComponent->mSpeed = currentWaypoint.movingPlatform.speed;
        subComponent->mWaitTime = currentWaypoint.movingPlatform.wait; // + 2;

        pathSize = m_Path->pathWaypoints.size() - 1;

        behavior = static_cast<PathBehavior>(m_Path->pathBehavior);

        targetPosition = nextWaypoint.position;
    }
    else
    {
        subComponent->mPosition = m_Parent->GetPosition();
        subComponent->mSpeed = 1.0f;
        subComponent->mWaitTime = 2.0f;

        targetPosition = m_Parent->GetPosition() + NiPoint3(0.0f, 10.0f, 0.0f);

        pathSize = 1;
        behavior = PathBehavior::Loop;
    }

    if (m_Parent->GetLOT() == 9483)
    {
        behavior = PathBehavior::Bounce;
    }
    else
    {
        return;
    }

    if (subComponent->mCurrentWaypointIndex >= pathSize)
    {
        subComponent->mCurrentWaypointIndex = pathSize;
        switch (behavior)
        {
        case PathBehavior::Once:
            EntityManager::Instance()->SerializeEntity(m_Parent);
            return;
        
        case PathBehavior::Bounce:
            subComponent->mInReverse = true;
            break;

        case PathBehavior::Loop:
            subComponent->mNextWaypointIndex = 0;
            break;
            
        default:
            break;
        }
    }
    else if (subComponent->mCurrentWaypointIndex == 0)
    {
        subComponent->mInReverse = false;
    }

    if (subComponent->mInReverse)
    {
        subComponent->mNextWaypointIndex = subComponent->mCurrentWaypointIndex - 1;
    }
    else
    {
        subComponent->mNextWaypointIndex = subComponent->mCurrentWaypointIndex + 1;
    }

    /*
    subComponent->mNextWaypointIndex = 0;
    subComponent->mCurrentWaypointIndex = 1;
    */

    //GameMessages::SendPlatformResync(m_Parent, UNASSIGNED_SYSTEM_ADDRESS);

    if (subComponent->mCurrentWaypointIndex == subComponent->mDesiredWaypointIndex)
    {
        // TODO: Send event?
        StopPathing();

        return;
    }

    m_Parent->CancelCallbackTimers();

    m_Parent->AddCallbackTimer(subComponent->mWaitTime, [this]
    {
        SetMovementState(MovementPlatformState::Moving);
    });

    auto travelTime = Vector3::Distance(targetPosition, subComponent->mPosition) / subComponent->mSpeed + 1.5;

    if (m_Parent->GetLOT() == 9483)
    {
        travelTime += 20;
    }

    const auto travelNext = subComponent->mWaitTime + travelTime;

    m_Parent->AddCallbackTimer(travelTime, [subComponent, this] {
        for (CppScripts::Script* script : CppScripts::GetEntityScripts(m_Parent)) {
            script->OnWaypointReached(m_Parent, subComponent->mNextWaypointIndex);
        }
    });

    m_Parent->AddCallbackTimer(travelNext, [this]
    {
        ContinuePathing();
    });

    EntityManager::Instance()->SerializeEntity(m_Parent);
}

void MovingPlatformComponent::StopPathing()
{
    //m_Parent->CancelCallbackTimers();

    auto* subComponent = static_cast<MoverSubComponent*>(m_MoverSubComponent);

    m_PathingStopped = true;

    subComponent->mState = MovementPlatformState::Stopped;
    subComponent->mDesiredWaypointIndex = -1;
    subComponent->mShouldStopAtDesiredWaypoint = false;

    EntityManager::Instance()->SerializeEntity(m_Parent);

    //GameMessages::SendPlatformResync(m_Parent, UNASSIGNED_SYSTEM_ADDRESS);
}

void MovingPlatformComponent::SetSerialized(bool value) 
{
    m_Serialize = value;
}

bool MovingPlatformComponent::GetNoAutoStart() const
{
    return m_NoAutoStart;
}

void MovingPlatformComponent::SetNoAutoStart(const bool value) 
{
    m_NoAutoStart = value;
}

void MovingPlatformComponent::WarpToWaypoint(size_t index)
{
    const auto& waypoint = m_Path->pathWaypoints[index];

    m_Parent->SetPosition(waypoint.position);
    m_Parent->SetRotation(waypoint.rotation);

    EntityManager::Instance()->SerializeEntity(m_Parent);
}

size_t MovingPlatformComponent::GetLastWaypointIndex() const
{
    return m_Path->pathWaypoints.size() - 1;
}

MoverSubComponent* MovingPlatformComponent::GetMoverSubComponent() const
{
    return static_cast<MoverSubComponent*>(m_MoverSubComponent);
}
