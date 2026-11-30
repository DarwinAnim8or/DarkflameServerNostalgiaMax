#include "ChoiceBuildComponent.h"
#include "Entity.h"
#include "EntityManager.h"
#include "dZoneManager.h"
#include "CDClientManager.h"
#include "CDClientDatabase.h"
#include <sstream>

ChoiceBuildComponent::ChoiceBuildComponent(Entity* parent, int32_t componentId) : Component(parent) {
    // CDClient ChoiceBuildComponent.selections: comma-separated list of LOTs.
    // Queried directly: CDClientManager never registers a ChoiceBuildComponent table, so GetTable returned null and
    // the first choice build created (Nimbus Station, zone 1200) crashed the world server on startup.
    auto result = CDClientDatabase::ExecuteQuery("SELECT selections FROM ChoiceBuildComponent WHERE id = " + std::to_string(componentId));
    if (!result.eof() && !result.fieldIsNull(0)) {
        std::stringstream ss(result.getStringField(0));
        std::string token;
        while (std::getline(ss, token, ',')) {
            try {
                if (!token.empty()) m_Selections.push_back(std::stoi(token));
            } catch (...) {}
        }
    }
    result.finalize();
}

ChoiceBuildComponent::~ChoiceBuildComponent() {
}

void ChoiceBuildComponent::Serialize(RakNet::BitStream* outBitStream, bool bIsInitialUpdate, unsigned int& flags) {
    // LWOChoiceBuildComponent::Unserialize (0x00c743e0).
    const bool hasData = bIsInitialUpdate || m_IsDirty;
    outBitStream->Write(hasData);
    if (hasData) {
        outBitStream->Write(m_BuildState);
        outBitStream->Write(m_SelectedBuildID);
        outBitStream->Write(m_Reserved);
        m_IsDirty = false;
    }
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
