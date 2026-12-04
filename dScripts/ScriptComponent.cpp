/*
 * Darkflame Universe
 * Copyright 2018
 */

#include "Entity.h"
#include "ScriptComponent.h"
#include "InvalidScript.h"
#include "GeneralUtils.h"

ScriptComponent::ScriptComponent(Entity* parent, std::string scriptName, bool serialized, bool client) : Component(parent) {
	m_Serialized = serialized;
	m_Client = client;

	SetScript(scriptName);
}

ScriptComponent::~ScriptComponent() {

}

void ScriptComponent::Serialize(RakNet::BitStream* outBitStream, bool bIsInitialUpdate, unsigned int& flags) {
    // Alpha 0.179.12 LWOScriptComponent::Unserialize (0x00d49f00): hasNetVars flag bit [always];
    // if set: u16 length, then the ScriptNetworkVarUpdate table as len x UTF-16 chars.
    // Construction carries the whole table; later serializations carry only the vars changed since the last
    // one (Entity::SendNetworkVar), since the client re-dispatches every var it receives to the script.
    std::string netVars;
    if (bIsInitialUpdate) {
        const auto& networkSettings = m_Parent->GetNetworkSettings();
        for (size_t i = 0; i < networkSettings.size(); i++) {
            netVars += networkSettings[i]->GetString(true);
            if (i + 1 < networkSettings.size()) netVars += "\n";
        }
    } else {
        netVars = m_Parent->TakePendingNetworkVarUpdates();
    }

    const bool hasNetworkSettings = !netVars.empty();
    outBitStream->Write(hasNetworkSettings);

    if (hasNetworkSettings) {
        const auto wNetVars = GeneralUtils::ASCIIToUTF16(netVars);
        outBitStream->Write(static_cast<uint16_t>(wNetVars.size()));
        if (!wNetVars.empty()) {
            outBitStream->WriteBits(reinterpret_cast<const unsigned char*>(wNetVars.data()),
                                    static_cast<uint16_t>(wNetVars.size()) * 2 * 8);
        }
    }
}

CppScripts::Script* ScriptComponent::GetScript() {
	return m_Script;
}

void ScriptComponent::SetScript(const std::string& scriptName) {
	//we don't need to delete the script because others may be using it :) 
	/*if (m_Client) {
		m_Script = new InvalidScript();
		return;
	}*/

	m_Script = CppScripts::GetScript(m_Parent, scriptName);
}
