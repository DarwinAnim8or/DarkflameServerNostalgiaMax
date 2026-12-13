#include "ExhibitModeration.h"

#include "Character.h"
#include "ChatPackets.h"
#include "Database.h"
#include "dConfig.h"
#include "dLogger.h"
#include "Entity.h"
#include "EntityManager.h"
#include "ExhibitComponent.h"
#include "Game.h"
#include "GameMessages.h"
#include "GeneralUtils.h"
#include "Player.h"
#include "dZoneManager.h"

#include <algorithm>
#include <cfloat>
#include <cstdlib>
#include <sstream>
#include <thread>

#include "../thirdparty/cpp-httplib/httplib.h"

// Tells NexusDashboard-Alpha to run its AI reviews (showcase models, pet and character names) now instead of at
// their next 30 s poll. Off unless dashboard_review_token is set (it must match the dashboard's SHOWCASE_REVIEW_TOKEN).
// Runs on its own thread with short timeouts so a slow or stopped dashboard never holds up the world; a missed
// request is caught by the poll.
void ExhibitModeration::RequestDashboardReview() {
	const auto token = Game::config->GetValue("dashboard_review_token");
	if (token.empty()) return;

	auto host = Game::config->GetValue("dashboard_review_host");
	if (host.empty()) host = "127.0.0.1";
	int port = std::atoi(Game::config->GetValue("dashboard_review_port").c_str());
	if (port <= 0) port = 8000;

	std::thread([host, port, token]() {
		httplib::Client client(host, port);
		client.set_connection_timeout(2);
		client.set_read_timeout(5);
		client.set_write_timeout(2);
		client.Post("/showcases/review-now", httplib::Headers{ { "X-Review-Token", token } }, std::string(), "text/plain");
	}).detach();
}

namespace {
	constexpr uint64_t SubkeyFlags = (1ULL << 32) | (1ULL << 60); // OBJECT_BIT_PERSISTENT | OBJECT_BIT_CHARACTER

	// `ugc.filename` is stored WTF8 (UTF-8 compatible); decode back to UTF-16 for the wire.
	std::u16string Wtf8ToUtf16(const std::string& name) {
		std::u16string out;
		for (size_t i = 0; i < name.size();) {
			const unsigned char c = static_cast<unsigned char>(name[i]);
			if (c < 0x80) { out.push_back(c); i += 1; }
			else if ((c & 0xE0) == 0xC0 && i + 1 < name.size()) { out.push_back(((c & 0x1F) << 6) | (name[i + 1] & 0x3F)); i += 2; }
			else if ((c & 0xF0) == 0xE0 && i + 2 < name.size()) { out.push_back(((c & 0x0F) << 12) | ((name[i + 1] & 0x3F) << 6) | (name[i + 2] & 0x3F)); i += 3; }
			else { out.push_back(c); i += 1; }
		}
		return out;
	}

	uint32_t CharacterIdOf(Entity* entity) {
		return entity != nullptr && entity->GetCharacter() != nullptr ? entity->GetCharacter()->GetID() : 0;
	}

	std::string NameOf(Entity* entity) {
		return entity != nullptr && entity->GetCharacter() != nullptr ? entity->GetCharacter()->GetName() : "?";
	}

	std::u16string ModelName(uint64_t ugcId) {
		try {
			auto* stmt = Database::CreatePreppedStmt("SELECT `filename` FROM `ugc` WHERE `id` = ? LIMIT 1;");
			stmt->setUInt64(1, ugcId);
			auto* res = stmt->executeQuery();
			std::u16string name = res->next() ? Wtf8ToUtf16(res->getString(1)) : u"";
			delete res;
			delete stmt;
			return name;
		} catch (sql::SQLException& e) {
			Game::logger->Log("ExhibitModeration", "ugc name lookup failed: %s\n", e.what());
			return u"";
		}
	}

	void Tell(const SystemAddress& sysAddr, const std::string& message) {
		ChatPackets::SendSystemMessage(sysAddr, GeneralUtils::ASCIIToUTF16(message));
	}

	// Runs an UPDATE on one exhibit row; returns the number of rows changed (-1 on error).
	int UpdateRow(const std::string& sql, const std::string& instance) {
		try {
			auto* stmt = Database::CreatePreppedStmt(sql);
			stmt->setString(1, instance);
			const int changed = stmt->executeUpdate();
			delete stmt;
			return changed;
		} catch (sql::SQLException& e) {
			Game::logger->Log("ExhibitModeration", "update failed: %s\n", e.what());
			return -1;
		}
	}

