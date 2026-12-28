#include "PropertyEntranceComponent.h"

#include <algorithm>

#include "PropertySelectQueryProperty.h"
#include "RocketLaunchpadControlComponent.h"
#include "Character.h"
#include "GameMessages.h"
#include "dLogger.h"
#include "Database.h"
#include "CDClientDatabase.h"
#include "PropertyManagementComponent.h"

namespace {
	// PropertySelectQuery iCurrentSortType. 0-3 are the menu's sort buttons (sortValue in PropertyNavigator.gfx).
	// 4 is not a sort: it marks the one entry in the message as the player's own property ("isPlayersOwn").
	constexpr int32_t SORT_FRIENDS = 0;
	constexpr int32_t SORT_REPUTATION = 1;
	constexpr int32_t SORT_NEWEST = 3;
	constexpr int32_t SORT_PLAYERS_OWN = 4;
}

PropertyEntranceComponent::PropertyEntranceComponent(Entity* parent) : Component(parent)
{
}

void PropertyEntranceComponent::OnUse(Entity* entity)
{
	OpenMenu(entity, LWOOBJID_EMPTY);
}

void PropertyEntranceComponent::OpenMenu(Entity* entity, const LWOOBJID rocketId)
{
	auto* launcher = m_Parent->GetComponent<RocketLaunchpadControlComponent>();
	auto* character = entity->GetCharacter();

	// LOT 3998 and 4664 have this component without a launchpad, so there is nowhere to go from them.
	if (launcher == nullptr || launcher->GetTargetZone() == 0 || character == nullptr) return;

	const auto cloneId = character->GetPropertyCloneID();

	auto& visit = m_Visits[entity->GetObjectID()];
	visit.rocketId = rocketId;
	visit.offeredClones = { cloneId };

	// The alpha client opens the menu when the first PropertySelectQuery arrives (onPropertySelectQuery 0x00d2a660);
	// the menu then asks for the list itself with PropertyEntranceSync. This first message has to be the "player's own"
	// one, because the client only stores myCloneID (used by the "your property" button) from that kind.
	GameMessages::SendPropertySelectQuery(
		m_Parent->GetObjectID(), 0, 0, false, SORT_PLAYERS_OWN, cloneId, { GetOwnEntry(entity) }, entity->GetSystemAddress()
	);
}

PropertySelectQueryProperty PropertyEntranceComponent::GetOwnEntry(Entity* entity) const
{
	auto* character = entity->GetCharacter();
	const auto zoneId = m_Parent->GetComponent<RocketLaunchpadControlComponent>()->GetTargetZone();

	PropertySelectQueryProperty entry {};
	entry.CloneId = character->GetPropertyCloneID();
	entry.OwnerId = entity->GetObjectID();
	entry.OwnerName = character->GetName();
	entry.IsModerated = true;

	try
	{
		auto* lookup = Database::CreatePreppedStmt(
			"SELECT id, name, description, privacy_option, mod_approved, reputation FROM properties WHERE clone_id = ? AND zone_id = ? LIMIT 1;"
		);
		lookup->setUInt(1, entry.CloneId);
		lookup->setUInt(2, zoneId);

		auto* result = lookup->executeQuery();
		const bool claimed = result->next();

		if (claimed)
		{
			entry.PropertyId = result->getUInt64(1);
			entry.Name = result->getString(2).c_str();
			entry.Description = result->getString(3).c_str();
			entry.IsModerated = result->getInt(4) != static_cast<int32_t>(PropertyPrivacyOption::Public) || result->getBoolean(5);
			entry.Reputation = static_cast<float>(result->getUInt64(6));
		}

		delete result;
		delete lookup;

		if (claimed) return entry;
	}
	catch (sql::SQLException& e)
	{
		Game::logger->Log("PropertyEntranceComponent", "Failed to look up the property of %llu: %s\n", entity->GetObjectID(), e.what());
	}

	// Not claimed yet: still offer it, since the player has to go there to claim it.
	auto result = CDClientDatabase::ExecuteQuery("SELECT name, description FROM PropertyTemplate WHERE mapID = " + std::to_string(zoneId) + ";");

	if (!result.eof())
	{
		entry.Name = result.getStringField(0, "");
		entry.Description = result.getStringField(1, "");
	}

	result.finalize();

	return entry;
}

void PropertyEntranceComponent::OnEnterProperty(Entity* entity, const LWOCLONEID cloneId)
{
	const auto visit = m_Visits.find(entity->GetObjectID());

	if (visit == m_Visits.end()) return;

	// Only properties this player was shown, so a made up clone ID doesn't get anyone into a private property.
	if (visit->second.offeredClones.count(cloneId) == 0)
	{
		Game::logger->Log("PropertyEntranceComponent", "%llu asked for property clone %u, which was not offered\n", entity->GetObjectID(), cloneId);

		return;
	}

	const auto rocketId = visit->second.rocketId;

	m_Visits.erase(visit);

	auto* launcher = m_Parent->GetComponent<RocketLaunchpadControlComponent>();

	if (launcher == nullptr) return;

	launcher->Launch(entity, rocketId, LWOMAPID_INVALID, cloneId);
}

