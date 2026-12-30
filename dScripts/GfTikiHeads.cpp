#include "GfTikiHeads.h"

#include <algorithm>

#include "EntityManager.h"
#include "Spawner.h"
#include "dZoneManager.h"

namespace {
	void RemoveRamp() {
		for (auto* spawner : dZoneManager::Instance()->GetSpawnersByName("Ramp")) {
			spawner->Deactivate(); // Reset would spawn a new ramp otherwise
			spawner->Reset();
		}
	}

	void SpawnRamp() {
		for (auto* spawner : dZoneManager::Instance()->GetSpawnersByName("Ramp")) {
			spawner->Reset();
			spawner->Activate();
		}
	}

	// Position of the head that belongs here in the choice build's selections, -1 if this isn't part of the puzzle.
	int32_t GetRightChoice(Entity* choiceBuild) {
		const auto& groups = choiceBuild->GetGroups();
		const auto inGroup = [&groups](const std::string& group) {
			return std::find(groups.begin(), groups.end(), group) != groups.end();
		};

		if (inGroup("SmallTiki")) return 0;
		if (inGroup("MediumTiki")) return 1;
		if (inGroup("LargeTiki")) return 2;

		return -1;
	}
}

void GfTikiChoiceBuild::OnNotifyObject(Entity* self, Entity* sender, const std::string& name, int32_t param1, int32_t param2) {
	if (name != "ChoicebuildComplete") return;

	const auto rightChoice = GetRightChoice(self);
	if (rightChoice == -1) return;

	self->SetVar<bool>(u"TikiSet", param1 == rightChoice);

	const auto choiceBuilds = EntityManager::Instance()->GetEntitiesInGroup("CBGroup");
	const auto solved = std::count_if(choiceBuilds.begin(), choiceBuilds.end(), [](Entity* choiceBuild) {
		return choiceBuild->GetVar<bool>(u"TikiSet");
	}) == 3;

	for (auto* manager : EntityManager::Instance()->GetEntitiesInGroup("TikiPuzzleManager")) {
		for (auto* script : CppScripts::GetEntityScripts(manager)) {
			script->OnNotifyObject(manager, self, solved ? "RampTimer" : "CorrectTimer");
		}
	}

	if (solved) SpawnRamp();
}

void GfTikiHead::OnStartup(Entity* self) {
	self->AddToGroup("TikiHeads");
}

void GfTikiHead::OnDie(Entity* self, Entity* killer) {
	// The original cleared this on the head itself, so a smashed head kept counting as the right one.
	auto* choiceBuild = self->GetParentEntity();
	if (choiceBuild != nullptr) choiceBuild->SetVar<bool>(u"TikiSet", false);

	RemoveRamp();
}

void GfTikiPuzzleManager::OnNotifyObject(Entity* self, Entity* sender, const std::string& name, int32_t param1, int32_t param2) {
	if (name != "CorrectTimer" && name != "RampTimer") return;

	self->CancelTimer("RightTikiTimer");
	self->CancelTimer("TikiPuzzle");

	if (name == "RampTimer") self->AddTimer("TikiPuzzle", m_SolvedResetTime);
	else self->AddTimer("RightTikiTimer", m_UnsolvedResetTime);
}

void GfTikiPuzzleManager::OnTimerDone(Entity* self, std::string timerName) {
	if (timerName != "RightTikiTimer" && timerName != "TikiPuzzle") return;

	for (auto* head : EntityManager::Instance()->GetEntitiesInGroup("TikiHeads")) {
		head->Smash();
	}

	for (auto* choiceBuild : EntityManager::Instance()->GetEntitiesInGroup("CBGroup")) {
		choiceBuild->SetVar<bool>(u"TikiSet", false);
	}

	RemoveRamp();
}
