#include "GfReneeServer.h"
#include "Entity.h"
#include "InventoryComponent.h"
#include "MissionComponent.h"

#include <utility>

void GfReneeServer::OnMissionDialogueOK(Entity* self, Entity* target, int missionID, MissionState missionState) {
	// Accepting arrives as "active" (RespondToMission has already run), or "available"; the turn-in is a later state.
	if (missionID == SecretEntranceMission && missionState <= MissionState::MISSION_STATE_ACTIVE) GiveIdolBricks(self, target);
}

void GfReneeServer::OnUse(Entity* self, Entity* user) {
	auto* missionComponent = user != nullptr ? user->GetComponent<MissionComponent>() : nullptr;
	if (missionComponent == nullptr) return;

	if (missionComponent->GetMissionState(SecretEntranceMission) == MissionState::MISSION_STATE_ACTIVE) {
		GiveIdolBricks(self, user);
	}
}

void GfReneeServer::GiveIdolBricks(Entity* self, Entity* player) {
	if (self->GetLOT() != ReneeLOT || player == nullptr) return;

	auto* inventoryComponent = player->GetComponent<InventoryComponent>();
	if (inventoryComponent == nullptr) return;

	// L_GF_IDOL_BRICKS.lua; the same list as the IdolShowcase pedestal's exhibit_must_use_brick_lots.
	static const std::pair<LOT, uint32_t> idolBricks[] = { {610, 1}, {109, 2}, {1199, 1}, {576, 1}, {72, 2} };

	for (const auto& [lot, count] : idolBricks) {
		const auto have = inventoryComponent->GetLotCount(lot);
		if (have < count) inventoryComponent->AddItem(lot, count - have);
	}
}
