#define _USE_MATH_DEFINES
#include <cmath>
#include "KnockbackBehavior.h"
#include "BehaviorBranchContext.h"
#include "BehaviorContext.h"
#include "BaseCombatAIComponent.h"
#include "DestroyableComponent.h"
#include "EntityManager.h"
#include "MovementAIComponent.h"

// Alpha KnockbackBehavior::cast (0x00a36270) has no BitStream argument: the client applies the push itself from the
// parameters, and nothing crosses the wire. Release read and wrote a "blocked" bit here.
void KnockbackBehavior::Handle(BehaviorContext* context, RakNet::BitStream* bitStream, BehaviorBranchContext branch)
{
	Push(context, branch);
}

void KnockbackBehavior::Calculate(BehaviorContext* context, RakNet::BitStream* bitStream, BehaviorBranchContext branch)
{
	Push(context, branch);
}

void KnockbackBehavior::Push(const BehaviorContext* context, const BehaviorBranchContext& branch) const
{
	// Alpha LWOControllablePhysComponent::msgKnockback (0x00c783e0): up to 5 is an instant step of that many units,
	// anything above is a launch at that speed. Launches are not done here yet.
	if (std::abs(this->m_strength) > 5.0f) return;

	if (this->m_ignoreSelf && branch.target == context->originator) return;

	const auto pushedId = this->m_caster ? context->originator : branch.target;
	const auto sourceId = this->m_caster ? branch.target : context->originator;

	auto* pushed = EntityManager::Instance()->GetEntity(pushedId);

	if (pushed == nullptr || pushed->IsPlayer() || pushed->GetIsDead()) return;

	auto* movementAi = pushed->GetComponent<MovementAIComponent>();

	if (movementAi == nullptr || pushed->GetComponent<BaseCombatAIComponent>() == nullptr) return;

	auto* destroyable = pushed->GetComponent<DestroyableComponent>();

	if (destroyable != nullptr && destroyable->IsKnockbackImmune()) return;

	NiPoint3 direction;

	if (this->m_relative)
	{
		direction = pushed->GetRotation().GetForwardVector() * -1.0f;
	}
	else
	{
		auto* source = EntityManager::Instance()->GetEntity(sourceId);

		if (source == nullptr) return;

		direction = pushed->GetPosition() - source->GetPosition();
	}

	const auto length = std::sqrt(direction.x * direction.x + direction.z * direction.z);

	if (length < 0.001f) return;

	// The client tilts the push up by the angle and scales the whole vector to strength, so only cos(angle) is level.
	const auto level = this->m_strength * std::abs(std::cos(this->m_angle * static_cast<float>(M_PI) / 180.0f)) / length;

	movementAi->StepBy(NiPoint3(direction.x * level, 0.0f, direction.z * level));
}

void KnockbackBehavior::Load()
{
	this->m_strength = GetFloat("strength");
	this->m_angle = GetFloat("angle");
	this->m_relative = GetBoolean("relative");
	this->m_caster = GetBoolean("caster");
	this->m_ignoreSelf = GetBoolean("ignore_self", true);
}