	Entity* FindExhibit(const std::string& instance) {
		for (auto* exhibit : EntityManager::Instance()->GetEntitiesByComponent(COMPONENT_TYPE_EXHIBIT)) {
			if (ExhibitModeration::InstanceOf(exhibit) == instance) return exhibit;
		}
		return nullptr;
	}

	Entity* NearestExhibit(Entity* to) {
		Entity* best = nullptr;
		float bestDistance = FLT_MAX;
		for (auto* exhibit : EntityManager::Instance()->GetEntitiesByComponent(COMPONENT_TYPE_EXHIBIT)) {
			const float distance = NiPoint3::DistanceSquared(exhibit->GetPosition(), to->GetPosition());
			if (distance < bestDistance) {
				bestDistance = distance;
				best = exhibit;
			}
		}
		return best;
	}

	// Re-sends the approved model (or "empty") to everyone in this world.
	void BroadcastApproved(const std::string& instance) {
		auto* exhibit = FindExhibit(instance);
		if (exhibit == nullptr) return; // other worlds pick it up on their next showcaseRefresh query
		uint64_t subkey = 0;
		std::u16string name;
		if (!ExhibitModeration::Lookup(instance, nullptr, false, subkey, name)) return;
		GameMessages::SendExhibitModelQueryResponse(exhibit->GetObjectID(), subkey, name, UNASSIGNED_SYSTEM_ADDRESS, true);
	}

	// A blueprint that passed review once (moderator, dashboard AI, or placed by a moderator) goes live on any
	// showcase without another review, until it is edited (OnBlueprintEdited) or a moderator clears it.
	bool IsApproved(uint64_t ugcId) {
		try {
			auto* stmt = Database::CreatePreppedStmt(
				"SELECT 1 FROM `exhibit_approved_blueprints` WHERE `blueprint_id` = ? "
				"UNION ALL SELECT 1 FROM `exhibit_models` WHERE `blueprint_id` = ? LIMIT 1;");
			stmt->setUInt64(1, ugcId);
			stmt->setUInt64(2, ugcId);
			auto* res = stmt->executeQuery();
			const bool approved = res->next();
			delete res;
			delete stmt;
			return approved;
		} catch (sql::SQLException& e) {
			Game::logger->Log("ExhibitModeration", "approval check failed: %s\n", e.what());
			return false;
		}
	}

	void SetApproved(uint64_t ugcId, bool approved) {
		if (ugcId == 0) return;
		try {
			auto* stmt = Database::CreatePreppedStmt(approved
				? "INSERT IGNORE INTO `exhibit_approved_blueprints`(`blueprint_id`) VALUES (?);"
				: "DELETE FROM `exhibit_approved_blueprints` WHERE `blueprint_id` = ?;");
			stmt->setUInt64(1, ugcId);
			stmt->execute();
			delete stmt;
		} catch (sql::SQLException& e) {
			Game::logger->Log("ExhibitModeration", "storing approval failed: %s\n", e.what());
		}
	}

	// One blueprint column of one exhibit row (0 if none).
	uint64_t RowBlueprint(const std::string& instance, const char* column) {
		uint64_t id = 0;
		try {
			auto* stmt = Database::CreatePreppedStmt(std::string("SELECT `") + column + "` FROM `exhibit_models` WHERE `exhibit_instance` = ? LIMIT 1;");
			stmt->setString(1, instance);
			auto* res = stmt->executeQuery();
			if (res->next()) id = res->getUInt64(1);
			delete res;
			delete stmt;
		} catch (sql::SQLException& e) {
			Game::logger->Log("ExhibitModeration", "row read failed: %s\n", e.what());
		}
		return id;
	}

	// Placements made in this world that wait for review. The dashboard decides them in the database only, so
	// Update() watches these rows and shows the outcome here.
	struct Waiting {
		std::string instance;
		uint64_t ugcId;
		LWOOBJID player;
		float age;
	};
	std::vector<Waiting> waiting;
	float sinceCheck = 0;
	constexpr float CheckInterval = 3.0f;
	constexpr float GiveUpAfter = 30.0f * 60.0f; // a moderator may still decide it later; the pedestal refresh shows that

	void NotifyModerators(const std::string& message) {
		for (auto* player : Player::GetAllPlayers()) {
			if (player->GetGMLevel() >= ExhibitModeration::ModeratorLevel) Tell(player->GetSystemAddress(), message);
		}
	}

