#pragma once
#include "CppScripts.h"

/**
 * Server side of alpha script component 854 (scripts\ai\AG\L_AG_SENTINEL_GUARD.lua), shared by Renee and the
 * Epsilon NPCs. Only Renee (LOT 6236) does anything here.
 *
 * She offers and receives 381 "Secret Entrance" (migrations/cdserver/7_gf_secret_entrance.sql). Like her alpha
 * client script (L_GF_IDOL_BRICKS.lua), the server hands out the idol bricks when the mission is accepted, and
 * tops them up when she is used again while it is still active.
 */
class GfReneeServer : public CppScripts::Script {
public:
	void OnMissionDialogueOK(Entity* self, Entity* target, int missionID, MissionState missionState) override;
	void OnUse(Entity* self, Entity* user) override;

private:
	static void GiveIdolBricks(Entity* self, Entity* player);

	static constexpr LOT ReneeLOT = 6236;
	static constexpr uint32_t SecretEntranceMission = 381;
};
