#include "ChoiceBuildComponent.h"
#include "Entity.h"
#include "EntityManager.h"
#include "EntityInfo.h"
#include "dZoneManager.h"
#include "CDClientManager.h"
#include "CDClientDatabase.h"
#include "GameMessages.h"
#include "RebuildComponent.h"
#include "DestroyableComponent.h"
#include "CppScripts.h"
#include "dLogger.h"
#include "Game.h"
#include <sstream>

namespace {
    // How long the choice window may stay open before the activator is freed for someone else.
    constexpr float kPendingTimeout = 60.0f;
    // If the client never sends RebuildStart for the spawned build, start it for the builder after this long.
    constexpr float kRebuildStartFallback = 2.0f;
}

ChoiceBuildComponent::ChoiceBuildComponent(Entity* parent, int32_t componentId) : Component(parent) {
    // CDClient ChoiceBuildComponent.selections: comma-separated list of LOTs.
    // Queried directly: CDClientManager never registers a ChoiceBuildComponent table, so GetTable returned null and
    // the first choice build created (Nimbus Station, zone 1200) crashed the world server on startup.
    auto result = CDClientDatabase::ExecuteQuery("SELECT selections, imaginationOverride FROM ChoiceBuildComponent WHERE id = " + std::to_string(componentId));
    if (!result.eof()) {
        if (!result.fieldIsNull(0)) {
            std::stringstream ss(result.getStringField(0));
            std::string token;
            while (std::getline(ss, token, ',')) {
                try {
                    if (!token.empty()) m_Selections.push_back(std::stoi(token));
                } catch (...) {}
            }
        }
        if (!result.fieldIsNull(1)) m_ImaginationOverride = result.getIntField(1);
    }
    result.finalize();

    // LDF u_imaginationoverride wins over the CDClient value (client LoadConfigData 0x00c74390).
    if (m_Parent->HasVar(u"imaginationoverride")) {
        m_ImaginationOverride = m_Parent->GetVarAs<int32_t>(u"imaginationoverride");
    }
}

ChoiceBuildComponent::~ChoiceBuildComponent() {
}

void ChoiceBuildComponent::Serialize(RakNet::BitStream* outBitStream, bool bIsInitialUpdate, unsigned int& flags) {
    // LWOChoiceBuildComponent::Unserialize (0x00c743e0). The last id (+0x50) is the builder: the client puts it in
    // ChoiceBuildSelectionConfirmed and in the RebuildStart it sends to the spawned build, and only closes the window
    // on a TerminateInteraction for that player.
    const bool hasData = bIsInitialUpdate || m_IsDirty;
    outBitStream->Write(hasData);
    if (hasData) {
        outBitStream->Write(m_BuildState);
        outBitStream->Write(m_SelectedBuildID);
        outBitStream->Write(m_Builder);
        m_IsDirty = false;
    }
}

void ChoiceBuildComponent::Update(float deltaTime) {
    if (m_BuildState == 0) {
        // Window open, nothing picked yet.
        if (m_Builder != LWOOBJID_EMPTY) {
            m_PendingTime += deltaTime;
            if (m_PendingTime >= kPendingTimeout || EntityManager::Instance()->GetEntity(m_Builder) == nullptr) {
                ResetChoice();
            }
        }
        return;
    }

    auto* build = EntityManager::Instance()->GetEntity(m_SelectedBuildID);
    if (build == nullptr) {
        // The spawned build reset (after its reset_time) or was smashed: offer the choice again.
        ResetChoice();
        return;
    }

    auto* rebuild = build->GetComponent<RebuildComponent>();
    if (rebuild == nullptr) return;

    m_PendingTime += deltaTime;

    const auto state = rebuild->GetState();
    if (state == eRebuildState::REBUILD_INCOMPLETE) {
        // Cancelled mid-build. There is no activator on a chosen build, so it could not be resumed: drop it, which
        // brings the choice back.
        rebuild->ResetRebuild(false);
    } else if (state == eRebuildState::REBUILD_OPEN && rebuild->GetBuilder() == nullptr && m_PendingTime >= kRebuildStartFallback) {
        auto* builder = EntityManager::Instance()->GetEntity(m_Builder);
        if (builder != nullptr) {
            Game::logger->Log("ChoiceBuildComponent", "No RebuildStart for %llu, starting it for %llu\n", m_SelectedBuildID, m_Builder);
            rebuild->OnUse(builder);
        }
        m_PendingTime = -1000.0f; // once
    }
}

