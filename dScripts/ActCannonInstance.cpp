#include "ActCannonInstance.h"
#include "GameMessages.h"
#include "Preconditions.h"
#include "Game.h"
#include "dLogger.h"

void ActCannonInstance::OnUse(Entity* self, Entity* user) {
	if (user == nullptr) return;

	// GF entry cannon 4860: precondition 32, mission 230 (collect cannonballs) completed.
	// The NS Duck Showcaser 6637 reuses this flow without a precondition.
	const auto passed = self->GetLOT() != 4860 || Preconditions::Check(user, 32);

	Game::logger->Log("ActCannonInstance", "Use of %i by %llu, %s\n", self->GetLOT(), user->GetObjectID(), passed ? "passed" : "precondition failed");

	GameMessages::SendNotifyClientObject(self->GetObjectID(), passed ? u"Clicked" : u"PreconditionFail",
		0, 0, user->GetObjectID(), "", user->GetSystemAddress());
}
