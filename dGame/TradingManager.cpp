#include "TradingManager.h"
#include "EntityManager.h"
#include "GameMessages.h"
#include "InventoryComponent.h"
#include "../dWorldServer/ObjectIDManager.h"
#include "Game.h"
#include "dLogger.h"
#include "Item.h"
#include "Character.h"
#include "CharacterComponent.h"
#include "MissionComponent.h"

#include <unordered_set>

TradingManager* TradingManager::m_Address = nullptr;

Trade::Trade(LWOOBJID tradeId, LWOOBJID participantA, LWOOBJID participantB) 
{
    m_TradeId = tradeId;
    m_ParticipantA = participantA;
    m_ParticipantB = participantB;
}

Trade::~Trade() 
{
    
}

LWOOBJID Trade::GetTradeId() const
{
    return m_TradeId;
}

bool Trade::IsParticipant(LWOOBJID playerId) const
{
    return m_ParticipantA == playerId || m_ParticipantB == playerId;
}

LWOOBJID Trade::GetOther(LWOOBJID playerId) const
{
    if (playerId == m_ParticipantA) return m_ParticipantB;
    if (playerId == m_ParticipantB) return m_ParticipantA;
    return LWOOBJID_EMPTY;
}

bool Trade::IsInviteAccepted() const
{
    return m_InviteAccepted;
}

void Trade::SetInviteAccepted()
{
    m_InviteAccepted = true;
}

LWOOBJID Trade::GetParticipantA() const
{
    return m_ParticipantA;
}

LWOOBJID Trade::GetParticipantB() const
{
    return m_ParticipantB;
}

Entity* Trade::GetParticipantAEntity() const
{
    return EntityManager::Instance()->GetEntity(m_ParticipantA);
}

Entity* Trade::GetParticipantBEntity() const
{
    return EntityManager::Instance()->GetEntity(m_ParticipantB);
}

void Trade::SetCoins(LWOOBJID participant, uint64_t coins) 
{
    if (participant == m_ParticipantA)
    {
        m_CoinsA = coins;
    }
    else if (participant == m_ParticipantB)
    {
        m_CoinsB = coins;
    }
}

void Trade::SetItems(LWOOBJID participant, std::vector<TradeItem> items)
{
    // The receiving client clears its own "ready" flag on ServerTradeUpdate (LWOTradeComponent 0x00d76f70 case 801),
    // so the offer change voids the partner's acceptance.
    if (participant == m_ParticipantA)
    {
        m_ItemsA = items;
        m_AcceptedB = false;
    }
    else if (participant == m_ParticipantB)
    {
        m_ItemsB = items;
        m_AcceptedA = false;
    }
}

void Trade::SetAccepted(LWOOBJID participant, bool value)
{
    // Alpha: ClientTradeAccept (803) and ServerTradeAccept (807) carry no payload. 807 to the partner means "the other
    // side accepted"; each client closes its window itself once both it and its partner accepted (0x00d779e0).
    if (participant == m_ParticipantA)
    {
        m_AcceptedA = value;

        Game::logger->Log("Trade", "Accepted from A (%d), B: (%d)\n", value, m_AcceptedB);

        auto* entityB = GetParticipantBEntity();

        if (entityB != nullptr && value)
        {
            GameMessages::SendServerTradeAccept(m_ParticipantB, true, entityB->GetSystemAddress());
        }
    }
    else if (participant == m_ParticipantB)
    {
        m_AcceptedB = value;

        Game::logger->Log("Trade", "Accepted from B (%d), A: (%d)\n", value, m_AcceptedA);

        auto* entityA = GetParticipantAEntity();

        if (entityA != nullptr && value)
        {
            GameMessages::SendServerTradeAccept(m_ParticipantA, true, entityA->GetSystemAddress());
        }
    }
    else
    {
        return;
    }

    if (m_AcceptedA && m_AcceptedB)
    {
        Complete();
    }
}

