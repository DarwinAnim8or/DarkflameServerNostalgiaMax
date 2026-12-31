#include "MovementAIComponent.h"

#include <algorithm>
#include <utility>
#include <cmath>

#include "ControllablePhysicsComponent.h"
#include "BaseCombatAIComponent.h"
#include "dpCommon.h"
#include "dpWorld.h"
#include "EntityManager.h"
#include "PetComponent.h"
#include "SimplePhysicsComponent.h"
#include "DetourCrowd.h"
#include "DetourNavMeshQuery.h"

std::map<LOT, float> MovementAIComponent::m_PhysicsSpeedCache = {};

// How often clients are told where a moving entity is. The alpha client dead-reckons from the last position + velocity
// (LWOBasePhysComponent::PredictFrameStats 0x00c49500) and glides towards that; once it is 15 units off it snaps, and
// after 6.4 s without an update it goes back to the last position it was sent. 200 ms is the client's own move packet
// interval.
static constexpr float MOVE_SYNC_INTERVAL = 0.2f;

MovementAIComponent::MovementAIComponent(Entity* parent, MovementAIInfo info) : Component(parent) {
	m_Info = std::move(info);
	m_Done = true;

	m_BaseCombatAI = nullptr;
	
	m_BaseCombatAI = reinterpret_cast<BaseCombatAIComponent*>(m_Parent->GetComponent(COMPONENT_TYPE_BASE_COMBAT_AI));

	//Try and fix the insane values:
	if (m_Info.wanderRadius > 5.0f) m_Info.wanderRadius = m_Info.wanderRadius * 0.5f;
	if (m_Info.wanderRadius > 8.0f) m_Info.wanderRadius = 8.0f;
	if (m_Info.wanderSpeed > 0.5f) m_Info.wanderSpeed = m_Info.wanderSpeed * 0.5f;

	m_BaseSpeed = GetBaseSpeed(m_Parent->GetLOT());

	m_NextWaypoint = GetCurrentPosition();
	m_Acceleration = 0.4f;
	m_Interrupted = false;
	m_PullPoint = {};
	m_HaltDistance = 0;
	m_Timer = 0;
	m_CurrentSpeed = 0;
	m_Speed = 0;
	m_TotalTime = 0;
	m_LockRotation = false;
}

MovementAIComponent::~MovementAIComponent() {
	ReleaseCrowdAgent();
}

