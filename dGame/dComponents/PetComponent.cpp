#include "PetComponent.h"
#include <algorithm>
#include "GameMessages.h"
#include "BrickDatabase.h"
#include "CDClientDatabase.h"
#include "CDClientManager.h"
#include "CDComponentsRegistryTable.h"
#include "ChatPackets.h"
#include "EntityManager.h"
#include "Character.h"
#include "CharacterComponent.h"
#include "InventoryComponent.h"
#include "Item.h"
#include "MissionComponent.h"
#include "SwitchComponent.h"
#include "DestroyableComponent.h"
#include "dpWorld.h"
#include "PetDigServer.h"
#include "../dWorldServer/ObjectIDManager.h"

#include "Game.h"
#include "dChatFilter.h"
#include "Database.h"
#include "NameModeration.h"
#include "ExhibitModeration.h"

static constexpr LOT PEANUT_PET_LOT = 3050;     // Elephant
static constexpr LOT BAG_OF_PEANUTS_LOT = 6265;

std::unordered_map<LOT, PetComponent::PetPuzzleData> PetComponent::buildCache {};
std::unordered_map<LWOOBJID, LWOOBJID> PetComponent::currentActivities {};
std::unordered_map<LWOOBJID, LWOOBJID> PetComponent::activePets {};

/**
 * Maps all the pet lots to a flag indicating that the player has caught it. All basic pets have been guessed by ObjID
 * while the faction ones could be checked using their respective missions.
 */
std::map<LOT, uint32_t> PetComponent::petFlags = {
        { 3050, 801 },  // Elephant
        { 3054, 803 },  // Cat
        { 3195, 806 },  // Triceratops
        { 3254, 807 },  // Terrier
        { 3261, 811 },  // Skunk
        { 3672, 813 },  // Bunny
        { 3994, 814 },  // Crocodile
        { 5635, 815 },  // Doberman
        { 5636, 816 },  // Buffalo
        { 5637, 818 },  // Robot Dog
        { 5639, 819 },  // Red Dragon
        { 5640, 820 },  // Tortoise
        { 5641, 821 },  // Green Dragon
        { 5643, 822 },  // Panda, see mission 786
        { 5642, 823 },  // Mantis
        { 6720, 824 },  // Warthog
        { 3520, 825 },  // Lion, see mission 1318
        { 7638, 826 },  // Goat
        { 7694, 827 },  // Crab
        { 12294, 829 }, // Reindeer
        { 12431, 830 }, // Stegosaurus, see mission 1386
        { 12432, 831 }, // Saber cat, see mission 1389
        { 12433, 832 }, // Gryphon, see mission 1392
        { 12434, 833 }, // Alien, see mission 1188
        // 834: unknown?, see mission 506, 688
        { 16210, 836 },  // Ninjago Earth Dragon, see mission 1836
        { 13067, 838 }, // Skeleton dragon
};

PetComponent::PetComponent(Entity* parent, uint32_t componentId) : Component(parent)
{
    m_ComponentId = componentId;

    m_Interaction = LWOOBJID_EMPTY;
    m_Owner = LWOOBJID_EMPTY;
    m_ModerationStatus = 0;
    m_Tamer = LWOOBJID_EMPTY;
    m_ModelId = LWOOBJID_EMPTY;
    m_Timer = 0;
    m_TimerAway = 0;
    m_DatabaseId = LWOOBJID_EMPTY;
    m_Status = 67108866; // Tamable
    m_Ability = PetAbilityType::Invalid;
    m_StartPosition = NiPoint3::ZERO;
    m_MovementAI = nullptr;
    m_TresureTime = 0;
    m_Preconditions = nullptr;
}

void PetComponent::Serialize(RakNet::BitStream* outBitStream, bool bIsInitialUpdate, unsigned int& flags) 
{
    const bool tamed = m_Owner != LWOOBJID_EMPTY;

    outBitStream->Write1(); // Dirty?

    outBitStream->Write<uint32_t>(static_cast<unsigned int>(m_Status));
    outBitStream->Write<uint32_t>(static_cast<uint32_t>(tamed ? m_Ability : PetAbilityType::Invalid)); // Something with the overhead icon?

    const bool interacting = m_Interaction != LWOOBJID_EMPTY;

    outBitStream->Write(interacting);
    if (interacting)
    {
        outBitStream->Write(m_Interaction);
    }
    
    outBitStream->Write(tamed);
    if (tamed)
    {
        outBitStream->Write(m_Owner);
    }

    // Alpha LWOPetComponent::Unserialize (0x00cf8620): hasName, u8 len, UTF-16 name. No moderation
    // status and no owner name (1.10.64 additions).
    outBitStream->Write(tamed);
    if (tamed)
    {
        const auto nameData = GeneralUtils::ASCIIToUTF16(m_Name);

        outBitStream->Write(static_cast<uint8_t>(nameData.size()));
        for (const auto c : nameData)
        {
            outBitStream->Write(c);
        }
    }
}

bool PetComponent::CanTame(Entity* originator)
{
    // Pet taming is learned from Coalessa at the Pet Ranch: accepting her "Tame a Pet" (110) unlocks the
    // tame-pet emote (115, locked by default). Characters that took 110 before this gate existed get it here.
    auto* character = originator->GetCharacter();

    if (character == nullptr)
    {
        return false;
    }

    const auto& emotes = character->GetUnlockedEmotes();

    if (std::find(emotes.begin(), emotes.end(), TAME_PET_EMOTE) != emotes.end())
    {
        return true;
    }

    auto* missionComponent = originator->GetComponent<MissionComponent>();

    if (missionComponent == nullptr || missionComponent->GetMission(TAME_A_PET_MISSION) == nullptr) // never accepted
    {
        return false;
    }

    character->UnlockEmote(TAME_PET_EMOTE);

    return true;
}