void Trade::Complete() 
{
    auto* entityA = GetParticipantAEntity();
    auto* entityB = GetParticipantBEntity();
    
    if (entityA == nullptr || entityB == nullptr) return;

    auto* inventoryA = entityA->GetComponent<InventoryComponent>();
    auto* inventoryB = entityB->GetComponent<InventoryComponent>();
    auto* missionsA = entityA->GetComponent<MissionComponent>();
    auto* missionsB = entityB->GetComponent<MissionComponent>();
    auto* characterA = entityA->GetCharacter();
    auto* characterB = entityB->GetCharacter();

    if (inventoryA == nullptr || inventoryB == nullptr || characterA == nullptr || characterB == nullptr || missionsA == nullptr || missionsB == nullptr) return;

    // Copy the offers: CancelTrade below deletes this trade.
    const LWOOBJID tradeId = m_TradeId;
    const uint64_t coinsA = m_CoinsA;
    const uint64_t coinsB = m_CoinsB;
    const std::vector<TradeItem> itemsA = m_ItemsA;
    const std::vector<TradeItem> itemsB = m_ItemsB;

    // Validate both offers against the current inventories/coins before moving anything.
    const auto offerValid = [](InventoryComponent* inventory, Character* character, uint64_t coins, const std::vector<TradeItem>& items) {
        if (character->GetCoins() < 0 || coins > static_cast<uint64_t>(character->GetCoins())) return false;

        std::unordered_set<LWOOBJID> seen; // an item offered twice would be given twice

        for (const auto& tradeItem : items)
        {
            auto* item = inventory->FindItemById(tradeItem.itemId);

            if (!seen.insert(tradeItem.itemId).second) return false;
            if (item != nullptr && (item->GetBound() || item->GetInventory()->GetType() == VENDOR_BUYBACK)) return false;
            if (item == nullptr || item->GetLot() != tradeItem.itemLot || tradeItem.itemCount == 0 || tradeItem.itemCount > item->GetCount()) return false;
        }

        return true;
    };

    if (!offerValid(inventoryA, characterA, coinsA, itemsA) || !offerValid(inventoryB, characterB, coinsB, itemsB))
    {
        Game::logger->Log("Trade", "Trade (%llu) offers no longer valid, canceling\n", tradeId);

        Cancel();

        TradingManager::Instance()->CancelTrade(tradeId);

        return;
    }

    Game::logger->Log("Trade", "Completing trade (%llu): A gives %llu coins + %u items, B gives %llu coins + %u items\n", tradeId, coinsA, static_cast<uint32_t>(itemsA.size()), coinsB, static_cast<uint32_t>(itemsB.size()));

    characterA->SetCoins(characterA->GetCoins() - static_cast<int64_t>(coinsA) + static_cast<int64_t>(coinsB), LOOT_SOURCE_TRADE);
    characterB->SetCoins(characterB->GetCoins() - static_cast<int64_t>(coinsB) + static_cast<int64_t>(coinsA), LOOT_SOURCE_TRADE);

    const auto removeOffer = [](InventoryComponent* inventory, MissionComponent* missions, const std::vector<TradeItem>& items) {
        for (const auto& tradeItem : items)
        {
            auto* item = inventory->FindItemById(tradeItem.itemId);

            if (item == nullptr) continue;

            if (item->IsEquipped()) item->UnEquip();

            // Remove the exact traded item (not just any stack of that LOT); no disassembly.
            item->SetCount(item->GetCount() - tradeItem.itemCount, false, false);

            missions->Progress(MissionTaskType::MISSION_TASK_TYPE_ITEM_COLLECTION, tradeItem.itemLot, LWOOBJID_EMPTY, "", -static_cast<int32_t>(tradeItem.itemCount));
        }
    };

    removeOffer(inventoryA, missionsA, itemsA);
    removeOffer(inventoryB, missionsB, itemsB);

    for (const auto& tradeItem : itemsA)
    {
        inventoryB->AddItem(tradeItem.itemLot, tradeItem.itemCount);
    }

    for (const auto& tradeItem : itemsB)
    {
        inventoryA->AddItem(tradeItem.itemLot, tradeItem.itemCount);
    }

    TradingManager::Instance()->CancelTrade(tradeId);

    characterA->SaveXMLToDatabase();
    characterB->SaveXMLToDatabase();
}

void Trade::Cancel() 
{
    auto* entityA = GetParticipantAEntity();
    auto* entityB = GetParticipantBEntity();
    
    if (entityA == nullptr || entityB == nullptr) return;

    GameMessages::SendServerTradeCancel(entityA->GetObjectID(), entityA->GetSystemAddress());
    GameMessages::SendServerTradeCancel(entityB->GetObjectID(), entityB->GetSystemAddress());
}

void Trade::SendUpdateToOther(LWOOBJID participant) 
{
    Entity* other = nullptr;
    Entity* self = nullptr;
    uint64_t coins;
    std::vector<TradeItem> itemIds;

    Game::logger->Log("Trade", "Attempting to send trade update\n");
    
    if (participant == m_ParticipantA)
    {
        other = GetParticipantBEntity();
        self = GetParticipantAEntity();
        coins = m_CoinsA;
        itemIds = m_ItemsA;
    }
    else if (participant == m_ParticipantB)
    {
        other = GetParticipantAEntity();
        self = GetParticipantBEntity();
        coins = m_CoinsB;
        itemIds = m_ItemsB;
    }
    else
    {
        return;
    }
    
    if (other == nullptr || self == nullptr) return;

    std::vector<TradeItem> items {};
    
    auto* inventoryComponent = self->GetComponent<InventoryComponent>();

    if (inventoryComponent == nullptr) return;

    for (const auto tradeItem : itemIds)
    {
        auto* item = inventoryComponent->FindItemById(tradeItem.itemId);

        if (item == nullptr) return;

        if (tradeItem.itemCount > item->GetCount()) return;

        items.push_back(tradeItem);
    }

    Game::logger->Log("Trade", "Sending trade update\n");
    
    GameMessages::SendServerTradeUpdate(other->GetObjectID(), coins, items, other->GetSystemAddress());
}

TradingManager::TradingManager()
{
}

TradingManager::~TradingManager()
{
    for (const auto& pair : trades)
    {
        delete pair.second;
    }
    
    trades.clear();
}

Trade* TradingManager::GetTrade(LWOOBJID tradeId) const
{
    const auto& pair = trades.find(tradeId);

    if (pair == trades.end()) return nullptr;

    return pair->second;
}

Trade* TradingManager::GetPlayerTrade(LWOOBJID playerId) const
{
    for (const auto& pair : trades)
    {
        if (pair.second->IsParticipant(playerId))
        {
            return pair.second;
        }
    }
    
    return nullptr;
}

void TradingManager::CancelTrade(LWOOBJID tradeId) 
{
    auto* trade = GetTrade(tradeId);

    if (trade == nullptr) return;
    
    delete trade;

    trades.erase(tradeId);
}

Trade* TradingManager::NewTrade(LWOOBJID participantA, LWOOBJID participantB) 
{
    const LWOOBJID tradeId = ObjectIDManager::Instance()->GenerateObjectID();

    auto* trade = new Trade(tradeId, participantA, participantB);
    
    trades[tradeId] = trade;

    Game::logger->Log("TradingManager", "Created new trade between (%llu) <-> (%llu)\n", participantA, participantB);

    return trade;
}