void MovementAIComponent::Update(const float deltaTime) {
	if (m_Interrupted)
	{
		const auto source = GetCurrentWaypoint();

		const auto speed = deltaTime * 2.5f;
		
		NiPoint3 velocity;

		velocity.x = (m_PullPoint.x - source.x) * speed;
		velocity.y = (m_PullPoint.y - source.y) * speed;
		velocity.z = (m_PullPoint.z - source.z) * speed;

		SetPosition(source + velocity);

		if (Vector3::DistanceSquared(GetCurrentPosition(), m_PullPoint) < 2 * 2)
		{
			m_Interrupted = false;
		}

		return;
	}

	if (m_CrowdAgent >= 0)
	{
		UpdateCrowd(deltaTime);

		return;
	}
	
	if (AtFinalWaypoint()) // Are we done?
	{
		return;
	}

	if (m_HaltDistance > 0)
	{
		if (Vector3::DistanceSquared(ApproximateLocation(), GetDestination()) < m_HaltDistance * m_HaltDistance) // Prevent us from hugging the target
		{
			Stop();

			return;
		}
	}

	if (m_Timer > 0)
	{
		m_Timer -= deltaTime;

		if (m_Timer > 0)
		{
			// Keep our position current between waypoints: loot, targeting and collision all read it.
			SetPosition(GetLegPosition());

			m_SyncTimer -= deltaTime;

			if (m_SyncTimer <= 0)
			{
				m_SyncTimer = MOVE_SYNC_INTERVAL;

				SetVelocity(m_LegVelocity);

				EntityManager::Instance()->SerializeEntity(m_Parent);
			}

			return;
		}

		m_Timer = 0;
	}

	const auto source = GetCurrentWaypoint();
	
	SetPosition(source);

	NiPoint3 velocity = NiPoint3::ZERO;

	// Paths repeat their first and last points. Skip those, or clients are told to stand still for a frame at each.
	auto hasWaypoint = AdvanceWaypointIndex();

	while (hasWaypoint && Vector3::DistanceSquared(GetCurrentWaypoint(), source) < 0.05f * 0.05f)
	{
		hasWaypoint = AdvanceWaypointIndex();
	}

	if (hasWaypoint) // Do we have another waypoint to seek?
	{
		if (m_Speed * m_BaseSpeed <= 0) // Would never get there
		{
			Stop();

			return;
		}

		m_NextWaypoint = GetCurrentWaypoint();

		// This used to ramp up once per waypoint, so anything that re-paths often (pets) never got up to speed.
		m_CurrentSpeed = m_Speed;

		const auto speed = m_CurrentSpeed * m_BaseSpeed;

		const auto delta = m_NextWaypoint - source;

		// Normalize the vector
		const auto length = sqrtf(delta.x * delta.x + delta.y * delta.y + delta.z * delta.z);

		if (length > 0)
		{
			velocity.x = (delta.x / length) * speed;
			velocity.y = (delta.y / length) * speed;
			velocity.z = (delta.z / length) * speed;
		}

		// Calclute the time it will take to reach the next waypoint with the current speed
		m_TotalTime = m_Timer = length / speed;
		
		SetRotation(NiQuaternion::LookAt(source, m_NextWaypoint));
	}
	else
	{
		// Check if there are more waypoints in the queue, if so set our next destination to the next waypoint
		if (!m_Queue.empty())
		{
			SetDestination(m_Queue.top());

			m_Queue.pop();

			return; // The next update starts that leg; no need to have clients stop in between.
		}
		else
		{
			// We have reached our final waypoint
			Stop();

			m_ScriptedPath = false;

			if (m_PathFinishedCallback) {
				const auto callback = m_PathFinishedCallback;
				callback();
			}

			return;
		}
	}
	
	m_LegStart = source;
	m_LegVelocity = velocity;
	m_SyncTimer = MOVE_SYNC_INTERVAL;

	SetVelocity(velocity);

	EntityManager::Instance()->SerializeEntity(m_Parent);
}

const MovementAIInfo& MovementAIComponent::GetInfo() const
{
	return m_Info;
}

bool MovementAIComponent::AdvanceWaypointIndex()
{
	if (m_PathIndex >= m_CurrentPath.size())
	{
		return false;
	}
	
	m_PathIndex++;

	return true;
}

NiPoint3 MovementAIComponent::GetCurrentWaypoint() const
{
	if (m_PathIndex >= m_CurrentPath.size())
	{
		return GetCurrentPosition();
	}

	return m_CurrentPath[m_PathIndex];
}

NiPoint3 MovementAIComponent::GetNextWaypoint() const
{
	return m_NextWaypoint;
}

NiPoint3 MovementAIComponent::GetCurrentPosition() const
{
	return m_Parent->GetPosition();
}

NiPoint3 MovementAIComponent::GetLegPosition() const
{
	if (m_TotalTime <= 0) // Not underway yet
	{
		return GetCurrentPosition();
	}

	const auto factor = (m_TotalTime - m_Timer) / m_TotalTime;

	return NiPoint3(
		m_LegStart.x + factor * (m_NextWaypoint.x - m_LegStart.x),
		m_LegStart.y + factor * (m_NextWaypoint.y - m_LegStart.y),
		m_LegStart.z + factor * (m_NextWaypoint.z - m_LegStart.z)
	);
}

NiPoint3 MovementAIComponent::ApproximateLocation() const
{
	auto source = GetCurrentPosition();
	
	if (m_Done || m_CrowdAgent >= 0) // The crowd moves the entity every frame, so its position is already current.
	{
		return source;
	}
	
	NiPoint3 approximation = GetLegPosition();
	
	if (dpWorld::Instance().IsLoaded())
	{
		approximation.y = dpWorld::Instance().GetHeightAtPoint(approximation);
	}

	return approximation;
}

bool MovementAIComponent::Warp(const NiPoint3& point) 
{
	Stop();

	ReleaseCrowdAgent(); // Re-placed at the new spot on the next SetDestination.
	
	NiPoint3 destination = point;

	if (dpWorld::Instance().IsLoaded())
	{
		destination.y = dpWorld::Instance().GetHeightAtPoint(point);

		if (std::abs(destination.y - point.y) > 3)
		{
			return false;
		}
	}

	SetPosition(destination);

	EntityManager::Instance()->SerializeEntity(m_Parent);

	return true;
}