	void ListPending(const SystemAddress& sysAddr) {
		try {
			auto* stmt = Database::CreatePreppedStmt(
				"SELECT m.`exhibit_instance`, m.`pending_blueprint_id`, COALESCE(c.`name`, '?'), m.`pending_at` "
				"FROM `exhibit_models` m LEFT JOIN `charinfo` c ON c.`id` = m.`pending_character_id` "
				"WHERE m.`pending_blueprint_id` <> 0 ORDER BY m.`pending_at` LIMIT 20;");
			auto* res = stmt->executeQuery();
			int count = 0;
			while (res->next()) {
				std::stringstream line;
				line << res->getString(1) << ": blueprint " << res->getUInt64(2) << " by " << res->getString(3) << " at " << res->getString(4);
				Tell(sysAddr, line.str());
				++count;
			}
			delete res;
			delete stmt;
			Tell(sysAddr, count == 0 ? "No showcase models are waiting for approval." : "Use /exhibit preview|approve|reject <instance>.");
		} catch (sql::SQLException& e) {
			Game::logger->Log("ExhibitModeration", "pending list failed: %s\n", e.what());
			Tell(sysAddr, "Could not read the showcase queue; see the world log.");
		}
	}
}

void ExhibitModeration::EnsureTable() {
	static bool done = false;
	if (done) return;
	try {
		auto* ensure = Database::CreatePreppedStmt(
			"CREATE TABLE IF NOT EXISTS `exhibit_models` ("
			"`exhibit_instance` VARCHAR(64) NOT NULL PRIMARY KEY,"
			"`blueprint_id` BIGINT UNSIGNED NOT NULL,"
			"`character_id` INT NOT NULL DEFAULT 0,"
			"`placed_at` TIMESTAMP NOT NULL DEFAULT CURRENT_TIMESTAMP,"
			"`pending_blueprint_id` BIGINT UNSIGNED NOT NULL DEFAULT 0,"
			"`pending_character_id` INT NOT NULL DEFAULT 0,"
			"`pending_at` TIMESTAMP NULL DEFAULT NULL,"
			// written by NexusDashboard-Alpha's AI pre-screen (migrations/dlu/8_exhibit_ai_review.sql)
			"`ai_checked_blueprint` BIGINT UNSIGNED NOT NULL DEFAULT 0,"
			"`ai_verdict` VARCHAR(16) NULL DEFAULT NULL,"
			"`ai_reason` TEXT NULL,"
			"`ai_checked_at` TIMESTAMP NULL DEFAULT NULL)");
		ensure->execute();
		delete ensure;
		// migrations/dlu/10_exhibit_approved_blueprints.sql
		auto* approved = Database::CreatePreppedStmt(
			"CREATE TABLE IF NOT EXISTS `exhibit_approved_blueprints` ("
			"`blueprint_id` BIGINT UNSIGNED NOT NULL PRIMARY KEY,"
			"`approved_at` TIMESTAMP NOT NULL DEFAULT CURRENT_TIMESTAMP)");
		approved->execute();
		delete approved;
		done = true;
	} catch (sql::SQLException& e) {
		Game::logger->Log("ExhibitModeration", "EnsureTable failed: %s\n", e.what());
	}
}

std::string ExhibitModeration::InstanceOf(Entity* exhibit) {
	if (exhibit == nullptr) return "";
	auto name = exhibit->GetVarAsString(u"exhibit_instance_name");
	if (!name.empty()) return name;
	const auto* zone = dZoneManager::Instance()->GetZone();
	const auto mapId = zone != nullptr ? zone->GetZoneID().GetMapID() : 0;
	return "zone" + std::to_string(mapId) + "_" + std::to_string(exhibit->GetObjectID());
}

bool ExhibitModeration::Enabled() {
	return Game::config->GetValue("exhibit_moderation") != "0";
}

