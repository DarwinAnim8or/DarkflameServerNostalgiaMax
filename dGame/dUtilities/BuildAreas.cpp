#include "BuildAreas.h"

#include "AMFFormat.h"
#include "CDClientDatabase.h"
#include "ChatPackets.h"
#include "Entity.h"
#include "EntityManager.h"
#include "ExhibitModeration.h"
#include "Game.h"
#include "GameMessages.h"
#include "GeneralUtils.h"
#include "Inventory.h"
#include "InventoryComponent.h"
#include "Item.h"
#include "MissionComponent.h"
#include "Player.h"
#include "dLogger.h"
#include "../dWorldServer/ObjectIDManager.h"

#include <algorithm>
#include <map>
#include <set>

namespace {
	const std::string DuckInstance = "DuckShowcase01";
	constexpr uint32_t DuckMission = 370;

	constexpr uint32_t TableBag = 9; // the client's brick-by-brick table; the server has no such bag

	constexpr float CheckInterval = 0.3f;
	constexpr float LoadTime = 5.0f;    // a client that is still loading would miss the messages
	constexpr float LeaveTime = 1.0f;   // so walking along the edge doesn't keep swapping
	constexpr float TableTimeout = 15.0f; // bricks still on the table this long after leaving: swap back anyway

	struct LentBrick {
		LWOOBJID id = LWOOBJID_EMPTY;
		LOT lot = LOT_NULL;
		uint32_t count = 0;
		uint32_t onTable = 0;
	};

	struct Visitor {
		float inWorld = 0;
		std::string area; // empty: not in a build area
		float outside = 0;
		std::vector<LentBrick> lent; // not empty: the client shows these in place of the player's own bricks
		std::map<LOT, uint32_t> ownOnTable; // the player's own bricks they are building with
		BuildAreas::BrickList challenge; // of the area they are in
		std::set<std::string> seenInfo;
	};

	std::map<LWOOBJID, Visitor> visitors;
	float sinceCheck = 0;

	Visitor* Find(LWOOBJID playerId) {
		const auto visitor = visitors.find(playerId);
		return visitor != visitors.end() ? &visitor->second : nullptr;
	}

	// The client's inventory folder is relative to its ui folder, as the database has it.
	const std::string& IconOf(LOT lot) {
		static std::map<LOT, std::string> icons;
		const auto known = icons.find(lot);
		if (known != icons.end()) return known->second;

		auto& icon = icons[lot];
		auto result = CDClientDatabase::ExecuteQuery(
			"SELECT r.icon_asset FROM ComponentsRegistry c JOIN RenderComponent r ON r.id = c.component_id "
			"WHERE c.component_type = 2 AND c.id = " + std::to_string(lot) + " LIMIT 1;");
		if (!result.eof() && !result.fieldIsNull(0)) icon = result.getStringField(0);
		result.finalize();
		return icon;
	}

	void ShowTooltip(Entity* player, const std::string& text) {
		AMFStringValue dialogText;
		dialogText.SetStringValue(text);
		AMFIntegerValue time;
		time.SetIntegerValue(6000); // ms
		AMFTrueValue show;

		AMFArrayValue args;
		args.InsertValue("strDialogText", &dialogText);
		args.InsertValue("iTime", &time);
		args.InsertValue("bShow", &show);
		GameMessages::SendUIMessageServerToSingleClient(player, player->GetSystemAddress(), "ToggleTooltip", &args);
	}

	void Tell(Entity* player, const std::string& text) {
		ShowTooltip(player, text);
		ChatPackets::SendSystemMessage(player->GetSystemAddress(), GeneralUtils::ASCIIToUTF16(text));
	}

