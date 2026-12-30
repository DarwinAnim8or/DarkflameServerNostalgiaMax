#pragma once

#include "dCommonVars.h"

#include <string>
#include <utility>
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

	using ModelList = std::vector<std::pair<uint64_t, std::u16string>>;

	/**
	 * Every model the exhibit should cycle through for `viewer`: all approved models it has shown (newest first, at most
	 * worldconfig exhibit_max_models, default 20) plus the viewer's own pending one. The client shows a random one of
	 * them on each refresh. @return false if the exhibit never had anything.
	 */
	bool LookupAll(const std::string& instance, Entity* viewer, ModelList& models);

	/// Sends the approved list to every pedestal of `instance` in this world, to everyone. Ends its spotlights.
	void BroadcastModels(const std::string& instance);

	/// Shows one model alone on the pedestal for 30 seconds, to everyone or only to `onlyFor`; then the list returns.
	void Spotlight(Entity* exhibit, uint64_t ugcId, Entity* onlyFor);

	/**
	 * Whether a blueprint is made of exactly the bricks the pedestal asks for: its level setting
	 * exhibit_must_use_brick_lots, "LOT[-count]:LOT[-count]...", e.g. "610:109-2:1199:576:72-2". Colours don't matter.
	 * True if the pedestal has no list, false if the model can't be read.
	 */
	bool HasRequiredBricks(Entity* exhibit, uint64_t ugcId);

	/// What to answer when `viewer`'s client asks for the pedestal's models: its spotlight, if any, else LookupAll.
	bool ModelsFor(Entity* exhibit, Entity* viewer, ModelList& models);

	/// Answers that question. Nothing is sent if the exhibit never had a model: it stays as the level made it.
	/// `viewer` may be null while they are still loading.
	void SendModelsFor(Entity* exhibit, Entity* viewer, const SystemAddress& sysAddr);

	/**
	 * Call every frame. Every few seconds, checks this world's placements that wait for review: once the dashboard's
	 * AI review (or a moderator elsewhere) decides one, shows the result in this world and tells the player. Also sends
	 * out lists that changed in the database (e.g. a model removed on the dashboard), because clients don't ask again.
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
