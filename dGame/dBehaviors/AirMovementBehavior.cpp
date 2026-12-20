#include "AirMovementBehavior.h"
#include "BehaviorBranchContext.h"
#include "BehaviorContext.h"
#include "EntityManager.h"

void AirMovementBehavior::Handle(BehaviorContext* context, RakNet::BitStream* bitStream, BehaviorBranchContext branch)
{
	uint32_t handle = 0;

	bitStream->Read(handle);

	context->RegisterSyncBehavior(handle, this, branch);
}

void AirMovementBehavior::Calculate(BehaviorContext* context, RakNet::BitStream* bitStream, BehaviorBranchContext branch)
{
	const auto handle = context->GetUniqueSkillId();

	bitStream->Write(handle);
}

void AirMovementBehavior::Sync(BehaviorContext* context, RakNet::BitStream* bit_stream, BehaviorBranchContext branch)
{
	uint32_t behaviorId = 0;

	bit_stream->Read(behaviorId);

	if (!IsOwnAction(behaviorId)) return;

	LWOOBJID target = LWOOBJID_EMPTY;

	bit_stream->Read(target);

	auto* behavior = CreateBehavior(behaviorId);

	if (EntityManager::Instance()->GetEntity(target) != nullptr)
	{
		branch.target = target;
	}

	// The alpha's AirMovementStatusEffect sends only the landing/hit behavior id and the target it touched
	// (12 bytes): the action itself is left to the server. Run it as a server cast when no data follows.
	if (bit_stream->GetNumberOfUnreadBits() == 0)
	{
		RakNet::BitStream scratch;

		behavior->Calculate(context, &scratch, branch);

		context->ExecuteUpdates();

		return;
	}

	behavior->Handle(context, bit_stream, branch);
}

void AirMovementBehavior::Load()
{
}
