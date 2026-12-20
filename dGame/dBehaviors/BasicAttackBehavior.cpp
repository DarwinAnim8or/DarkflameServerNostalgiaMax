#include "BasicAttackBehavior.h"
#include "BehaviorBranchContext.h"
#include "Game.h"
#include "dLogger.h"
#include "EntityManager.h"
#include "DestroyableComponent.h"
#include "BehaviorContext.h"
#include "GeneralUtils.h"
#include "CDClientDatabase.h"
#include <map>
#include <set>
#include <sstream>

namespace {
	// Alpha Factions rows: factionList plus factionListFriendly. A friendly list (the player's, faction 1) names the
	// factions it is NOT hostile to; a hostile list names the ones it is. -1 means no faction and is never hostile.
	struct AlphaFaction { bool friendlyList = false; std::set<int32_t> list; bool found = false; };

	const AlphaFaction& GetAlphaFaction(int32_t faction) {
		static std::map<int32_t, AlphaFaction> cache;
		auto it = cache.find(faction);
		if (it != cache.end()) return it->second;

		AlphaFaction entry;
		auto result = CDClientDatabase::ExecuteQuery("SELECT factionList, factionListFriendly FROM Factions WHERE faction = " + std::to_string(faction));
		if (!result.eof()) {
			entry.found = true;
			entry.friendlyList = !result.fieldIsNull(1) && result.getIntField(1) != 0;
			if (!result.fieldIsNull(0)) {
				std::stringstream ss(result.getStringField(0));
				std::string token;
				while (std::getline(ss, token, ',')) {
					try { if (!token.empty()) entry.list.insert(std::stoi(token)); } catch (...) {}
				}
			}
		}
		result.finalize();
		return cache.emplace(faction, entry).first->second;
	}

	bool OneWayHostile(int32_t from, int32_t to) {
		if (from == -1 || to == -1 || from == to) return false;
		const auto& faction = GetAlphaFaction(from);
		if (!faction.found) return false;
		const bool listed = faction.list.count(to) != 0;
		return faction.friendlyList ? !listed : listed;
	}

	bool AlphaFactionsHostile(const DestroyableComponent* attacker, const DestroyableComponent* target) {
		const auto& a = attacker->GetFactionIDs();
		const auto& b = target->GetFactionIDs();
		if (b.empty()) return false; // no faction: neutral
		for (const auto fa : a) for (const auto fb : b) {
			if (OneWayHostile(fa, fb) || OneWayHostile(fb, fa)) return true;
		}
		return false;
	}
}

bool AlphaFactionsHostileTo(const DestroyableComponent* attacker, const DestroyableComponent* target) {
	return attacker != nullptr && target != nullptr && AlphaFactionsHostile(attacker, target);
}