bool ExhibitModeration::Place(const std::string& instance, uint64_t ugcId, Entity* player) {
	EnsureTable();
	const uint32_t characterId = CharacterIdOf(player);
	const bool moderator = player != nullptr && player->GetGMLevel() >= ModeratorLevel;
	const bool live = !Enabled() || moderator || IsApproved(ugcId);
	if (live && Enabled()) SetApproved(ugcId, true);

	try {
		if (live) {
			auto* stmt = Database::CreatePreppedStmt(
				"INSERT INTO `exhibit_models`(`exhibit_instance`, `blueprint_id`, `character_id`, `placed_at`) VALUES (?,?,?,NOW()) "
				"ON DUPLICATE KEY UPDATE `blueprint_id` = VALUES(`blueprint_id`), `character_id` = VALUES(`character_id`), `placed_at` = NOW(), "
				"`pending_blueprint_id` = 0, `pending_character_id` = 0, `pending_at` = NULL");
			stmt->setString(1, instance);
			stmt->setUInt64(2, ugcId);
			stmt->setInt(3, characterId);
			stmt->execute();
			delete stmt;
			waiting.erase(std::remove_if(waiting.begin(), waiting.end(), [&](const Waiting& w) { return w.instance == instance; }), waiting.end());
		} else {
			auto* stmt = Database::CreatePreppedStmt(
				"INSERT INTO `exhibit_models`(`exhibit_instance`, `blueprint_id`, `character_id`, `pending_blueprint_id`, `pending_character_id`, `pending_at`) "
				"VALUES (?,0,0,?,?,NOW()) "
				"ON DUPLICATE KEY UPDATE `pending_blueprint_id` = VALUES(`pending_blueprint_id`), `pending_character_id` = VALUES(`pending_character_id`), `pending_at` = NOW()");
			stmt->setString(1, instance);
			stmt->setUInt64(2, ugcId);
			stmt->setInt(3, characterId);
			stmt->execute();
			delete stmt;

			Game::logger->Log("ExhibitModeration", "%s queued blueprint %llu for %s\n", NameOf(player).c_str(), ugcId, instance.c_str());
			waiting.erase(std::remove_if(waiting.begin(), waiting.end(), [&](const Waiting& w) { return w.instance == instance; }), waiting.end());
			waiting.push_back({ instance, ugcId, player != nullptr ? player->GetObjectID() : LWOOBJID_EMPTY, 0 });
			RequestDashboardReview();
			NotifyModerators("[Showcase] " + NameOf(player) + " submitted a model for " + instance + ". /exhibit preview|approve|reject " + instance);
		}
	} catch (sql::SQLException& e) {
		Game::logger->Log("ExhibitModeration", "Place failed: %s\n", e.what());
	}
	return live;
}

void ExhibitModeration::Update(float deltaTime) {
	if (waiting.empty()) return;
	sinceCheck += deltaTime;
	if (sinceCheck < CheckInterval) return;
	const float elapsed = sinceCheck;
	sinceCheck = 0;

	for (auto it = waiting.begin(); it != waiting.end();) {
		it->age += elapsed;
		uint64_t approved = 0, pending = 0;
		bool found = false;
		try {
			auto* stmt = Database::CreatePreppedStmt("SELECT `blueprint_id`, `pending_blueprint_id` FROM `exhibit_models` WHERE `exhibit_instance` = ? LIMIT 1;");
			stmt->setString(1, it->instance);
			auto* res = stmt->executeQuery();
			if (res->next()) {
				found = true;
				approved = res->getUInt64(1);
				pending = res->getUInt64(2);
			}
			delete res;
			delete stmt;
		} catch (sql::SQLException& e) {
			Game::logger->Log("ExhibitModeration", "review check failed: %s\n", e.what());
			++it;
			continue; // try again next time
		}

		if (found && pending == it->ugcId) {
			if (it->age >= GiveUpAfter) it = waiting.erase(it);
			else ++it;
			continue;
		}

		auto* player = EntityManager::Instance()->GetEntity(it->player);
		if (found && approved == it->ugcId) {
			Game::logger->Log("ExhibitModeration", "blueprint %llu on %s was approved\n", it->ugcId, it->instance.c_str());
			SetApproved(it->ugcId, true);
			BroadcastApproved(it->instance);
			if (player != nullptr) Tell(player->GetSystemAddress(), "Your model passed review. Everyone can see it on the showcase now.");
		} else if (found && pending == 0) {
			Game::logger->Log("ExhibitModeration", "blueprint %llu on %s was not approved\n", it->ugcId, it->instance.c_str());
			if (player != nullptr) {
				Tell(player->GetSystemAddress(), "Your model didn't pass review, so it won't be shown on the showcase.");
				// Take it off the pedestal for them: they were the only one seeing it.
				auto* exhibit = FindExhibit(it->instance);
				uint64_t subkey = 0;
				std::u16string name;
				if (exhibit != nullptr && ExhibitModeration::Lookup(it->instance, player, false, subkey, name)) {
					GameMessages::SendExhibitModelQueryResponse(exhibit->GetObjectID(), subkey, name, player->GetSystemAddress(), false);
				}
			}
		}
		// Otherwise someone else placed a newer model there, or the row was cleared: nothing to report.
		it = waiting.erase(it);
	}
}