void PetComponent::OnUse(Entity* originator)
{
    if (m_Owner != LWOOBJID_EMPTY)
    {
        return;
    }

    if (m_Tamer != LWOOBJID_EMPTY)
    {
        auto* tamer = EntityManager::Instance()->GetEntity(m_Tamer);

        if (tamer != nullptr)
        {
            return;
        }
        
        m_Tamer = LWOOBJID_EMPTY;
    }

    auto* inventoryComponent = originator->GetComponent<InventoryComponent>();

    if (inventoryComponent == nullptr)
    {
        return;
    }

    if (m_Preconditions != nullptr && !m_Preconditions->Check(originator, true)) {
        return;
    }

    if (!CanTame(originator)) {
        ChatPackets::SendSystemMessage(originator->GetSystemAddress(), u"You haven't learned to tame pets yet. Visit Coalessa at the Pet Ranch first!");

        return;
    }

    // Stinky pets (skunk, dragons) turn tamable only after being hit with the water gun (DamagingPets).
    if (m_Parent->GetVar<bool>(u"IsEvil"))
    {
        ChatPackets::SendSystemMessage(originator->GetSystemAddress(), u"This pet is too stinky to tame. Spray it with your water gun first!");

        return;
    }

    // The elephant has to be bribed with a bag of peanuts, which is used up once the pet is tamed.
    if (m_Parent->GetLOT() == PEANUT_PET_LOT && inventoryComponent->GetLotCount(BAG_OF_PEANUTS_LOT) == 0)
    {
        ChatPackets::SendSystemMessage(originator->GetSystemAddress(), u"This elephant won't be tamed without a Bag of Peanuts.");

        return;
    }

    auto* movementAIComponent = m_Parent->GetComponent<MovementAIComponent>();

    if (movementAIComponent != nullptr)
    {
        movementAIComponent->HoldPosition(); // Nothing may push the pet away from the tamer during the minigame.
    }

    inventoryComponent->DespawnPet();

    const auto& cached = buildCache.find(m_Parent->GetLOT());
    int32_t imaginationCost = 0;

    if (cached == buildCache.end())
    {
        std::stringstream query;

        query << "SELECT ValidPiecesLXF, PuzzleModelLot, Timelimit, NumValidPieces, imagCostPerBuild FROM TamingBuildPuzzles WHERE NPCLot = " << std::to_string(m_Parent->GetLOT()) << ";";

        auto result = CDClientDatabase::ExecuteQuery(query.str());

        if (result.eof())
        {
            ChatPackets::SendSystemMessage(originator->GetSystemAddress(), u"Failed to find the puzzle minigame for this pet.");

            return;
        }

        // The alpha client loads the puzzle model (ValidPiecesLXF) and checks the pieces itself
        // (LWOPlayerPetTamingComponent::TryBuild), so the server never reads the .lxfml.
        PetPuzzleData data;
        data.puzzleModelLot = result.getIntField(1);
        data.timeLimit = result.getFloatField(2);
        data.numValidPieces = result.getIntField(3);
        data.imaginationCost = result.getIntField(4);
        if (data.timeLimit <= 0) data.timeLimit = 60;
        imaginationCost = data.imaginationCost;

        buildCache[m_Parent->GetLOT()] = data;

        result.finalize();
    }
    else
    {
        imaginationCost = cached->second.imaginationCost;
    }

    auto* destroyableComponent = originator->GetComponent<DestroyableComponent>();
    
    if (destroyableComponent == nullptr)
    {
        return;
    }

    auto imagination = destroyableComponent->GetImagination();

    if (imagination < imaginationCost)
    {
        return;
    }

    auto petPosition = m_Parent->GetPosition();

    auto originatorPosition = originator->GetPosition();

    m_Parent->SetRotation(NiQuaternion::LookAt(petPosition, originatorPosition));

    // Where the tamer is made to stand. The alpha client only lets bricks be picked while the pet is still the
    // player's interaction (LWOPlayerPetTamingComponent::SelectPiece is reached through
    // LWOCharacterComponent::HandleMouseNonInteraction, which asks the interaction target for GetInteraction == 4),
    // and LWOCharacterComponent::CheckForInteractions (0x00c669a0) ends that interaction every 500 ms once the 3D
    // distance to the pet exceeds its interaction distance: the object's interaction_distance, else 16. At 15 units,
    // plus any height difference, the tamer was out of range right after the teleport and no brick could be clicked.
    // The puzzle sits halfway between player and pet, so standing closer costs nothing.
    float interactionDistance = m_Parent->GetVar<float>(u"interaction_distance");

    if (interactionDistance <= 0)
    {
        interactionDistance = 10;
    }
    else
    {
        interactionDistance *= 0.65f;
    }

    auto position = originatorPosition;
    
    NiPoint3 forward = NiQuaternion::LookAt(m_Parent->GetPosition(), originator->GetPosition()).GetForwardVector(); //m_Parent->GetRotation().GetForwardVector();
    forward.y = 0;

    if (dpWorld::Instance().IsLoaded())
    {
        /*
        if (interactionDistance > 2)
        {
            interactionDistance -= 1;
        }
        */

        NiPoint3 attempt = petPosition + forward * interactionDistance;
        
        /*
        float deg = std::atan2(petPosition.z - originatorPosition.z, petPosition.x - originatorPosition.x); //* 180 / M_PI;

        auto position = NiPoint3(
            petPosition.x + interactionDistance * std::cos(-deg),
            petPosition.y,
            petPosition.z + interactionDistance * std::sin(-deg)
        );
        */

        float y = dpWorld::Instance().GetHeightAtPoint(attempt);

        // Step in toward the pet while the spot is on a different level. This stepped from the player along the
        // pet's facing, which could land anywhere, including out of the client's interaction range.
        while (std::abs(y - petPosition.y) > 4 && interactionDistance > 4)
        {
            interactionDistance -= 0.5f;

            attempt = petPosition + forward * interactionDistance;

            y = dpWorld::Instance().GetHeightAtPoint(attempt);
        }

        // attempt.y is still the pet's height (forward has no y); stand the tamer on the navmesh instead.
        attempt.y = y;
        position = attempt;
    }
    else
    {
        position = petPosition + forward * interactionDistance;
    }
    

    auto rotation = NiQuaternion::LookAt(position, petPosition);

    //GameMessages::SendTeleport(originator->GetObjectID(), position, rotation, originator->GetSystemAddress(), true);
    
    GameMessages::SendNotifyPetTamingMinigame(
        originator->GetObjectID(),
        m_Parent->GetObjectID(),
        LWOOBJID_EMPTY,
        true,
        NOTIFY_TYPE_BEGIN,
        petPosition,
        position,
        rotation,
        UNASSIGNED_SYSTEM_ADDRESS
    );

    GameMessages::SendNotifyPetTamingMinigame(
        m_Parent->GetObjectID(),
        LWOOBJID_EMPTY,
        originator->GetObjectID(),
        true,
        NOTIFY_TYPE_BEGIN,
        petPosition,
        position,
        rotation,
        UNASSIGNED_SYSTEM_ADDRESS
    );

    m_Tamer = originator->GetObjectID();
    SetStatus(5);

    // m_Timer was the wander countdown until now, and with a tamer set Update treats it as the taming time limit:
    // left running it failed the minigame a few seconds in. Live set the limit on StartServerPetMinigameTimer, which
    // the alpha client never sends (it runs its own "UpdateTamingTimer"), so no server limit until one is ported.
    m_Timer = 0;

    currentActivities.insert_or_assign(m_Tamer, m_Parent->GetObjectID());

    // Notify the start of a pet taming minigame
    for (CppScripts::Script* script : CppScripts::GetEntityScripts(m_Parent)) {
        script->OnNotifyPetTamingMinigame(m_Parent, originator, NOTIFY_TYPE_BEGIN);
    }
}

