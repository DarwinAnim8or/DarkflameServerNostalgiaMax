#include "ActSharkPlayerDeathTrigger.h"
#include "Entity.h"
#include "GameMessages.h"
#include "Game.h"
#include "dLogger.h"
#include "MissionComponent.h"
#include "Mission.h"

// Alpha L_ACT_SHARK_PLAYER_DEATH_TRIGGER.lua kills in onCollisionPhantom: the water plane (a Trigger Wall, LOT 4734, or
// a Contest DeathPlane, LOT 2929, with this script as custom_script_server) eats any player touching it. The live
// version moved the kill to a fireEvent "achieve" sent by the client, which the alpha client never sends.
void ActSharkPlayerDeathTrigger::OnCollisionPhantom(Entity* self, Entity* target) {
	if (target == nullptr || !target->IsPlayer() || target->GetIsDead() || !target->GetPlayerReadyForUpdates()) return;

	// UpdateMissionTask{taskType = "complete", value = 445/446/447, value2 = 1, target = self}: the "eaten by a shark"
	// achievements. Their single tasks have uids 663/664/665.
	auto* missionComponent = target->GetComponent<MissionComponent>();
	if (missionComponent != nullptr) {
		static const std::pair<uint32_t, uint32_t> sharkTasks[] = { {445, 663}, {446, 664}, {447, 665} };
		for (const auto& task : sharkTasks) {
			auto* mission = missionComponent->GetMission(task.first);
			if (mission != nullptr && mission->IsComplete()) continue;
			missionComponent->ForceProgress(task.first, task.second, 1);
		}
	}

	Game::logger->Log("ActSharkPlayerDeathTrigger", "Shark plane %llu (LOT %i) killing %llu\n", self->GetObjectID(), self->GetLOT(), target->GetObjectID());

	target->Smash(self->GetObjectID(), eKillType::VIOLENT, u"shark-death");
}

void ActSharkPlayerDeathTrigger::OnFireEventServerSide(Entity *self, Entity *sender, std::string args, int32_t param1,
                                                       int32_t param2, int32_t param3) {
	if (args == "achieve") {
		MissionComponent* mis = static_cast<MissionComponent*>(sender->GetComponent(COMPONENT_TYPE_MISSION));
		if (!mis) return;

		mis->Progress(MissionTaskType::MISSION_TASK_TYPE_SCRIPT, 8419);

		if (sender->GetIsDead() || !sender->GetPlayerReadyForUpdates()) return; //Don't kill already dead players or players not ready

		Game::logger->Log("ActSharkPlayerDeathTrigger", "%i\n", self->GetLOT());

		if (sender->GetCharacter()) {
			sender->Smash(self->GetObjectID(), eKillType::VIOLENT, u"big-shark-death");
		}
	}
}
