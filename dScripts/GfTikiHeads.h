#pragma once
#include "CppScripts.h"

/**
 * Tiki heads puzzle in the cut GF tiki village. Three choice builds (group CBGroup) each need the right head: small,
 * medium and large, which then form steps. With all three right, the "Ramp" spawner network bridges the gap to the
 * pirate flag for a while.
 */

/** The choice builds, LOT 6462 (scripts\ai\GF\CHOICEBUILD_TIKI_OBJECT.lua) */
class GfTikiChoiceBuild : public CppScripts::Script
{
public:
	void OnNotifyObject(Entity* self, Entity* sender, const std::string& name, int32_t param1 = 0, int32_t param2 = 0) override;
};

/** The built heads, LOT 6491-6493 (scripts\ai\GF\L_GF_TIKI_QUICKBUILD.lua) */
class GfTikiHead : public CppScripts::Script
{
public:
	void OnStartup(Entity* self) override;
	void OnDie(Entity* self, Entity* killer) override;
};

/** The block the flag is on, group TikiPuzzleManager (scripts\ai\GF\TIKI_CHOICEBUILD_PUZZLE.lua) */
class GfTikiPuzzleManager : public CppScripts::Script
{
public:
	void OnNotifyObject(Entity* self, Entity* sender, const std::string& name, int32_t param1 = 0, int32_t param2 = 0) override;
	void OnTimerDone(Entity* self, std::string timerName) override;
private:
	const float m_UnsolvedResetTime = 30.0f;
	const float m_SolvedResetTime = 45.0f;
};
