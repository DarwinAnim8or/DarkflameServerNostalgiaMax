#pragma once
#include "CppScripts.h"

/**
 * Server side of alpha script component 854 (scripts\ai\AG\L_AG_SENTINEL_GUARD.lua), shared by Renee and the
 * Epsilon NPCs. Only Renee (LOT 6236) does anything here.
 *
 * Her alpha client script (L_GF_IDOL_BRICKS.lua) hands out the idol bricks when 381 "Secret Entrance" is offered,
 * but in the alpha data nobody offers 381: it is a discovery (build the idol, place it on the IdolShowcase
 * pedestal). So the server gives the same bricks when 380 "Find Renee" is turned in to her, and tops them up
 * when she is used again while 381 is still incomplete.
 */
class GfReneeServer : public CppScripts::Script {
public:
	void OnMissionDialogueOK(Entity* self, Entity* target, int missionID, MissionState missionState) override;
	void OnUse(Entity* self, Entity* user) override;

private:
	static void GiveIdolBricks(Entity* self, Entity* player);

	static constexpr LOT ReneeLOT = 6236;
	static constexpr uint32_t FindReneeMission = 380;
	static constexpr uint32_t SecretEntranceMission = 381;
};
