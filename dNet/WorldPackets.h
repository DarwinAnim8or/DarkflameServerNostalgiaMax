#ifndef WORLDPACKETS_H
#define WORLDPACKETS_H

#include "dCommonVars.h"
#include <string>
#include <unordered_map>
#include <vector>
#include "LDFFormat.h"
#include "NiPoint3.h"
#include "NiQuaternion.h"

class User;
struct SystemAddress;

namespace WorldPackets {
    void SendLoadStaticZone(const SystemAddress& sysAddr, uint16_t instanceID, float x, float y, float z, uint32_t checksum);
	// Tells the client to load the zone this server runs. Does nothing on a server without a zone (character select).
	// again: the client is already in this zone.
	void SendLoadCurrentZone(const SystemAddress& sysAddr, bool again = false);
	void SendCharacterList(const SystemAddress& sysAddr, User * user);
	void SendCharacterCreationResponse(const SystemAddress& sysAddr, eCreationResponse response);
	void SendCharacterRenameResponse(const SystemAddress& sysAddr, eRenameResponse response);
    void SendCharacterDeleteResponse(const SystemAddress& sysAddr, bool response);
	void SendTransferToWorld(const SystemAddress& sysAddr, const std::string& serverIP, uint32_t serverPort, bool mythranShift);
	void SendServerState(const SystemAddress& sysAddr);
    void SendCreateCharacter(const SystemAddress& sysAddr, const LWOOBJID& objectID, const std::string& xmlData, const std::u16string& username, int32_t gm, const std::vector<LDFBaseData*>& saveData = {}, const NiPoint3& position = NiPoint3(-629.0f, 613.4f, -30.0f), const NiQuaternion& rotation = NiQuaternion::IDENTITY);
	void SendChatModerationResponse(const SystemAddress& sysAddr, bool requestAccepted, uint8_t chatChannel, const std::string& receiver, const std::vector<std::u16string>& rejectedWords, uint8_t chatMode);
    void SendGMLevelChange(const SystemAddress& sysAddr, bool success, uint8_t highestLevel, uint8_t prevLevel, uint8_t newLevel);
}

#endif // WORLDPACKETS_H
