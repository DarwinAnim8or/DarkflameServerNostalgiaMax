#include "ExhibitVotes.h"

#include "CDClientDatabase.h"
#include "Character.h"
#include "ChatPackets.h"
#include "Database.h"
#include "dLogger.h"
#include "Entity.h"
#include "ExhibitModeration.h"
#include "Game.h"
#include "GameMessages.h"
#include "GeneralUtils.h"
#include "MissionComponent.h"
#include "Player.h"
#include "User.h"
#include "tinyxml2.h"

#include <algorithm>
#include <cmath>
#include <ctime>
#include <set>

namespace {
	// ExhibitVoteResponse codes (client table 0x015832a8). 1 = database failure, 4 and 5 = missing modifiers.
	constexpr int32_t VoteOk = 0;
	constexpr int32_t VoteDatabaseFailure = 1;
	constexpr int32_t VoteNoVotesLeft = 2;
	constexpr int32_t VoteNeedsModeration = 3;
	constexpr int32_t VoteNoOwner = 6;

	constexpr float MaxVoteDistance = 150.0f; // the client has its own, tighter check
	constexpr float DeliverInterval = 5.0f;

	struct VoteConfig {
		int32_t votesPerDay = 3;
		uint32_t perVoteCast = 1;
		uint32_t perVoteReceived = 2;
	};

	const VoteConfig& Config() {
		static VoteConfig config;
		static bool loaded = false;
		if (loaded) return config;
		loaded = true;
		auto result = CDClientDatabase::ExecuteQuery("SELECT character_votes_per_day, reputationPerVoteCast, reputationPerVoteReceived FROM WorldConfig LIMIT 1;");
		if (!result.eof()) {
			config.votesPerDay = std::max(0, result.getIntField(0, config.votesPerDay));
			config.perVoteCast = static_cast<uint32_t>(std::max(0L, std::lround(result.getFloatField(1, 1.0))));
			config.perVoteReceived = static_cast<uint32_t>(std::max(0L, std::lround(result.getFloatField(2, 2.0))));
		}
		result.finalize();
		return config;
	}

	uint32_t Today() {
		return static_cast<uint32_t>(std::time(nullptr) / 86400);
	}

	// migrations/dlu/14_exhibit_votes.sql. Votes stay when their model is deleted: removing them would give the voters
	// their votes of that day back.
	void EnsureTables() {
		static bool done = false;
		if (done) return;
		try {
			auto* votes = Database::CreatePreppedStmt(
				"CREATE TABLE IF NOT EXISTS `exhibit_votes` ("
				"`blueprint_id` BIGINT UNSIGNED NOT NULL,"
				"`account_id` INT NOT NULL,"
				"`character_id` BIGINT NOT NULL,"
				"`vote_day` INT UNSIGNED NOT NULL,"
				"PRIMARY KEY (`blueprint_id`, `account_id`),"
				"KEY `account_day` (`account_id`, `vote_day`))");
			votes->execute();
			delete votes;
			auto* reputation = Database::CreatePreppedStmt(
				"CREATE TABLE IF NOT EXISTS `character_reputation` ("
				"`character_id` BIGINT NOT NULL PRIMARY KEY,"
				"`reputation` BIGINT UNSIGNED NOT NULL DEFAULT 0,"
				"`pending` INT UNSIGNED NOT NULL DEFAULT 0,"
				"`seeded` BOOLEAN NOT NULL DEFAULT FALSE)");
			reputation->execute();
			delete reputation;
			done = true;
		} catch (sql::SQLException& e) {
			Game::logger->Log("ExhibitVotes", "EnsureTables failed: %s\n", e.what());
		}
	}

	void AddReputation(uint32_t characterId, uint32_t amount, uint32_t pending) {
		if (characterId == 0 || amount == 0) return;
		EnsureTables();
		try {
			auto* stmt = Database::CreatePreppedStmt(
				"INSERT INTO `character_reputation`(`character_id`, `reputation`, `pending`) VALUES (?, ?, ?) "
				"ON DUPLICATE KEY UPDATE `reputation` = `reputation` + VALUES(`reputation`), `pending` = `pending` + VALUES(`pending`);");
			stmt->setUInt(1, characterId);
			stmt->setUInt(2, amount);
			stmt->setUInt(3, pending);
			stmt->execute();
			delete stmt;
		} catch (sql::SQLException& e) {
			Game::logger->Log("ExhibitVotes", "adding %u reputation to character %u failed: %s\n", amount, characterId, e.what());
		}
	}

