#include "ChestComponent.h"
#include "Entity.h"
#include "EntityManager.h"
#include "EntityInfo.h"
#include "GameMessages.h"
#include "InventoryComponent.h"
#include "CharacterComponent.h"
#include "CDClientManager.h"
#include "CDObjectsTable.h"
#include "dConfig.h"
#include "dLogger.h"
#include "Game.h"

std::unordered_map<LWOOBJID, LWOOBJID> ChestComponent::s_OpenChests = {};

namespace {
    // How long an untouched chest stays in the world (worldconfig "loot_chest_lifetime", seconds).
    float ChestLifetime() {
        const auto value = Game::config->GetValue("loot_chest_lifetime");
        if (value.empty()) return 120.0f;
        try {
            return std::stof(value);
        } catch (...) {
            return 120.0f;
        }
    }

    bool IsPowerup(LOT lot) {
        auto* objectsTable = CDClientManager::Instance()->GetTable<CDObjectsTable>("Objects");
        const auto& object = objectsTable->GetByID(lot);
        return object.id != 0 && object.type == "Powerup";
    }

    // Smashables hanging from ropes or masts ("GF - Hanging Shark" 2186, "NS - Hanging Crate" 6654). A chest spawned
    // at their position floats in the air out of reach, so their chest loot goes straight into the killer's inventory.
    bool IsHangingSource(LOT lot) {
        return lot == 2186 || lot == 6654;
    }
}

ChestComponent::ChestComponent(Entity* parent) : Component(parent) {
}

ChestComponent::~ChestComponent() {
    for (auto it = s_OpenChests.begin(); it != s_OpenChests.end();) {
        if (it->second == m_Parent->GetObjectID()) it = s_OpenChests.erase(it);
        else ++it;
    }
}

void ChestComponent::Serialize(RakNet::BitStream* outBitStream, bool bIsInitialUpdate, unsigned int& flags) {
    // LWOChestComponent::Unserialize (0x00c73000): construction-only, no leading flag.
    if (bIsInitialUpdate) {
        outBitStream->Write(m_OwnerObjId);
        outBitStream->Write(m_LootSourceObjId);
    }
}

bool ChestComponent::LootChestsEnabled() {
    const auto value = Game::config->GetValue("loot_chests");
    return value.empty() || value != "0";
}

ChestComponent* ChestComponent::GetOpenChest(const LWOOBJID& player) {
    const auto it = s_OpenChests.find(player);
    if (it == s_OpenChests.end()) return nullptr;
    auto* chest = EntityManager::Instance()->GetEntity(it->second);
    return chest != nullptr ? chest->GetComponent<ChestComponent>() : nullptr;
}

bool ChestComponent::IsFloorLoot(LOT lot) {
    return IsPowerup(lot) || Inventory::FindInventoryTypeForLot(lot) == BRICKS;
}

bool ChestComponent::SpawnLootChest(Entity* owner, Entity* source, const std::unordered_map<LOT, int32_t>& items) {
    if (owner == nullptr || source == nullptr) return false;

    std::vector<std::pair<LOT, int32_t>> chestItems;
    for (const auto& pair : items) {
        if (pair.second <= 0 || IsFloorLoot(pair.first)) continue;
        chestItems.emplace_back(pair.first, pair.second);
    }
    if (chestItems.empty()) return false;

    if (IsHangingSource(source->GetLOT())) {
        auto* inventory = owner->GetComponent<InventoryComponent>();
        if (inventory == nullptr) return false;
        auto* character = owner->GetComponent<CharacterComponent>();
        for (const auto& item : chestItems) {
            if (character != nullptr) character->TrackLOTCollection(item.first);
            inventory->AddItem(item.first, item.second, INVALID, {}, LWOOBJID_EMPTY, true, false, LWOOBJID_EMPTY, INVALID, 1);
        }
        return true;
    }

    EntityInfo info;
    info.lot = LootChestLot;
    info.pos = source->GetPosition();
    info.rot = NiQuaternion::IDENTITY;
    info.spawnerID = source->GetObjectID();

    auto* chestEntity = EntityManager::Instance()->CreateEntity(info);
    if (chestEntity == nullptr) return false;

    auto* chest = chestEntity->GetComponent<ChestComponent>();
    if (chest == nullptr) {
        Game::logger->Log("ChestComponent", "LOT %i has no chest component; dropping loot on the floor\n", LootChestLot);
        chestEntity->ScheduleKillAfterUpdate();
        return false;
    }

    chest->SetOwner(owner->GetObjectID());
    chest->SetLootSourceId(source->GetLOT());
    for (const auto& item : chestItems) chest->AddLoot(item.first, item.second);

    EntityManager::Instance()->ConstructEntity(chestEntity);
    return true;
}

