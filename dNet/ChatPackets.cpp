/*
 * Darkflame Universe
 * Copyright 2018
 */

#include "ChatPackets.h"
#include "RakNetTypes.h"
#include "BitStream.h"
#include "Game.h"
#include "PacketUtils.h"
#include "dMessageIdentifiers.h"
#include "dServer.h"
#include <algorithm>
#include "dLogger.h"
#include "GeneralUtils.h"

namespace {
void WriteAlphaGeneralChatMessage(RakNet::BitStream& bitStream, char chatChannel, const std::string& senderName, LWOOBJID senderID, const std::u16string& message) {
    // 0.179.12 alpha ChatMessage layout (Process_Chat_GeneralChatMessage @ 0x009a0840):
    //   0x00..0x06 (7B)  PacketHeader (CHAT, MSG_CHAT_GENERAL_CHAT_MESSAGE)
    //   0x07..0x0e (8B)  unused / sender padding
    //   0x0f       (1B)  chatChannel
    //   0x10..0x13 (4B)  messageLength (wchars including NUL)
    //   0x14..0x55 (66B) senderName (WCHAR[33])
    //   0x56..0x5d (8B)  unknownRegion86[8]
    //   0x5e..0x65 (8B)  senderID (LWOOBJID)
    //   0x66..0x67 (2B)  sourceID (u16)
    //   0x68..     (var) message (WCHAR[], NUL-terminated, max 512 wchars)
    PacketUtils::WriteHeader(bitStream, CHAT, MSG_CHAT_GENERAL_CHAT_MESSAGE);

    bitStream.Write(static_cast<uint64_t>(0));
    bitStream.Write(static_cast<uint8_t>(chatChannel));

    const uint32_t msgLen = static_cast<uint32_t>(std::min<size_t>(message.size(), 512));
    bitStream.Write(static_cast<uint32_t>(msgLen + 1));
    PacketUtils::WriteWString(bitStream, senderName, 33);

    bitStream.Write(static_cast<uint64_t>(0)); // unknownRegion86[8] @ 0x56
    bitStream.Write(senderID);                 // senderID @ 0x5e
    bitStream.Write(static_cast<uint16_t>(0)); // sourceID @ 0x66

    for (uint32_t i = 0; i < msgLen; ++i) {
        bitStream.Write(static_cast<uint16_t>(message[i]));
    }
    bitStream.Write(static_cast<uint16_t>(0));
}
}

void ChatPackets::SendChatMessage(const SystemAddress& sysAddr, char chatChannel, const std::string& senderName, LWOOBJID playerObjectID, bool senderMythran, const std::u16string& message) {
    (void)senderMythran;
    CBITSTREAM
    WriteAlphaGeneralChatMessage(bitStream, chatChannel, senderName, playerObjectID, message);
    SEND_PACKET_BROADCAST
}

void ChatPackets::SendSystemMessage(const SystemAddress& sysAddr, const std::u16string& message, const bool broadcast) {
    (void)broadcast;
    CBITSTREAM
    // Sender "System", not "": the chat box (chatbox.gfx updateChatText) only starts a new message clip when the sender
    // differs from the previous one, and that starts out as ''. An empty sender as the first message of a session
    // appends to a clip that doesn't exist ("CallMethod - 'addString' on invalid object") and is lost. The message clip
    // renders "System" exactly like an empty sender (author "System", SYSTEM_COLOR).
    WriteAlphaGeneralChatMessage(bitStream, 4, "System", 0, message);

	//This is so Wincent's announcement works:
	if (sysAddr != UNASSIGNED_SYSTEM_ADDRESS) {
		SEND_PACKET;
		return;
	}
	
	SEND_PACKET_BROADCAST;
}

void ChatPackets::SendMessageFail(const SystemAddress& sysAddr) {
    //0x00 - "Chat is currently disabled."
    //0x01 - "Upgrade to a full LEGO Universe Membership to chat with other players."

    CBITSTREAM;
    PacketUtils::WriteHeader(bitStream, CLIENT, MSG_CLIENT_SEND_CANNED_TEXT);
    bitStream.Write<uint8_t>(0); //response type, options above ^
    //docs say there's a wstring here-- no idea what it's for, or if it's even needed so leaving it as is for now.
    SEND_PACKET;
}
