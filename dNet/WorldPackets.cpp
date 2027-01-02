#include "dCommonVars.h"
#include "WorldPackets.h"
#include "BitStream.h"
#include "dMessageIdentifiers.h"
#include "PacketUtils.h"
#include "GeneralUtils.h"
#include "User.h"
#include "Character.h"
#include "dLogger.h"
#include <iostream>
#include "Game.h"
#include "LDFFormat.h"
#include "dServer.h"
#include "dZoneManager.h"
#include "ZCompression.h"

void WorldPackets::SendLoadStaticZone(const SystemAddress& sysAddr, uint16_t instanceID, float x, float y, float z, uint32_t checksum) {
    RakNet::BitStream bitStream;
    PacketUtils::WriteHeader(bitStream, CLIENT, MSG_CLIENT_LOAD_STATIC_ZONE);
    
	auto zone = dZoneManager::Instance()->GetZone()->GetZoneID();
	bitStream.Write(static_cast<uint16_t>(zone.GetMapID()));
	bitStream.Write(instanceID);
	//bitStream.Write(static_cast<uint32_t>(zone.GetCloneID()));
	bitStream.Write(0);

    bitStream.Write(checksum);
    bitStream.Write(static_cast<uint16_t>(0));     // ??

    bitStream.Write(x);
    bitStream.Write(y);
    bitStream.Write(z);

    bitStream.Write(static_cast<uint32_t>(0));     // Change this to eventually use 4 on activity worlds
    
    SEND_PACKET
}

void WorldPackets::SendLoadCurrentZone(const SystemAddress& sysAddr, bool again) {
	auto* zone = dZoneManager::Instance()->GetZone();
	if (zone == nullptr) return;

	NiPoint3 pos = NiPoint3::ZERO;
	if (zone->GetZoneID().GetMapID() == 1100) pos = zone->GetSpawnPos();

	// The client skips loading when map, instance and clone all match the zone it is in
	// (LWOResMgr2Interface::MainThread_HandleLoadZoneSendMsg, 0x00806840). It uses the instance for nothing else, so give it
	// one it hasn't had. Real ones count up from 0 and stay below 0x8000.
	auto instanceID = static_cast<uint16_t>(zone->GetZoneID().GetInstanceID());
	if (again) {
		static uint16_t s_TimesLoadedAgain = 0;
		instanceID = 0x8000 | (++s_TimesLoadedAgain & 0x7FFF);
	}

	SendLoadStaticZone(sysAddr, instanceID, pos.x, pos.y, pos.z, zone->GetChecksum());
}

void WorldPackets::SendCharacterList ( const SystemAddress& sysAddr, User* user ) {
	if (!user) return;

	RakNet::BitStream bitStream;
	PacketUtils::WriteHeader(bitStream, CLIENT, MSG_CLIENT_CHARACTER_LIST_RESPONSE);
	
	std::vector<Character*> characters = user->GetCharacters();
	bitStream.Write(static_cast<uint8_t>(characters.size()));
    bitStream.Write(static_cast<uint8_t>(0)); //character index in front, just picking 0
	
	for (uint32_t i = 0; i < characters.size(); ++i) {
		bitStream.Write(characters[i]->GetObjectID());
        bitStream.Write(static_cast<uint32_t>(0));
		
		PacketUtils::WriteWString(bitStream, characters[i]->GetName(), 33);
        PacketUtils::WriteWString(bitStream, characters[i]->GetUnapprovedName(), 33);
		
		bitStream.Write(static_cast<uint8_t>(characters[i]->GetNameRejected()));
        bitStream.Write(static_cast<uint8_t>(false));
		
		PacketUtils::WriteString(bitStream, "", 10);
		
		bitStream.Write(characters[i]->GetShirtColor());
        bitStream.Write(characters[i]->GetShirtStyle());
        bitStream.Write(characters[i]->GetPantsColor());
        bitStream.Write(characters[i]->GetHairStyle());
        bitStream.Write(characters[i]->GetHairColor());
        bitStream.Write(characters[i]->GetLeftHand());
        bitStream.Write(characters[i]->GetRightHand());
        bitStream.Write(characters[i]->GetEyebrows());
        bitStream.Write(characters[i]->GetEyes());
        bitStream.Write(characters[i]->GetMouth());
        bitStream.Write(static_cast<uint32_t>(0));

        bitStream.Write(static_cast<uint16_t>(characters[i]->GetZoneID()));
        bitStream.Write(static_cast<uint16_t>(characters[i]->GetZoneInstance()));
        bitStream.Write(characters[i]->GetZoneClone());

        bitStream.Write(characters[i]->GetLastLogin());

        const auto& equippedItems = characters[i]->GetEquippedItems();
        bitStream.Write(static_cast<uint16_t>(equippedItems.size()));
        
        for (uint32_t j = 0; j < equippedItems.size(); ++j) {
            bitStream.Write(equippedItems[j]);
        }
	}
	
	SEND_PACKET
}

