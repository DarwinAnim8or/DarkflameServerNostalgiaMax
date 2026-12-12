#include "InterruptBehavior.h"
#include "BehaviorBranchContext.h"
#include "BehaviorContext.h"
#include "Game.h"
#include "dLogger.h"
#include "EntityManager.h"
#include "SkillComponent.h"


// Alpha InterruptBehavior::cast (0x00a40650) has no BitStream argument: no bits cross the wire. Release read and wrote
// up to three bits here.
void InterruptBehavior::Handle(BehaviorContext* context, RakNet::BitStream* bitStream, BehaviorBranchContext branch)
{
	// "target" (default 1) picks the target; otherwise the caster is interrupted.
	const auto subject = this->m_target ? branch.target : context->caster;

	if (subject == LWOOBJID_EMPTY || subject == context->originator) return;

	auto* target = EntityManager::Instance()->GetEntity(subject);

	if (target == nullptr) return;

	auto* skillComponent = target->GetComponent<SkillComponent>();

	if (skillComponent == nullptr) return;

	skillComponent->Interrupt();
}


void InterruptBehavior::Calculate(BehaviorContext* context, RakNet::BitStream* bitStream, BehaviorBranchContext branch)
{
	Handle(context, bitStream, branch);
}


void InterruptBehavior::Load()
{
	this->m_target = GetBoolean("target", true);
	
	this->m_interruptBlock = GetBoolean("interrupt_block");
}