	void ProgressRanks(Entity* player, uint32_t amount) {
		auto* missionComponent = player != nullptr ? player->GetComponent<MissionComponent>() : nullptr;
		if (missionComponent == nullptr || amount == 0) return;
		missionComponent->Progress(MissionTaskType::MISSION_TASK_TYPE_EARN_REPUTATION, 0, 0LL, "", static_cast<int32_t>(amount));
	}

	void Tell(Entity* player, const std::string& message) {
		ChatPackets::SendSystemMessage(player->GetSystemAddress(), GeneralUtils::ASCIIToUTF16(message));
	}

	// Takes the pending amount off the row. False if it changed in the meantime: try again next time.
	bool ClaimPending(uint32_t characterId, uint32_t amount) {
		auto* stmt = Database::CreatePreppedStmt("UPDATE `character_reputation` SET `pending` = `pending` - ? WHERE `character_id` = ? AND `pending` >= ?;");
		stmt->setUInt(1, amount);
		stmt->setUInt(2, characterId);
		stmt->setUInt(3, amount);
		const bool claimed = stmt->executeUpdate() == 1;
		delete stmt;
		return claimed;
	}

	std::set<LWOOBJID> seenBefore; // players already here at the previous check, so their client is done loading
	float sinceDelivery = 0;

	void DeliverPending() {
		const auto& players = Player::GetAllPlayers();
		std::set<LWOOBJID> seenNow;
		std::map<uint32_t, Entity*> ready;
		for (auto* player : players) {
			if (player == nullptr || player->GetCharacter() == nullptr) continue;
			seenNow.insert(player->GetObjectID());
			if (seenBefore.count(player->GetObjectID()) != 0) ready[player->GetCharacter()->GetID()] = player;
		}
		seenBefore.swap(seenNow);
		if (ready.empty()) return;

		EnsureTables();
		std::vector<std::pair<uint32_t, uint32_t>> earned;
		try {
			auto* stmt = Database::CreatePreppedStmt("SELECT `character_id`, `pending` FROM `character_reputation` WHERE `pending` > 0;");
			auto* res = stmt->executeQuery();
			while (res->next()) {
				if (ready.count(res->getUInt(1)) != 0) earned.emplace_back(res->getUInt(1), res->getUInt(2));
			}
			delete res;
			delete stmt;

			for (const auto& entry : earned) {
				if (!ClaimPending(entry.first, entry.second)) continue;
				auto* player = ready[entry.first];
				ProgressRanks(player, entry.second);
				ExhibitVotes::SendTotal(player);
				Tell(player, "Players voted for your models! You earned " + std::to_string(entry.second) + " reputation.");
			}
		} catch (sql::SQLException& e) {
			Game::logger->Log("ExhibitVotes", "handing out reputation failed: %s\n", e.what());
		}
	}
}

std::map<uint64_t, ExhibitVotes::ModelInfo> ExhibitVotes::InfoFor(const std::vector<uint64_t>& ugcIds) {
	std::map<uint64_t, ModelInfo> infos;
	if (ugcIds.empty()) return infos;
	EnsureTables();

	std::string marks = "?";
	for (size_t i = 1; i < ugcIds.size(); ++i) marks += ",?";
	try {
		auto* stmt = Database::CreatePreppedStmt(
			"SELECT u.`id`, u.`account_id`, u.`character_id`, COALESCE(c.`name`, ''), "
			"(SELECT COUNT(*) FROM `exhibit_votes` v WHERE v.`blueprint_id` = u.`id`) "
			"FROM `ugc` u LEFT JOIN `charinfo` c ON c.`id` = u.`character_id` WHERE u.`id` IN (" + marks + ");");
		for (size_t i = 0; i < ugcIds.size(); ++i) stmt->setUInt64(static_cast<unsigned int>(i + 1), ugcIds[i]);
		auto* res = stmt->executeQuery();
		while (res->next()) {
			auto& info = infos[res->getUInt64(1)];
			info.ownerAccount = res->getUInt(2);
			info.ownerCharacter = res->getUInt(3);
			info.ownerName = res->getString(4).c_str();
			info.votes = res->getUInt(5);
		}
		delete res;
		delete stmt;
	} catch (sql::SQLException& e) {
		Game::logger->Log("ExhibitVotes", "InfoFor failed: %s\n", e.what());
	}
	return infos;
}

bool ExhibitVotes::VotingAllowed(Entity* exhibit) {
	return exhibit != nullptr && exhibit->GetVarAsString(u"exhibit_voting_allowed") == "1";
}

