#include "AgSurvivalMech.h"
#include "DestroyableComponent.h"
#include "EntityManager.h"

void AgSurvivalMech::OnStartup(Entity *self) {
    BaseWavesGenericEnemy::OnStartup(self);

    auto* destroyable = self->GetComponent<DestroyableComponent>();
    if (destroyable != nullptr) {
        destroyable->SetFaction(4);
        // Set after construction: without this clients keep the factionless (CDClient -1) mech until it takes damage
        EntityManager::Instance()->SerializeEntity(self);
    }
}

uint32_t AgSurvivalMech::GetPoints() {
    return 200;
}