void ChestComponent::AddLoot(LOT lot, int32_t count) {
    if (lot == LOT_NULL || count <= 0) return;
    // One list entry per item kind; the record carries the stack size.
    for (auto& pair : m_Loot) {
        if (pair.second.lot == lot) {
            pair.second.count += count;
            return;
        }
    }
    m_Loot[m_NextKey++] = LootEntry{ lot, count };
}

void ChestComponent::Update(float deltaTime) {
    if (m_Closing) return;

    m_Lifetime += deltaTime;
    if (m_Lifetime < ChestLifetime()) return;

    // Left alone too long: the chest goes, and what was in it with it (like loot left on the floor).
    m_Closing = true;
    if (auto* owner = EntityManager::Instance()->GetEntity(m_OwnerObjId)) {
        if (s_OpenChests.count(m_OwnerObjId) && s_OpenChests[m_OwnerObjId] == m_Parent->GetObjectID()) {
            GameMessages::SendLootCloseWindow(m_Parent->GetObjectID(), owner->GetSystemAddress());
            s_OpenChests.erase(m_OwnerObjId);
        }
    }
    m_Parent->Smash(LWOOBJID_EMPTY, eKillType::SILENT);
}

void ChestComponent::OnUse(Entity* originator) {
    if (originator == nullptr || m_Closing) return;

    // The client only offers the chest to its owner (IsLocalCharOwnerOfChest 0x00c730d0); check it here too.
    if (originator->GetObjectID() != m_OwnerObjId) return;

    if (m_Loot.empty()) {
        Close(originator);
        return;
    }

    m_Opened = true;
    s_OpenChests[originator->GetObjectID()] = m_Parent->GetObjectID();

    // The window reads the chest's copy of the list, so it has to arrive first.
    SendLootList(originator);
    GameMessages::SendLootOpenWindow(m_Parent->GetObjectID(), originator->GetSystemAddress());
}

void ChestComponent::HandleTakeItem(Entity* player, uint32_t index) {
    if (player == nullptr || m_Closing || player->GetObjectID() != m_OwnerObjId) return;

    if (index >= m_Loot.size()) {
        Game::logger->Log("ChestComponent", "Loot index %u out of range (%zu items) on %llu\n", index, m_Loot.size(), m_Parent->GetObjectID());
        return;
    }

    auto it = m_Loot.begin();
    std::advance(it, index);
    const auto entry = it->second;
    m_Loot.erase(it);

    GiveEntry(player, entry);

    if (m_Loot.empty()) {
        Close(player);
    } else {
        SendLootList(player);
    }
}

void ChestComponent::HandleTakeAll(Entity* player) {
    if (player == nullptr || m_Closing || player->GetObjectID() != m_OwnerObjId) return;

    const auto loot = m_Loot;
    m_Loot.clear();
    for (const auto& pair : loot) GiveEntry(player, pair.second);

    Close(player);
}

void ChestComponent::HandleWindowClosed(Entity* player) {
    if (player == nullptr) return;
    const auto it = s_OpenChests.find(player->GetObjectID());
    if (it != s_OpenChests.end() && it->second == m_Parent->GetObjectID()) s_OpenChests.erase(it);
}

void ChestComponent::SendLootList(Entity* player) {
    std::vector<std::pair<LWOOBJID, LootEntry>> list(m_Loot.begin(), m_Loot.end());
    std::vector<GameMessages::LootSelectionItem> items;
    items.reserve(list.size());
    for (const auto& pair : list) items.push_back({ pair.first, pair.second.lot, pair.second.count });
    GameMessages::SendLootSelectionUpdate(m_Parent->GetObjectID(), items, player->GetSystemAddress());
}

void ChestComponent::GiveEntry(Entity* player, const LootEntry& entry) {
    auto* inventory = player->GetComponent<InventoryComponent>();
    if (inventory == nullptr) return;

    if (auto* character = player->GetComponent<CharacterComponent>()) character->TrackLOTCollection(entry.lot);

    // Same as picking the item up off the floor (Entity::PickupItem).
    inventory->AddItem(entry.lot, entry.count, INVALID, {}, LWOOBJID_EMPTY, true, false, LWOOBJID_EMPTY, INVALID, 1);
}

void ChestComponent::Close(Entity* player) {
    if (m_Closing) return;
    m_Closing = true;

    if (player != nullptr) {
        GameMessages::SendLootCloseWindow(m_Parent->GetObjectID(), player->GetSystemAddress());
        s_OpenChests.erase(player->GetObjectID());
    }

    m_Parent->Smash(LWOOBJID_EMPTY, eKillType::SILENT);
}
