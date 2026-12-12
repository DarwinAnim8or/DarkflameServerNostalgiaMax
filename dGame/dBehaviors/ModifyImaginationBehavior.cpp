#include "ModifyImaginationBehavior.h"
#include "BehaviorBranchContext.h"
#include "BehaviorContext.h"
#include "DestroyableComponent.h"
#include "EntityManager.h"

void ModifyImaginationBehavior::Handle(BehaviorContext* context, RakNet::BitStream* bitStream, const BehaviorBranchContext branch)
{
	// The alpha sends ModifyImagination to args.caster, not the target.
	auto* entity = EntityManager::Instance()->GetEntity(context->caster);

	if (entity == nullptr)
	{
		return;
	}

	auto* destroyable = entity->GetComponent<DestroyableComponent>();

	if (destroyable == nullptr)
	{
		return;
	}

	destroyable->Imagine(this->m_amount);
}

void ModifyImaginationBehavior::Calculate(BehaviorContext* context, RakNet::BitStream* bitStream, const BehaviorBranchContext branch)
{
	Handle(context, bitStream, branch);
}

void ModifyImaginationBehavior::Load()
{
	this->m_amount = GetInt("amount");
}
