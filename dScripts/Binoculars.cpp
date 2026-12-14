#include "Binoculars.h"
#include "Character.h"
#include "GameMessages.h"
#include "Game.h"
#include "dServer.h"
#include "EntityManager.h"
#include "MissionComponent.h"
#include "Mission.h"
#include "MissionTask.h"

namespace {
	int32_t GetBinocularFlag(Entity* binoculars) {
		const auto number = binoculars->GetVarAsString(u"number");
		if (number.empty()) return -1;

		return std::stoi(std::to_string(Game::server->GetZoneID()).substr(0, 2) + number);
	}
}

void Binoculars::OnUse(Entity* self, Entity* user) {
	auto* character = user->GetCharacter();
	if (character == nullptr) return;

	const auto flag = GetBinocularFlag(self);
	if (flag < 0) return;

	if (!character->GetPlayerFlag(flag)) {
		character->SetPlayerFlag(flag, true);
		GameMessages::SendFireEventClientSide(self->GetObjectID(), user->GetSystemAddress(), u"achieve", LWOOBJID_EMPTY, 0, -1, LWOOBJID_EMPTY);
	}

	// Live tracks the Observer achievements with player-flag tasks (type 24), which the flag above progresses.
	// Alpha (missions 488/489/510/511) uses a script task (type 1) targeting the binoculars' LOT instead, which
	// L_BINOCULARS.lua progressed itself. Sync the task to the number of this zone's binoculars of this LOT
	// whose flag is set, so flags set before this fix also count and a binocular is never counted twice.
	auto* missionComponent = user->GetComponent<MissionComponent>();
	if (missionComponent == nullptr) return;

	const auto lot = self->GetLOT();
	int32_t flagCount = 0;
	for (auto* binoculars : EntityManager::Instance()->GetEntitiesByLOT(lot)) {
		const auto otherFlag = GetBinocularFlag(binoculars);
		if (otherFlag >= 0 && character->GetPlayerFlag(otherFlag)) flagCount++;
	}

	bool found = false;
	for (const auto& pair : missionComponent->GetMissions()) {
		auto* mission = pair.second;
		if (mission == nullptr) continue;

		for (auto* task : mission->GetTasks()) {
			if (task->GetType() != MissionTaskType::MISSION_TASK_TYPE_SCRIPT || task->GetTarget() != static_cast<uint32_t>(lot)) continue;

			found = true;
			const auto current = static_cast<int32_t>(task->GetProgress());
			if (!mission->IsComplete() && flagCount > current) {
				mission->Progress(MissionTaskType::MISSION_TASK_TYPE_SCRIPT, lot, self->GetObjectID(), "", flagCount - current);
			}
		}
	}

	// Not accepted yet: this accepts the achievement and progresses it by the full count.
	if (!found && flagCount > 0) {
		missionComponent->Progress(MissionTaskType::MISSION_TASK_TYPE_SCRIPT, lot, self->GetObjectID(), "", flagCount);
	}
}