void BasicAttackBehavior::Handle(BehaviorContext* context, RakNet::BitStream* bitStream, BehaviorBranchContext branch) {
	if (context->unmanaged) {
		auto* entity = EntityManager::Instance()->GetEntity(branch.target);

		auto* destroyableComponent = entity->GetComponent<DestroyableComponent>();
		if (destroyableComponent != nullptr) {
			PlayFx(u"onhit", entity->GetObjectID());
			destroyableComponent->Damage(this->m_maxDamage, context->originator);
		}

		this->m_onSuccess->Handle(context, bitStream, branch);

		return;
	}
	
	// Alpha BasicAttack (FUN_00a26320 -> 0x00a26580 -> 0x00a27110): align, u16 bit count, a "blocked" bit, a "can harm"
	// bit; if set, a u8 result flag (1 success, 2 armor, 3 immune) and that action's data. The client sends
	// no damage numbers: the server rolls the damage itself.
	bitStream->AlignReadToByteBoundary();

	uint16_t allocatedBits = 0;
	bitStream->Read(allocatedBits);
	if (allocatedBits == 0) return;

	const auto baseAddress = bitStream->GetReadOffset();

	bool blocked = false;
	bitStream->Read(blocked);
	if (blocked) { // blocked (HandleBlocking 0x00a26f10)
		if (this->m_onFailBlocked != nullptr) this->m_onFailBlocked->Handle(context, bitStream, branch);
		bitStream->SetReadOffset(baseAddress + allocatedBits);
		return;
	}

	bool canBeHarmed = false;
	bitStream->Read(canBeHarmed);
	if (!canBeHarmed) { // can't harm
		if (this->m_onFailImmune != nullptr) this->m_onFailImmune->Handle(context, bitStream, branch);
		bitStream->SetReadOffset(baseAddress + allocatedBits);
		return;
	}

	uint8_t result = 0;
	bitStream->Read(result);

	if (result == 1 || result == 2) {
		auto* entity = EntityManager::Instance()->GetEntity(branch.target);
		if (entity != nullptr) {
			auto* destroyableComponent = entity->GetComponent<DestroyableComponent>();

			// The client picks the target, so check it here: only enemies of the attacker, or smashables, take
			// damage. A wrong faction on the client (NPCs with no faction were sent as 0 "Generic Enemy") let
			// players kill quest NPCs.
			auto* attacker = EntityManager::Instance()->GetEntity(context->originator);
			auto* attackerDestroyable = attacker != nullptr ? attacker->GetComponent<DestroyableComponent>() : nullptr;
			const bool canHarm = destroyableComponent != nullptr &&
				(destroyableComponent->GetIsSmashable() || attackerDestroyable == nullptr ||
				 attackerDestroyable->IsEnemy(entity) || AlphaFactionsHostile(attackerDestroyable, destroyableComponent));

			if (canHarm) {
				const auto damage = this->m_maxDamage > this->m_minDamage
					? GeneralUtils::GenerateRandomNumber<uint32_t>(this->m_minDamage, this->m_maxDamage)
					: this->m_minDamage;
				PlayFx(u"onhit", entity->GetObjectID());
				destroyableComponent->Damage(damage, context->originator);
			}
		}
	}

	switch (result) {
	case 0:
		break;
	case 1:
		this->m_onSuccess->Handle(context, bitStream, branch);
		break;
	case 2:
		if (this->m_onFailArmor != nullptr) this->m_onFailArmor->Handle(context, bitStream, branch);
		break;
	case 3:
		if (this->m_onFailImmune != nullptr) this->m_onFailImmune->Handle(context, bitStream, branch);
		break;
	default:
		Game::logger->Log("BasicAttackBehavior", "Unknown result flag (%i)!\n", result);
		break;
	}

	bitStream->SetReadOffset(baseAddress + allocatedBits);
}

void BasicAttackBehavior::Calculate(BehaviorContext* context, RakNet::BitStream* bitStream, BehaviorBranchContext branch) {
	auto* self = EntityManager::Instance()->GetEntity(context->originator);
	if (self == nullptr) {
		Game::logger->Log("BasicAttackBehavior", "Invalid self entity (%llu)!\n", context->originator);
		return;
	}

	// Alpha layout (see Handle): align, u16 bit count, can-harm bit, u8 result flag, action data.
	bitStream->AlignWriteToByteBoundary();

	const auto allocatedAddress = bitStream->GetWriteOffset();
	bitStream->Write(uint16_t(0));
	const auto startAddress = bitStream->GetWriteOffset();

	bitStream->Write0(); // not blocked

	auto* entity = EntityManager::Instance()->GetEntity(branch.target);
	auto* destroyableComponent = entity != nullptr ? entity->GetComponent<DestroyableComponent>() : nullptr;

	if (destroyableComponent == nullptr) {
		bitStream->Write0(); // can't harm
		if (this->m_onFailImmune != nullptr) this->m_onFailImmune->Calculate(context, bitStream, branch);
	} else {
		bitStream->Write1();
		bitStream->Write<uint8_t>(1); // success

		const auto damage = this->m_maxDamage > this->m_minDamage
			? GeneralUtils::GenerateRandomNumber<uint32_t>(this->m_minDamage, this->m_maxDamage)
			: this->m_minDamage;
		PlayFx(u"onhit", entity->GetObjectID(), 1);
		destroyableComponent->Damage(damage, context->originator, false);
		context->ScheduleUpdate(branch.target);

		this->m_onSuccess->Calculate(context, bitStream, branch);
	}

	const auto endAddress = bitStream->GetWriteOffset();
	const uint16_t allocate = endAddress - startAddress;

	bitStream->SetWriteOffset(allocatedAddress);
	bitStream->Write(allocate);
	bitStream->SetWriteOffset(endAddress);
}

void BasicAttackBehavior::Load() {
	this->m_minDamage = GetInt("min damage");
	if (this->m_minDamage == 0) this->m_minDamage = 1;

	this->m_maxDamage = GetInt("max damage");
	if (this->m_maxDamage == 0) this->m_maxDamage = 1;

	this->m_onSuccess = GetAction("on_success");
	this->m_onFailArmor = GetAction("on_fail_armor");
	this->m_onFailImmune = GetAction("on_fail_immune");
	this->m_onFailBlocked = GetAction("on_fail_blocked");
}
