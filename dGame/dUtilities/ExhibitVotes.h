#pragma once

#include "dCommonVars.h"

#include <cstdint>
#include <map>
#include <string>
#include <vector>

class Entity;

/**
 * Voting on showcase models, and the reputation it gives.
 *
 * The client opens its voting window only on pedestals whose level setting exhibit_voting_allowed is 1 (it reads its
 * own copy of the level; ours has to match). An account can vote once per model, and character_votes_per_day times a
 * day (WorldConfig, UTC days). Casting gives reputationPerVoteCast, receiving gives reputationPerVoteReceived.
 *
 * Reputation counts towards the "earn reputation" achievements, which are the ranks the property vendor asks for.
 * `character_reputation` keeps the total; `pending` is what the owner of a model earned while we couldn't progress
 * their achievements (offline or in another world). Update() hands it out in whichever world they are.
 */
namespace ExhibitVotes {
	struct ModelInfo {
		uint32_t ownerAccount = 0;
		uint32_t ownerCharacter = 0;
		std::string ownerName;
		uint32_t votes = 0;
	};

	/// Blueprint ids on the wire carry the persistent (32) and character (60) bits; ugc.id does not.
	constexpr uint64_t ToUgcId(uint64_t blueprintSubKey) { return blueprintSubKey & ~((1ULL << 32) | (1ULL << 60)); }

	/// Owner and votes of the given blueprints (plain ugc ids). Unknown blueprints are left out.
	std::map<uint64_t, ModelInfo> InfoFor(const std::vector<uint64_t>& ugcIds);

	/// The pedestal's level setting exhibit_voting_allowed.
	bool VotingAllowed(Entity* exhibit);

	/// How many votes the account can still cast today.
	int32_t VotesLeft(uint32_t accountId);

	/// ExhibitVote (616): checks the vote, stores it, hands out the reputation and answers the voter.
	void HandleVote(Entity* voter, Entity* exhibit, uint64_t ugcId);

	/// Adds to a character's total only; the caller progresses the achievements.
	void AddTotal(uint32_t characterId, uint32_t amount);

	/// Tells the player's client their total, after it changed.
	void SendTotal(Entity* player);

	/// A character's total reputation.
	uint64_t TotalOf(uint32_t characterId);

	/// Call at login, before the player can earn anything: the first time, starts the total with the reputation of the
	/// missions the character had completed before totals were kept.
	void SeedTotal(uint32_t characterId, const std::string& xmlData);

	void OnCharacterDeleted(uint32_t characterId);

	/// Call every frame.
	void Update(float deltaTime);
}
