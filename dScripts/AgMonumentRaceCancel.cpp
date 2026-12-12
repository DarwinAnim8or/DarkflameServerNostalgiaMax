#include "AgMonumentRaceCancel.h"
#include "EntityManager.h"

void AgMonumentRaceCancel::OnCollisionPhantom(Entity *self, Entity *target) {
    if (target == nullptr || !target->IsPlayer()) return;

    // Alpha L_AG_SCENE_2_INCLUDE GetCourseManager: group "race", LOT 6011 (Rusty). Live used "race_manager".
    std::vector<Entity*> managers;
    for (auto* entity : EntityManager::Instance()->GetEntitiesInGroup("race")) {
        if (entity != nullptr && entity->GetLOT() == 6011) managers.push_back(entity);
    }
    if (managers.empty()) managers = EntityManager::Instance()->GetEntitiesInGroup("race_manager");
    if (!managers.empty()) {
        managers[0]->OnFireEventServerSide(target, "course_cancel");
    }
}
