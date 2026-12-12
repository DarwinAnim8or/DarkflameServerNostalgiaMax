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

#include <algorithm>
#include <cmath>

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
    m_LastSimTime = std::chrono::steady_clock::now();

    if (m_Path == nullptr) {
        Game::logger->Log("MovingPlatformComponent", "Path not found: %s\n", pathName.c_str());
    }

    // Alpha: the client moves the platform along the path itself, starting from the waypoint the server serializes
    // and unlocking LWOPlatformComponent::Run() once PlatformResync (694) arrives on PhysicsComponentReady.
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

void MovingPlatformComponent::SetStoppedInitial() {
    m_PathingStopped = true;
    m_LastSimTime = std::chrono::steady_clock::now();
    if (auto* mover = static_cast<MoverSubComponent*>(m_MoverSubComponent)) {
        mover->mState = MovementPlatformState::Stopped;
    }
}

uint32_t MovingPlatformComponent::NextWaypoint(uint32_t cur, bool reversed, bool& outNewReversed) const {
    outNewReversed = reversed;
    if (m_Path == nullptr || m_Path->pathWaypoints.size() < 2) return cur;

    const uint32_t count = static_cast<uint32_t>(m_Path->pathWaypoints.size());
    // Matches alpha FUN_00d0aa80 (next index) + FUN_00d0abc0 (bounce direction flip on arrival).
    int32_t next = reversed ? static_cast<int32_t>(cur) - 1 : static_cast<int32_t>(cur) + 1;
    if (next < 0) {
        if (m_Path->pathBehavior == PathBehavior::Once) {
            return cur;
        }
        if (m_Path->pathBehavior == PathBehavior::Bounce) {
            next = 1;
            outNewReversed = false;
        } else {
            next = static_cast<int32_t>(count) - 1;
        }
    } else if (static_cast<uint32_t>(next) >= count) {
        if (m_Path->pathBehavior == PathBehavior::Once) {
            return cur;
        }
        if (m_Path->pathBehavior == PathBehavior::Bounce) {
            next = static_cast<int32_t>(count) - 2;
            outNewReversed = true;
        } else {
            next = 0;
        }
    }
    return static_cast<uint32_t>(next);
}

float MovingPlatformComponent::SegmentTravelTime(uint32_t from, uint32_t to) const {
    if (m_Path == nullptr || from >= m_Path->pathWaypoints.size() || to >= m_Path->pathWaypoints.size()) return 0.0f;
    const auto& a = m_Path->pathWaypoints[from];
    const auto& b = m_Path->pathWaypoints[to];
    const float d = Vector3::Distance(a.position, b.position);
    if (d <= 1e-4f) return 0.0f;
    const float vi = a.movingPlatform.speed > 1e-4f ? a.movingPlatform.speed : 1.0f;
    const float vf = b.movingPlatform.speed > 1e-4f ? b.movingPlatform.speed : 1.0f;
    // Constant acceleration a = (vf^2 - vi^2) / (2d) (FUN_006676e0) => T = (vf - vi) / a = 2d / (vi + vf).
    return (2.0f * d) / (vi + vf);
}

float MovingPlatformComponent::ComputeCycleDuration() const {
    if (m_Path == nullptr || m_Path->pathWaypoints.size() < 2 || m_Path->pathBehavior == PathBehavior::Once) return 0.0f;

    const auto* mover = static_cast<const MoverSubComponent*>(m_MoverSubComponent);
    if (mover == nullptr) return 0.0f;

    const uint32_t startIdx = mover->mCurrentWaypointIndex;
    const bool startRev = mover->mInReverse;
    uint32_t cur = startIdx;
    bool rev = startRev;
    float total = 0.0f;
    const size_t maxSteps = m_Path->pathWaypoints.size() * 2 + 2;
    for (size_t step = 0; step < maxSteps; ++step) {
        bool nextRev = rev;
        const uint32_t next = NextWaypoint(cur, rev, nextRev);
        if (next == cur) return 0.0f;
        total += std::max(0.0f, m_Path->pathWaypoints[cur].movingPlatform.wait);
        total += SegmentTravelTime(cur, next);
        cur = next;
        rev = nextRev;
        if (cur == startIdx && rev == startRev) return total;
    }
    return 0.0f;
}