float MovementAIComponent::GetTimer() const
{
	return m_Timer;
}

bool MovementAIComponent::AtFinalWaypoint() const
{
	return m_Done;
}

void MovementAIComponent::Stop()
{
	if (m_Done)
	{
		return;
	}

	if (m_CrowdAgent >= 0)
	{
		dpWorld::Instance().ResetCrowdAgentTarget(m_CrowdAgent);

		m_LastSentVelocity = NiPoint3::ZERO;
		m_LastSentPosition = GetCurrentPosition();
		m_CrowdSyncTimer = MOVE_SYNC_INTERVAL;
		m_CrowdSinceSync = 0.0f;
	}

	SetPosition(ApproximateLocation());

	SetVelocity(NiPoint3::ZERO);
	
	m_TotalTime = m_Timer = 0;
	
	m_Done = true;

	m_CurrentPath = {};

	m_PathIndex = 0;

	m_CurrentSpeed = 0;
	
	EntityManager::Instance()->SerializeEntity(m_Parent);
}

void MovementAIComponent::HoldPosition()
{
	Stop();

	ReleaseCrowdAgent();
}

void MovementAIComponent::PullToPoint(const NiPoint3& point)
{
	Stop();

	ReleaseCrowdAgent();
	
	m_Interrupted = true;
	m_PullPoint = point;
}

void MovementAIComponent::StepBy(const NiPoint3& delta)
{
	if (m_Interrupted || (m_ScriptedPath && !m_Done))
	{
		return;
	}

	NiPoint3 destination;

	if (!dpWorld::Instance().TryStepAlongNavmesh(ApproximateLocation(), delta, destination))
	{
		return;
	}

	if (m_CrowdAgent >= 0)
	{
		SetPosition(destination);

		// Not left to UpdateCrowd: it ignores moves under half a unit and would drag the entity back.
		ReplaceCrowdAgent();
	}
	else
	{
		Stop(); // Combat AI sends a new destination from here.

		SetPosition(destination);
	}

	EntityManager::Instance()->SerializeEntity(m_Parent);
}

void MovementAIComponent::SetPath(std::vector<NiPoint3> path) 
{
	if (path.empty())
	{
		return;
	}

	// Scripted routes may leave the navmesh on purpose: walk them waypoint by waypoint as before.
	if (m_CrowdAgent >= 0)
	{
		Stop();
		ReleaseCrowdAgent();
	}

	m_ScriptedPath = true;

	std::reverse(path.begin(), path.end());

	for (const auto& point : path)
    {
		m_Queue.push(point);
	}

	SetDestination(m_Queue.top());

	m_Queue.pop();
}

void MovementAIComponent::SetStraightPath(const std::vector<NiPoint3>& points)
{
	if (points.empty() || m_Interrupted)
	{
		return;
	}

	Stop();

	ReleaseCrowdAgent();

	m_CurrentPath = { GetCurrentPosition() };
	m_CurrentPath.insert(m_CurrentPath.end(), points.begin(), points.end());

	m_PathIndex = 0;

	m_TotalTime = m_Timer = 0;

	m_Done = false;
}

float MovementAIComponent::GetBaseSpeed(LOT lot) 
{
	// Check if the lot is in the cache
	const auto& it = m_PhysicsSpeedCache.find(lot);
	
	if (it != m_PhysicsSpeedCache.end())
	{
		return it->second;
	}
	
	CDComponentsRegistryTable* componentRegistryTable = CDClientManager::Instance()->GetTable<CDComponentsRegistryTable>("ComponentsRegistry");
	CDPhysicsComponentTable* physicsComponentTable = CDClientManager::Instance()->GetTable<CDPhysicsComponentTable>("PhysicsComponent");

	int32_t componentID;
	CDPhysicsComponent* physicsComponent = nullptr;

 	componentID = componentRegistryTable->GetByIDAndType(lot, COMPONENT_TYPE_CONTROLLABLE_PHYSICS, -1);

	if (componentID != -1)
	{
		physicsComponent = physicsComponentTable->GetByID(componentID);

		goto foundComponent;
	}

	componentID = componentRegistryTable->GetByIDAndType(lot, COMPONENT_TYPE_SIMPLE_PHYSICS, -1);

	if (componentID != -1)
	{
		physicsComponent = physicsComponentTable->GetByID(componentID);

		goto foundComponent;
	}

	foundComponent:

	float speed;

	if (physicsComponent == nullptr)
	{
		speed = 8;
	}
	else
	{
		speed = physicsComponent->speed;
	}

	m_PhysicsSpeedCache[lot] = speed;

	return speed;
}

