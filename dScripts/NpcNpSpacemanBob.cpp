#include "NpcNpSpacemanBob.h"
#include "DestroyableComponent.h"
#include "Entity.h"
#include "GameMessages.h"
#include "MissionState.h"
#include "Game.h"
#include "dLogger.h"
#include "EntityManager.h"
#include "MissionComponent.h"

void NpcNpSpacemanBob::OnMissionDialogueOK(Entity* self, Entity* target, int missionID, MissionState missionState)
{
	Game::logger->Log("NpcNpSpacemanBob", "MissionDialogueOK: mission %i, state %i, target %llu\n",
		missionID, static_cast<int>(missionState), target != nullptr ? target->GetObjectID() : 0);

	// MissionDialogueOK also comes on accepting (state 1); only the hand-in (state 4) is the imagination unlock.
	if (missionID != 173 || missionState != MissionState::MISSION_STATE_READY_TO_COMPLETE || target == nullptr) return;

	auto* missionComponent = target->GetComponent<MissionComponent>();
	if (missionComponent == nullptr) return;

	Game::logger->Log("NpcNpSpacemanBob", "Imagination unlock for %llu\n", target->GetObjectID());

	// Fill the new imagination bar (mission 173 rewards the max imagination).
	auto* destroyable = target->GetComponent<DestroyableComponent>();
	if (destroyable != nullptr) {
		const auto maxImagination = static_cast<int32_t>(destroyable->GetMaxImagination());
		destroyable->SetImagination(maxImagination > 0 ? maxImagination : 6);
		EntityManager::Instance()->SerializeEntity(target);
	}

	missionComponent->CompleteMission(664);
	// mission_bob.lua moves the player onto the "Imag_Cam_Player_Loc" marker itself.
}
