#pragma once

#include "dCommonVars.h"

#include <string>
#include <vector>

class Entity;

/**
 * Showcase (exhibit pedestal) moderation.
 *
 * `exhibit_models` holds, per exhibit instance, the approved blueprint everyone sees (`blueprint_id`, 0 = none)
 * and a placement waiting for a moderator (`pending_blueprint_id`, 0 = none). Until it is approved, a pending
 * model is shown only to the player who placed it. Moderators (and everyone when worldconfig
 * exhibit_moderation=0) go live straight away.
 */
namespace ExhibitModeration {
	constexpr eGameMasterLevel ModeratorLevel = GAME_MASTER_LEVEL_LEAD_MODERATOR; // same level that approves properties

	void EnsureTable();

	/// worldconfig exhibit_moderation (default 1).
	bool Enabled();

	/// Stores a placement. Returns true if it is live for everyone, false if it waits for approval.
	bool Place(const std::string& instance, uint64_t ugcId, Entity* player);

	/**
	 * What `viewer` should see on the exhibit: the approved model, or their own pending one. With
	 * `pendingOnly`, the pending model whoever placed it (moderator preview).
	 * @return false if the exhibit has no row at all (never used: leave the pedestal as the level made it).
	 *         Otherwise `subkey` is the blueprint subkey to send, 0 meaning "empty".
	 */
	bool Lookup(const std::string& instance, Entity* viewer, bool pendingOnly, uint64_t& subkey, std::u16string& name);

	/// A blueprint was deleted (model trashed): drop it from every exhibit, approved or pending.
	void OnBlueprintDeleted(uint64_t ugcId);

	/// /exhibit <pending|preview|approve|reject|clear> [instance]; the caller checks ModeratorLevel.
	void HandleCommand(Entity* moderator, const std::vector<std::string>& args, const SystemAddress& sysAddr);
}
