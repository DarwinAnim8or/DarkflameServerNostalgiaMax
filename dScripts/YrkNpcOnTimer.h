#pragma once
#include "CppScripts.h"

struct Path;

/**
 * scripts\ai\YRK\L_YRK_NPC_ON_TIMER.lua: the ZP town residents (LOT 3268-3272), placed in Zorillo Plaza and on the
 * NS property (Resident1Path / Resident2Path). They walk their spawner's attached_path in a loop, running the
 * waypoint actions (delay, emote, pathspeed), and run while the skunk event sends npc_panic.
 *
 * The alpha drove this with FollowWaypoints / SetPathingSpeed / onArrived; here a MovementAIComponent walks one
 * waypoint at a time and a poll timer stands in for onArrived.
 */
class YrkNpcOnTimer : public CppScripts::Script {
public:
	void OnStartup(Entity* self) override;
	void OnTimerDone(Entity* self, std::string timerName) override;
	void OnNotifyObject(Entity* self, Entity* sender, const std::string& name, int32_t param1 = 0, int32_t param2 = 0) override;

private:
	static const Path* GetAttachedPath(Entity* self);
	static void SetPathingSpeed(Entity* self, float speed);
	void MoveToCurrentWaypoint(Entity* self);
	void RunWaypointActions(Entity* self);
	void ContinueWaypoints(Entity* self);
};
