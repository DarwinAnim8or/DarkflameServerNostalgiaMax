#include "NameModeration.h"

#include "Database.h"
#include "dConfig.h"
#include "dLogger.h"
#include "Entity.h"
#include "ExhibitModeration.h"
#include "Game.h"
#include "GeneralUtils.h"
#include "PetComponent.h"

#include <algorithm>
#include <cctype>
#include <vector>

namespace {
	struct WatchedPet {
		LWOOBJID petDatabaseId;
		LWOOBJID owner;
		float age;
	};
	std::vector<WatchedPet> watched;
	float sinceCheck = 0;
	constexpr float CheckInterval = 3.0f;
	constexpr float GiveUpAfter = 30.0f * 60.0f; // a moderator may decide later; the pet picks it up when next summoned

	// Lower case, letter swaps undone, separators dropped: "B.4-d W0rd" -> "badword".
	std::string Fold(const std::string& text) {
		std::string out;
		for (const unsigned char c : text) {
			char folded = static_cast<char>(std::tolower(c));
			switch (folded) {
			case '0': folded = 'o'; break;
			case '1': case '!': case '|': folded = 'i'; break;
			case '3': folded = 'e'; break;
			case '4': case '@': folded = 'a'; break;
			case '5': case '$': folded = 's'; break;
			case '7': folded = 't'; break;
			default: break;
			}
			if (std::isalnum(static_cast<unsigned char>(folded))) out.push_back(folded);
		}
		return out;
	}

	std::string Lower(const std::string& text) {
		std::string out = text;
		std::transform(out.begin(), out.end(), out.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
		return out;
	}
}

bool NameModeration::Enabled() {
	return Game::config->GetValue("name_moderation") != "0";
}

bool NameModeration::SkipsReview(Entity* player) {
	return !Enabled() || (player != nullptr && player->GetGMLevel() >= ExhibitModeration::ModeratorLevel);
}

bool NameModeration::IsBlocked(const std::string& name) {
	const auto list = Game::config->GetValue("name_blocklist");
	if (list.empty()) return false;

	const auto lower = Lower(name);
	const auto folded = Fold(name);
	for (auto word : GeneralUtils::SplitString(list, ',')) {
		word.erase(0, word.find_first_not_of(" \t"));
		word.erase(word.find_last_not_of(" \t\r\n") + 1);
		if (word.empty()) continue;
		const auto lowerWord = Lower(word);
		const auto foldedWord = Fold(word);
		if (lower.find(lowerWord) != std::string::npos) return true;
		if (!foldedWord.empty() && folded.find(foldedWord) != std::string::npos) return true;
	}
	return false;
}

void NameModeration::WatchPet(LWOOBJID petDatabaseId, LWOOBJID owner) {
	watched.erase(std::remove_if(watched.begin(), watched.end(), [&](const WatchedPet& w) { return w.petDatabaseId == petDatabaseId; }), watched.end());
	watched.push_back({ petDatabaseId, owner, 0 });
}

void NameModeration::Update(float deltaTime) {
	if (watched.empty()) return;
	sinceCheck += deltaTime;
	if (sinceCheck < CheckInterval) return;
	const float elapsed = sinceCheck;
	sinceCheck = 0;

	for (auto it = watched.begin(); it != watched.end();) {
		it->age += elapsed;
		int approved = -1;
		std::string name;
		try {
			auto* stmt = Database::CreatePreppedStmt("SELECT `pet_name`, `approved` FROM `pet_names` WHERE `id` = ? LIMIT 1;");
			stmt->setUInt64(1, it->petDatabaseId);
			auto* res = stmt->executeQuery();
			if (res->next()) {
				name = res->getString(1).c_str();
				approved = res->getInt(2);
			}
			delete res;
			delete stmt;
		} catch (sql::SQLException& e) {
			Game::logger->Log("NameModeration", "pet name check failed: %s\n", e.what());
			++it;
			continue; // try again next time
		}

		if (approved == 1) {
			if (it->age >= GiveUpAfter) it = watched.erase(it);
			else ++it;
			continue;
		}

		// 2 approved, 0 rejected; no row means it was deleted (e.g. the pet was released): nothing to show.
		if (approved >= 0) {
			Game::logger->Log("NameModeration", "pet %llu name \"%s\" was %s\n", it->petDatabaseId, name.c_str(), approved == 2 ? "approved" : "rejected");
			PetComponent::OnNameModerated(it->owner, it->petDatabaseId, approved == 2, name);
		}
		it = watched.erase(it);
	}
}
