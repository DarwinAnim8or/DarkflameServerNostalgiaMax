#include "YrkNpcOnTimer.h"

#include <algorithm>
#include <cmath>

#include "Entity.h"
#include "GameMessages.h"
#include "GeneralUtils.h"
#include "Game.h"
#include "dLogger.h"
#include "dZoneManager.h"
#include "Zone.h"
#include "MovementAIComponent.h"

namespace {
	const std::u16string PathNameVar = u"attached_path";
	const std::u16string WaypointVar = u"yrkWaypoint";      // waypoint we're walking to / standing at
	const std::u16string DirectionVar = u"yrkDirection";    // +1 / -1 (bounce paths)
	const std::u16string ActionVar = u"yrkAction";          // next waypoint action to run at the current waypoint
	const std::u16string BaseYVar = u"yrkBaseY";            // spawn height, for waypoints with placeholder heights
	const std::u16string RunningVar = u"bRunning";
	const std::u16string FailedVar = u"yrkFailedMoves";

	const std::string PollTimer = "YrkPathPoll";
	const std::string ActionTimer = "YrkPathAction";
	const std::string RetryTimer = "YrkPathRetry";

	constexpr float PollInterval = 0.25f;
	// L_YRK_NPC_ON_TIMER idle.onEnter uses SetPathingSpeed{speed=.75} and calls it walking, but the alpha client only
	// plays the walk animation below .53 of the physics speed (GetGroundMovementAnim 0x00c7fa60).
	constexpr float IdleSpeed = 0.5f;
	constexpr float RunSpeed = 2.0f;   // the Lua uses 5 (x7 base speed is far too fast here); clamp to a jog
}

const Path* YrkNpcOnTimer::GetAttachedPath(Entity* self) {
	const auto pathName = self->GetVarAsString(PathNameVar);
	if (pathName.empty()) return nullptr;

	auto* zone = dZoneManager::Instance()->GetZone();
	if (zone == nullptr) return nullptr;

	const auto* path = zone->GetPath(pathName);
	if (path == nullptr || path->pathWaypoints.empty()) return nullptr;

	return path;
}

void YrkNpcOnTimer::SetPathingSpeed(Entity* self, float speed) {
	auto* movementAI = self->GetComponent<MovementAIComponent>();
	if (movementAI == nullptr) return;

	// MovementAIComponent speed is a multiplier on the LOT's physics speed (7 for the residents).
	speed = std::max(0.1f, std::min(speed, RunSpeed));
	movementAI->SetSpeed(speed);
	movementAI->SetCurrentSpeed(speed);
}

void YrkNpcOnTimer::OnStartup(Entity* self) {
	const auto* path = GetAttachedPath(self);
	if (path == nullptr) {
		Game::logger->Log("YrkNpcOnTimer", "%llu (LOT %i) has no usable attached_path '%s'; standing still\n",
			self->GetObjectID(), self->GetLOT(), self->GetVarAsString(PathNameVar).c_str());
		return;
	}

	if (self->GetComponent<MovementAIComponent>() == nullptr) {
		// movementType, wanderRadius, wanderSpeed, wanderChance, wanderDelayMin, wanderDelayMax
		auto* movementAI = new MovementAIComponent(self, MovementAIInfo{ "", 0.0f, 0.5f, 0.0f, 0.0f, 0.0f });
		self->AddComponent(COMPONENT_TYPE_MOVEMENT_AI, movementAI);
	}

	auto* movementAI = self->GetComponent<MovementAIComponent>();
	if (movementAI == nullptr) return;
	movementAI->SetHaltDistance(0.0f);

	int32_t start = 0;
	if (self->HasVar(u"attached_path_start")) {
		start = self->GetVarAs<int32_t>(u"attached_path_start");
	}
	if (start < 0 || start >= static_cast<int32_t>(path->pathWaypoints.size())) start = 0;

	self->SetVar<int32_t>(WaypointVar, start);
	self->SetVar<int32_t>(DirectionVar, 1);
	self->SetVar<int32_t>(ActionVar, 0);
	self->SetVar<int32_t>(FailedVar, 0);
	self->SetVar<float>(BaseYVar, self->GetPosition().y);
	self->SetVar<bool>(RunningVar, false);

	SetPathingSpeed(self, IdleSpeed);

	// The spawner sits on the start waypoint: "arrive" there (runs its actions), then walk on. Stagger the
	// residents a little and give the zone a moment to finish loading first.
	self->AddTimer(RetryTimer, 1.0f + GeneralUtils::GenerateRandomNumber<float>(0, 2));
}