void MovementAIComponent::SetPosition(const NiPoint3& value) 
{
	auto* controllablePhysicsComponent = m_Parent->GetComponent<ControllablePhysicsComponent>();

	if (controllablePhysicsComponent != nullptr)
	{
		controllablePhysicsComponent->SetPosition(value);

		return;
	}

	auto* simplePhysicsComponent = m_Parent->GetComponent<SimplePhysicsComponent>();

	if (simplePhysicsComponent != nullptr)
	{
		simplePhysicsComponent->SetPosition(value);
	}
}

void MovementAIComponent::SetRotation(const NiQuaternion& value) 
{
	if (m_LockRotation)
	{
		return;
	}

	auto* controllablePhysicsComponent = m_Parent->GetComponent<ControllablePhysicsComponent>();

	if (controllablePhysicsComponent != nullptr)
	{
		controllablePhysicsComponent->SetRotation(value);

		return;
	}

	auto* simplePhysicsComponent = m_Parent->GetComponent<SimplePhysicsComponent>();

	if (simplePhysicsComponent != nullptr)
	{
		simplePhysicsComponent->SetRotation(value);
	}
}

void MovementAIComponent::SetVelocity(const NiPoint3& value) 
{
	auto* controllablePhysicsComponent = m_Parent->GetComponent<ControllablePhysicsComponent>();

	if (controllablePhysicsComponent != nullptr)
	{
		controllablePhysicsComponent->SetVelocity(value);

		return;
	}

	auto* simplePhysicsComponent = m_Parent->GetComponent<SimplePhysicsComponent>();

	if (simplePhysicsComponent != nullptr)
	{
		simplePhysicsComponent->SetVelocity(value);
	}
}

void MovementAIComponent::SetDestination(const NiPoint3& value)
{
	if (m_Interrupted)
	{
		return;
	}
	
	/*if (Vector3::DistanceSquared(value, GetDestination()) < 2 * 2)
	{
		return;
	}*/

	if (CanUseCrowd() && (m_CrowdAgent >= 0 || AcquireCrowdAgent()))
	{
		auto& world = dpWorld::Instance();

		world.SetCrowdAgentMaxSpeed(m_CrowdAgent, GetCrowdMaxSpeed());

		// Combat AI re-sends the target every half second; the crowd is already steering there.
		if (!m_Done && Vector3::DistanceSquared(value, m_CrowdTarget) < 0.5f * 0.5f)
		{
			return;
		}

		if (!world.SetCrowdAgentTarget(m_CrowdAgent, value)) // No navmesh near the target, same as an empty path
		{
			return;
		}

		m_CrowdTarget = value;
		m_CrowdStallTimer = 0;
		m_CurrentPath = { GetCurrentPosition(), value };
		m_PathIndex = 0;
		m_TotalTime = m_Timer = 0;
		m_CurrentSpeed = m_Speed;
		m_Done = false;

		return;
	}

	const auto location = ApproximateLocation();

	if (!AtFinalWaypoint())
	{
		SetPosition(location);
	}

	std::vector<NiPoint3> computedPath;
	
	if (dpWorld::Instance().IsLoaded())
	{
		computedPath = dpWorld::Instance().GetPath(GetCurrentPosition(), value, m_Info.wanderSpeed);
	}
	else
	{
		// Than take 10 points between the current position and the destination and make that the path

		auto point = location;

		auto delta = value - point;

		auto step = delta / 10;

		for (int i = 0; i < 10; i++)
		{
			point = point + step;

			computedPath.push_back(point);
		}
	}

	if (computedPath.empty()) // Somehow failed
	{
		return;
	}

	m_CurrentPath.clear();

	m_CurrentPath.push_back(location);

	// Simply path
	for (auto point : computedPath)
	{
		if (dpWorld::Instance().IsLoaded())
		{
			point.y = dpWorld::Instance().GetHeightAtPoint(point);
		}

		m_CurrentPath.push_back(point);
	}

	m_CurrentPath.push_back(computedPath[computedPath.size() - 1]);
	
	m_PathIndex = 0;
	
	m_TotalTime = m_Timer = 0;
	
	m_Done = false;
}