// Pet speeds in units per second; MovementAIComponent wants a multiple of the LOT's physics speed (6 for every pet).
// The alpha client picks the animation from that same multiple (GetGroundMovementAnim 0x00c7fa60): walking below
// 0.53 (if the model has a walk animation), otherwise the run animation played at speed / physics speed, so 15 units/s looked like a frantic sprint.
static constexpr float PET_WALK_SPEED = 2.5f; // PetComponent.walkSpeed, the same for every pet
static constexpr float PET_RUN_SPEED = 5.0f;  // PetComponent.runSpeed
// PetComponent.sprintSpeed is 10, but players run at 16.1: the pet would drop behind and be warped over and over.
static constexpr float PET_CATCH_UP_SPEED = 17.5f;
static constexpr float PET_WALK_DISTANCE = 8.0f;
static constexpr float PET_CATCH_UP_DISTANCE = 14.0f; // Below the 15 units at which Update starts counting towards a warp

static float ToSpeedMultiplier(Entity* pet, float unitsPerSecond)
{
    const auto baseSpeed = MovementAIComponent::GetBaseSpeed(pet->GetLOT());

    return baseSpeed > 0 ? unitsPerSecond / baseSpeed : 1.0f;
}

static float GetFollowSpeed(float distance)
{
    if (distance <= PET_WALK_DISTANCE) return PET_WALK_SPEED;
    if (distance >= PET_CATCH_UP_DISTANCE) return PET_CATCH_UP_SPEED;

    const auto factor = (distance - PET_WALK_DISTANCE) / (PET_CATCH_UP_DISTANCE - PET_WALK_DISTANCE);

    return PET_RUN_SPEED + factor * (PET_CATCH_UP_SPEED - PET_RUN_SPEED);
}

void PetComponent::Update(float deltaTime) 
{
    if (m_StartPosition == NiPoint3::ZERO)
    {
        m_StartPosition = m_Parent->GetPosition();
    }

    if (m_Owner == LWOOBJID_EMPTY)
    {
        if (m_Tamer != LWOOBJID_EMPTY)
        {
            if (m_Timer > 0)
            {
                m_Timer -= deltaTime;

                if (m_Timer <= 0)
                {
                    m_Timer = 0;

                    ClientFailTamingMinigame();
                }
            }
        }
        else
        {
            if (m_Timer > 0)
            {
                m_Timer -= deltaTime;

                if (m_Timer <= 0)
                {
                    Wander();
                    EntityManager::Instance()->SerializeEntity(m_Parent);
                }
            }
            else
            {
                m_Timer = 5;
            }
        }

        return;
    }

    auto* owner = GetOwner();

    if (owner == nullptr)
    {
        m_Parent->Kill();

        return;
    }

    m_MovementAI = m_Parent->GetComponent<MovementAIComponent>();

    if (m_MovementAI == nullptr)
    {
        return;
    }

    if (m_TresureTime > 0)
    {
        auto* tresure = EntityManager::Instance()->GetEntity(m_Interaction);

        if (tresure == nullptr)
        {
            m_TresureTime = 0;

            return;
        }

        m_TresureTime -= deltaTime;
        
        m_MovementAI->Stop();

        if (m_TresureTime <= 0)
        {
            m_Parent->SetOwnerOverride(m_Owner);

            tresure->Smash(m_Parent->GetObjectID());

            m_Interaction = LWOOBJID_EMPTY;

            m_TresureTime = 0;
        }

        return;
    }

    auto destination = owner->GetPosition();
    NiPoint3 position = m_MovementAI->GetCurrentPosition();

    float distanceToOwner = Vector3::DistanceSquared(position, destination);

    if (distanceToOwner > 50 * 50 || m_TimerAway > 5)
    {
        m_MovementAI->Warp(destination);

        m_Timer = 1;
        m_TimerAway = 0;

        return;
    }

    if (distanceToOwner > 15 * 15 || std::abs(destination.y - position.y) >= 3)
    {
        m_TimerAway += deltaTime;
    }
    else
    {
        m_TimerAway = 0;
    }

    if (m_Timer > 0)
    {
        m_Timer -= deltaTime;
        
        return;
    }

    SwitchComponent* closestSwitch = SwitchComponent::GetClosestSwitch(position);

    float haltDistance = 5;

    if (closestSwitch != nullptr)
    {
        if (!closestSwitch->GetActive())
        {
            NiPoint3 switchPosition = closestSwitch->GetParentEntity()->GetPosition();
            float distance = Vector3::DistanceSquared(position, switchPosition);
            if (distance < 3 * 3)
            {
                m_Interaction = closestSwitch->GetParentEntity()->GetObjectID();
                closestSwitch->EntityEnter(m_Parent);
            }
            else if (distance < 20 * 20)
            {
                haltDistance = 1;

                destination = switchPosition;
            }
        }
    }

    Entity* closestTresure = PetDigServer::GetClosestTresure(position);

    if (closestTresure != nullptr)
    {
        // Skeleton Dragon Pat special case for bone digging
        if (closestTresure->GetLOT() == 12192 && m_Parent->GetLOT() != 13067)
        {
            goto skipTresure;
        }

        NiPoint3 tresurePosition = closestTresure->GetPosition();
        float distance = Vector3::DistanceSquared(position, tresurePosition);
        if (distance < 3 * 3)
        {
            m_Interaction = closestTresure->GetObjectID();
            
            Command(NiPoint3::ZERO, LWOOBJID_EMPTY, 1, 202, true);

            m_TresureTime = 2;
        }
        else if (distance < 10 * 10)
        {
            haltDistance = 1;

            destination = tresurePosition;
        }
    }

    skipTresure:

    // At once a second the pet reached its owner's old position and stood there until the next look.
    m_Timer = 0.25f;

    if (Vector3::DistanceSquared(position, destination) < haltDistance * haltDistance)
    {
        m_MovementAI->Stop();

        return;
    }

    m_MovementAI->SetHaltDistance(haltDistance);
    
    m_MovementAI->SetSpeed(ToSpeedMultiplier(m_Parent, GetFollowSpeed(std::sqrt(Vector3::DistanceSquared(position, destination)))));

    m_MovementAI->SetDestination(destination);
}