void YrkNpcOnTimer::MoveToCurrentWaypoint(Entity* self) {
	const auto* path = GetAttachedPath(self);
	auto* movementAI = self->GetComponent<MovementAIComponent>();
	if (path == nullptr || movementAI == nullptr) return;

	const auto index = self->GetVar<int32_t>(WaypointVar);
	if (index < 0 || index >= static_cast<int32_t>(path->pathWaypoints.size())) return;

	NiPoint3 target = path->pathWaypoints[index].position;

	// Movement paths in the alpha .luz files store a placeholder height (0.5 on the NS property, whose ground is at
	// ~205). Keep the walker at its own height then; the navmesh path snaps it to the ground.
	const auto baseY = self->GetVar<float>(BaseYVar);
	if (std::abs(target.y - baseY) > 20.0f) {
		target.y = baseY;
	}

	SetPathingSpeed(self, self->GetVar<bool>(RunningVar) ? RunSpeed : movementAI->GetSpeed());
	movementAI->SetDestination(target);

	if (movementAI->AtFinalWaypoint()) {
		// No path (off the navmesh?). Skip this waypoint after a pause rather than spinning.
		const auto failed = self->GetVar<int32_t>(FailedVar) + 1;
		self->SetVar<int32_t>(FailedVar, failed);
		if (failed == 1 || failed % 50 == 0) {
			Game::logger->Log("YrkNpcOnTimer", "%llu: no route to waypoint %i of %s (%f, %f, %f)\n",
				self->GetObjectID(), index, path->pathName.c_str(), target.x, target.y, target.z);
		}
		ContinueWaypoints(self);
		self->AddTimer(RetryTimer, 2.0f);
		return;
	}

	self->AddTimer(PollTimer, PollInterval);
}

void YrkNpcOnTimer::RunWaypointActions(Entity* self) {
	const auto* path = GetAttachedPath(self);
	if (path == nullptr) return;

	const auto index = self->GetVar<int32_t>(WaypointVar);
	if (index < 0 || index >= static_cast<int32_t>(path->pathWaypoints.size())) return;

	const auto& config = path->pathWaypoints[index].config;
	auto action = self->GetVar<int32_t>(ActionVar);

	// While running (skunk event) the Lua skips the waypoint actions and keeps going.
	const bool running = self->GetVar<bool>(RunningVar);

	while (!running && action < static_cast<int32_t>(config.size())) {
		auto* data = config[action];
		action++;
		self->SetVar<int32_t>(ActionVar, action);

		if (data == nullptr) continue;

		const auto name = GeneralUtils::UTF16ToWTF8(data->GetKey());
		const auto value = data->GetValueAsString();

		if (name == "delay") {
			float delay = 0.0f;
			try { delay = std::stof(value); } catch (...) { delay = 0.0f; }
			if (delay > 0.0f) {
				self->AddTimer(ActionTimer, delay);
				return;
			}
		} else if (name == "emote") {
			if (!value.empty()) {
				GameMessages::SendPlayAnimation(self, GeneralUtils::ASCIIToUTF16(value));
				// The Lua waits GetAnimationTime (at least 1 s); the server has no animation lengths.
				self->AddTimer(ActionTimer, 2.0f);
				return;
			}
		} else if (name == "pathspeed") {
			float speed = IdleSpeed;
			try { speed = std::stof(value); } catch (...) { speed = IdleSpeed; }
			SetPathingSpeed(self, speed);
		}
	}

	self->SetVar<int32_t>(ActionVar, 0);
	ContinueWaypoints(self);
	MoveToCurrentWaypoint(self);
}

void YrkNpcOnTimer::ContinueWaypoints(Entity* self) {
	const auto* path = GetAttachedPath(self);
	if (path == nullptr) return;

	const auto count = static_cast<int32_t>(path->pathWaypoints.size());
	auto index = self->GetVar<int32_t>(WaypointVar);
	auto direction = self->GetVar<int32_t>(DirectionVar);
	if (direction == 0) direction = 1;

	if (count <= 1) {
		index = 0;
	} else if (path->pathBehavior == PathBehavior::Bounce) {
		if (index + direction < 0 || index + direction >= count) direction = -direction;
		index += direction;
	} else if (path->pathBehavior == PathBehavior::Once) {
		if (index + 1 < count) index++;
	} else { // Loop
		index = (index + 1) % count;
	}

	self->SetVar<int32_t>(WaypointVar, index);
	self->SetVar<int32_t>(DirectionVar, direction);
	self->SetVar<int32_t>(ActionVar, 0);
}

void YrkNpcOnTimer::OnTimerDone(Entity* self, std::string timerName) {
	if (timerName == PollTimer) {
		auto* movementAI = self->GetComponent<MovementAIComponent>();
		if (movementAI == nullptr) return;

		if (!movementAI->AtFinalWaypoint()) {
			self->AddTimer(PollTimer, PollInterval);
			return;
		}

		// onArrived
		self->SetVar<int32_t>(FailedVar, 0);
		self->SetVar<int32_t>(ActionVar, 0);

		const auto* path = GetAttachedPath(self);
		if (path != nullptr && path->pathBehavior == PathBehavior::Once &&
			self->GetVar<int32_t>(WaypointVar) + 1 >= static_cast<int32_t>(path->pathWaypoints.size())) {
			return; // end of a one-way path
		}

		RunWaypointActions(self);
	} else if (timerName == ActionTimer) {
		RunWaypointActions(self);
	} else if (timerName == RetryTimer) {
		MoveToCurrentWaypoint(self);
	}
}

void YrkNpcOnTimer::OnNotifyObject(Entity* self, Entity* sender, const std::string& name, int32_t param1, int32_t param2) {
	if (name == "npc_panic") {
		self->SetVar<bool>(RunningVar, true);
		SetPathingSpeed(self, RunSpeed);
	} else if (name == "npc_idle") {
		self->SetVar<bool>(RunningVar, false);
		SetPathingSpeed(self, IdleSpeed);
	}
}