void MovingPlatformComponent::AdvanceSimulation() {
    const auto now = std::chrono::steady_clock::now();
    auto* mover = static_cast<MoverSubComponent*>(m_MoverSubComponent);
    if (m_PathingStopped || m_Path == nullptr || m_Path->pathWaypoints.size() < 2 || mover == nullptr) {
        m_LastSimTime = now;
        return;
    }

    float dt = std::chrono::duration<float>(now - m_LastSimTime).count();
    m_LastSimTime = now;
    if (dt <= 0.0f) return;

    // For unbounded free-moving Loop/Bounce paths, reduce large elapsed times modulo one full cycle.
    if (mover->mDesiredWaypointIndex < 0 && m_Path->pathBehavior != PathBehavior::Once && dt > 60.0f) {
        const float cycle = ComputeCycleDuration();
        if (cycle > 1e-3f) {
            dt = std::fmod(dt, cycle);
        }
    }

    constexpr int kMaxSteps = 512;
    for (int step = 0; step < kMaxSteps && dt > 1e-6f; ++step) {
        const uint32_t cur = mover->mCurrentWaypointIndex;
        if (cur >= m_Path->pathWaypoints.size()) {
            mover->mCurrentWaypointIndex = 0;
            mover->mPercentBetweenPoints = 0.0f;
            mover->mIdleTimeElapsed = 0.0f;
            break;
        }

        // Desired waypoint / end-of-path check (matches FUN_00d0ae10).
        if (mover->mDesiredWaypointIndex >= 0 && cur == static_cast<uint32_t>(mover->mDesiredWaypointIndex) &&
            mover->mPercentBetweenPoints <= 1e-5f) {
            const bool stop = mover->mShouldStopAtDesiredWaypoint;
            mover->mDesiredWaypointIndex = -1;
            mover->mShouldStopAtDesiredWaypoint = false;
            if (stop) {
                m_PathingStopped = true;
                mover->mState = MovementPlatformState::Stopped;
                mover->mIdleTimeElapsed = 0.0f;
                break;
            }
        }

        bool nextRev = mover->mInReverse;
        const uint32_t next = NextWaypoint(cur, mover->mInReverse, nextRev);
        if (next == cur) {
            m_PathingStopped = true;
            mover->mState = MovementPlatformState::Stopped;
            mover->mPercentBetweenPoints = 0.0f;
            mover->mIdleTimeElapsed = 0.0f;
            break;
        }
        mover->mNextWaypointIndex = next;

        const auto& wpA = m_Path->pathWaypoints[cur];
        const auto& wpB = m_Path->pathWaypoints[next];

        // 1. Waypoint wait phase at percent == 0 (matches FUN_00d08de0 / FUN_00d09690).
        if (mover->mPercentBetweenPoints <= 1e-5f) {
            const float wait = std::max(0.0f, wpA.movingPlatform.wait);
            if (wait > 0.0f && mover->mIdleTimeElapsed < wait) {
                const float remWait = wait - mover->mIdleTimeElapsed;
                if (dt < remWait) {
                    mover->mIdleTimeElapsed += dt;
                    dt = 0.0f;
                    break;
                }
                dt -= remWait;
                mover->mIdleTimeElapsed = wait;
                if (dt <= 1e-6f) break;
            }
        }

        // 2. Travel phase along segment cur -> next (matches FUN_00d0be10 / FUN_006676e0 / FUN_00667720).
        const float d = Vector3::Distance(wpA.position, wpB.position);
        const float vi = wpA.movingPlatform.speed > 1e-4f ? wpA.movingPlatform.speed : 1.0f;
        const float vf = wpB.movingPlatform.speed > 1e-4f ? wpB.movingPlatform.speed : 1.0f;
        const float dRem = d * (1.0f - mover->mPercentBetweenPoints);
        const float v0 = vi + (vf - vi) * mover->mPercentBetweenPoints;
        const float tRem = (dRem > 1e-4f) ? (2.0f * dRem) / (v0 + vf) : 0.0f;

        if (dt < tRem && d > 1e-4f) {
            const float acc = (dRem > 1e-4f) ? (vf * vf - v0 * v0) / (2.0f * dRem) : 0.0f;
            const float s = v0 * dt + 0.5f * acc * dt * dt;
            mover->mPercentBetweenPoints = std::clamp(mover->mPercentBetweenPoints + s / d, 0.0f, 1.0f);
            mover->mIdleTimeElapsed = 0.0f;
            dt = 0.0f;
            break;
        }

        // Arrived at `next`.
        dt -= tRem;
        mover->mCurrentWaypointIndex = next;
        mover->mInReverse = nextRev;
        mover->mPercentBetweenPoints = 0.0f;
        mover->mIdleTimeElapsed = 0.0f;

        // Check desired waypoint on arrival (FUN_00d0ae10).
        if (mover->mDesiredWaypointIndex >= 0 && next == static_cast<uint32_t>(mover->mDesiredWaypointIndex)) {
            const bool stop = mover->mShouldStopAtDesiredWaypoint;
            mover->mDesiredWaypointIndex = -1;
            mover->mShouldStopAtDesiredWaypoint = false;
            if (stop) {
                m_PathingStopped = true;
                mover->mState = MovementPlatformState::Stopped;
                break;
            }
        }
    }
}

