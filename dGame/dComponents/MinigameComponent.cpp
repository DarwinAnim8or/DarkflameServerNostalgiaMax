#include "MinigameComponent.h"
#include "Entity.h"
#include "EntityManager.h"

#include <algorithm>

MinigameComponent::MinigameComponent(Entity* parent) : Component(parent) {
}

MinigameComponent::~MinigameComponent() {
}

void MinigameComponent::Serialize(RakNet::BitStream* outBitStream, bool bIsInitialUpdate, unsigned int& flags) {
    // LWOActivityComponent::Unserialize (0x00c41b90) — inherited by the minigame component.
    outBitStream->Write(!m_Users.empty());
    if (!m_Users.empty()) {
        outBitStream->Write(static_cast<uint32_t>(m_Users.size()));
        for (const auto& user : m_Users) {
            outBitStream->Write(user);
            const auto& data = m_UserData[user];
            for (int i = 0; i < 10; i++) {
                outBitStream->Write(i < static_cast<int>(data.size()) ? data[i] : 0.0f);
            }
        }
    }
}

void MinigameComponent::AddUser(const LWOOBJID& playerID) {
    if (HasUser(playerID)) return;
    m_Users.push_back(playerID);
    m_UserData[playerID] = std::vector<float>(10, 0.0f);
    EntityManager::Instance()->SerializeEntity(m_Parent);
}

void MinigameComponent::RemoveUser(const LWOOBJID& playerID) {
    m_Users.erase(std::remove(m_Users.begin(), m_Users.end(), playerID), m_Users.end());
    m_UserData.erase(playerID);
    EntityManager::Instance()->SerializeEntity(m_Parent);
}

bool MinigameComponent::HasUser(const LWOOBJID& playerID) const {
    return std::find(m_Users.begin(), m_Users.end(), playerID) != m_Users.end();
}

void MinigameComponent::SetUserData(const LWOOBJID& playerID, int slot, float value) {
    if (slot < 0 || slot >= 10) return;
    m_UserData[playerID].resize(10, 0.0f);
    m_UserData[playerID][slot] = value;
    EntityManager::Instance()->SerializeEntity(m_Parent);
}

float MinigameComponent::GetUserData(const LWOOBJID& playerID, int slot) const {
    const auto& iter = m_UserData.find(playerID);
    if (iter == m_UserData.end() || slot < 0 || slot >= static_cast<int>(iter->second.size())) return 0.0f;
    return iter->second[slot];
}
