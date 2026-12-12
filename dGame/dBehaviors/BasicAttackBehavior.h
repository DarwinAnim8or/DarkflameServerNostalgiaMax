#pragma once
#include "Behavior.h"

class DestroyableComponent;

// Alpha Factions table hostility (factionList / factionListFriendly), on top of DestroyableComponent::IsEnemy.
bool AlphaFactionsHostileTo(const DestroyableComponent* attacker, const DestroyableComponent* target);

class BasicAttackBehavior final : public Behavior
{
public:
	uint32_t m_minDamage;

	uint32_t m_maxDamage;

	Behavior* m_onSuccess;

	Behavior* m_onFailArmor = nullptr;

	Behavior* m_onFailImmune = nullptr;

	Behavior* m_onFailBlocked = nullptr;
	
	explicit BasicAttackBehavior(const uint32_t behaviorId) : Behavior(behaviorId)
	{
	}

	void Handle(BehaviorContext* context, RakNet::BitStream* bitStream, BehaviorBranchContext branch) override;

	void Calculate(BehaviorContext* context, RakNet::BitStream* bitStream, BehaviorBranchContext branch) override;
	
	void Load() override;
};