	// What LWOExhibitComponent::ShowShowcaseInfo (0x00c94eb0) sends to ShowcaseInfo.gfx when a pedestal is clicked.
	void ShowInfo(Entity* player, Entity* exhibit, const std::string& instance, const BuildAreas::BrickList& bricks) {
		auto text = exhibit->GetVarAsString(u"exhibit_instance_description");
		if (text.empty() && instance == DuckInstance) text = "SHOWCASE - BUILD A DUCK!";
		if (text.empty() && instance == "IdolShowcase") text = "SHOWCASE - BUILD THE IDOL!";
		if (text.empty() && bricks.empty()) return; // nothing to say

		uint32_t total = 0;
		std::string icons;
		for (const auto& [lot, count] : bricks) {
			total += count;
			for (uint32_t i = 0; i < count; ++i) icons += IconOf(lot) + "|";
		}

		AMFStringValue description;
		description.SetStringValue(text);
		AMFIntegerValue numBricks;
		numBricks.SetIntegerValue(total); // 0 reads "Any number of"
		AMFStringValue brickIcons;
		brickIcons.SetStringValue(icons);
		AMFTrueValue yes;
		AMFFalseValue no;

		AMFArrayValue args;
		args.InsertValue("description", &description);
		args.InsertValue("numBricks", &numBricks);
		if (bricks.empty()) {
			args.InsertValue("hasRequiredBricks", &no);
		} else {
			args.InsertValue("hasRequiredBricks", &yes);
			args.InsertValue("brickIcons", &brickIcons);
		}
		GameMessages::SendUIMessageServerToSingleClient(player, player->GetSystemAddress(), "ToggleShowcaseInfo", &args);
	}

	// By LOT and not by object: bricks that were on the table may come back as other stacks than the server knows.
	void RemoveFromClient(Entity* player, LOT lot, uint32_t bag, uint32_t count) {
		if (count == 0) return;
		GameMessages::SendRemoveItemFromInventory(player, player->GetSystemAddress(), LWOOBJID_EMPTY, lot, bag, count, 0);
	}

	Inventory* BricksOf(Entity* player) {
		auto* inventoryComponent = player->GetComponent<InventoryComponent>();
		return inventoryComponent != nullptr ? inventoryComponent->GetInventory(eInventoryType::BRICKS) : nullptr;
	}

	void Lend(Entity* player, Visitor& visitor) {
		const auto& bricks = visitor.challenge;
		auto* own = BricksOf(player);
		if (own == nullptr || bricks.empty() || !visitor.lent.empty()) return;
		// The client only takes out a kind of brick if all of them are in its bag. Update tries again.
		if (!visitor.ownOnTable.empty()) return;

		std::map<LOT, uint32_t> totals;
		for (const auto& entry : own->GetItems()) totals[entry.second->GetLot()] += entry.second->GetCount();
		for (const auto& [lot, count] : totals) RemoveFromClient(player, lot, eInventoryType::BRICKS, count);

		uint32_t slot = 0;
		for (const auto& [lot, count] : bricks) {
			LWOOBJID id = ObjectIDManager::GenerateRandomObjectID();
			id = GeneralUtils::SetBit(id, OBJECT_BIT_CHARACTER);
			id = GeneralUtils::SetBit(id, OBJECT_BIT_PERSISTENT);
			GameMessages::SendAddItemToInventoryClientSync(player, player->GetSystemAddress(), lot, eInventoryType::BRICKS, slot++, id, false, count);
			visitor.lent.push_back({ id, lot, count, 0 });
		}

		Game::logger->Log("BuildAreas", "%llu: %s bricks in, %u own kinds hidden\n", player->GetObjectID(), visitor.area.c_str(), static_cast<uint32_t>(totals.size()));
		Tell(player, "Challenge: use only these bricks! Your own bricks are safe, and come back when you leave the build area.");
	}

	void TakeBack(Entity* player, Visitor& visitor) {
		if (visitor.lent.empty()) return;

		for (const auto& brick : visitor.lent) {
			RemoveFromClient(player, brick.lot, eInventoryType::BRICKS, brick.count - brick.onTable);
			RemoveFromClient(player, brick.lot, TableBag, brick.onTable);
		}
		visitor.lent.clear(); // from here on, the client gets changes to the real bag again

		auto* own = BricksOf(player);
		if (own != nullptr) {
			for (const auto& entry : own->GetItems()) {
				const auto* item = entry.second;
				GameMessages::SendAddItemToInventoryClientSync(player, player->GetSystemAddress(), item->GetLot(), eInventoryType::BRICKS, item->GetSlot(), item->GetId(), false, item->GetCount(), item->GetSubKey());
			}
		}

		Game::logger->Log("BuildAreas", "%llu: own bricks back\n", player->GetObjectID());
		Tell(player, "You left the build area. Your own bricks are back.");
	}

