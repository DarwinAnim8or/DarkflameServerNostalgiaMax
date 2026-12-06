#include "BaseWavesGenericEnemy.h"
#include "BaseCombatAIComponent.h"
#include "Player.h"
#include <limits>
#include "dZoneManager.h"

void BaseWavesGenericEnemy::OnStartup(Entity *self) {
    self->SetNetworkVar<uint32_t>(u"points", GetPoints());

    // Wave mobs spawn at the arena edge, outside the default 25-unit aggro radius (the alpha CDClient has no
    // aggro/tether columns), so they would idle there. Let them chase across the arena and hunt the nearest player
    // straight away; real damage threat takes over once players start hitting them.
    auto* combatAI = self->GetComponent<BaseCombatAIComponent>();
    if (combatAI == nullptr)
        return;

    combatAI->SetHardTetherRadius(500.0f);

    Entity* nearest = nullptr;
    auto nearestDistance = std::numeric_limits<float>::max();
    for (auto* player : Player::GetAllPlayers()) {
        if (player == nullptr || player->GetIsDead())
            continue;

        const auto distance = Vector3::DistanceSquared(self->GetPosition(), player->GetPosition());
        if (distance < nearestDistance) {
            nearestDistance = distance;
            nearest = player;
        }
    }

    if (nearest != nullptr) {
        combatAI->Taunt(nearest->GetObjectID(), 1.0f);
    }
}

void BaseWavesGenericEnemy::OnDie(Entity *self, Entity *killer) {
    auto* zoneControlObject = dZoneManager::Instance()->GetZoneControlObject();
    if (zoneControlObject != nullptr) {
        zoneControlObject->OnFireEventServerSide(killer, "Survival_Update", GetPoints());
    }
}