void WorldPackets::SendCharacterCreationResponse ( const SystemAddress& sysAddr, eCreationResponse response ) {
	RakNet::BitStream bitStream;
	PacketUtils::WriteHeader(bitStream, CLIENT, MSG_CLIENT_CHARACTER_CREATE_RESPONSE);
	// Alpha (Process_World_CharacterCreateResponse 0x009a8450) reads one byte: 0 success, 1 "Unable To
	// Create Character", 2 FE_CC_NAME_IS_UNAVAILABLE, 3 FE_CC_NAME_ALREADY_IN_USE. It has no value 4.
	if (response == CREATION_RESPONSE_CUSTOM_NAME_IN_USE) response = CREATION_RESPONSE_PREDEFINED_NAME_IN_USE;
	bitStream.Write(response);
	SEND_PACKET
}

void WorldPackets::SendCharacterRenameResponse ( const SystemAddress& sysAddr, eRenameResponse response ) {
	RakNet::BitStream bitStream;
	PacketUtils::WriteHeader(bitStream, CLIENT, MSG_CLIENT_CHARACTER_RENAME_RESPONSE);
	bitStream.Write(response);
	SEND_PACKET
}

void WorldPackets::SendCharacterDeleteResponse(const SystemAddress& sysAddr, bool response) {
    //TODO: verify: this packet doesn't appear to exist inside of Alpha??
    /*RakNet::BitStream bitStream;
    PacketUtils::WriteHeader(bitStream, CLIENT, MSG_CLIENT_CHARACTER);
    bitStream.Write(static_cast<uint8_t>(response));
    SEND_PACKET*/
}

void WorldPackets::SendTransferToWorld ( const SystemAddress& sysAddr, const std::string& serverIP, uint32_t serverPort, bool mythranShift ) {
	RakNet::BitStream bitStream;
	PacketUtils::WriteHeader(bitStream, CLIENT, MSG_CLIENT_TRANSFER_TO_WORLD);
	
	PacketUtils::WriteString(bitStream, serverIP, 33);
    bitStream.Write(static_cast<uint16_t>(serverPort));
	bitStream.Write(static_cast<uint8_t>(mythranShift));
	
	SEND_PACKET
}

void WorldPackets::SendServerState ( const SystemAddress& sysAddr ) {
    //TODO: verify: not present in alpha??
	//RakNet::BitStream bitStream;
	//PacketUtils::WriteHeader(bitStream, CLIENT, MSG_CLIENT_STATE);
	//bitStream.Write(static_cast<uint8_t>(1)); //If the server is receiving this request, it probably is ready anyway.
	//SEND_PACKET
}