void PetComponent::TryBuild(std::vector<Brick>& bricks, bool clientFailed) 
{
    if (m_Tamer == LWOOBJID_EMPTY) return;

    auto* tamer = EntityManager::Instance()->GetEntity(m_Tamer);

    if (tamer == nullptr)
    {
        m_Tamer = LWOOBJID_EMPTY;

        return;
    }

    const auto& cached = buildCache.find(m_Parent->GetLOT());

    if (cached == buildCache.end())
    {
        GameMessages::SendPetTamingTryBuildResult(m_Tamer, false, 0, tamer->GetSystemAddress());

        return;
    }

    auto* destroyableComponent = tamer->GetComponent<DestroyableComponent>();
    
    if (destroyableComponent == nullptr)
    {
        return;
    }

    auto imagination = destroyableComponent->GetImagination();

    imagination -= cached->second.imaginationCost;

    destroyableComponent->SetImagination(imagination);

    EntityManager::Instance()->SerializeEntity(tamer);

    // Live-client path only: the alpha checks the build itself and never sends PetTamingTryBuild. buildFile is no
    // longer filled in, so this would always fail if something did send it.
    const auto& trueBricks = BrickDatabase::Instance()->GetBricks(cached->second.buildFile);

    if (trueBricks.empty() || bricks.empty())
    {
        GameMessages::SendPetTamingTryBuildResult(m_Tamer, false, 0, tamer->GetSystemAddress());

        return;
    }
    
	auto* brickIDTable = CDClientManager::Instance()->GetTable<CDBrickIDTableTable>("BrickIDTable");

    int32_t correct = 0;

    for (const auto& brick : bricks)
    {
        const auto brickEntries = brickIDTable->Query([brick](const CDBrickIDTable& entry)
        {
            return entry.NDObjectID == brick.designerID;
        });

        if (brickEntries.empty())
        {
            continue;
        }

        const auto designerID = brickEntries[0].LEGOBrickID;
        
        for (const auto& trueBrick : trueBricks)
        {
            if (designerID == trueBrick.designerID && brick.materialID == trueBrick.materialID)
            {
                correct++;

                break;
            }
        }
    }

    const auto success = correct >= cached->second.numValidPieces;

    GameMessages::SendPetTamingTryBuildResult(m_Tamer, success, correct, tamer->GetSystemAddress());

    if (!success)
    {
        if (imagination < cached->second.imaginationCost)
        {
            ClientFailTamingMinigame();
        }
    }
    else
    {
        m_Timer = 0;
    }
}

void PetComponent::NotifyTamingBuildSuccess(NiPoint3 position) 
{
    if (m_Tamer == LWOOBJID_EMPTY) return;

    auto* tamer = EntityManager::Instance()->GetEntity(m_Tamer);

    if (tamer == nullptr)
    {
        m_Tamer = LWOOBJID_EMPTY;

        return;
    }

    const auto& cached = buildCache.find(m_Parent->GetLOT());

    if (cached == buildCache.end())
    {
        return;
    }

    GameMessages::SendPlayFXEffect(tamer, -1, u"petceleb", "", LWOOBJID_EMPTY, 1, 1, true);
    GameMessages::SendPlayAnimation(tamer, u"rebuild-celebrate");

    EntityInfo info {};
    info.lot = cached->second.puzzleModelLot;
    info.pos = position;
    info.rot = NiQuaternion::IDENTITY;
    info.spawnerID = tamer->GetObjectID();

    auto* modelEntity = EntityManager::Instance()->CreateEntity(info);
    
    m_ModelId = modelEntity->GetObjectID();

    EntityManager::Instance()->ConstructEntity(modelEntity);

    GameMessages::SendNotifyTamingModelLoadedOnServer(m_Tamer, tamer->GetSystemAddress());

    GameMessages::SendPetResponse(m_Tamer, m_Parent->GetObjectID(), 0, 10, 0, tamer->GetSystemAddress());

    auto* inventoryComponent = tamer->GetComponent<InventoryComponent>();

    if (inventoryComponent == nullptr)
    {
        return;
    }

    if (m_Parent->GetLOT() == PEANUT_PET_LOT)
    {
        inventoryComponent->RemoveItem(BAG_OF_PEANUTS_LOT, 1);
    }

    LWOOBJID petSubKey = ObjectIDManager::Instance()->GenerateRandomObjectID();

	petSubKey = GeneralUtils::SetBit(petSubKey, OBJECT_BIT_CHARACTER);
	petSubKey = GeneralUtils::SetBit(petSubKey, OBJECT_BIT_PERSISTENT);

    m_DatabaseId = petSubKey;
    
    std::string petName = tamer->GetCharacter()->GetName();
    petName += "'s Pet";

    // Alpha: AddPetToPlayer is what opens the naming dialog (LWOPetControlComponent::iSendMessage 0x00cfa080 case
    // 0x269 toggles "TogglePetNaming"); the client answers with RequestSetPetName.
    GameMessages::SendAddPetToPlayer(m_Tamer, 0, GeneralUtils::ASCIIToUTF16(petName), petSubKey, m_Parent->GetLOT(), tamer->GetSystemAddress());

    GameMessages::SendRegisterPetID(m_Tamer, m_Parent->GetObjectID(), tamer->GetSystemAddress());

    GameMessages::SendRegisterPetDBID(m_Tamer, petSubKey, tamer->GetSystemAddress());

    DatabasePet databasePet {};

    databasePet.lot = m_Parent->GetLOT();
    // Approved, so Activate below keeps this name instead of reloading a (missing) moderation entry and sending the
    // client an empty SetPetName, which would commit the pending pet nameless before the player names it.
    databasePet.moderationState = 2;
    databasePet.name = petName;

    inventoryComponent->SetDatabasePet(petSubKey, databasePet);

    // Alpha pet LOTs (e.g. 3054 Cat Pet) have no item component. A tamed pet is instead a LOT 3903 "Pet Inventory
    // Item" whose subkey is the pet DB ID: LWOInventoryComponent::GetItemDetails (0x00cc5070) special-cases 3903 and
    // FillinDetailsPet (0x00cc4c40) looks the subkey up in the pet list (GetLotForPetByDBID / GetNameForPetByDBID)
    // for the pet's name and icon. Using it (Item::UseNonEquip) summons the pet by that subkey.
    const auto petItemLot = CDClientManager::Instance()->GetTable<CDComponentsRegistryTable>("ComponentsRegistry")->GetByIDAndType(m_Parent->GetLOT(), COMPONENT_TYPE_ITEM, -1) != -1
        ? m_Parent->GetLOT()
        : LOT_PET_INVENTORY_ITEM;

    inventoryComponent->AddItem(petItemLot, 1, INVALID, {}, LWOOBJID_EMPTY, true, false, petSubKey);
    Item* item = inventoryComponent->FindItemBySubKey(petSubKey);

    if (item != nullptr)
    {
        Activate(item, false);
    }
    else
    {
        inventoryComponent->DespawnPet();

        m_Owner = m_Tamer;
        m_OwnerName = tamer->GetCharacter()->GetName();
        m_Name = petName;
        activePets[m_Owner] = m_Parent->GetObjectID();
        m_Timer = 3;

        EntityManager::Instance()->SerializeEntity(m_Parent);
    }

    m_Timer = 0;

    GameMessages::SendNotifyPetTamingMinigame(
        m_Tamer,
        LWOOBJID_EMPTY,
        LWOOBJID_EMPTY,
        false,
        NOTIFY_TYPE_NAMINGPET,
        NiPoint3::ZERO,
        NiPoint3::ZERO,
        NiQuaternion::IDENTITY,
        UNASSIGNED_SYSTEM_ADDRESS
    );

    // Triggers the catch a pet missions
    if (petFlags.find(m_Parent->GetLOT()) != petFlags.end()) {
        tamer->GetCharacter()->SetPlayerFlag(petFlags.at(m_Parent->GetLOT()), true);
    }

    auto* missionComponent = tamer->GetComponent<MissionComponent>();

    if (missionComponent != nullptr)
    {
        //missionComponent->ForceProgress(506, 768, 1, false);
        missionComponent->Progress(MissionTaskType::MISSION_TASK_TYPE_PET_TAMING, m_Parent->GetLOT());
    }

    SetStatus(1);

    auto* characterComponent = tamer->GetComponent<CharacterComponent>();
    if (characterComponent != nullptr) {
        characterComponent->UpdatePlayerStatistic(PetsTamed);
    }
}

