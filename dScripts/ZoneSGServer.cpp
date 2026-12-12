#include "ZoneSGServer.h"
#include "EntityManager.h"

// The zone control object starts before the level objects exist, so the cannon is looked up when needed.
// GF ship gallery cannon 1864, NS duck gallery cannon 7583.
static Entity* GetCannon() {
    for (const LOT lot : { 1864, 7583 }) {
        const auto cannons = EntityManager::Instance()->GetEntitiesByLOT(lot);
        if (!cannons.empty()) return cannons.front();
    }
    return nullptr;
}

void ZoneSGServer::OnStartup(Entity *self) {
}

void ZoneSGServer::OnActivityStateChangeRequest(Entity *self, const LWOOBJID senderID, const int32_t value1,
                                                const int32_t value2, const std::u16string &stringValue) {
    // GameMessages::HandleActivityStateChangeRequest already hands every request to the shooting gallery entities;
    // forwarding here as well would start the game twice.
}

void ZoneSGServer::OnFireEventServerSide(Entity *self, Entity *sender, std::string args, int32_t param1, int32_t param2,
                                         int32_t param3) {
    auto* cannon = GetCannon();
    if (cannon != nullptr) {
        cannon->OnFireEventServerSide(sender, args, param1, param2, param3);
    }
}

// The cannon has no scripted activity component, so it never hears that its player left the instance.
void ZoneSGServer::OnPlayerExit(Entity* self, Entity* player) {
    auto* cannon = GetCannon();
    if (cannon == nullptr) return;

    for (auto* script : CppScripts::GetEntityScripts(cannon)) {
        script->OnPlayerExit(cannon, player);
    }
}