void WorldPackets::SendCreateCharacter(const SystemAddress& sysAddr, const LWOOBJID& objectID, const std::string& xmlData, const std::u16string& username, int32_t gm, const std::vector<LDFBaseData*>& saveData, const NiPoint3& position, const NiQuaternion& rotation) {
    RakNet::BitStream bitStream;
    PacketUtils::WriteHeader(bitStream, CLIENT, MSG_CLIENT_CREATE_CHARACTER);
    
    RakNet::BitStream data;
    // The alpha client restores the character from flat LDF keys (missions, inventory, stats); saveData carries them.
    data.Write<uint32_t>(14 + static_cast<uint32_t>(saveData.size())); //LDF key count

    LDFData<LWOOBJID>* objid = new LDFData<LWOOBJID>(u"objid", objectID);
    LDFData<LOT>* lot = new LDFData<LOT>(u"template", 1);
    LDFData<std::u16string>* name = new LDFData<std::u16string>(u"name", username);
    LDFData<int32_t>* gmlevel = new LDFData<int32_t>(u"gmlevel", gm);
    // Without this key the chat box stays in mode 2 and never asks the server to check the words in general chat.
    // GMs above forum moderator skip the word filter, so they keep mode 2.
    LDFData<int32_t>* chatmode = new LDFData<int32_t>(u"chatmode", gm > GAME_MASTER_LEVEL_FORUM_MODERATOR ? 2 : 0);
    // The client checks these before it lets anyone use the editor and the map commands, which it registers at level 6.
    // MapEditing checks the GM level again for everything that reaches the server.
    const bool canEdit = gm >= GAME_MASTER_LEVEL_JUNIOR_DEVELOPER;
    LDFData<bool>* editor_enabled = new LDFData<bool>(u"editor_enabled", canEdit);
    LDFData<int32_t>* editor_level = new LDFData<int32_t>(u"editor_level", canEdit ? 9 : 0);

    LDFData<float>* posX = new LDFData<float>(u"position.x", position.x);
    LDFData<float>* posY = new LDFData<float>(u"position.y", position.y);
    LDFData<float>* posZ = new LDFData<float>(u"position.z", position.z);

    // Process_World_CreateCharacter builds the local player from rotation.x/y/z/w too; without them it reads
    // zeros, fails its unit-length check and falls back to identity, so the player ignores the spawn facing.
    LDFData<float>* rotX = new LDFData<float>(u"rotation.x", rotation.x);
    LDFData<float>* rotY = new LDFData<float>(u"rotation.y", rotation.y);
    LDFData<float>* rotZ = new LDFData<float>(u"rotation.z", rotation.z);
    LDFData<float>* rotW = new LDFData<float>(u"rotation.w", rotation.w);
    
    objid->WriteToPacket(&data);
    lot->WriteToPacket(&data);
    name->WriteToPacket(&data);
    gmlevel->WriteToPacket(&data);
    chatmode->WriteToPacket(&data);
    editor_enabled->WriteToPacket(&data);
    editor_level->WriteToPacket(&data);
    posX->WriteToPacket(&data);
    posY->WriteToPacket(&data);
    posZ->WriteToPacket(&data);
    rotX->WriteToPacket(&data);
    rotY->WriteToPacket(&data);
    rotZ->WriteToPacket(&data);
    rotW->WriteToPacket(&data);

    // No "xmlData" key: the alpha client never reads one (the string isn't in the binary); its state comes from saveData.

    for (auto* entry : saveData) entry->WriteToPacket(&data);
    
    delete objid;
    delete lot;
    delete gmlevel;
    delete chatmode;
    delete name;
    delete editor_level;
    delete editor_enabled;

    delete posX;
    delete posY;
    delete posZ;
    delete rotX;
    delete rotY;
    delete rotZ;
    delete rotW;
    
#ifdef _WIN32
    bitStream.Write<uint32_t>(data.GetNumberOfBytesUsed() + 1);
    bitStream.Write<uint8_t>(0);
    bitStream.Write((char*)data.GetData(), data.GetNumberOfBytesUsed());
#else 
    //Compress the data before sending:
    const int reservedSize = 5 * 1024 * 1024;
    uint8_t compressedData[reservedSize];
    size_t size = ZCompression::Compress(data.GetData(), data.GetNumberOfBytesUsed(), compressedData, reservedSize);

    bitStream.Write<uint32_t>(size + 9); //size of data + header bytes (8)
    bitStream.Write<uint8_t>(1);         //compressed boolean, true
    bitStream.Write<uint32_t>(data.GetNumberOfBytesUsed());
    bitStream.Write<uint32_t>(size);

    for (size_t i = 0; i < size; i++)
        bitStream.Write(compressedData[i]);
#endif

    PacketUtils::SavePacket("chardata.bin", (const char *)bitStream.GetData(), static_cast<uint32_t>(bitStream.GetNumberOfBytesUsed()));
    SEND_PACKET
    Game::logger->Log("WorldPackets", "Sent CreateCharacter for ID: %llu\n", objectID);
}

void WorldPackets::SendChatModerationResponse(const SystemAddress& sysAddr, bool requestAccepted, uint8_t chatChannel, const std::string& receiver, const std::vector<std::u16string>& rejectedWords, uint8_t chatMode) {
	CBITSTREAM
	// Process_World_ChatStringModeration (0x009aa4b0) reads bAcceptable @0x07, ucChatChannel @0x0a, ucChatMode @0x0b,
	// wsWhisperName[33] @0x0c and, if not acceptable, the rejected words from 0x4e (u16 length + wchars each). Those
	// offsets start after the 0x53 byte, so 0x07 is the first byte after WriteHeader's padding.
	PacketUtils::WriteHeader(bitStream, CLIENT, MSG_CLIENT_CHAT_MODERATION_STRING);

	bitStream.Write(static_cast<uint8_t>(requestAccepted));
	bitStream.Write(static_cast<uint16_t>(0));
	bitStream.Write(chatChannel); // the chat box finds the waiting tab by channel (and name, for whispers)
	bitStream.Write(chatMode);
	PacketUtils::WritePacketWString(receiver, 33, &bitStream);

	for (const auto& word : rejectedWords) {
		bitStream.Write(static_cast<uint16_t>(word.size()));
		for (const auto character : word) bitStream.Write(static_cast<uint16_t>(character));
	}

	SEND_PACKET
}

void WorldPackets::SendGMLevelChange(const SystemAddress& sysAddr, bool success, uint8_t highestLevel, uint8_t prevLevel, uint8_t newLevel) {
    CBITSTREAM
    PacketUtils::WriteHeader(bitStream, CLIENT, MSG_CLIENT_MAKE_GM_RESPONSE);
    
    bitStream.Write<uint8_t>(success);
    bitStream.Write<uint16_t>(highestLevel);
    bitStream.Write<uint16_t>(prevLevel);
    bitStream.Write<uint16_t>(newLevel);
    
    SEND_PACKET
}