NiPoint3 MovementAIComponent::GetDestination() const
{
	if (m_CurrentPath.empty())
	{
		return GetCurrentPosition();
	}

	return m_CurrentPath[m_CurrentPath.size() - 1];
}

void MovementAIComponent::SetSpeed(const float value)
{
	m_Speed = value;
	m_Acceleration = value / 5;
}

float MovementAIComponent::GetSpeed() const
{
	return m_Speed;
}

void MovementAIComponent::SetAcceleration(const float value)
{
	m_Acceleration = value;
}

float MovementAIComponent::GetAcceleration() const
{
	return m_Acceleration;
}

void MovementAIComponent::SetHaltDistance(const float value)
{
	m_HaltDistance = value;
}

float MovementAIComponent::GetHaltDistance() const
{
	return m_HaltDistance;
}

void MovementAIComponent::SetCurrentSpeed(float value) 
{
	m_CurrentSpeed = value;
}

float MovementAIComponent::GetCurrentSpeed() const
{
	return m_CurrentSpeed;
}

void MovementAIComponent::SetLockRotation(bool value) 
{
	m_LockRotation = value;
}

bool MovementAIComponent::GetLockRotation() const
{
	return m_LockRotation;
}

bool MovementAIComponent::CanUseCrowd() const
{
	return dpWorld::Instance().HasCrowd()
		&& !m_ScriptedPath
		&& (m_Parent->GetComponent<BaseCombatAIComponent>() != nullptr || m_Parent->GetComponent<PetComponent>() != nullptr);
}

float MovementAIComponent::GetCrowdMaxSpeed() const
{
	return m_Speed * m_BaseSpeed;
}

bool MovementAIComponent::AcquireCrowdAgent()
{
	if (m_CrowdAgent >= 0)
	{
		return true;
	}

	auto& world = dpWorld::Instance();

	const auto position = GetCurrentPosition();

	NiPoint3 snapped;

	const auto index = world.AddCrowdAgent(position, GetCrowdMaxSpeed(), snapped);

	if (index < 0)
	{
		return false;
	}

	// Spawned somewhere the navmesh does not cover (a ledge, a building): keep the old pathing for this one.
	const auto dx = snapped.x - position.x;
	const auto dz = snapped.z - position.z;

	if (dx * dx + dz * dz > 3 * 3 || std::abs(snapped.y - position.y) > 3)
	{
		world.RemoveCrowdAgent(index);

		return false;
	}

	m_CrowdAgent = index;

	SetPosition(snapped);

	m_LastCrowdPosition = snapped;
	m_LastSentPosition = snapped;
	m_LastSentVelocity = NiPoint3::ZERO;
	m_CrowdSyncTimer = 0;
	m_CrowdSinceSync = 0;
	m_CrowdStallTimer = 0;

	return true;
}

void MovementAIComponent::ReleaseCrowdAgent()
{
	if (m_CrowdAgent < 0)
	{
		return;
	}

	dpWorld::Instance().RemoveCrowdAgent(m_CrowdAgent);

	m_CrowdAgent = -1;
}

void MovementAIComponent::ReplaceCrowdAgent()
{
	const auto wasMoving = !m_Done;
	const auto target = m_CrowdTarget;

	ReleaseCrowdAgent();

	if (!AcquireCrowdAgent())
	{
		m_Done = true;
		m_CurrentPath = {};
		SetVelocity(NiPoint3::ZERO);
		EntityManager::Instance()->SerializeEntity(m_Parent);

		return;
	}

	if (wasMoving && !dpWorld::Instance().SetCrowdAgentTarget(m_CrowdAgent, target))
	{
		Stop();
	}
}

