#pragma once

#include "dCommonVars.h"

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

class Entity;

/**
 * What happens when a player walks into a showcase's build area (a type 5 path in the .luz, named after the pedestal's
 * exhibit_instance_name).
 *
 * The pedestal's info panel ("build a ...", and the bricks it asks for) opens once per visit to the world. A click can't
 * open it on a pedestal with voting, there the client shows its voting window instead.
 *
 * On a challenge (a pedestal with exhibit_must_use_brick_lots) the player's brick bag also shows only the challenge's
 * bricks, until they leave the area. That is only what their client shows. The bag itself never changes, so nothing can
 * get lost if they walk off, log out or crash; building doesn't use up bricks on the server either.
 */
namespace BuildAreas {
	/// LOT and count.
	using BrickList = std::vector<std::pair<LOT, uint32_t>>;

	/// Reads exhibit_must_use_brick_lots: "LOT[-count]:LOT[-count]...".
	BrickList ParseBricks(const std::string& list);

	/// Call every frame.
	void Update(float deltaTime);

	/// Call when a brick was dropped in a build area, before brick-by-brick opens: swaps the bricks if Update hasn't yet.
	void BeforeBrickMode(Entity* player, Entity* exhibit);

	/// Whether the player's client shows challenge bricks in place of their own. Changes to the real brick bag must not
	/// be sent to it then; it gets the whole bag when they leave.
	bool HidesBricks(LWOOBJID playerId);

	/// Whether the item is one of the challenge bricks, which the server's inventory doesn't have.
	bool IsLent(LWOOBJID playerId, LWOOBJID itemId);

	/// The client moved bricks between its brick bag and the brick-by-brick table (bag 9).
	void OnTableMove(LWOOBJID playerId, LOT lot, uint32_t count, bool toTable);

	/// The player threw a challenge brick away. Returns how many went; `count` 0 means the whole stack.
	uint32_t OnLentRemoved(LWOOBJID playerId, LWOOBJID itemId, LOT lot, uint32_t count);

	/// The "Build a Duck" mission (370) only counts a duck made of the challenge's bricks. Tells the player if it isn't.
	/// `exhibit` is the pedestal, or null if the model was handed to the showcase operator.
	bool CountsForShowcaseMission(Entity* player, Entity* exhibit, uint64_t ugcId);

	/// The bricks the alpha's client script hands out for the duck; the server ignores what clients give themselves.
	void GiveDuckReward(Entity* player);
}