void PetComponent::RequestSetPetName(std::u16string name) 
{
    if (m_Tamer == LWOOBJID_EMPTY)
    {
        if (m_Owner != LWOOBJID_EMPTY)
        {
            auto* owner = GetOwner();

            if (owner == nullptr) return;

            // Approved: shown at once. Waiting: keeps its current name until the verdict (NameModeration::Update).
            // Blocked: refused, keeps its current name.
            const auto requested = GeneralUtils::UTF16ToWTF8(name);
            const auto status = SetPetNameForModeration(requested, owner);

            if (status == 0)
            {
                GameMessages::SendPetNameRejected(m_Owner, owner->GetSystemAddress());
                return;
            }

            if (status == 1)
            {
                // Save the waiting state with the old name: the watch list is per world process, so after a world
                // change only Activate can pick up the verdict, and it re-reads pet_names only when the state isn't 2.
                m_ModerationStatus = 1;

                auto* waitingInventory = owner->GetComponent<InventoryComponent>();
                if (waitingInventory != nullptr)
                {
                    auto waitingPet = waitingInventory->GetDatabasePet(m_DatabaseId);
                    if (waitingPet.lot != LOT_NULL)
                    {
                        waitingPet.moderationState = m_ModerationStatus;
                        waitingInventory->SetDatabasePet(m_DatabaseId, waitingPet);
                    }
                }

                ChatPackets::SendSystemMessage(owner->GetSystemAddress(), u"Your pet's new name is waiting for review.");
                return;
            }

            m_ModerationStatus = 2;
            m_Name = requested;
            m_Parent->SetVar<std::string>(u"npcName", m_Name);
            EntityManager::Instance()->SerializeEntity(m_Parent);

            auto* ownerInventory = owner->GetComponent<InventoryComponent>();
            if (ownerInventory != nullptr)
            {
                auto databasePet = ownerInventory->GetDatabasePet(m_DatabaseId);
                if (databasePet.lot != LOT_NULL)
                {
                    databasePet.name = m_Name;
                    databasePet.moderationState = m_ModerationStatus;
                    ownerInventory->SetDatabasePet(m_DatabaseId, databasePet);
                }
            }

            GameMessages::SendSetPetName(m_Owner, GeneralUtils::ASCIIToUTF16(m_Name), m_DatabaseId, owner->GetSystemAddress());
            GameMessages::SendSetPetNameModerated(m_Owner, m_DatabaseId, m_ModerationStatus, owner->GetSystemAddress());
        }

        return;
    }

    auto* tamer = EntityManager::Instance()->GetEntity(m_Tamer);

    if (tamer == nullptr)
    {
        m_Tamer = LWOOBJID_EMPTY;

        return;
    }

    Game::logger->Log("PetComponent", "Got set pet name (%s)\n", GeneralUtils::UTF16ToWTF8(name).c_str());

    auto* inventoryComponent = tamer->GetComponent<InventoryComponent>();

    if (inventoryComponent == nullptr)
    {
        return;
    }

    // Approved names are used at once. A name waiting for review (or refused by the blocklist) leaves the pet as
    // "<Tamer>'s Pet" until NameModeration applies the verdict; taming finishes either way.
    const auto requested = GeneralUtils::UTF16ToWTF8(name);
    const auto status = SetPetNameForModeration(requested, tamer);

    m_ModerationStatus = status == 1 ? 1 : 2;
    m_Name = status == 2 ? requested : DefaultName(tamer);

    // Keep the saved pet in step, so the name comes back with it.
    auto databasePet = inventoryComponent->GetDatabasePet(m_DatabaseId);
    if (databasePet.lot != LOT_NULL)
    {
        databasePet.name = m_Name;
        databasePet.moderationState = m_ModerationStatus;
        inventoryComponent->SetDatabasePet(m_DatabaseId, databasePet);
    }

    // Only construction carries the object name, so this reaches players who load the pet from now on.
    m_Parent->SetVar<std::string>(u"npcName", m_Name);

    EntityManager::Instance()->SerializeEntity(m_Parent);

    // Alpha SetPetName (621) names the pet AddPetToPlayer left pending; once is enough.
    GameMessages::SendSetPetName(m_Tamer, GeneralUtils::ASCIIToUTF16(m_Name), m_DatabaseId, tamer->GetSystemAddress());
    GameMessages::SendPetNameChanged(m_Parent->GetObjectID(), m_ModerationStatus, GeneralUtils::ASCIIToUTF16(m_Name), GeneralUtils::ASCIIToUTF16(m_OwnerName), UNASSIGNED_SYSTEM_ADDRESS);
    GameMessages::SendSetPetNameModerated(m_Tamer, m_DatabaseId, m_ModerationStatus, tamer->GetSystemAddress());

    if (status == 0) GameMessages::SendPetNameRejected(m_Tamer, tamer->GetSystemAddress());
    else if (status == 1) ChatPackets::SendSystemMessage(tamer->GetSystemAddress(), u"Your pet's name is waiting for review. Until then it's called \"" + GeneralUtils::ASCIIToUTF16(m_Name) + u"\".");

    GameMessages::SendNotifyPetTamingMinigame(
        m_Tamer,
        m_Parent->GetObjectID(),
        m_Tamer,
        false,
        NOTIFY_TYPE_SUCCESS,
        NiPoint3::ZERO,
        NiPoint3::ZERO,
        NiQuaternion::IDENTITY,
        UNASSIGNED_SYSTEM_ADDRESS
    );

    GameMessages::SendTerminateInteraction(m_Tamer, eTerminateType::FROM_INTERACTION, m_Parent->GetObjectID());

    auto* modelEntity = EntityManager::Instance()->GetEntity(m_ModelId);

    if (modelEntity != nullptr)
    {
        modelEntity->Smash(m_Tamer);
    }

    currentActivities.erase(m_Tamer);

    m_Tamer = LWOOBJID_EMPTY;

    // Notify the end of a pet taming minigame
    for (CppScripts::Script* script : CppScripts::GetEntityScripts(m_Parent)) {
        script->OnNotifyPetTamingMinigame(m_Parent, tamer, NOTIFY_TYPE_SUCCESS);
    }
}