void MovingPlatformComponent::Serialize(RakNet::BitStream* outBitStream, bool bIsInitialUpdate, unsigned int& flags) {
    // Alpha LWOPlatformComponent::Unserialize (0x00d080f0):
    //   bit hasPathName -> u8 length, wchar[length]            (+0x9c; only needed on construction: sending it on
    //                                                           updates clears +0x98 and re-runs SetupPath before
    //                                                           the new state is read)
    //   bit hasState    -> u32 waypoint (+0xc4), bit reversed (+0xce), bit stopped (+0xcc),
    //                      f32 percentBetweenPoints (+0xc8), f32 idleTime (+0xd0), bit (+0xd6),
    //                      bit hasDesired -> u32 desiredWaypoint (+0xd8), bit stopAtDesired (+0xdc),
    //                      bit hasIdleRotation -> quaternion
    AdvanceSimulation();

    const auto hasPath = bIsInitialUpdate && HasPath();
    outBitStream->Write(hasPath);
    if (hasPath) {
        const auto length = static_cast<uint8_t>(std::min<size_t>(m_PathName.size(), 255));
        outBitStream->Write(length);
        for (size_t i = 0; i < length; i++) {
            outBitStream->Write(static_cast<uint16_t>(m_PathName[i]));
        }
    }

    auto* mover = static_cast<MoverSubComponent*>(m_MoverSubComponent);
    const auto hasState = HasPath() && mover != nullptr;
    outBitStream->Write(hasState);
    if (hasState) {
        outBitStream->Write<uint32_t>(mover->mCurrentWaypointIndex);
        outBitStream->Write(mover->mInReverse);
        outBitStream->Write(m_PathingStopped);                       // stopped (+0xcc)
        outBitStream->Write<float_t>(mover->mPercentBetweenPoints);
        // On construction, send 0 for idleTime so FUN_00d088d0 leaves +0x70 at 0 before PlatformResync (694)
        // delivers the live idleTime on PhysicsComponentReady (PlatformResync does not reset +0x70).
        outBitStream->Write<float_t>(bIsInitialUpdate ? 0.0f : mover->mIdleTimeElapsed);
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
    AdvanceSimulation();
    auto* subComponent = static_cast<MoverSubComponent*>(m_MoverSubComponent);
    if (m_Path != nullptr && index >= m_Path->pathWaypoints.size()) return;

    if (subComponent->mCurrentWaypointIndex == index && subComponent->mPercentBetweenPoints <= 1e-4f) {
        if (stopAtWaypoint) {
            subComponent->mPercentBetweenPoints = 0.0f;
            subComponent->mIdleTimeElapsed = 0.0f;
            StopPathing();
            return;
        }
        subComponent->mDesiredWaypointIndex = -1;
        subComponent->mShouldStopAtDesiredWaypoint = false;
        StartPathing();
        return;
    }

    if (subComponent->mPercentBetweenPoints > 1e-4f && m_Path != nullptr && m_Path->pathWaypoints.size() >= 2) {
        bool nextRev = subComponent->mInReverse;
        const uint32_t next = NextWaypoint(subComponent->mCurrentWaypointIndex, subComponent->mInReverse, nextRev);
        const bool targetBehind = (index == subComponent->mCurrentWaypointIndex) ||
                                  (!subComponent->mInReverse && index < subComponent->mCurrentWaypointIndex) ||
                                  (subComponent->mInReverse && index > subComponent->mCurrentWaypointIndex);
        if (targetBehind && next != subComponent->mCurrentWaypointIndex) {
            // Mid-segment reversal: flip onto the opposite leg at the same world position so the client doesn't snap.
            subComponent->mCurrentWaypointIndex = next;
            subComponent->mNextWaypointIndex = next;
            subComponent->mPercentBetweenPoints = std::clamp(1.0f - subComponent->mPercentBetweenPoints, 0.0f, 1.0f);
            subComponent->mInReverse = !subComponent->mInReverse;
            subComponent->mIdleTimeElapsed = 0.0f;
        }
    } else {
        subComponent->mInReverse = index < subComponent->mCurrentWaypointIndex;
        subComponent->mPercentBetweenPoints = 0.0f;
        subComponent->mIdleTimeElapsed = 0.0f;
    }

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

    if (desiredIndex >= 0 && static_cast<uint32_t>(desiredIndex) == index && stopAtDesired) {
        StopPathing();
        return;
    }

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
    m_LastSimTime = std::chrono::steady_clock::now();

    EntityManager::Instance()->SerializeEntity(m_Parent);
}

float MovingPlatformComponent::GetTravelTime(uint32_t from, uint32_t to) const
{
    if (m_Path == nullptr || from >= m_Path->pathWaypoints.size() || to >= m_Path->pathWaypoints.size()) return 0.0f;

    return SegmentTravelTime(from, to) + std::max(0.0f, m_Path->pathWaypoints[from].movingPlatform.wait);
}

void MovingPlatformComponent::StartPathing() 
{
    // Alpha: client advances smoothly once unlocked by PlatformResync (694); server tracks elapsed time via
    // AdvanceSimulation() for late joiners and resync replies.
    m_PathingStopped = false;
    m_LastSimTime = std::chrono::steady_clock::now();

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
    AdvanceSimulation();

    auto* subComponent = static_cast<MoverSubComponent*>(m_MoverSubComponent);

    m_PathingStopped = true;
    m_LastSimTime = std::chrono::steady_clock::now();

    subComponent->mState = MovementPlatformState::Stopped;
    subComponent->mDesiredWaypointIndex = -1;
    subComponent->mShouldStopAtDesiredWaypoint = false;

    EntityManager::Instance()->SerializeEntity(m_Parent);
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

NiPoint3 MovingPlatformComponent::GetSimulatedPosition()
{
    AdvanceSimulation();

    auto* mover = static_cast<MoverSubComponent*>(m_MoverSubComponent);
    if (m_Path == nullptr || m_Path->pathWaypoints.empty() || mover == nullptr) return m_Parent->GetPosition();

    const auto count = m_Path->pathWaypoints.size();
    const auto cur = std::min<size_t>(mover->mCurrentWaypointIndex, count - 1);
    const auto next = std::min<size_t>(mover->mNextWaypointIndex, count - 1);
    const auto& a = m_Path->pathWaypoints[cur].position;
    if (cur == next || mover->mPercentBetweenPoints <= 1e-5f) return a;

    const auto& b = m_Path->pathWaypoints[next].position;
    const auto t = mover->mPercentBetweenPoints;
    return NiPoint3(a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t);
}

float MovingPlatformComponent::GetTimeToLastWaypoint() const
{
    const auto* mover = static_cast<const MoverSubComponent*>(m_MoverSubComponent);
    if (m_Path == nullptr || m_Path->pathWaypoints.size() < 2 || mover == nullptr) return 0.0f;

    float total = 0.0f;
    for (uint32_t i = mover->mCurrentWaypointIndex; i + 1 < m_Path->pathWaypoints.size(); i++) {
        total += GetTravelTime(i, i + 1);
    }
    return total;
}

size_t MovingPlatformComponent::GetLastWaypointIndex() const
{
    return m_Path->pathWaypoints.size() - 1;
}

MoverSubComponent* MovingPlatformComponent::GetMoverSubComponent() const
{
    return static_cast<MoverSubComponent*>(m_MoverSubComponent);
}
