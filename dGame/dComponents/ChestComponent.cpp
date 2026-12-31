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
#include "PhantomPhysicsComponent.h"
#include "RebuildComponent.h"
#include "dpWorld.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <vector>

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

    // New loot goes into an unopened chest of the same player this close by, instead of a chest of its own
    // (worldconfig "loot_chest_combine_radius", units; 0 = every drop gets its own chest).
    float ChestCombineRadius() {
        const auto value = Game::config->GetValue("loot_chest_combine_radius");
        if (value.empty()) return 20.0f;
        try {
            return std::stof(value);
        } catch (...) {
            return 20.0f;
        }
    }

    // Not onto another floor or down a cliff, where the player would not see where the loot went.
    constexpr float ChestCombineHeight = 8.0f;

    // How far a chest stays from quickbuilds and their activators, so the player can get at the quickbuild.
    constexpr float QuickBuildClearance = 8.0f;

    // Everything nearby a player uses to build or rebuild a quickbuild.
    std::vector<NiPoint3> GetQuickBuildPoints(const NiPoint3& position) {
        std::vector<NiPoint3> points;

        const auto add = [&](const NiPoint3& point) {
            // Twice the clearance: moving away from one quickbuild must not end up on the next.
            if (std::abs(point.y - position.y) > ChestCombineHeight) return;
            if (std::hypot(point.x - position.x, point.z - position.z) > QuickBuildClearance * 2.0f) return;
            points.push_back(point);
        };

        for (auto* entity : EntityManager::Instance()->GetEntitiesByComponent(COMPONENT_TYPE_REBUILD)) {
            if (entity->GetIsDead()) continue;

            add(entity->GetPosition());

            auto* rebuild = entity->GetComponent<RebuildComponent>();
            if (rebuild != nullptr && rebuild->GetActivatorPosition() != NiPoint3::ZERO) add(rebuild->GetActivatorPosition());
        }

        return points;
    }

    float DistanceToClosest(const std::vector<NiPoint3>& points, const NiPoint3& position) {
        auto closest = std::numeric_limits<float>::max();
        for (const auto& point : points) closest = std::min<float>(closest, std::hypot(point.x - position.x, point.z - position.z));
        return closest;
    }

    // Where to put a chest that dropped at this position: right there, or on walkable ground next to it if a quickbuild
    // is in the way. Without a navmesh there is no telling what is next to it, so the chest stays where it is.
    NiPoint3 FindClearPosition(const NiPoint3& position, Entity* owner) {
        const auto points = GetQuickBuildPoints(position);

        auto best = position;
        auto bestDistance = DistanceToClosest(points, position);
        if (bestDistance >= QuickBuildClearance) return position;

        // The navmesh floats a little above or below the real ground: keep the offset the drop had.
        float groundHeight = 0.0f;
        if (!dpWorld::Instance().TryGetNavmeshHeight(position, ChestCombineHeight, groundHeight)) return position;

        auto toOwner = 0.0f;
        if (owner != nullptr) toOwner = std::atan2(owner->GetPosition().z - position.z, owner->GetPosition().x - position.x);

        // Beside the quickbuild as seen by the owner first; between the two or behind it only if there is no room.
        constexpr float step = QuickBuildClearance + 1.0f;
        for (const auto degrees : { 90.0f, -90.0f, 45.0f, -45.0f, 135.0f, -135.0f, 0.0f, 180.0f }) {
            const auto angle = toOwner + degrees * 3.14159265f / 180.0f;

            NiPoint3 candidate;
            if (!dpWorld::Instance().TryStepAlongNavmesh(position, NiPoint3(std::cos(angle) * step, 0.0f, std::sin(angle) * step), candidate)) continue;

            candidate.y += position.y - groundHeight;

            const auto distance = DistanceToClosest(points, candidate);
            if (distance <= bestDistance) continue;

            best = candidate;
            bestDistance = distance;
            if (distance >= QuickBuildClearance) break;
        }

        return best;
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

    if (auto* existing = FindChestToCombine(owner->GetObjectID(), source->GetPosition())) {
        for (const auto& item : chestItems) existing->AddLoot(item.first, item.second);
        existing->m_Lifetime = 0.0f;
        existing->m_CheckPosition = true;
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
    chest->m_DropPosition = info.pos;
    for (const auto& item : chestItems) chest->AddLoot(item.first, item.second);

    // Not constructed yet: enemies like the mechs leave a quickbuild behind, but only after their loot has dropped.
    // The first Update looks for a clear spot and shows the chest there.
    return true;
}

ChestComponent* ChestComponent::FindChestToCombine(const LWOOBJID& owner, const NiPoint3& position) {
    const auto radius = ChestCombineRadius();
    if (radius <= 0.0f) return nullptr;

    ChestComponent* closest = nullptr;
    auto closestDistance = radius * radius;

    for (auto* entity : EntityManager::Instance()->GetEntitiesByComponent(COMPONENT_TYPE_CHEST)) {
        auto* chest = entity->GetComponent<ChestComponent>();
        if (chest == nullptr || chest->m_Closing || chest->m_Opened || chest->m_OwnerObjId != owner) continue;
        if (std::abs(chest->m_DropPosition.y - position.y) > ChestCombineHeight) continue;

        const auto distance = NiPoint3::DistanceSquared(chest->m_DropPosition, position);
        if (distance > closestDistance) continue;

        closest = chest;
        closestDistance = distance;
    }

    return closest;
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

bool ChestComponent::UpdatePosition() {
    // The owner has the window open, or may have: leave it be.
    if (m_Opened) return false;

    const auto position = FindClearPosition(m_DropPosition, EntityManager::Instance()->GetEntity(m_OwnerObjId));

    if (!m_Constructed) {
        if (auto* physics = m_Parent->GetComponent<PhantomPhysicsComponent>()) {
            physics->SetPosition(position);
            m_DropPosition = position;
        }

        m_Constructed = true;
        EntityManager::Instance()->ConstructEntity(m_Parent);
        return false;
    }

    if (position == m_DropPosition) return false;

    // A quickbuild appeared next to a chest players already see: replace it with one in a clear spot.
    EntityInfo info;
    info.lot = LootChestLot;
    info.pos = position;
    info.rot = NiQuaternion::IDENTITY;
    info.spawnerID = m_Parent->GetSpawnerID();

    auto* chestEntity = EntityManager::Instance()->CreateEntity(info);
    if (chestEntity == nullptr) return false;

    auto* chest = chestEntity->GetComponent<ChestComponent>();
    if (chest == nullptr) {
        chestEntity->ScheduleKillAfterUpdate();
        return false;
    }

    chest->m_OwnerObjId = m_OwnerObjId;
    chest->m_LootSourceObjId = m_LootSourceObjId;
    chest->m_DropPosition = position;
    chest->m_Loot = m_Loot;
    chest->m_NextKey = m_NextKey;
    chest->m_CheckPosition = false;
    chest->m_Constructed = true;
    EntityManager::Instance()->ConstructEntity(chestEntity);

    m_Loot.clear();
    m_Closing = true;
    m_Parent->Smash(LWOOBJID_EMPTY, eKillType::SILENT);
    return true;
}

void ChestComponent::Update(float deltaTime) {
    if (m_Closing) return;

    if (m_CheckPosition) {
        m_CheckPosition = false;
        if (UpdatePosition()) return;
    }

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