void ChoiceBuildComponent::OnUse(Entity* originator) {
    if (originator == nullptr || m_Selections.empty()) return;

    // Busy: someone else has the window open, or a choice is already standing.
    if (m_BuildState != 0) return;
    if (m_Builder != LWOOBJID_EMPTY && m_Builder != originator->GetObjectID()) return;

    if (m_ImaginationOverride > 0) {
        auto* destroyable = originator->GetComponent<DestroyableComponent>();
        if (destroyable != nullptr && destroyable->GetImagination() < m_ImaginationOverride) {
            // The client shows QB_TOOLTIP_NOT_ENOUGH_IMAGINATION itself (msgCheckUseRequirements 0x00c744d0).
            return;
        }
    }

    m_Builder = originator->GetObjectID();
    m_PendingTime = 0.0f;
    m_IsDirty = true;
    EntityManager::Instance()->SerializeEntity(m_Parent);

    GameMessages::SendEnableActivity(m_Parent->GetObjectID(), true, false, originator->GetSystemAddress());
}

void ChoiceBuildComponent::HandleSelectionConfirmed(Entity* player, uint32_t index) {
    if (player == nullptr) return;

    if (m_BuildState != 0 || player->GetObjectID() != m_Builder) {
        Game::logger->Log("ChoiceBuildComponent", "Ignoring choice %u from %llu on %llu (state %i, builder %llu)\n",
            index, player->GetObjectID(), m_Parent->GetObjectID(), m_BuildState, m_Builder);
        return;
    }

    if (index >= m_Selections.size()) {
        Game::logger->Log("ChoiceBuildComponent", "Choice index %u out of range on %llu\n", index, m_Parent->GetObjectID());
        ResetChoice();
        return;
    }

    EntityInfo info;
    info.lot = m_Selections[index];
    info.pos = m_Parent->GetPosition();
    info.rot = m_Parent->GetRotation();
    info.spawnerID = m_Parent->GetObjectID();

    auto* build = EntityManager::Instance()->CreateEntity(info, nullptr, m_Parent);
    if (build == nullptr) {
        ResetChoice();
        return;
    }

    if (auto* rebuild = build->GetComponent<RebuildComponent>()) {
        // The choice build is the activator; don't put a quick build activator (6604) next to it. The client moves the
        // builder to the activator position when the build starts, so it must be the choice build's own position
        // (ZERO sent players to the world origin).
        rebuild->SetSelfActivator(true);
        rebuild->SetNoActivatorObject(true);
        rebuild->SetActivatorPosition(m_Parent->GetPosition());

        const auto choiceId = m_Parent->GetObjectID();
        const auto chosen = static_cast<int32_t>(index);
        rebuild->AddRebuildCompleteCallback([choiceId, chosen](Entity* user) {
            // Alpha scripts listen for ChoicebuildComplete{ index } on the choice build (L_NS_CONCERT_CHOICEBUILD.lua).
            auto* choice = EntityManager::Instance()->GetEntity(choiceId);
            if (choice == nullptr) return;
            for (auto* script : CppScripts::GetEntityScripts(choice)) {
                script->OnNotifyObject(choice, user, "ChoicebuildComplete", chosen);
            }
        });
    }

    // A built choice is smashed to choose again (alpha GF pillars: one player smashes and rebuilds them while another
    // waits on the ledge). Its DestructibleComponent row has faction -1, and Entity's is_smashable LDF override turns
    // smashing off for a spawned object without that key, so set both here.
    if (auto* destroyable = build->GetComponent<DestroyableComponent>()) {
        destroyable->SetIsSmashable(true);
        destroyable->AddFaction(6); // smashables
    }

    EntityManager::Instance()->ConstructEntity(build);

    Game::logger->Log("ChoiceBuildComponent", "%llu chose %i (LOT %i) on %llu -> %llu\n",
        player->GetObjectID(), index, info.lot, m_Parent->GetObjectID(), build->GetObjectID());

    m_SelectedIndex = static_cast<int32_t>(index);
    m_SelectedBuildID = build->GetObjectID();
    m_BuildState = 1;
    m_PendingTime = 0.0f;
    m_IsDirty = true;
    EntityManager::Instance()->SerializeEntity(m_Parent);
}

void ChoiceBuildComponent::HandleTerminateInteraction(Entity* player) {
    // The client also sends this right after a pick (the window closes); only a close without a pick frees us.
    if (player == nullptr || m_BuildState != 0 || player->GetObjectID() != m_Builder) return;
    ResetChoice();
}

void ChoiceBuildComponent::ResetChoice() {
    m_BuildState = 0;
    m_SelectedBuildID = LWOOBJID_EMPTY;
    m_SelectedIndex = -1;
    m_Builder = LWOOBJID_EMPTY;
    m_PendingTime = 0.0f;
    m_IsDirty = true;
    EntityManager::Instance()->SerializeEntity(m_Parent);
}

void ChoiceBuildComponent::SetBuildState(int32_t state) {
    m_BuildState = state;
    m_IsDirty = true;
    EntityManager::Instance()->SerializeEntity(m_Parent);
}

void ChoiceBuildComponent::SetSelectedBuildID(const LWOOBJID& id) {
    m_SelectedBuildID = id;
    m_IsDirty = true;
    EntityManager::Instance()->SerializeEntity(m_Parent);
}
