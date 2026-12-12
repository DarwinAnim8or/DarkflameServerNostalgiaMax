#pragma once
#include "Behavior.h"

/**
 * Alpha template 49 (ModifyImaginationBehavior, Cast 0x00a419f0): adds "amount" imagination to the caster (negative
 * amounts spend it, e.g. the charge-up weapons). Release reused id 49 for RemoveBuff. Reads and writes no bits.
 */
class ModifyImaginationBehavior final : public Behavior
{
public:
	int32_t m_amount;

	explicit ModifyImaginationBehavior(const uint32_t behaviorId) : Behavior(behaviorId)
	{
	}

	void Handle(BehaviorContext* context, RakNet::BitStream* bitStream, BehaviorBranchContext branch) override;

	void Calculate(BehaviorContext* context, RakNet::BitStream* bitStream, BehaviorBranchContext branch) override;

	void Load() override;
};
