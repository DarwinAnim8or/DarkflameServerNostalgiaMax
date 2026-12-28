#pragma once
#include "Behavior.h"

class KnockbackBehavior final : public Behavior
{
public:
	/*
	 * Inherited
	 */

	float m_strength;
	float m_angle;
	bool m_relative;
	bool m_caster;
	bool m_ignoreSelf;

	explicit KnockbackBehavior(const uint32_t behaviorID) : Behavior(behaviorID)
	{
	}

	void Handle(BehaviorContext* context, RakNet::BitStream* bitStream, BehaviorBranchContext branch) override;

	void Calculate(BehaviorContext* context, RakNet::BitStream* bitStream, BehaviorBranchContext branch) override;

	void Load() override;

private:
	/**
	 * Moves the pushed enemy on the server the way the clients do on their own. Players move themselves.
	 */
	void Push(const BehaviorContext* context, const BehaviorBranchContext& branch) const;
};
