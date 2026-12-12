#define _USE_MATH_DEFINES
#include <cmath>
#include "KnockbackBehavior.h"
#include "BehaviorBranchContext.h"
#include "BehaviorContext.h"
#include "EntityManager.h"
#include "GameMessages.h"
#include "DestroyableComponent.h"

// Alpha KnockbackBehavior::cast (0x00a36270) has no BitStream argument: the client applies the push itself from the
// parameters, and nothing crosses the wire. Release read and wrote a "blocked" bit here.
void KnockbackBehavior::Handle(BehaviorContext* context, RakNet::BitStream* bitStream, BehaviorBranchContext branch)
{
}

void KnockbackBehavior::Calculate(BehaviorContext* context, RakNet::BitStream* bitStream, BehaviorBranchContext branch)
{
}

void KnockbackBehavior::Load()
{
	this->m_strength = GetInt("strength");
	this->m_angle = GetInt("angle");
	this->m_relative = GetBoolean("relative");
	this->m_time = GetInt("time_ms");
}
