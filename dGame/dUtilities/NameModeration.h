#pragma once

#include "dCommonVars.h"

#include <string>

class Entity;

/**
 * Pet and character name moderation.
 *
 * Two layers: an instant check against worldconfig name_blocklist, then NexusDashboard-Alpha's AI review
 * (app/name_review.py), which decides names waiting in the database:
 * - pets: pet_names.approved 1 = waiting, 2 = approved, 0 = rejected. A pet shows "<Owner>'s Pet" until its name
 *   is approved; a rejected (or AI-unsure) name stays "<Owner>'s Pet".
 * - characters: charinfo.pending_name waits (the character is "Minifig<time>" meanwhile); approved moves it to
 *   name, rejected sets needs_rename so the player picks another at character select.
 * Without the dashboard's AI (no API key) names wait for a moderator on the dashboard.
 */
namespace NameModeration {
	/// worldconfig name_moderation (default 1). 0: every name that passes the blocklist is approved at once.
	bool Enabled();

	/// Whether this player's names skip review (moderation off, or a moderator).
	bool SkipsReview(Entity* player);

	/// worldconfig name_blocklist: comma-separated words, matched case-insensitively anywhere in the name, also
	/// after undoing common letter swaps (0->o, 1->i, 3->e, 4->a, 5->s, 7->t, @->a, $->s) and dropping separators.
	bool IsBlocked(const std::string& name);

	/// Follows a pet name waiting for review; Update() applies the verdict to the pet when it comes.
	void WatchPet(LWOOBJID petDatabaseId, LWOOBJID owner);

	/// Call every frame: every few seconds, checks the watched pet names.
	void Update(float deltaTime);
}