void PetComponent::ClientExitTamingMinigame(bool voluntaryExit) 
{
    if (m_Tamer == LWOOBJID_EMPTY) return;

    auto* tamer = EntityManager::Instance()->GetEntity(m_Tamer);

    if (tamer == nullptr)
    {
        m_Tamer = LWOOBJID_EMPTY;

        return;
    }

    GameMessages::SendNotifyPetTamingMinigame(
        m_Tamer,
        m_Parent->GetObjectID(),
        m_Tamer,
        false,
        NOTIFY_TYPE_QUIT,
        NiPoint3::ZERO,
        NiPoint3::ZERO,
        NiQuaternion::IDENTITY,
        UNASSIGNED_SYSTEM_ADDRESS
    );

    GameMessages::SendNotifyTamingModelLoadedOnServer(m_Tamer, tamer->GetSystemAddress());

    GameMessages::SendTerminateInteraction(m_Tamer, eTerminateType::FROM_INTERACTION, m_Parent->GetObjectID());

    currentActivities.erase(m_Tamer);

    SetStatus(67108866);
    m_Tamer = LWOOBJID_EMPTY;
    m_Timer = 0;
    
    EntityManager::Instance()->SerializeEntity(m_Parent);

    // Notify the end of a pet taming minigame
    for (CppScripts::Script* script : CppScripts::GetEntityScripts(m_Parent)) {
        script->OnNotifyPetTamingMinigame(m_Parent, tamer, NOTIFY_TYPE_QUIT);
    }
}

void PetComponent::StartTimer() 
{
    const auto& cached = buildCache.find(m_Parent->GetLOT());

    if (cached == buildCache.end())
    {
        return;
    }

    m_Timer = cached->second.timeLimit;
}

void PetComponent::ClientFailTamingMinigame() 
{    
    if (m_Tamer == LWOOBJID_EMPTY) return;

    auto* tamer = EntityManager::Instance()->GetEntity(m_Tamer);

    if (tamer == nullptr)
    {
        m_Tamer = LWOOBJID_EMPTY;

        return;
    }

    GameMessages::SendNotifyPetTamingMinigame(
        m_Tamer,
        m_Parent->GetObjectID(),
        m_Tamer,
        false,
        NOTIFY_TYPE_FAILED,
        NiPoint3::ZERO,
        NiPoint3::ZERO,
        NiQuaternion::IDENTITY,
        UNASSIGNED_SYSTEM_ADDRESS
    );

    GameMessages::SendNotifyTamingModelLoadedOnServer(m_Tamer, tamer->GetSystemAddress());

    GameMessages::SendTerminateInteraction(m_Tamer, eTerminateType::FROM_INTERACTION, m_Parent->GetObjectID());

    currentActivities.erase(m_Tamer);

    SetStatus(67108866);
    m_Tamer = LWOOBJID_EMPTY;
    m_Timer = 0;
    
    EntityManager::Instance()->SerializeEntity(m_Parent);

    // Notify the end of a pet taming minigame
    for (CppScripts::Script* script : CppScripts::GetEntityScripts(m_Parent)) {
        script->OnNotifyPetTamingMinigame(m_Parent, tamer, NOTIFY_TYPE_FAILED);
    }
}

void PetComponent::Wander() 
{
    m_MovementAI = m_Parent->GetComponent<MovementAIComponent>();

    if (m_MovementAI == nullptr || !m_MovementAI->AtFinalWaypoint()) {
        return;
	}

	m_MovementAI->SetHaltDistance(0);
	
	const auto& info = m_MovementAI->GetInfo();

	const auto div = static_cast<int>(info.wanderDelayMax);
	m_Timer = (div == 0 ? 0 : GeneralUtils::GenerateRandomNumber<int>(0, div)) + info.wanderDelayMin; //set a random timer to stay put.
	
	const float radius = info.wanderRadius * sqrt(static_cast<double>(GeneralUtils::GenerateRandomNumber<float>(0, 1))); //our wander radius + a bit of random range
	const float theta = ((static_cast<double>(GeneralUtils::GenerateRandomNumber<float>(0, 1)) * 2 * PI));

	const NiPoint3 delta =
	{
		radius * cos(theta),
		0,
		radius * sin(theta)
	};

	auto destination = m_StartPosition + delta;

	if (dpWorld::Instance().IsLoaded()) {
		destination.y = dpWorld::Instance().GetHeightAtPoint(destination);
	}

	if (Vector3::DistanceSquared(destination, m_MovementAI->GetCurrentPosition()) < 2 * 2) {
		m_MovementAI->Stop();

		return;
	}

	m_MovementAI->SetSpeed(ToSpeedMultiplier(m_Parent, PET_WALK_SPEED));

	m_MovementAI->SetDestination(destination);

	// Stand still for that long after getting there, not counting the walk
	m_Timer += std::sqrt(Vector3::DistanceSquared(m_MovementAI->GetCurrentPosition(), destination)) / PET_WALK_SPEED;
}

