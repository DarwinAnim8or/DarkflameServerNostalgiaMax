#include "AgSurvivalBuffStation.h"
#include "DestroyableComponent.h"
#include "Entity.h"
#include "EntityManager.h"
#include "GameMessages.h"

namespace {
    const float dieTime = 25.0f;
    const float dropLifeTime = 3.0f;
    const float dropArmorTime = 6.0f;
    const float dropImaginationTime = 4.0f;

    const LOT lifePowerup = 177;
    const LOT armorPowerup = 6431;
    const LOT imaginationPowerup = 935;
}

void AgSurvivalBuffStation::OnRebuildComplete(Entity* self, Entity* target) {
    auto* destroyable = self->GetComponent<DestroyableComponent>();
    if (destroyable != nullptr) {
        destroyable->SetFaction(1); // Player faction, so the darklings attack it
        EntityManager::Instance()->SerializeEntity(self);
    }

    if (target != nullptr) self->SetVar<LWOOBJID>(u"builder", target->GetObjectID());

    self->AddTimer("DieTime", dieTime);
    self->AddTimer("DropLifeTime", dropLifeTime);
    self->AddTimer("DropArmorTime", dropArmorTime);
    self->AddTimer("DropImagTime", dropImaginationTime);
}

void AgSurvivalBuffStation::OnTimerDone(Entity* self, std::string timerName) {
    if (timerName == "DieTime") {
        self->Smash();
        return;
    }

    LOT powerup = LOT_NULL;
    float interval = 0.0f;
    if (timerName == "DropLifeTime") {
        powerup = lifePowerup;
        interval = dropLifeTime;
    } else if (timerName == "DropArmorTime") {
        powerup = armorPowerup;
        interval = dropArmorTime;
    } else if (timerName == "DropImagTime") {
        powerup = imaginationPowerup;
        interval = dropImaginationTime;
    } else {
        return;
    }

    auto* builder = EntityManager::Instance()->GetEntity(self->GetVar<LWOOBJID>(u"builder"));
    if (builder != nullptr) {
        GameMessages::SendDropClientLoot(builder, self->GetObjectID(), powerup, 0, self->GetPosition(), 1);
    }

    self->AddTimer(timerName, interval);
}