bool ExhibitModeration::Lookup(const std::string& instance, Entity* viewer, bool pendingOnly, uint64_t& subkey, std::u16string& name) {
	EnsureTable();
	subkey = 0;
	name.clear();

	uint64_t approved = 0, pending = 0;
	uint32_t pendingCharacter = 0;
	try {
		auto* stmt = Database::CreatePreppedStmt(
			"SELECT `blueprint_id`, `pending_blueprint_id`, `pending_character_id` FROM `exhibit_models` WHERE `exhibit_instance` = ? LIMIT 1;");
		stmt->setString(1, instance);
		auto* res = stmt->executeQuery();
		const bool found = res->next();
		if (found) {
			approved = res->getUInt64(1);
			pending = res->getUInt64(2);
			pendingCharacter = res->getUInt(3);
		}
		delete res;
		delete stmt;
		if (!found) return false;
	} catch (sql::SQLException& e) {
		Game::logger->Log("ExhibitModeration", "Lookup failed: %s\n", e.what());
		return false;
	}

	const bool ownPending = pending != 0 && viewer != nullptr && CharacterIdOf(viewer) == pendingCharacter;
	const uint64_t shown = pendingOnly ? pending : (ownPending ? pending : approved);
	if (shown == 0) return true;

	subkey = shown | SubkeyFlags;
	name = ModelName(shown);
	return true;
}

void ExhibitModeration::OnBlueprintDeleted(uint64_t ugcId) {
	EnsureTable();
	try {
		auto* approved = Database::CreatePreppedStmt("UPDATE `exhibit_models` SET `blueprint_id` = 0, `character_id` = 0 WHERE `blueprint_id` = ?;");
		approved->setUInt64(1, ugcId);
		approved->execute();
		delete approved;
		auto* pending = Database::CreatePreppedStmt("UPDATE `exhibit_models` SET `pending_blueprint_id` = 0, `pending_character_id` = 0, `pending_at` = NULL WHERE `pending_blueprint_id` = ?;");
		pending->setUInt64(1, ugcId);
		pending->execute();
		delete pending;
	} catch (sql::SQLException& e) {
		Game::logger->Log("ExhibitModeration", "OnBlueprintDeleted failed: %s\n", e.what());
	}
}

void ExhibitModeration::OnBlueprintEdited(uint64_t ugcId, Entity* editor) {
	EnsureTable();
	SetApproved(ugcId, false);
	try {
		// Showcases showing the old version: take it down and queue the new one, unless another model already
		// waits there (then it just comes down).
		std::vector<std::string> requeued;
		auto* find = Database::CreatePreppedStmt("SELECT `exhibit_instance` FROM `exhibit_models` WHERE `blueprint_id` = ? AND `pending_blueprint_id` = 0;");
		find->setUInt64(1, ugcId);
		auto* res = find->executeQuery();
		while (res->next()) requeued.push_back(res->getString(1).c_str());
		delete res;
		delete find;

		auto* requeue = Database::CreatePreppedStmt(
			"UPDATE `exhibit_models` SET `pending_blueprint_id` = `blueprint_id`, `pending_character_id` = `character_id`, `pending_at` = NOW(), "
			"`blueprint_id` = 0, `character_id` = 0 WHERE `blueprint_id` = ? AND `pending_blueprint_id` = 0;");
		requeue->setUInt64(1, ugcId);
		requeue->execute();
		delete requeue;

		auto* takeDown = Database::CreatePreppedStmt("UPDATE `exhibit_models` SET `blueprint_id` = 0, `character_id` = 0 WHERE `blueprint_id` = ?;");
		takeDown->setUInt64(1, ugcId);
		takeDown->execute();
		delete takeDown;

		// The dashboard skips a blueprint it already has a verdict for; the new version needs a fresh one.
		auto* forget = Database::CreatePreppedStmt("UPDATE `exhibit_models` SET `ai_checked_blueprint` = 0 WHERE `ai_checked_blueprint` = ?;");
		forget->setUInt64(1, ugcId);
		const int stale = forget->executeUpdate();
		delete forget;

		for (const auto& instance : requeued) {
			Game::logger->Log("ExhibitModeration", "blueprint %llu was edited; %s needs review again\n", ugcId, instance.c_str());
			BroadcastApproved(instance); // others now see the pedestal empty
			waiting.erase(std::remove_if(waiting.begin(), waiting.end(), [&](const Waiting& w) { return w.instance == instance; }), waiting.end());
			waiting.push_back({ instance, ugcId, editor != nullptr ? editor->GetObjectID() : LWOOBJID_EMPTY, 0 });
		}
		if (!requeued.empty() || stale > 0) RequestDashboardReview();
		if (!requeued.empty() && editor != nullptr) {
			Tell(editor->GetSystemAddress(), "You changed a model that is on a showcase, so it is being reviewed again. Other players will see it once it passes.");
		}
	} catch (sql::SQLException& e) {
		Game::logger->Log("ExhibitModeration", "OnBlueprintEdited failed: %s\n", e.what());
	}
}

