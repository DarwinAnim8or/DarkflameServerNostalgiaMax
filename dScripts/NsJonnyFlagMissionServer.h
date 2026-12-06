#pragma once
#include "CppScripts.h"

/**
 * Alpha L_NS_JONNY_FLAG_MISSION_SERVER.lua (Jonny Thunder, mission 482 "Flag Explorer").
 * The client fires "updateMission" after accepting 482; the server counts the flags already collected
 * (player flags 1211-1220) and moves the mission task up to that count, so flags grabbed before the
 * mission still count. (1.10's version of this script is NsJohnnyMissionServer, missions 773-777.)
 */
class NsJonnyFlagMissionServer : public CppScripts::Script {
public:
	void OnFireEventServerSide(Entity* self, Entity* sender, std::string args, int32_t param1, int32_t param2, int32_t param3) override;

	/**
	 * Raises the active mission 482 task to the number of NS flag collectibles the player has; never lowers it.
	 */
	static void SyncFlagMission(Entity* player);

	static constexpr uint32_t MissionID = 482;
	static constexpr int32_t FlagLOT = 6726;
	static constexpr uint32_t FirstFlag = 1211;
	static constexpr uint32_t LastFlag = 1220;
};
