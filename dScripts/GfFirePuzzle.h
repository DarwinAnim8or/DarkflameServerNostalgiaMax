#pragma once
#include "CppScripts.h"

/**
 * Campfire in the cut GF tiki village (scripts\TestAndExample\L_FIREPUZZLE.lua, 4/09/09). A pirate swings over the
 * fire; putting it out with a water gun opens the Fire_Puzzle_Mover door for a while.
 */
class GfFirePuzzle : public CppScripts::Script
{
public:
	void OnStartup(Entity* self) override;
	void OnFireEventServerSide(Entity* self, Entity* sender, std::string args, int32_t param1, int32_t param2, int32_t param3) override;
	void OnProximityUpdate(Entity* self, Entity* entering, std::string name, std::string status) override;
	void OnSkillEventFired(Entity* self, Entity* caster, const std::string& message) override;
	void OnTimerDone(Entity* self, std::string timerName) override;
private:
	void SetBurning(Entity* self, bool burning);
	void BurnPlayers(Entity* self);
	void MoveDoor(uint32_t waypoint);
	void SwapPirate(Entity* self, LOT lot, const NiPoint3& position);

	// The original walking pirate (2416) is gone from the alpha database; 1934 wears the same shirt as the swinger.
	const LOT m_SwingingPirate = 2364;
	const LOT m_WalkingPirate = 1934;

	const uint32_t m_DoorClosed = 0;
	const uint32_t m_DoorOpen = 1;

	const float m_FireRadius = 4.0f;
	const float m_FireCooldown = 2.0f;
	const uint32_t m_FireSkill = 43;
	const uint32_t m_FireBehavior = 115;
};