void ExhibitModeration::HandleCommand(Entity* moderator, const std::vector<std::string>& args, const SystemAddress& sysAddr) {
	EnsureTable();
	const std::string action = args.empty() ? "pending" : args[0];

	if (action == "pending") {
		ListPending(sysAddr);
		return;
	}

	std::string instance;
	if (args.size() >= 2) {
		instance = args[1];
	} else {
		auto* nearest = NearestExhibit(moderator);
		if (nearest == nullptr) {
			Tell(sysAddr, "No showcase in this world; give the instance name (see /exhibit pending).");
			return;
		}
		instance = InstanceOf(nearest);
	}

	const std::string who = NameOf(moderator);

	if (action == "preview") {
		auto* exhibit = FindExhibit(instance);
		uint64_t subkey = 0;
		std::u16string name;
		if (exhibit == nullptr) {
			Tell(sysAddr, instance + " is not in this world; go there to preview it.");
		} else if (!Lookup(instance, moderator, true, subkey, name) || subkey == 0) {
			Tell(sysAddr, "Nothing is waiting for approval on " + instance + ".");
		} else {
			GameMessages::SendExhibitModelQueryResponse(exhibit->GetObjectID(), subkey, name, sysAddr, false);
			Tell(sysAddr, "Showing the pending model on " + instance + " to you only; it reverts on the next refresh.");
		}
		return;
	}

	int changed = -1;
	std::string done;
	if (action == "approve") {
		SetApproved(RowBlueprint(instance, "pending_blueprint_id"), true);
		changed = UpdateRow(
			"UPDATE `exhibit_models` SET `blueprint_id` = `pending_blueprint_id`, `character_id` = `pending_character_id`, `placed_at` = NOW(), "
			"`pending_blueprint_id` = 0, `pending_character_id` = 0, `pending_at` = NULL WHERE `exhibit_instance` = ? AND `pending_blueprint_id` <> 0;", instance);
		done = "Approved the pending model on " + instance + ".";
	} else if (action == "reject") {
		changed = UpdateRow(
			"UPDATE `exhibit_models` SET `pending_blueprint_id` = 0, `pending_character_id` = 0, `pending_at` = NULL "
			"WHERE `exhibit_instance` = ? AND `pending_blueprint_id` <> 0;", instance);
		done = "Rejected the pending model on " + instance + ".";
	} else if (action == "clear") {
		// Taken down by a moderator: it has to pass review again before it can go back up.
		SetApproved(RowBlueprint(instance, "blueprint_id"), false);
		changed = UpdateRow(
			"UPDATE `exhibit_models` SET `blueprint_id` = 0, `character_id` = 0, `pending_blueprint_id` = 0, `pending_character_id` = 0, `pending_at` = NULL "
			"WHERE `exhibit_instance` = ?;", instance);
		done = "Cleared " + instance + ".";
	} else {
		Tell(sysAddr, "Usage: /exhibit [pending | preview | approve | reject | clear] [instance]. Without an instance: the nearest showcase.");
		return;
	}

	if (changed < 0) {
		Tell(sysAddr, "Database error; see the world log.");
		return;
	}
	if (changed == 0) {
		Tell(sysAddr, action == "clear" ? instance + " has never had a model." : "Nothing is waiting for approval on " + instance + ".");
		return;
	}

	Game::logger->Log("ExhibitModeration", "%s: %s %s\n", who.c_str(), action.c_str(), instance.c_str());
	BroadcastApproved(instance);
	Tell(sysAddr, done);
}
