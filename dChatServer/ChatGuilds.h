#pragma once

#include "dCommonVars.h"
#include "RakNetTypes.h"

#include <vector>

struct PlayerData;

/**
 * Guilds for the 0.179.12 alpha client. The client sends:
 *   WORLD 20 TMP_GUILD_CREATE (forwarded by the world server as CHAT GUILD_CREATE)
 *   CHAT 21 GUILD_INVITE, 22 GUILD_INVITE_RESPONSE, 23 GUILD_LEAVE, 24 GUILD_KICK, 26 GUILD_GET_ALL
 * and handles CLIENT 47 and 49..55, 57 replies (see ChatGuilds.cpp for the layouts).
 */
namespace ChatGuilds {
	// Creates the guild tables if they are missing (same SQL as migrations/dlu/3_guilds.sql).
	void EnsureTables();

	void HandleCreate(Packet* packet);
	void HandleInvite(Packet* packet);
	void HandleInviteResponse(Packet* packet);
	void HandleLeave(Packet* packet);
	void HandleKick(Packet* packet);
	void HandleGetAll(Packet* packet);

	// Online members of the player's guild, the player included. Empty when the player has no guild.
	std::vector<PlayerData*> GetOnlineGuildmates(LWOOBJID playerID);

	void OnPlayerOnline(PlayerData* player);
	void OnPlayerOffline(PlayerData* player);
	// The player arrived in another world: updates their location in their guildmates' rosters.
	void OnWorldChanged(PlayerData* player);
	// Drops the player's unanswered guild invite (they left the world it was shown in).
	void ClearInvite(LWOOBJID playerID);
}
