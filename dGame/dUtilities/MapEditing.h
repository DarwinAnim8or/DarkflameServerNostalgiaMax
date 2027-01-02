#pragma once

struct Packet;

/**
 * Server side of the client's map commands: /pushmap, /pullmap, /lockmap, /unlockmap, /reloadmap and the per-scene,
 * terrain, zone and trigger variants. All of them work on the zone the player is in.
 *
 * Everything needs GM level map_edit_gmlevel (worldconfig.ini), checked here for each packet: the client's own check
 * counts for nothing. A push only replaces files that belong to the current zone, after copying the old ones to
 * res/map_backups. Worlds read their files at startup, so players see a push after /reloadmap.
 *
 * A lock is a file next to the .luz, so it holds for every instance of the zone and across restarts.
 */
namespace MapEditing {
	/// 9: restarts every instance of this map.
	void HandleReload(Packet* packet);

	/// 10: may this player push now? If the answer is yes the client sends the push straight away.
	void HandlePushRequest(Packet* packet);

	/// 11: the files.
	void HandlePush(Packet* packet);

	/// 12: sends the server's files.
	void HandlePull(Packet* packet);

	/// 13: locks or unlocks the map for the player's account. An operator (GM 9) can remove anyone's lock.
	void HandleLock(Packet* packet);
}
