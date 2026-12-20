#include "SwitchBehavior.h"
#include "BehaviorBranchContext.h"
#include "EntityManager.h"
#include "dLogger.h"
#include "DestroyableComponent.h"
#include "BehaviorContext.h"
#include "BuffComponent.h"
#include "BasicAttackBehavior.h"

namespace {
	bool IsEnemyOf(const LWOOBJID originator, const LWOOBJID target) {
		auto* self = EntityManager::Instance()->GetEntity(originator);
		auto* other = EntityManager::Instance()->GetEntity(target);
		if (self == nullptr || other == nullptr) return false;
		auto* destroyable = self->GetComponent<DestroyableComponent>();
		if (destroyable == nullptr) return false;
		// Same test BasicAttack uses: IsEnemy alone misses mobs the alpha Factions table makes hostile, so the
		// flintlock bullet's "isEnemyFaction" switch (behavior 216) never reached its damage.
		return destroyable->IsEnemy(other) || AlphaFactionsHostileTo(destroyable, other->GetComponent<DestroyableComponent>());
	}
}

// Alpha SwitchBehavior::cast (0x00a39bd0) checks one condition, in this order:
//   distance set (> -1)    -> 1 bit: the client's within-distance result
//   imagination >= 1       -> 1 bit: the client's "has enough imagination" result
//   isEnemyFaction         -> no bit: both sides evaluate IsEnemy(originator, target)
//   none of these          -> no bit and no child
void SwitchBehavior::Handle(BehaviorContext* context, RakNet::BitStream* bitStream, const BehaviorBranchContext branch)
{
	bool state = false;

	if (this->m_distance > -1.0f || this->m_imagination >= 1)
	{
		bitStream->Read(state);
	}
	else if (this->m_isEnemyFaction)
	{
		state = IsEnemyOf(context->originator, branch.target);
	}
	else
	{
		return;
	}

	if (state)
	{
		this->m_actionTrue->Handle(context, bitStream, branch);
	}
	else
	{
		this->m_actionFalse->Handle(context, bitStream, branch);
	}
}

void SwitchBehavior::Calculate(BehaviorContext* context, RakNet::BitStream* bitStream, BehaviorBranchContext branch)
{
	bool state;

	if (this->m_distance > -1.0f)
	{
		auto* self = EntityManager::Instance()->GetEntity(context->caster);
		auto* target = EntityManager::Instance()->GetEntity(branch.target);

		state = self != nullptr && target != nullptr &&
			Vector3::DistanceSquared(self->GetPosition(), target->GetPosition()) <= this->m_distance * this->m_distance;

		bitStream->Write(state);
	}
	else if (this->m_imagination >= 1)
	{
		auto* self = EntityManager::Instance()->GetEntity(context->caster);
		auto* destroyable = self != nullptr ? self->GetComponent<DestroyableComponent>() : nullptr;

		// NPCs have no imagination pool to check, so they always take the "true" branch.
		state = destroyable == nullptr || !self->IsPlayer() || destroyable->GetImagination() >= this->m_imagination;

		bitStream->Write(state);
	}
	else if (this->m_isEnemyFaction)
	{
		state = IsEnemyOf(context->originator, branch.target);
	}
	else
	{
		return;
	}

	if (state)
	{
		this->m_actionTrue->Calculate(context, bitStream, branch);
	}
	else
	{
		this->m_actionFalse->Calculate(context, bitStream, branch);
	}
}

void SwitchBehavior::Load()
{
	this->m_actionTrue = GetAction("action_true");
	
	this->m_actionFalse = GetAction("action_false");
	
	this->m_imagination = GetInt("imagination");
	
	this->m_isEnemyFaction = GetBoolean("isEnemyFaction");

	this->m_targetHasBuff = GetInt("target_has_buff");

	this->m_distance = GetFloat("distance", -1.0f);
}
