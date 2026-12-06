#include "NsJonnyFlagMissionServer.h"
#include "Character.h"
#include "Entity.h"
#include "MissionComponent.h"
#include "Mission.h"
#include "MissionTask.h"

void NsJonnyFlagMissionServer::OnFireEventServerSide(Entity* self, Entity* sender, std::string args, int32_t param1, int32_t param2, int32_t param3) {
	if (args == "updateMission") SyncFlagMission(sender);
}

void NsJonnyFlagMissionServer::SyncFlagMission(Entity* player) {
	if (player == nullptr) return;

	auto* character = player->GetCharacter();
	auto* missionComponent = player->GetComponent<MissionComponent>();
	if (character == nullptr || missionComponent == nullptr) return;
	if (missionComponent->GetMissionState(MissionID) != MissionState::MISSION_STATE_ACTIVE) return;

	auto* mission = missionComponent->GetMission(MissionID);
	if (mission == nullptr) return;

	int32_t flagCount = 0;
	for (auto flag = FirstFlag; flag <= LastFlag; flag++) {
		if (character->GetPlayerFlag(flag)) flagCount++;
	}

	int32_t current = 0;
	for (auto* task : mission->GetTasks()) {
		current = std::max(current, static_cast<int32_t>(task->GetProgress()));
	}

	// The lua sends UpdateMissionTask{taskType = "complete", value2 = count}; progressing by the difference
	// goes through the normal path, so the client is echoed and completion is checked.
	if (flagCount > current) {
		missionComponent->Progress(MissionTaskType::MISSION_TASK_TYPE_SCRIPT, FlagLOT, LWOOBJID_EMPTY, "", flagCount - current);
	}
}
