#include "ModularBuildComponent.h"
#include "Entity.h"
#include "Character.h"
#include "GameMessages.h"
#include "InventoryComponent.h"
#include "Item.h"
#include "Game.h"
#include "dLogger.h"
#include <map>

// Player -> the modular build object they are building at.
static std::map<LWOOBJID, LWOOBJID> s_ActiveBuilds;

ModularBuildComponent::ModularBuildComponent(Entity* parent) : Component(parent) {
}

bool ModularBuildComponent::EndBuild(Entity* player) {
    if (player == nullptr) return false;

    const auto it = s_ActiveBuilds.find(player->GetObjectID());
    if (it == s_ActiveBuilds.end()) return false;

    const auto buildObject = it->second;
    s_ActiveBuilds.erase(it);

    if (player->GetCharacter() != nullptr) player->GetCharacter()->SetBuildMode(false);
    GameMessages::SendSetBuildMode(buildObject, player->GetSystemAddress(), false, player->GetObjectID(), player->GetPosition());

    // The hat only works in build areas: take it off again (no-op when the player just took it off themselves).
    if (auto* inventory = player->GetComponent<InventoryComponent>()) {
        for (const auto hatLot : { 6086, 7009, 7010 }) {
            auto* hat = inventory->FindItemByLot(hatLot);
            if (hat != nullptr && hat->IsEquipped()) hat->UnEquip();
        }
    }

    Game::logger->Log("ModularBuildComponent", "Ended modular build on %llu for %llu\n", buildObject, player->GetObjectID());
    return true;
}

ModularBuildComponent::~ModularBuildComponent() {
}

void ModularBuildComponent::Serialize(RakNet::BitStream* outBitStream, bool bIsInitialUpdate, unsigned int& flags) {
    // Alpha slot-5 Unserialize is the empty stub (0x009b00c0): this component contributes 0 replica bits.
}

void ModularBuildComponent::OnUse(Entity* originator) {
    // Alpha flow (LWOModularBuildComponent::msgClientUse 0x00cebd40): the client looks for a thinking hat itself, equips it
    // (EquipInventory) and then sends RequestUse on this object. It only enters build mode when the server sends SetBuildMode
    // with bStart to this object (handler 0x00cebbe0 -> EnterModBuild 0x00ce9e80), which also moves the player to startPos.
    if (originator == nullptr || originator->GetCharacter() == nullptr) return;

    auto* inventory = originator->GetComponent<InventoryComponent>();
    if (inventory == nullptr) return;

    // Without a hat the client shows its own "talk to Bob / Skylane" hints and never sends RequestUse, but don't trust that.
    const bool hasHat = inventory->FindItemByLot(6086) != nullptr || inventory->FindItemByLot(7009) != nullptr || inventory->FindItemByLot(7010) != nullptr;
    // (IsThinkingHat lists the same three LOTs.)
    if (!hasHat) {
        Game::logger->Log("ModularBuildComponent", "%llu used %llu without a thinking hat\n", originator->GetObjectID(), m_Parent->GetObjectID());
        return;
    }

    Game::logger->Log("ModularBuildComponent", "Starting modular build on %llu (LOT %i) for %llu\n", m_Parent->GetObjectID(), m_Parent->GetLOT(), originator->GetObjectID());

    s_ActiveBuilds[originator->GetObjectID()] = m_Parent->GetObjectID();
    originator->GetCharacter()->SetBuildMode(true);

    // Put the Thinking Hat on. The client asks for it itself (EquipInventory) just before this RequestUse, but
    // InventoryComponent::EquipItem refuses the hat outside build mode, so that request always lost the race.
    for (const auto hatLot : { 6086, 7009, 7010 }) {
        auto* hat = inventory->FindItemByLot(hatLot);
        if (hat == nullptr) continue;
        if (!hat->IsEquipped()) hat->Equip();
        break;
    }
    GameMessages::SendSetBuildMode(m_Parent->GetObjectID(), originator->GetSystemAddress(), true, originator->GetObjectID(), originator->GetPosition());
}