	void Enter(Entity* player, Visitor& visitor, Entity* exhibit, const std::string& instance) {
		visitor.area = instance;
		visitor.outside = 0;

		visitor.challenge = BuildAreas::ParseBricks(exhibit->GetVarAsString(u"exhibit_must_use_brick_lots"));
		if (visitor.seenInfo.insert(instance).second) ShowInfo(player, exhibit, instance, visitor.challenge);
		Lend(player, visitor);
	}

	void Leave(Entity* player, Visitor& visitor) {
		TakeBack(player, visitor);
		visitor.area.clear();
		visitor.challenge.clear();
		visitor.outside = 0;
	}
}

BuildAreas::BrickList BuildAreas::ParseBricks(const std::string& list) {
	BrickList bricks;
	if (list.empty()) return bricks;
	for (const auto& entry : GeneralUtils::SplitString(list, ':')) {
		const auto parts = GeneralUtils::SplitString(entry, '-');
		int32_t lot = 0;
		int32_t count = 1;
		if (parts.empty() || !GeneralUtils::TryParse(parts[0], lot) || lot <= 0) continue;
		if (parts.size() > 1 && (!GeneralUtils::TryParse(parts[1], count) || count <= 0)) count = 1;
		bricks.emplace_back(lot, static_cast<uint32_t>(count));
	}
	return bricks;
}

void BuildAreas::Update(float deltaTime) {
	sinceCheck += deltaTime;
	if (sinceCheck < CheckInterval) return;
	const float elapsed = sinceCheck;
	sinceCheck = 0;

	std::set<LWOOBJID> present;
	for (auto* player : Player::GetAllPlayers()) {
		if (player == nullptr || player->GetCharacter() == nullptr) continue;
		present.insert(player->GetObjectID());

		auto& visitor = visitors[player->GetObjectID()];
		visitor.inWorld += elapsed;
		if (visitor.inWorld < LoadTime) continue;

		auto* exhibit = GameMessages::FindBuildAreaExhibit(player->GetPosition());
		const auto instance = exhibit != nullptr ? ExhibitModeration::InstanceOf(exhibit) : "";

		if (!visitor.area.empty() && instance != visitor.area) {
			visitor.outside += elapsed;
			const bool building = std::any_of(visitor.lent.begin(), visitor.lent.end(), [](const LentBrick& brick) { return brick.onTable > 0; });
			if (visitor.outside < (building ? TableTimeout : LeaveTime)) continue;
			Leave(player, visitor);
		}
		visitor.outside = 0;

		if (visitor.area.empty() && exhibit != nullptr) Enter(player, visitor, exhibit, instance);
		else Lend(player, visitor);
	}

	for (auto visitor = visitors.begin(); visitor != visitors.end();) {
		visitor = present.count(visitor->first) != 0 ? std::next(visitor) : visitors.erase(visitor);
	}
}

void BuildAreas::BeforeBrickMode(Entity* player, Entity* exhibit) {
	if (player == nullptr || exhibit == nullptr) return;
	auto& visitor = visitors[player->GetObjectID()];
	visitor.ownOnTable.clear(); // it opens with an empty table
	const auto instance = ExhibitModeration::InstanceOf(exhibit);
	if (visitor.area == instance) {
		Lend(player, visitor);
		return;
	}
	if (!visitor.area.empty()) Leave(player, visitor);
	Enter(player, visitor, exhibit, instance);
}

bool BuildAreas::HidesBricks(LWOOBJID playerId) {
	const auto* visitor = Find(playerId);
	return visitor != nullptr && !visitor->lent.empty();
}