void PetComponent::Activate(Item* item, bool registerPet) 
{
    m_ItemId = item->GetId();
    m_DatabaseId = item->GetSubKey();
    
    auto* inventoryComponent = item->GetInventory()->GetComponent();

    if (inventoryComponent == nullptr) return;

    inventoryComponent->DespawnPet();

    m_Owner = inventoryComponent->GetParent()->GetObjectID();

    auto* owner = GetOwner();

    if (owner == nullptr) return;
    SetStatus(1);

    auto databaseData = inventoryComponent->GetDatabasePet(m_DatabaseId);

    m_ModerationStatus = databaseData.moderationState;
    m_Name = databaseData.name; // what it showed last; LoadPetNameFromModeration replaces it once a review is done

    bool updatedModerationStatus = false;

    //Load mod status from db:
    if (m_ModerationStatus != 2)
    {
        LoadPetNameFromModeration();

        databaseData.name = m_Name;
        databaseData.moderationState = m_ModerationStatus;

        inventoryComponent->SetDatabasePet(m_DatabaseId, databaseData);

        updatedModerationStatus = true;
    }
    else
    {
        m_Name = databaseData.name;
    }

    m_OwnerName = owner->GetCharacter()->GetName();

    // The construction packet's name field becomes the object's name on the client (LWOGameObject::LoadDataFromTemplate
    // 0x009d3d70 prefers the per-object "name" over the template's), so the pet shows its own name, not "Cat Pet".
    m_Parent->SetVar<std::string>(u"npcName", m_Name);

    if (updatedModerationStatus)
    {
        GameMessages::SendSetPetName(m_Owner, GeneralUtils::ASCIIToUTF16(m_Name), m_DatabaseId, owner->GetSystemAddress());
        GameMessages::SendSetPetNameModerated(m_Owner, m_DatabaseId, m_ModerationStatus, owner->GetSystemAddress());
    }

    GameMessages::SendMarkInventoryItemAsActive(m_Owner, true, 0, m_ItemId, GetOwner()->GetSystemAddress());

    activePets[m_Owner] = m_Parent->GetObjectID();

    m_Timer = 3;

    EntityManager::Instance()->SerializeEntity(m_Parent);

    owner->GetCharacter()->SetPlayerFlag(69, true);

    if (registerPet)
    {
        // No AddPetToPlayer here: in alpha it always opens the naming dialog (LWOPetControlComponent 0x00cfa080,
        // case 0x269), so it is only sent when a pet is first tamed. RegisterPetID alone makes it the active pet.
        GameMessages::SendRegisterPetID(m_Owner, m_Parent->GetObjectID(), owner->GetSystemAddress());

        GameMessages::SendRegisterPetDBID(m_Owner, m_DatabaseId, owner->GetSystemAddress());
    }

    GameMessages::SendShowPetActionButton(m_Owner, 3, true, owner->GetSystemAddress());
}

void PetComponent::Deactivate() 
{
    GameMessages::SendPlayFXEffect(m_Parent->GetObjectID(), -1, u"despawn", "", LWOOBJID_EMPTY, 1, 1, true);

    GameMessages::SendMarkInventoryItemAsActive(m_Owner, false, 0, m_ItemId, GetOwner()->GetSystemAddress());

    activePets.erase(m_Owner);

    m_Parent->Kill();

    auto* owner = GetOwner();

    if (owner == nullptr) return;

    // Live cleared the client's current pet with an empty AddPetToPlayer; in alpha that opens the naming dialog.
    // Clearing the active pet ID is enough: the pet stays in the client's list, as it stays owned.
    GameMessages::SendRegisterPetID(m_Owner, LWOOBJID_EMPTY, owner->GetSystemAddress());

    GameMessages::SendRegisterPetDBID(m_Owner, LWOOBJID_EMPTY, owner->GetSystemAddress());

    GameMessages::SendShowPetActionButton(m_Owner, 0, false, owner->GetSystemAddress());
}

void PetComponent::Release() 
{
    auto* inventoryComponent = GetOwner()->GetComponent<InventoryComponent>();

    if (inventoryComponent == nullptr)
    {
        return;
    }
    
    Deactivate();

    // Released for good: drop it from the client's pet list too (alpha RemovePetFromPlayer, 618).
    GameMessages::SendRemovePetFromPlayer(m_Owner, m_DatabaseId, GetOwner()->GetSystemAddress());

    inventoryComponent->RemoveDatabasePet(m_DatabaseId);

    auto* item = inventoryComponent->FindItemBySubKey(m_DatabaseId);

    // Alpha pets tamed without an item component have none.
    if (item != nullptr) item->SetCount(0, false, false);
}

void PetComponent::Command(NiPoint3 position, LWOOBJID source, int32_t commandType, int32_t typeId, bool overrideObey) 
{
    auto* owner = GetOwner();

    if (owner == nullptr)
    {
        return;
    }

    if (commandType == 1) {
        // Emotes
        GameMessages::SendPlayEmote(m_Parent->GetObjectID(), typeId, owner->GetObjectID(), UNASSIGNED_SYSTEM_ADDRESS);
    } else if (commandType == 3) {
        // Follow me, ???
    } else if (commandType == 6) {
        // TODO: Go to player
    }

    if (owner->GetGMLevel() >= GAME_MASTER_LEVEL_DEVELOPER)
    {
        ChatPackets::SendSystemMessage(owner->GetSystemAddress(), u"Commmand Type: " + (GeneralUtils::to_u16string(commandType)) + u" - Type Id: " + (GeneralUtils::to_u16string(typeId)));
    }
}

LWOOBJID PetComponent::GetOwnerId() const
{
    return m_Owner;
}

Entity* PetComponent::GetOwner() const
{
    return EntityManager::Instance()->GetEntity(m_Owner);
}

LWOOBJID PetComponent::GetDatabaseId() const
{
    return m_DatabaseId;
}

LWOOBJID PetComponent::GetInteraction() const
{
    return m_Interaction;
}

LWOOBJID PetComponent::GetItemId() const
{
    return m_ItemId;
}