int32_t ExhibitVotes::VotesLeft(uint32_t accountId) {
	EnsureTables();
	int32_t left = 0;
	try {
		auto* stmt = Database::CreatePreppedStmt("SELECT COUNT(*) FROM `exhibit_votes` WHERE `account_id` = ? AND `vote_day` = ?;");
		stmt->setUInt(1, accountId);
		stmt->setUInt(2, Today());
		auto* res = stmt->executeQuery();
		if (res->next()) left = std::max(0, Config().votesPerDay - res->getInt(1));
		delete res;
		delete stmt;
	} catch (sql::SQLException& e) {
		Game::logger->Log("ExhibitVotes", "VotesLeft failed: %s\n", e.what());
	}
	return left;
}

void ExhibitVotes::HandleVote(Entity* voter, Entity* exhibit, uint64_t ugcId) {
	if (voter == nullptr || voter->GetCharacter() == nullptr || voter->GetParentUser() == nullptr || exhibit == nullptr) return;

	// The client only votes on pedestals that allow it, from nearby.
	if (!VotingAllowed(exhibit) || NiPoint3::DistanceSquared(voter->GetPosition(), exhibit->GetPosition()) > MaxVoteDistance * MaxVoteDistance) {
		Game::logger->Log("ExhibitVotes", "ignored a vote by %llu on exhibit %llu (voting off here, or too far away)\n", voter->GetObjectID(), exhibit->GetObjectID());
		return;
	}

	const auto& sysAddr = voter->GetSystemAddress();
	const auto accountId = voter->GetParentUser()->GetAccountID();
	const auto characterId = voter->GetCharacter()->GetID();
	const auto respond = [&](int32_t code, uint32_t votes, uint64_t ownerReputation, int32_t spent) {
		GameMessages::SendExhibitVoteResponse(exhibit->GetObjectID(), code, votes, ownerReputation, voter->GetObjectID(), spent, sysAddr);
	};

	// Only models that everyone can see here, not one that still waits for review.
	ExhibitModeration::ModelList models;
	ExhibitModeration::LookupAll(ExhibitModeration::InstanceOf(exhibit), nullptr, models);
	const bool shown = std::any_of(models.begin(), models.end(), [&](const ExhibitModeration::ModelList::value_type& model) {
		return ToUgcId(model.first) == ugcId;
	});
	if (!shown) return respond(VoteNeedsModeration, 0, 0, 0);

	const auto infos = InfoFor({ ugcId });
	const auto it = infos.find(ugcId);
	if (it == infos.end() || it->second.ownerName.empty()) return respond(VoteNoOwner, 0, 0, 0);
	const auto& info = it->second;
	if (info.ownerAccount == accountId) return Tell(voter, "You can't vote on your own models.");

	const auto left = VotesLeft(accountId);
	if (left <= 0) return respond(VoteNoVotesLeft, info.votes, 0, 0);

	try {
		auto* stmt = Database::CreatePreppedStmt("INSERT IGNORE INTO `exhibit_votes`(`blueprint_id`, `account_id`, `character_id`, `vote_day`) VALUES (?, ?, ?, ?);");
		stmt->setUInt64(1, ugcId);
		stmt->setUInt(2, accountId);
		stmt->setUInt(3, characterId);
		stmt->setUInt(4, Today());
		const bool stored = stmt->executeUpdate() == 1;
		delete stmt;
		if (!stored) return Tell(voter, "You already voted for this model.");
	} catch (sql::SQLException& e) {
		Game::logger->Log("ExhibitVotes", "storing a vote failed: %s\n", e.what());
		return respond(VoteDatabaseFailure, 0, 0, 0);
	}
	Game::logger->Log("ExhibitVotes", "character %u voted for blueprint %llu of character %u\n", characterId, ugcId, info.ownerCharacter);

	// The owner's ranks are progressed by Update(), wherever they are.
	AddReputation(info.ownerCharacter, Config().perVoteReceived, Config().perVoteReceived);
	AddReputation(characterId, Config().perVoteCast, 0);

	// The client fills in the votes left from its own counter, so that goes first.
	GameMessages::SendAdjustVotesLeft(voter->GetObjectID(), -1, sysAddr);
	respond(VoteOk, info.votes + 1, TotalOf(info.ownerCharacter), 1);

	ProgressRanks(voter, Config().perVoteCast);
	SendTotal(voter);

	// The voting window shows the vote count from the model list, so send the voter this model again.
	ExhibitModeration::Spotlight(exhibit, ugcId, voter);
}

