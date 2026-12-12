#pragma once
#include "Behavior.h"

class SpeedBehavior final : public Behavior
{
public:

	/*
	 * Inherited
	 */
	explicit SpeedBehavior(const uint32_t behaviorId) : Behavior(behaviorId)
	{
	}

	void Handle(BehaviorContext* context, RakNet::BitStream* bitStream, BehaviorBranchContext branch) override;
    
	void Calculate(BehaviorContext* context, RakNet::BitStream* bitStream, BehaviorBranchContext branch) override;

	void UnCast(BehaviorContext* context, BehaviorBranchContext branch) override;

    void Timer(BehaviorContext* context, BehaviorBranchContext branch, LWOOBJID second) override;

    void End(BehaviorContext* context, BehaviorBranchContext branch, LWOOBJID second) override;

	void Load() override;

private:
	LWOOBJID GetSubject(BehaviorContext* context, const BehaviorBranchContext& branch) const;

	void Apply(LWOOBJID subject, float sign) const;

    float m_RunSpeed;

    bool m_AffectsCaster;

    std::string m_FxName;

	// Timed boosts cast from a throwaway context (ground powerups), keyed by (target, behavior): the generation of
	// the latest pickup, so only its timer removes the boost.
	static std::map<std::pair<LWOOBJID, uint32_t>, uint32_t> s_TimedBoosts;
};