uint32_t PetComponent::GetStatus() const
{
    return m_Status;
}

PetAbilityType PetComponent::GetAbility() const
{
    return m_Ability;
}

void PetComponent::SetInteraction(LWOOBJID value)
{
    m_Interaction = value;
}

void PetComponent::SetStatus(uint32_t value)
{
    m_Status = value;
}

void PetComponent::SetAbility(PetAbilityType value) 
{
    m_Ability = value;
}

PetComponent* PetComponent::GetTamingPet(LWOOBJID tamer) 
{
    const auto& pair = currentActivities.find(tamer);

    if (pair == currentActivities.end())
    {
        return nullptr;
    }

    auto* entity = EntityManager::Instance()->GetEntity(pair->second);

    if (entity == nullptr)
    {
        currentActivities.erase(tamer);

        return nullptr;
    }

    return entity->GetComponent<PetComponent>();
}

PetComponent* PetComponent::GetActivePet(LWOOBJID owner) 
{
    const auto& pair = activePets.find(owner);

    if (pair == activePets.end())
    {
        return nullptr;
    }

    auto* entity = EntityManager::Instance()->GetEntity(pair->second);

    if (entity == nullptr)
    {
        activePets.erase(owner);
        
        return nullptr;
    }

    return entity->GetComponent<PetComponent>();
}

Entity* PetComponent::GetParentEntity() const
{
    return m_Parent;
}

PetComponent::~PetComponent()
{
}

int32_t PetComponent::SetPetNameForModeration(const std::string& petName, Entity* player) {
    if (NameModeration::IsBlocked(petName))
    {
        Game::logger->Log("PetComponent", "Pet name \"%s\" refused by the blocklist\n", petName.c_str());
        return 0;
    }

    // pet_names.approved: 2 approved, 1 waiting for review, 0 rejected (NexusDashboard-Alpha's moderation page and
    // AI review use the same values).
    const int32_t approved = NameModeration::SkipsReview(player) ? 2 : 1;

    try
    {
        auto deleteStmt = Database::CreatePreppedStmt("DELETE FROM pet_names WHERE id = ? LIMIT 1;");
        deleteStmt->setUInt64(1, m_DatabaseId);
        deleteStmt->execute();
        delete deleteStmt;

        auto stmt = Database::CreatePreppedStmt("INSERT INTO `pet_names` (`id`, `pet_name`, `approved`, `owner_id`) VALUES (?, ?, ?, ?);");
        stmt->setUInt64(1, m_DatabaseId);
        stmt->setString(2, petName);
        stmt->setInt(3, approved);
        stmt->setUInt64(4, player != nullptr && player->GetCharacter() != nullptr ? player->GetCharacter()->GetID() : 0);
        stmt->execute();
        delete stmt;
    }
    catch (sql::SQLException& e)
    {
        Game::logger->Log("PetComponent", "Storing pet name failed: %s\n", e.what());
        return 0;
    }

    if (approved == 1)
    {
        NameModeration::WatchPet(m_DatabaseId, player != nullptr ? player->GetObjectID() : LWOOBJID_EMPTY);
        ExhibitModeration::RequestDashboardReview();
    }

    return approved;
}

void PetComponent::LoadPetNameFromModeration() {
    auto stmt = Database::CreatePreppedStmt("SELECT pet_name, approved FROM pet_names WHERE id = ? LIMIT 1;");
    stmt->setUInt64(1, m_DatabaseId);

    auto res = stmt->executeQuery();

    // No row: nothing to review, keep the saved name.
    m_ModerationStatus = 2;

    if (res->next()) {
        const int approved = res->getInt(2);
        if (approved == 2) {
            m_Name = res->getString(1).c_str();
        } else if (approved == 1) {
            // Still waiting: keep showing the saved name and follow the review.
            m_ModerationStatus = 1;
            NameModeration::WatchPet(m_DatabaseId, m_Owner);
        } else {
            // Rejected. Stays 0 so every summon re-reads the row: a moderator may still approve it on the dashboard.
            m_ModerationStatus = 0;
            auto* owner = GetOwner();
            if (owner != nullptr) m_Name = DefaultName(owner);
        }
    }

    delete res;
    delete stmt;
}

std::string PetComponent::DefaultName(Entity* owner) {
    const auto* character = owner != nullptr ? owner->GetCharacter() : nullptr;
    return (character != nullptr ? character->GetName() : std::string("Your")) + "'s Pet";
}

void PetComponent::OnNameModerated(LWOOBJID ownerId, LWOOBJID petDatabaseId, bool approved, const std::string& name) {
    auto* owner = EntityManager::Instance()->GetEntity(ownerId);
    if (owner == nullptr) return; // offline: Activate reads the verdict next time the pet comes out

    auto* inventoryComponent = owner->GetComponent<InventoryComponent>();
    if (inventoryComponent == nullptr) return;

    auto databasePet = inventoryComponent->GetDatabasePet(petDatabaseId);
    if (databasePet.lot == LOT_NULL) return;

    const auto shown = approved ? name : DefaultName(owner);
    databasePet.name = shown;
    databasePet.moderationState = approved ? 2 : 0; // 0: re-checked at each summon (see LoadPetNameFromModeration)
    inventoryComponent->SetDatabasePet(petDatabaseId, databasePet);

    auto* active = GetActivePet(ownerId);
    if (active != nullptr && active->m_DatabaseId == petDatabaseId)
    {
        active->m_Name = shown;
        active->m_ModerationStatus = databasePet.moderationState;
        active->m_Parent->SetVar<std::string>(u"npcName", shown);
        EntityManager::Instance()->SerializeEntity(active->m_Parent);
    }

    // SetPetName names the client's current pet, so only send it while this one is out; otherwise the pet list
    // catches up at the next login (playerPet.[N].PetName) or when the pet is summoned.
    if (active != nullptr && active->m_DatabaseId == petDatabaseId)
    {
        GameMessages::SendSetPetName(ownerId, GeneralUtils::ASCIIToUTF16(shown), petDatabaseId, owner->GetSystemAddress());
    }

    ChatPackets::SendSystemMessage(owner->GetSystemAddress(), approved
        ? u"Your pet's name \"" + GeneralUtils::ASCIIToUTF16(name) + u"\" was approved."
        : u"Your pet's name wasn't approved, so it's called \"" + GeneralUtils::ASCIIToUTF16(shown) + u"\".");
}

void PetComponent::SetPreconditions(std::string& preconditions) {
    m_Preconditions = new PreconditionExpression(preconditions);
}