void PropertyEntranceComponent::OnPropertyEntranceSync(Entity* entity, const bool updateUi, const int32_t numResults, int32_t sortMethod, int32_t startIndex, const std::string& filterText)
{
	auto* launcher = m_Parent->GetComponent<RocketLaunchpadControlComponent>();
	const auto visit = m_Visits.find(entity->GetObjectID());

	if (launcher == nullptr || visit == m_Visits.end()) return;

	if (sortMethod < SORT_FRIENDS || sortMethod > SORT_NEWEST) sortMethod = SORT_FRIENDS;

	const bool moderating = entity->GetGMLevel() >= GAME_MASTER_LEVEL_LEAD_MODERATOR;
	const auto characterId = static_cast<uint32_t>(entity->GetObjectID()); // charinfo.id, without the object ID flags
	const auto search = "%" + filterText + "%";

	// Everything this player may visit here. friendship: NULL = not a friend, 2 = best friend (as in the chat server).
	const std::string source =
		" FROM (SELECT p.id, p.owner_id, p.clone_id, p.name, p.description, p.privacy_option, p.mod_approved, p.reputation, p.time_claimed, c.name AS owner_name, "
		"(SELECT MAX(f.best_friend) FROM friends f WHERE (f.player_id = ? AND f.friend_id = p.owner_id) OR (f.friend_id = ? AND f.player_id = p.owner_id)) AS friendship "
		"FROM properties p JOIN charinfo c ON c.id = p.owner_id WHERE p.zone_id = ? AND p.owner_id <> ?) q "
		"WHERE ((q.privacy_option = 2 AND (q.mod_approved = 1 OR ? = 1)) OR (q.privacy_option >= 1 AND q.friendship IS NOT NULL)) "
		"AND (q.name LIKE ? OR q.description LIKE ? OR q.owner_name LIKE ?)";

	const auto bindSource = [&](sql::PreparedStatement* statement)
	{
		statement->setUInt(1, characterId);
		statement->setUInt(2, characterId);
		statement->setUInt(3, launcher->GetTargetZone());
		statement->setUInt(4, characterId);
		statement->setInt(5, moderating ? 1 : 0);
		statement->setString(6, search.c_str());
		statement->setString(7, search.c_str());
		statement->setString(8, search.c_str());
	};

	// Visitor counts aren't known here (each property runs in its own world), so sorting by population falls back to reputation.
	std::string order = " ORDER BY q.reputation DESC, q.id";
	if (sortMethod == SORT_FRIENDS) order = " ORDER BY COALESCE(q.friendship, -1) DESC, q.reputation DESC, q.id";
	else if (sortMethod == SORT_NEWEST) order = " ORDER BY q.time_claimed DESC, q.id";

	int32_t total = 0;
	std::vector<PropertySelectQueryProperty> entries {};

	try
	{
		auto* count = Database::CreatePreppedStmt(("SELECT COUNT(*)" + source + ";").c_str());
		bindSource(count);

		auto* countResult = count->executeQuery();
		if (countResult->next()) total = countResult->getInt(1);

		delete countResult;
		delete count;

		// The menu keeps its page when the search text changes, which can point past the end of the new results.
		if (startIndex >= total) startIndex = 0;

		auto* lookup = Database::CreatePreppedStmt((
			"SELECT q.id, q.owner_id, q.clone_id, q.name, q.description, q.privacy_option, q.mod_approved, q.reputation, q.owner_name, COALESCE(q.friendship, -1)"
			+ source + order + " LIMIT ? OFFSET ?;").c_str());
		bindSource(lookup);
		lookup->setInt(9, numResults);
		lookup->setInt(10, startIndex);

		auto* result = lookup->executeQuery();

		while (result->next())
		{
			const auto friendship = result->getInt(10);

			PropertySelectQueryProperty entry {};
			entry.PropertyId = result->getUInt64(1);
			entry.OwnerId = result->getUInt64(2);
			entry.OwnerId = GeneralUtils::SetBit(entry.OwnerId, OBJECT_BIT_CHARACTER);
			entry.OwnerId = GeneralUtils::SetBit(entry.OwnerId, OBJECT_BIT_PERSISTENT);
			entry.CloneId = result->getUInt(3);
			entry.Name = result->getString(4).c_str();
			entry.Description = result->getString(5).c_str();
			entry.IsModerated = result->getInt(6) != static_cast<int32_t>(PropertyPrivacyOption::Public) || result->getBoolean(7);
			entry.Reputation = static_cast<float>(result->getUInt64(8));
			entry.OwnerName = result->getString(9).c_str();
			entry.IsBestFriend = friendship == 2;
			entry.IsFriend = friendship >= 0;

			if (moderating && !entry.IsModerated) entry.Name = "[Awaiting approval] " + entry.Name;

			visit->second.offeredClones.insert(entry.CloneId);
			entries.push_back(entry);
		}

		delete result;
		delete lookup;
	}
	catch (sql::SQLException& e)
	{
		// Still answer below, with an empty page.
		Game::logger->Log("PropertyEntranceComponent", "Failed to list properties: %s\n", e.what());
	}

	Game::logger->Log("PropertyEntranceComponent", "%llu: %zu of %i properties from %i (sort %i, filter \"%s\")\n",
		entity->GetObjectID(), entries.size(), total, startIndex, sortMethod, filterText.c_str());

	GameMessages::SendPropertySelectQuery(
		m_Parent->GetObjectID(), startIndex, total, updateUi, sortMethod, entity->GetCharacter()->GetPropertyCloneID(), entries, entity->GetSystemAddress()
	);
}
