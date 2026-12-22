#include "AgSurvivalShieldGenerator.h"
#include "DestroyableComponent.h"
#include "Entity.h"
#include "EntityManager.h"
#include "SkillComponent.h"

void AgSurvivalShieldGenerator::OnRebuildComplete(Entity* self, Entity* target) {
    auto* destroyable = self->GetComponent<DestroyableComponent>();
    if (destroyable != nullptr) {
        destroyable->SetFaction(1); // Player faction, so the darklings attack it
        EntityManager::Instance()->SerializeEntity(self);
    }

    CastShield(self);

    self->AddTimer("DieTime", 25.0f);
    self->AddTimer("TickTime", 1.0f);
}

void AgSurvivalShieldGenerator::OnTimerDone(Entity* self, std::string timerName) {
    if (timerName == "DieTime") {
        self->Smash();
    } else if (timerName == "TickTime") {
        CastShield(self);
        self->AddTimer("TickTime", 1.0f);
    }
}

void AgSurvivalShieldGenerator::CastShield(Entity* self) {
    auto* skillComponent = self->GetComponent<SkillComponent>();
    if (skillComponent == nullptr) return;

    // Skill 200 = behavior 1778 (SkillBehavior)
    skillComponent->CalculateBehavior(200, 1778, self->GetObjectID());
}