void ExhibitVotes::AddTotal(uint32_t characterId, uint32_t amount) {
	AddReputation(characterId, amount, 0);
}

void ExhibitVotes::SendTotal(Entity* player) {
	if (player == nullptr || player->GetCharacter() == nullptr) return;
	GameMessages::SendUpdateReputation(player->GetObjectID(), TotalOf(player->GetCharacter()->GetID()), player->GetSystemAddress());
}

uint64_t ExhibitVotes::TotalOf(uint32_t characterId) {
	EnsureTables();
	uint64_t total = 0;
	try {
		auto* stmt = Database::CreatePreppedStmt("SELECT `reputation` FROM `character_reputation` WHERE `character_id` = ? LIMIT 1;");
		stmt->setUInt(1, characterId);
		auto* res = stmt->executeQuery();
		if (res->next()) total = res->getUInt64(1);
		delete res;
		delete stmt;
	} catch (sql::SQLException& e) {
		Game::logger->Log("ExhibitVotes", "TotalOf failed: %s\n", e.what());
	}
	return total;
}

void ExhibitVotes::SeedTotal(uint32_t characterId, const std::string& xmlData) {
	EnsureTables();
	try {
		auto* check = Database::CreatePreppedStmt("SELECT `seeded` FROM `character_reputation` WHERE `character_id` = ? LIMIT 1;");
		check->setUInt(1, characterId);
		auto* res = check->executeQuery();
		const bool seeded = res->next() && res->getBoolean(1);
		delete res;
		delete check;
		if (seeded) return;

		uint32_t total = 0;
		tinyxml2::XMLDocument doc;
		if (doc.Parse(xmlData.c_str(), xmlData.size()) != tinyxml2::XML_SUCCESS) return;
		auto* obj = doc.FirstChildElement("obj");
		auto* missions = obj != nullptr ? obj->FirstChildElement("mis") : nullptr;
		auto* completed = missions != nullptr ? missions->FirstChildElement("done") : nullptr;
		if (completed != nullptr) {
			std::map<int, uint32_t> rewards;
			auto result = CDClientDatabase::ExecuteQuery("SELECT id, CAST(reward_reputation AS INTEGER) FROM Missions WHERE CAST(reward_reputation AS INTEGER) > 0;");
			while (!result.eof()) {
				rewards[result.getIntField(0)] = static_cast<uint32_t>(result.getIntField(1));
				result.nextRow();
			}
			result.finalize();
			for (auto* mission = completed->FirstChildElement("m"); mission != nullptr; mission = mission->NextSiblingElement("m")) {
				const auto reward = rewards.find(mission->IntAttribute("id"));
				if (reward != rewards.end()) total += reward->second;
			}
		}

		// The row may exist already, from votes received before this login. `seeded` is set last: it is read above it.
		auto* stmt = Database::CreatePreppedStmt(
			"INSERT INTO `character_reputation`(`character_id`, `reputation`, `seeded`) VALUES (?, ?, 1) "
			"ON DUPLICATE KEY UPDATE `reputation` = `reputation` + IF(`seeded`, 0, VALUES(`reputation`)), `seeded` = 1;");
		stmt->setUInt(1, characterId);
		stmt->setUInt(2, total);
		stmt->execute();
		delete stmt;
	} catch (sql::SQLException& e) {
		Game::logger->Log("ExhibitVotes", "SeedTotal failed: %s\n", e.what());
	}
}

void ExhibitVotes::OnCharacterDeleted(uint32_t characterId) {
	EnsureTables();
	try {
		auto* stmt = Database::CreatePreppedStmt("DELETE FROM `character_reputation` WHERE `character_id` = ?;");
		stmt->setUInt(1, characterId);
		stmt->execute();
		delete stmt;
	} catch (sql::SQLException& e) {
		Game::logger->Log("ExhibitVotes", "OnCharacterDeleted failed: %s\n", e.what());
	}
}

void ExhibitVotes::Update(float deltaTime) {
	sinceDelivery += deltaTime;
	if (sinceDelivery < DeliverInterval) return;
	sinceDelivery = 0;

	// A new day: everyone has all their votes again. The client caps its counter at the daily number.
	static uint32_t day = Today();
	if (day != Today()) {
		day = Today();
		for (auto* player : Player::GetAllPlayers()) {
			GameMessages::SendAdjustVotesLeft(player->GetObjectID(), Config().votesPerDay, player->GetSystemAddress());
		}
	}

	DeliverPending();
}