bool BuildAreas::IsLent(LWOOBJID playerId, LWOOBJID itemId) {
	const auto* visitor = Find(playerId);
	if (visitor == nullptr || itemId == LWOOBJID_EMPTY) return false;
	return std::any_of(visitor->lent.begin(), visitor->lent.end(), [itemId](const LentBrick& brick) { return brick.id == itemId; });
}

void BuildAreas::OnTableMove(LWOOBJID playerId, LOT lot, uint32_t count, bool toTable) {
	auto* visitor = Find(playerId);
	if (visitor == nullptr) return;

	if (visitor->lent.empty()) {
		auto& own = visitor->ownOnTable[lot];
		if (toTable) own += count;
		else own -= std::min(count, own);
		if (own == 0) visitor->ownOnTable.erase(lot);
		return;
	}

	for (auto& brick : visitor->lent) {
		if (brick.lot != lot) continue;
		if (toTable) brick.onTable += std::min(count, brick.count - brick.onTable);
		else brick.onTable -= std::min(count, brick.onTable);
		return;
	}
}

uint32_t BuildAreas::OnLentRemoved(LWOOBJID playerId, LWOOBJID itemId, LOT lot, uint32_t count) {
	auto* visitor = Find(playerId);
	if (visitor == nullptr) return 0;
	for (auto& brick : visitor->lent) {
		if (brick.id != itemId && brick.lot != lot) continue;
		const auto inBag = brick.count - brick.onTable;
		const auto removed = count == 0 ? inBag : std::min(count, inBag);
		brick.count -= removed; // the entry stays, even at 0: it is what keeps the player's own bricks hidden
		return removed;
	}
	return 0;
}

bool BuildAreas::CountsForShowcaseMission(Entity* player, Entity* exhibit, uint64_t ugcId) {
	auto* missionComponent = player != nullptr ? player->GetComponent<MissionComponent>() : nullptr;
	if (missionComponent == nullptr) return false;
	if (missionComponent->GetMissionState(DuckMission) != MissionState::MISSION_STATE_ACTIVE) return true;

	if (exhibit == nullptr) { // the operator: use the duck pedestal's list
		for (auto* candidate : EntityManager::Instance()->GetEntitiesByComponent(COMPONENT_TYPE_EXHIBIT)) {
			if (ExhibitModeration::InstanceOf(candidate) == DuckInstance) exhibit = candidate;
		}
	}
	if (exhibit == nullptr || ExhibitModeration::InstanceOf(exhibit) != DuckInstance) return false; // some other showcase
	if (ExhibitModeration::HasRequiredBricks(exhibit, ugcId)) return true;

	Tell(player, "That's not the right duck yet. Use all 6 bricks from the build area, and no others.");
	return false;
}

void BuildAreas::GiveDuckReward(Entity* player) {
	auto* inventoryComponent = player != nullptr ? player->GetComponent<InventoryComponent>() : nullptr;
	if (inventoryComponent == nullptr) return;

	// GiveBricks() in client/ai/NS/L_NS_DUCK_SHOWCASER.lua.
	static const std::vector<LOT> bricks = {
		16, 17, 18, 19, 24, 29, 30, 31, 32, 33, 37, 38, 39, 40, 41, 42, 49, 50, 51, 52, 53, 54, 55, 56, 59, 60, 61, 62, 66,
		70, 73, 75, 77, 80, 82, 84, 86, 88, 104, 105, 109, 111, 113, 114, 115, 143, 343, 348, 365, 366, 373, 392, 410, 427,
		428, 449, 456, 477, 480, 481, 487, 499, 500, 503, 524, 547, 551, 590, 606, 613, 669, 671, 672, 766, 789, 807, 816,
		817, 819, 863, 865, 870, 871, 872, 873, 874, 875, 876, 877, 882, 883, 884, 885, 886, 887, 890, 892, 893, 912, 916,
		917, 919, 933, 934 };
	for (int i = 0; i <= 20; ++i) {
		inventoryComponent->AddItem(bricks[GeneralUtils::GenerateRandomNumber<size_t>(0, bricks.size() - 1)], 1);
	}
}
