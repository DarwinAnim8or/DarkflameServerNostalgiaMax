#include "ExhibitModeration.h"

#include "CDClientManager.h"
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
#include "ZCompression.h"
#include "dZoneManager.h"
#include "tinyxml2.h"

#include <algorithm>
#include <cfloat>
#include <cstdlib>
#include <cstring>
#include <map>
#include <set>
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

	// A saved model as LXFML text. The client uploads it as sd0: "sd0" 01 FF, then chunks of [u32 size][zlib stream],
	// each at most 256 KiB inflated. Anything else is taken to be plain LXFML already.
	bool ReadLxfml(uint64_t ugcId, std::string& out) {
		std::string blob;
		try {
			auto* stmt = Database::CreatePreppedStmt("SELECT `lxfml` FROM `ugc` WHERE `id` = ? LIMIT 1;");
			stmt->setUInt64(1, ugcId);
			auto* res = stmt->executeQuery();
			if (res->next()) {
				auto* stream = res->getBlob(1);
				if (stream != nullptr) {
					std::stringstream data;
					data << stream->rdbuf();
					blob = data.str();
					delete stream;
				}
			}
			delete res;
			delete stmt;
		} catch (sql::SQLException& e) {
			Game::logger->Log("ExhibitModeration", "reading blueprint %llu failed: %s\n", ugcId, e.what());
			return false;
		}

		if (blob.compare(0, 3, "sd0") != 0) {
			out = blob;
			return !out.empty();
		}

		constexpr size_t maxSize = 16 * 1024 * 1024; // players send these: don't inflate without end
		std::vector<uint8_t> chunk(0x40000);
		out.clear();
		for (size_t at = 5; at + 4 <= blob.size();) {
			uint32_t size = 0;
			std::memcpy(&size, blob.data() + at, 4);
			at += 4;
			if (size > blob.size() - at) return false;
			int32_t error = 0;
			const auto inflated = ZCompression::Decompress(reinterpret_cast<const uint8_t*>(blob.data() + at), size, chunk.data(), static_cast<int32_t>(chunk.size()), error);
			if (inflated < 0 || out.size() + inflated > maxSize) return false;
			out.append(reinterpret_cast<const char*>(chunk.data()), inflated);
			at += size;
		}
		return !out.empty();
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
		ExhibitModeration::BroadcastModels(instance);
	}

	// A blueprint that passed review once (moderator, dashboard AI, or placed by a moderator) goes live on any
	// showcase without another review, until it is edited (OnBlueprintEdited) or a moderator clears it.
	bool IsApproved(uint64_t ugcId) {
		try {
			auto* stmt = Database::CreatePreppedStmt(
				"SELECT 1 FROM `exhibit_approved_blueprints` WHERE `blueprint_id` = ? "
				"UNION ALL SELECT 1 FROM `exhibit_models` WHERE `blueprint_id` = ? "
				"UNION ALL SELECT 1 FROM `exhibit_displayed` WHERE `blueprint_id` = ? LIMIT 1;");
			stmt->setUInt64(1, ugcId);
			stmt->setUInt64(2, ugcId);
			stmt->setUInt64(3, ugcId);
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

	// `exhibit_displayed` keeps every approved model a showcase has shown, so it keeps growing instead of holding only
	// the last placement. The client picks one of the models we send at random on each refresh.
	void AddDisplayed(const std::string& instance, uint64_t ugcId, uint32_t characterId) {
		if (ugcId == 0) return;
		try {
			auto* stmt = Database::CreatePreppedStmt(
				"INSERT INTO `exhibit_displayed`(`exhibit_instance`, `blueprint_id`, `character_id`, `placed_at`) VALUES (?,?,?,NOW()) "
				"ON DUPLICATE KEY UPDATE `character_id` = VALUES(`character_id`), `placed_at` = NOW()");
			stmt->setString(1, instance);
			stmt->setUInt64(2, ugcId);
			stmt->setInt(3, characterId);
			stmt->execute();
			delete stmt;
		} catch (sql::SQLException& e) {
			Game::logger->Log("ExhibitModeration", "storing displayed model failed: %s\n", e.what());
		}
	}

	// Adds the row's current model to the history if it isn't there (approved by something that doesn't write the
	// history). One statement, so it can't bring back a model that is being taken down at the same moment.
	void KeepCurrent(const std::string& instance) {
		UpdateRow(
			"INSERT IGNORE INTO `exhibit_displayed`(`exhibit_instance`, `blueprint_id`, `character_id`, `placed_at`) "
			"SELECT `exhibit_instance`, `blueprint_id`, `character_id`, `placed_at` FROM `exhibit_models` WHERE `exhibit_instance` = ? AND `blueprint_id` <> 0;", instance);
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

	// The approved blueprints (sorted) each instance in this world was last sent with. The client asks for the list
	// only when a pedestal loads and after its own placement (0x00c97820); its showcaseRefresh timer (0x00c94b60) just
	// picks again from the list it has. So Update() compares with the database and pushes changes made elsewhere: the
	// dashboard, another world.
	std::map<std::string, std::vector<uint64_t>> sent;

	// A model shown alone for a while, so a player sees what they just placed (or a moderator what they preview)
	// instead of a random pick. player: only for them, or LWOOBJID_EMPTY for everyone.
	struct Spotlit {
		std::string instance;
		LWOOBJID exhibit;
		uint64_t ugcId;
		LWOOBJID player;
		float left;
	};
	std::vector<Spotlit> spotlights;
	constexpr float SpotlightTime = 30.0f;

	std::vector<uint64_t> SortedIds(const ExhibitModeration::ModelList& models) {
		std::vector<uint64_t> ids;
		for (const auto& model : models) ids.push_back(model.first);
		std::sort(ids.begin(), ids.end());
		return ids;
	}

	// The client never shows a model on two pedestals of the same instance: each one picks from what the others don't
	// have (0x00c97960, with the registry at 0x0176ad8c). AG's BattyShowcase has a real, rotating pedestal and six
	// invisible ones in the bat cave, which used to take every model first and leave the real one empty. So the
	// invisible ones ("secondary") never get the model that is reserved for the real one ("main").
	bool ShowsModels(Entity* exhibit) {
		return exhibit->GetVarAsString(u"exhibit_include_models_mine") == "1" || exhibit->GetVarAsString(u"exhibit_include_models_public") == "1";
	}

	bool IsMain(Entity* exhibit) {
		return ShowsModels(exhibit) && exhibit->GetVarAsString(u"exhibit_accepts_dropped_models") == "1";
	}

	// The pedestals of the instance, the secondary ones first: they have to let go of a model before the main one can
	// pick it.
	struct Pedestals {
		std::vector<Entity*> secondary;
		std::vector<Entity*> others;
	};

	Pedestals PedestalsOf(const std::string& instance) {
		Pedestals pedestals;
		bool hasMain = false;
		for (auto* exhibit : EntityManager::Instance()->GetEntitiesByComponent(COMPONENT_TYPE_EXHIBIT)) {
			if (ExhibitModeration::InstanceOf(exhibit) != instance) continue;
			hasMain |= IsMain(exhibit);
			(ShowsModels(exhibit) && !IsMain(exhibit) ? pedestals.secondary : pedestals.others).push_back(exhibit);
		}
		if (!hasMain) {
			pedestals.others.insert(pedestals.others.end(), pedestals.secondary.begin(), pedestals.secondary.end());
			pedestals.secondary.clear();
		}
		return pedestals;
	}

	// The model only the main pedestal may show: the one in its spotlight, else the newest.
	uint64_t ReservedModel(const std::string& instance, LWOOBJID viewer, const ExhibitModeration::ModelList& models) {
		uint64_t reserved = models.empty() ? 0 : models.front().first;
		for (const auto& spot : spotlights) {
			if (spot.instance != instance) continue;
			if (viewer != LWOOBJID_EMPTY && spot.player == viewer) return spot.ugcId | SubkeyFlags; // their own goes first
			if (spot.player == LWOOBJID_EMPTY) reserved = spot.ugcId | SubkeyFlags;
		}
		return reserved;
	}

	void SendSecondary(Entity* exhibit, ExhibitModeration::ModelList models, uint64_t reserved, const SystemAddress& sysAddr, bool broadcast) {
		models.erase(std::remove_if(models.begin(), models.end(), [&](const auto& model) { return model.first == reserved; }), models.end());
		GameMessages::SendExhibitModelList(exhibit->GetObjectID(), models, sysAddr, broadcast, true);
	}

	// Sends every pedestal of the instance to one player, with their own pending model.
	void SendModelsTo(const std::string& instance, Entity* player) {
		ExhibitModeration::ModelList models;
		if (player == nullptr || !ExhibitModeration::LookupAll(instance, player, models)) return;
		const auto pedestals = PedestalsOf(instance);
		const auto reserved = ReservedModel(instance, player->GetObjectID(), models);
		for (auto* exhibit : pedestals.secondary) SendSecondary(exhibit, models, reserved, player->GetSystemAddress(), false);
		for (auto* exhibit : pedestals.others) GameMessages::SendExhibitModelList(exhibit->GetObjectID(), models, player->GetSystemAddress(), false);
	}

	// The IdolShowcase pedestal by the Battle Trench shows nothing until its level is left and entered again, i.e. until
	// it asks for its models a second time (why the first answer doesn't show is unknown). So send the list again each
	// time a player walks up to it. Every response respawns the shown model, hence once per approach only.
	const std::string ResendInstance = "IdolShowcase";
	constexpr float ResendInterval = 0.5f;
	constexpr float ResendEnter = 80.0f;
	constexpr float ResendLeave = 100.0f; // further, so standing on the edge doesn't keep respawning it
	std::set<std::pair<LWOOBJID, LWOOBJID>> nearPedestal; // player, pedestal
	float sinceNearCheck = 0;

	void ResendOnApproach(float deltaTime) {
		sinceNearCheck += deltaTime;
		if (sinceNearCheck < ResendInterval) return;
		sinceNearCheck = 0;

		std::set<std::pair<LWOOBJID, LWOOBJID>> stillNear;
		for (auto* exhibit : EntityManager::Instance()->GetEntitiesByComponent(COMPONENT_TYPE_EXHIBIT)) {
			if (ExhibitModeration::InstanceOf(exhibit) != ResendInstance) continue;
			for (auto* player : Player::GetAllPlayers()) {
				const auto key = std::make_pair(player->GetObjectID(), exhibit->GetObjectID());
				const bool wasNear = nearPedestal.count(key) != 0;
				const float range = wasNear ? ResendLeave : ResendEnter;
				if (NiPoint3::DistanceSquared(exhibit->GetPosition(), player->GetPosition()) > range * range) continue;
				stillNear.insert(key);

				ExhibitModeration::ModelList models;
				if (!wasNear && ExhibitModeration::ModelsFor(exhibit, player, models)) {
					GameMessages::SendExhibitModelList(exhibit->GetObjectID(), models, player->GetSystemAddress(), false);
				}
			}
		}
		nearPedestal.swap(stillNear);
	}

	// Ends spotlights that ran out: back to the full list.
	void UpdateSpotlights(float deltaTime) {
		std::vector<Spotlit> ended;
		for (auto it = spotlights.begin(); it != spotlights.end();) {
			it->left -= deltaTime;
			if (it->left > 0) { ++it; continue; }
			ended.push_back(*it);
			it = spotlights.erase(it);
		}
		for (const auto& spot : ended) {
			if (spot.player == LWOOBJID_EMPTY) ExhibitModeration::BroadcastModels(spot.instance);
			else SendModelsTo(spot.instance, EntityManager::Instance()->GetEntity(spot.player));
		}
	}

	// Pushes lists that changed in the database since this world last sent them.
	void PushChanges() {
		if (Player::GetAllPlayers().empty()) return;

		std::set<std::string> instances;
		for (auto* exhibit : EntityManager::Instance()->GetEntitiesByComponent(COMPONENT_TYPE_EXHIBIT)) {
			instances.insert(ExhibitModeration::InstanceOf(exhibit));
		}
		for (const auto& instance : instances) {
			// Everyone sees the model that was just placed here; the full list goes out when that ends.
			if (std::any_of(spotlights.begin(), spotlights.end(), [&](const Spotlit& s) { return s.instance == instance && s.player == LWOOBJID_EMPTY; })) continue;

			ExhibitModeration::ModelList models;
			const bool known = sent.find(instance) != sent.end();
			if (!ExhibitModeration::LookupAll(instance, nullptr, models)) { // never used, or a database error
				if (!known) sent[instance] = {};
				continue;
			}
			const auto ids = SortedIds(models);
			if (!known) sent[instance] = ids; // clients got this list when their pedestal loaded
			else if (sent[instance] != ids) ExhibitModeration::BroadcastModels(instance);
		}
	}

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
		// migrations/dlu/11_exhibit_displayed.sql
		auto* displayed = Database::CreatePreppedStmt(
			"CREATE TABLE IF NOT EXISTS `exhibit_displayed` ("
			"`exhibit_instance` VARCHAR(64) NOT NULL,"
			"`blueprint_id` BIGINT UNSIGNED NOT NULL,"
			"`character_id` INT NOT NULL DEFAULT 0,"
			"`placed_at` TIMESTAMP NOT NULL DEFAULT CURRENT_TIMESTAMP,"
			"PRIMARY KEY (`exhibit_instance`, `blueprint_id`))");
		displayed->execute();
		delete displayed;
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
			AddDisplayed(instance, ugcId, characterId);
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
	if (!spotlights.empty()) UpdateSpotlights(deltaTime);
	ResendOnApproach(deltaTime);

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
			AddDisplayed(it->instance, it->ugcId, CharacterIdOf(player));
			// Still showing it to the player who just placed it: everyone gets to see it alone now, instead of the
			// broadcast putting the player back on a random pick.
			LWOOBJID shownOn = LWOOBJID_EMPTY;
			for (const auto& s : spotlights) {
				if (s.instance == it->instance && s.player == it->player && s.ugcId == it->ugcId) shownOn = s.exhibit;
			}
			BroadcastApproved(it->instance);
			if (shownOn != LWOOBJID_EMPTY) Spotlight(EntityManager::Instance()->GetEntity(shownOn), it->ugcId, nullptr);
			if (player != nullptr) Tell(player->GetSystemAddress(), "Your model passed review. Everyone can see it on the showcase now.");
		} else if (found && pending == 0) {
			Game::logger->Log("ExhibitModeration", "blueprint %llu on %s was not approved\n", it->ugcId, it->instance.c_str());
			if (player != nullptr) {
				Tell(player->GetSystemAddress(), "Your model didn't pass review, so it won't be shown on the showcase.");
				// Take it off the pedestal for them: they were the only one seeing it.
				spotlights.erase(std::remove_if(spotlights.begin(), spotlights.end(), [&](const Spotlit& s) { return s.instance == it->instance && s.player == it->player; }), spotlights.end());
				SendModelsTo(it->instance, player);
			}
		}
		// Otherwise someone else placed a newer model there, or the row was cleared: nothing to report.
		it = waiting.erase(it);
	}

	PushChanges();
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

void ExhibitModeration::BroadcastModels(const std::string& instance) {
	// Every pedestal of the instance, not just one: see PedestalsOf.
	if (FindExhibit(instance) == nullptr) return; // other worlds notice the change in their own Update()
	ModelList models;
	if (!LookupAll(instance, nullptr, models)) return;
	sent[instance] = SortedIds(models);
	spotlights.erase(std::remove_if(spotlights.begin(), spotlights.end(), [&](const Spotlit& s) { return s.instance == instance; }), spotlights.end());
	const auto pedestals = PedestalsOf(instance);
	const auto reserved = ReservedModel(instance, LWOOBJID_EMPTY, models);
	for (auto* exhibit : pedestals.secondary) SendSecondary(exhibit, models, reserved, UNASSIGNED_SYSTEM_ADDRESS, true);
	for (auto* exhibit : pedestals.others) GameMessages::SendExhibitModelList(exhibit->GetObjectID(), models, UNASSIGNED_SYSTEM_ADDRESS, true);

	// That list has no pending model in it; the player who is waiting for theirs keeps seeing it.
	if (RowBlueprint(instance, "pending_blueprint_id") == 0) return;
	const auto pendingCharacter = RowBlueprint(instance, "pending_character_id");
	for (auto* player : Player::GetAllPlayers()) {
		if (pendingCharacter != 0 && CharacterIdOf(player) == pendingCharacter) SendModelsTo(instance, player);
	}
}

void ExhibitModeration::Spotlight(Entity* exhibit, uint64_t ugcId, Entity* onlyFor) {
	if (exhibit == nullptr || ugcId == 0) return;
	const auto exhibitId = exhibit->GetObjectID();
	const auto playerId = onlyFor != nullptr ? onlyFor->GetObjectID() : LWOOBJID_EMPTY;
	spotlights.erase(std::remove_if(spotlights.begin(), spotlights.end(), [&](const Spotlit& s) {
		return s.exhibit == exhibitId && (playerId == LWOOBJID_EMPTY || s.player == playerId);
	}), spotlights.end());
	spotlights.push_back({ InstanceOf(exhibit), exhibitId, ugcId, playerId, SpotlightTime });

	// Make the instance's secondary pedestals let go of it, or this one couldn't show it.
	const auto instance = InstanceOf(exhibit);
	const auto& sysAddr = onlyFor != nullptr ? onlyFor->GetSystemAddress() : UNASSIGNED_SYSTEM_ADDRESS;
	ModelList all;
	const auto pedestals = PedestalsOf(instance);
	if (!pedestals.secondary.empty() && LookupAll(instance, onlyFor, all)) {
		for (auto* other : pedestals.secondary) {
			if (other != exhibit) SendSecondary(other, all, ugcId | SubkeyFlags, sysAddr, onlyFor == nullptr);
		}
	}

	const ModelList models{ { ugcId | SubkeyFlags, ModelName(ugcId) } };
	if (onlyFor != nullptr) GameMessages::SendExhibitModelList(exhibitId, models, onlyFor->GetSystemAddress(), false);
	else GameMessages::SendExhibitModelList(exhibitId, models, UNASSIGNED_SYSTEM_ADDRESS, true);
}

bool ExhibitModeration::HasRequiredBricks(Entity* exhibit, uint64_t ugcId) {
	if (exhibit == nullptr) return false;
	const auto list = exhibit->GetVarAsString(u"exhibit_must_use_brick_lots");
	if (list.empty()) return true;

	// Models name bricks by LEGO design ID, the level by LOT.
	auto* brickTable = CDClientManager::Instance()->GetTable<CDBrickIDTableTable>("BrickIDTable");
	std::map<int, int> required;
	for (const auto& entry : GeneralUtils::SplitString(list, ':')) {
		const auto parts = GeneralUtils::SplitString(entry, '-');
		int32_t lot = 0;
		int32_t count = 1;
		if (parts.empty() || !GeneralUtils::TryParse(parts[0], lot)) continue;
		if (parts.size() > 1 && !GeneralUtils::TryParse(parts[1], count)) count = 1;

		const auto bricks = brickTable->Query([lot](const CDBrickIDTable& brick) { return brick.NDObjectID == lot; });
		if (bricks.empty()) {
			Game::logger->Log("ExhibitModeration", "%s asks for LOT %i, which is no brick\n", InstanceOf(exhibit).c_str(), lot);
			return false;
		}
		required[bricks[0].LEGOBrickID] += count;
	}

	std::string lxfml;
	tinyxml2::XMLDocument doc;
	if (!ReadLxfml(ugcId, lxfml) || doc.Parse(lxfml.c_str(), lxfml.size()) != tinyxml2::XML_SUCCESS) {
		Game::logger->Log("ExhibitModeration", "blueprint %llu can't be read, so its bricks can't be checked\n", ugcId);
		return false;
	}

	std::map<int, int> used;
	std::string usedText;
	const auto* root = doc.FirstChildElement("LXFML");
	const auto* bricks = root != nullptr ? root->FirstChildElement("Bricks") : nullptr;
	for (const auto* brick = bricks != nullptr ? bricks->FirstChildElement("Brick") : nullptr; brick != nullptr; brick = brick->NextSiblingElement("Brick")) {
		const int design = brick->IntAttribute("designID");
		++used[design];
		usedText += " " + std::to_string(design);
	}

	const bool matches = used == required;
	Game::logger->Log("ExhibitModeration", "blueprint %llu %s the bricks of %s (%s); design IDs used:%s\n",
		ugcId, matches ? "has" : "does not have", InstanceOf(exhibit).c_str(), list.c_str(), usedText.substr(0, 200).c_str());
	return matches;
}

bool ExhibitModeration::ModelsFor(Entity* exhibit, Entity* viewer, ModelList& models) {
	models.clear();
	if (exhibit == nullptr) return false;
	const Spotlit* spot = nullptr;
	for (const auto& s : spotlights) {
		if (s.exhibit != exhibit->GetObjectID()) continue;
		if (viewer != nullptr && s.player == viewer->GetObjectID()) { spot = &s; break; } // their own goes first
		if (s.player == LWOOBJID_EMPTY) spot = &s;
	}
	if (spot == nullptr) return LookupAll(InstanceOf(exhibit), viewer, models);
	models.emplace_back(spot->ugcId | SubkeyFlags, ModelName(spot->ugcId));
	return true;
}

bool ExhibitModeration::LookupAll(const std::string& instance, Entity* viewer, ModelList& models) {
	EnsureTable();
	models.clear();

	int limit = std::atoi(Game::config->GetValue("exhibit_max_models").c_str());
	if (limit <= 0) limit = 20;

	uint64_t approved = 0, pending = 0;
	uint32_t pendingCharacter = 0;
	bool found = false;
	ModelList history; // plain blueprint ids here; the subkey flags are added at the end
	try {
		auto* stmt = Database::CreatePreppedStmt(
			"SELECT `blueprint_id`, `pending_blueprint_id`, `pending_character_id` FROM `exhibit_models` WHERE `exhibit_instance` = ? LIMIT 1;");
		stmt->setString(1, instance);
		auto* res = stmt->executeQuery();
		if (res->next()) {
			found = true;
			approved = res->getUInt64(1);
			pending = res->getUInt64(2);
			pendingCharacter = res->getUInt(3);
		}
		delete res;
		delete stmt;

		// Newest first, so the limit drops the oldest. The row's current model is always included.
		auto* displayed = Database::CreatePreppedStmt(
			"SELECT d.`blueprint_id`, COALESCE(u.`filename`, '') FROM `exhibit_displayed` d LEFT JOIN `ugc` u ON u.`id` = d.`blueprint_id` "
			"WHERE d.`exhibit_instance` = ? ORDER BY d.`placed_at` DESC, d.`blueprint_id` DESC LIMIT ?;");
		displayed->setString(1, instance);
		displayed->setInt(2, limit);
		auto* rows = displayed->executeQuery();
		while (rows->next()) {
			found = true;
			history.emplace_back(rows->getUInt64(1), Wtf8ToUtf16(rows->getString(2)));
		}
		delete rows;
		delete displayed;
	} catch (sql::SQLException& e) {
		Game::logger->Log("ExhibitModeration", "LookupAll failed: %s\n", e.what());
		return false;
	}
	if (!found) return false;

	const auto listed = [&](uint64_t id) {
		return std::any_of(history.begin(), history.end(), [&](const ModelList::value_type& model) { return model.first == id; });
	};
	if (approved != 0 && !listed(approved)) {
		KeepCurrent(instance); // or it would be gone once the next model is approved
		history.emplace(history.begin(), approved, ModelName(approved));
		if (static_cast<int>(history.size()) > limit) history.pop_back();
	}
	// The placer sees their own waiting model among the approved ones.
	if (pending != 0 && viewer != nullptr && CharacterIdOf(viewer) == pendingCharacter && !listed(pending)) history.emplace_back(pending, ModelName(pending));

	models = std::move(history);
	for (auto& model : models) model.first |= SubkeyFlags;
	return true;
}

void ExhibitModeration::SendModelsFor(Entity* exhibit, Entity* viewer, const SystemAddress& sysAddr) {
	ModelList models;
	if (!ModelsFor(exhibit, viewer, models)) return;
	const auto instance = InstanceOf(exhibit);
	const auto secondary = PedestalsOf(instance).secondary;
	const bool spotlit = std::any_of(spotlights.begin(), spotlights.end(), [&](const Spotlit& s) { return s.exhibit == exhibit->GetObjectID(); });
	if (!spotlit && std::find(secondary.begin(), secondary.end(), exhibit) != secondary.end()) {
		const auto viewerId = viewer != nullptr ? viewer->GetObjectID() : LWOOBJID_EMPTY;
		SendSecondary(exhibit, models, ReservedModel(instance, viewerId, models), sysAddr, false);
	} else {
		GameMessages::SendExhibitModelList(exhibit->GetObjectID(), models, sysAddr, false);
	}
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
		// After exhibit_models, or KeepCurrent in another world could put it back from there.
		auto* displayed = Database::CreatePreppedStmt("DELETE FROM `exhibit_displayed` WHERE `blueprint_id` = ?;");
		displayed->setUInt64(1, ugcId);
		displayed->execute();
		delete displayed;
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
		// History entries just come down; the pedestal keeps its other models.
		std::vector<std::string> shrunk;
		auto* inHistory = Database::CreatePreppedStmt("SELECT `exhibit_instance` FROM `exhibit_displayed` WHERE `blueprint_id` = ?;");
		inHistory->setUInt64(1, ugcId);
		auto* historyRows = inHistory->executeQuery();
		while (historyRows->next()) shrunk.push_back(historyRows->getString(1).c_str());
		delete historyRows;
		delete inHistory;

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

		// After exhibit_models, or KeepCurrent in another world could put it back from there.
		auto* dropHistory = Database::CreatePreppedStmt("DELETE FROM `exhibit_displayed` WHERE `blueprint_id` = ?;");
		dropHistory->setUInt64(1, ugcId);
		dropHistory->execute();
		delete dropHistory;

		// The dashboard skips a blueprint it already has a verdict for; the new version needs a fresh one.
		auto* forget = Database::CreatePreppedStmt("UPDATE `exhibit_models` SET `ai_checked_blueprint` = 0 WHERE `ai_checked_blueprint` = ?;");
		forget->setUInt64(1, ugcId);
		const int stale = forget->executeUpdate();
		delete forget;

		for (const auto& instance : requeued) {
			Game::logger->Log("ExhibitModeration", "blueprint %llu was edited; %s needs review again\n", ugcId, instance.c_str());
			BroadcastApproved(instance); // others now see the pedestal without it
			waiting.erase(std::remove_if(waiting.begin(), waiting.end(), [&](const Waiting& w) { return w.instance == instance; }), waiting.end());
			waiting.push_back({ instance, ugcId, editor != nullptr ? editor->GetObjectID() : LWOOBJID_EMPTY, 0 });
		}
		for (const auto& instance : shrunk) {
			if (std::find(requeued.begin(), requeued.end(), instance) == requeued.end()) BroadcastApproved(instance);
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
			Spotlight(exhibit, subkey & ~SubkeyFlags, moderator);
			Tell(sysAddr, "Showing the pending model on " + instance + " to you only, for 30 seconds.");
		}
		return;
	}

	int changed = -1;
	std::string done;
	if (action == "approve") {
		const auto pendingId = RowBlueprint(instance, "pending_blueprint_id");
		SetApproved(pendingId, true);
		AddDisplayed(instance, pendingId, static_cast<uint32_t>(RowBlueprint(instance, "pending_character_id")));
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
		// Taken down by a moderator: every model on it has to pass review again before it can go back up.
		SetApproved(RowBlueprint(instance, "blueprint_id"), false);
		UpdateRow("DELETE FROM `exhibit_approved_blueprints` WHERE `blueprint_id` IN (SELECT `blueprint_id` FROM `exhibit_displayed` WHERE `exhibit_instance` = ?);", instance);
		changed = UpdateRow(
			"UPDATE `exhibit_models` SET `blueprint_id` = 0, `character_id` = 0, `pending_blueprint_id` = 0, `pending_character_id` = 0, `pending_at` = NULL "
			"WHERE `exhibit_instance` = ?;", instance);
		// After exhibit_models, or KeepCurrent in another world could put the current one back from there.
		const int wiped = UpdateRow("DELETE FROM `exhibit_displayed` WHERE `exhibit_instance` = ?;", instance);
		if (wiped < 0) changed = -1;
		else if (changed == 0) changed = wiped; // only older models were left on it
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
