#include "AgMonumentRaceGoal.h"
#include "EntityManager.h"


void AgMonumentRaceGoal::OnStartup(Entity* self) 
{
    self->SetProximityRadius(15, "RaceGoal");
}

void AgMonumentRaceGoal::OnProximityUpdate(Entity* self, Entity* entering, std::string name, std::string status) 
{
    if (name == "RaceGoal" && entering->IsPlayer() && status == "ENTER")
    {
        auto managers = EntityManager::Instance()->GetEntitiesInGroup("race_manager");
        if (managers.empty()) {
            // No course starter in this zone to record the time, so complete the course mission directly.
            // Alpha mission 286 "Get Fit!" (Complete the Obstacle Course) is a script task; live DLU used 1884,
            // which doesn't exist in the alpha CDClient.
            auto* missionComponent = entering->GetComponent<MissionComponent>();
            if (missionComponent != nullptr) {
                missionComponent->ForceProgressTaskType(286, 1, 1, false);
            }
            return;
        }

        managers[0]->OnFireEventServerSide(entering, "course_finish");
    }
}
