#ifndef CHESTCOMPONENT_H
#define CHESTCOMPONENT_H

#include "BitStream.h"
#include "dCommonVars.h"
#include "RakNetTypes.h"
#include "Component.h"
#include "NiPoint3.h"

#include <map>
#include <unordered_map>

class Entity;

/**
 * Alpha component id 22 (LWOChestComponent). Loot chests: in the 0.179 alpha a kill does not scatter items on the
 * floor, it drops a chest (LOT 2196 "Accessory Treasure Chest") owned by the killer. Opening it shows
 * LootSelection.gfx, where the owner takes items one by one or all at once.
 *
 * Replica (construction only, no flag bit): owner objId (64) + lootSourceId (32).
 *
 * Protocol (client: LWOChestComponent::iSendMessage 0x00c73270, NS_UIScene_LootSelection 0x00930e00):
 *  - the owner uses the chest (RequestUse) -> server sends LootSelectionUpdate (455, the item list), then
 *    LootOpenWindow (454), which opens the window over that list;
 *  - TakeLootChestItem (456) {u32 index in the list}, or LootTakeAll (559), to the chest;
 *  - the server answers with a new LootSelectionUpdate, or LootCloseWindow (571) once the chest is empty.
 */
class ChestComponent : public Component {
public:
    static const uint32_t ComponentType = COMPONENT_TYPE_CHEST;

    /** The chest object (CDClient: chest component 22, "Loot Drop Container"). */
    static const LOT LootChestLot = 2196;

    struct LootEntry {
        LOT lot = LOT_NULL;
        int32_t count = 0;
    };

    ChestComponent(Entity* parent);
    ~ChestComponent() override;

    void Serialize(RakNet::BitStream* outBitStream, bool bIsInitialUpdate, unsigned int& flags);
    void Update(float deltaTime) override;
    void OnUse(Entity* originator) override;

    /** TakeLootChestItem (456): the owner picked the item at this position in the list. */
    void HandleTakeItem(Entity* player, uint32_t index);

    /** LootTakeAll (559). */
    void HandleTakeAll(Entity* player);

    /** The window was closed without taking everything. */
    void HandleWindowClosed(Entity* player);

    LWOOBJID GetOwner() const { return m_OwnerObjId; }
    void SetOwner(const LWOOBJID& owner) { m_OwnerObjId = owner; }

    int32_t GetLootSourceId() const { return m_LootSourceObjId; }
    void SetLootSourceId(int32_t id) { m_LootSourceObjId = id; }

    bool IsOpened() const { return m_Opened; }
    void SetOpened(bool opened) { m_Opened = opened; }

    void AddLoot(LOT lot, int32_t count);
    bool IsEmpty() const { return m_Loot.empty(); }

    /**
     * Drops a chest holding these items at the source's position, owned by the player. Floor loot (see IsFloorLoot)
     * is left out: the caller drops that on the floor. Returns false (no chest) if nothing went in.
     * If the owner has an unopened chest close by, the items go into that one and its lifetime starts over.
     */
    static bool SpawnLootChest(Entity* owner, Entity* source, const std::unordered_map<LOT, int32_t>& items);

    /** Loot that never goes into a chest and drops loose on the floor: powerups and bricks. */
    static bool IsFloorLoot(LOT lot);

    /** Whether new loot should go into chests (worldconfig "loot_chests", default on). */
    static bool LootChestsEnabled();

    /** The chest whose window this player has open, for messages that do not arrive on the chest itself. */
    static ChestComponent* GetOpenChest(const LWOOBJID& player);

private:
    /** The owner's closest unopened chest within the combine radius, or nullptr. */
    static ChestComponent* FindChestToCombine(const LWOOBJID& owner, const NiPoint3& position);

    /** Shows a new chest, or moves one, clear of quickbuilds. Returns true if another chest took this one's place. */
    bool UpdatePosition();

    void SendLootList(Entity* player);
    void GiveEntry(Entity* player, const LootEntry& entry);
    void Close(Entity* player);

    LWOOBJID m_OwnerObjId = LWOOBJID_EMPTY;
    int32_t m_LootSourceObjId = -1;
    NiPoint3 m_DropPosition = NiPoint3::ZERO;
    bool m_CheckPosition = true;
    bool m_Constructed = false; // Whether clients have been sent the chest
    bool m_Opened = false;

    /** Keyed by a running id; the client lists the items in key order and answers with the position. */
    std::map<LWOOBJID, LootEntry> m_Loot;
    LWOOBJID m_NextKey = 1;

    float m_Lifetime = 0.0f;
    bool m_Closing = false;

    static std::unordered_map<LWOOBJID, LWOOBJID> s_OpenChests; // player -> chest
};

#endif // CHESTCOMPONENT_H
