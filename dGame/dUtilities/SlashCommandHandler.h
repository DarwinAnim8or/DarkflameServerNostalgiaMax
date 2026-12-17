/*
 * Darkflame Universe
 * Copyright 2018
 */

#ifndef SLASHCOMMANDHANDLER_H
#define SLASHCOMMANDHANDLER_H

#include "RakNetTypes.h"
#include "dCommonVars.h"
#include "NiPoint3.h"
#include "NiQuaternion.h"
#include <string>

class Entity;

namespace SlashCommandHandler {
    void HandleChatCommand(const std::u16string& command, Entity* entity, const SystemAddress& sysAddr);
    bool CheckIfAccessibleZone(const unsigned int zoneID);

    void SendAnnouncement(const std::string& title, const std::string& message);
    // Shows an announcement to the players in this world only (the chat server relays it to the other worlds).
    void ShowAnnouncementToLocalPlayers(const std::string& title, const std::string& message);

    void RegisterPendingPull(const std::string& playerName, LWOOBJID gmObjectID, const NiPoint3& fallbackPos, const NiQuaternion& fallbackRot);
    void CancelPendingPull(const std::string& playerName);
    bool ConsumePendingPull(const std::string& playerName, NiPoint3& outPos, NiQuaternion& outRot);
};

#endif // SLASHCOMMANDHANDLER_H