void MovementAIComponent::UpdateCrowd(const float deltaTime)
{
	auto& world = dpWorld::Instance();

	const auto* agent = world.GetCrowdAgent(m_CrowdAgent);

	if (agent == nullptr || m_Parent->GetIsDead())
	{
		// Dead enemies must not keep blocking the living ones.
		Stop();
		ReleaseCrowdAgent();

		return;
	}

	// Something other than the crowd moved us (warp, knockback, a script): put the agent where the entity is.
	if (Vector3::DistanceSquared(GetCurrentPosition(), m_LastCrowdPosition) > 0.5f * 0.5f)
	{
		ReplaceCrowdAgent();

		return;
	}

	world.SetCrowdAgentMaxSpeed(m_CrowdAgent, GetCrowdMaxSpeed());

	const NiPoint3 position(agent->npos[0], agent->npos[1], agent->npos[2]);

	if (Vector3::DistanceSquared(position, m_LastCrowdPosition) > 0.0001f)
	{
		SetPosition(position);

		m_LastCrowdPosition = position;
	}

	m_CrowdSinceSync += deltaTime;
	m_CrowdSyncTimer -= deltaTime;

	if (m_Done)
	{
		// Idle agents still get nudged aside by passing ones; tell clients when that adds up.
		if (Vector3::DistanceSquared(position, m_LastSentPosition) > 0.5f * 0.5f && m_CrowdSinceSync >= 0.25f)
		{
			m_LastSentPosition = position;
			m_CrowdSinceSync = 0;

			EntityManager::Instance()->SerializeEntity(m_Parent);
		}

		return;
	}

	// Arrival checks
	auto arrived = false;
	auto reachedGoal = false;

	if (m_HaltDistance > 0 && Vector3::DistanceSquared(position, m_CrowdTarget) < m_HaltDistance * m_HaltDistance)
	{
		arrived = true; // Prevent us from hugging the target
	}
	else if (agent->targetState == DT_CROWDAGENT_TARGET_FAILED)
	{
		arrived = true; // No path at all
	}
	else if (agent->targetState == DT_CROWDAGENT_TARGET_VALID && agent->state == DT_CROWDAGENT_STATE_WALKING)
	{
		// The last corner carries the END flag once the corridor reaches the goal (or the closest reachable point).
		if (agent->ncorners == 0)
		{
			arrived = reachedGoal = true;
		}
		else if ((agent->cornerFlags[agent->ncorners - 1] & DT_STRAIGHTPATH_END) != 0)
		{
			const auto* corner = &agent->cornerVerts[(agent->ncorners - 1) * 3];
			const auto dx = corner[0] - position.x;
			const auto dz = corner[2] - position.z;
			const auto arriveRadius = world.GetCrowdAgentRadius() * 0.75f;

			if (dx * dx + dz * dz < arriveRadius * arriveRadius)
			{
				arrived = reachedGoal = true;
			}
		}

		// Wedged against other agents or a partial path's dead end
		const auto speedSquared = agent->vel[0] * agent->vel[0] + agent->vel[2] * agent->vel[2];

		m_CrowdStallTimer = speedSquared < 0.1f * 0.1f ? m_CrowdStallTimer + deltaTime : 0;

		if (m_CrowdStallTimer > 1.5f)
		{
			arrived = true;
		}
	}

	if (arrived)
	{
		Stop();

		if (reachedGoal && m_PathFinishedCallback)
		{
			const auto callback = m_PathFinishedCallback;
			callback();
		}

		return;
	}

	// Clients extrapolate from position + velocity, so so resend when the velocity turns, and at least every MOVE_SYNC_INTERVAL.
	const NiPoint3 velocity(agent->vel[0], agent->vel[1], agent->vel[2]);
	const auto threshold = std::max(1.0f, agent->params.maxSpeed * 0.2f);
	const auto velocityChanged = Vector3::DistanceSquared(velocity, m_LastSentVelocity) > threshold * threshold;

	if (m_CrowdSyncTimer > 0 && !(velocityChanged && m_CrowdSinceSync >= 0.1f))
	{
		return;
	}

	if (velocity.x * velocity.x + velocity.z * velocity.z > 0.25f)
	{
		SetRotation(NiQuaternion::LookAt(position, NiPoint3(position.x + velocity.x, position.y, position.z + velocity.z)));
	}

	SetVelocity(velocity);

	m_LastSentVelocity = velocity;
	m_LastSentPosition = position;
	m_CrowdSyncTimer = MOVE_SYNC_INTERVAL;
	m_CrowdSinceSync = 0;

	EntityManager::Instance()->SerializeEntity(m_Parent);
}
