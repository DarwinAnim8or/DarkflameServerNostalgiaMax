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
 * model is shown only to the player who placed it. `exhibit_approved_blueprints` remembers what passed review, so
 * placing it again (anywhere) needs no new review until the blueprint is edited. Moderators (and everyone when worldconfig
 * exhibit_moderation=0) go live straight away.
 */
namespace ExhibitModeration {
	constexpr eGameMasterLevel ModeratorLevel = GAME_MASTER_LEVEL_LEAD_MODERATOR; // same level that approves properties

	void EnsureTable();

	/**
	 * The key an exhibit's model is stored under: its exhibit_instance_name, or, for a pedestal the level left
	 * unnamed, "zone<map id>_<object id>". Without the fallback every unnamed pedestal on every world shared one
	 * row ("") and showed whatever was last placed on any of them.
	 */
	std::string InstanceOf(Entity* exhibit);

	/// worldconfig exhibit_moderation (default 1).
	bool Enabled();

	/// Asks NexusDashboard-Alpha to run its AI reviews now (models and names); no-op without dashboard_review_token.
	void RequestDashboardReview();

	/// Stores a placement. Returns true if it is live for everyone, false if it waits for approval.
	bool Place(const std::string& instance, uint64_t ugcId, Entity* player);

	/**
	 * What `viewer` should see on the exhibit: the approved model, or their own pending one. With
	 * `pendingOnly`, the pending model whoever placed it (moderator preview).
	 * @return false if the exhibit has no row at all (never used: leave the pedestal as the level made it).
	 *         Otherwise `subkey` is the blueprint subkey to send, 0 meaning "empty".
	 */
	bool Lookup(const std::string& instance, Entity* viewer, bool pendingOnly, uint64_t& subkey, std::u16string& name);

	/**
	 * Call every frame. Every few seconds, checks this world's placements that wait for review: once the dashboard's
	 * AI review (or a moderator elsewhere) decides one, shows the result in this world and tells the player.
	 */
	void Update(float deltaTime);

	/**
	 * A blueprint was saved over in brick-by-brick: its approval no longer covers it. Showcases showing it take it
	 * down and queue it for review again, and the dashboard's old verdict is dropped.
	 */
	void OnBlueprintEdited(uint64_t ugcId, Entity* editor);

	/// A blueprint was deleted (model trashed): drop it from every exhibit, approved or pending.
	void OnBlueprintDeleted(uint64_t ugcId);

	/// /exhibit <pending|preview|approve|reject|clear> [instance]; the caller checks ModeratorLevel.
	void HandleCommand(Entity* moderator, const std::vector<std::string>& args, const SystemAddress& sysAddr);
}
