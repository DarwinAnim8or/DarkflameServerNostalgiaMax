#include "AgShipPlayerDeathTrigger.h"
#include "Entity.h"
#include "GameMessages.h"
#include "Game.h"
#include "dLogger.h"
#include "PhantomPhysicsComponent.h"
#include "dpEntity.h"
#include "dpShapeBox.h"

// DEBUG (VE kill plane): report the server box each trigger builds, to compare with VEFallDebug positions.
void AgShipPlayerDeathTrigger::OnStartup(Entity* self) {
	auto* phantom = self->GetComponent<PhantomPhysicsComponent>();
	auto* dpEnt = phantom != nullptr ? phantom->GetdpEntity() : nullptr;
	if (dpEnt == nullptr || dpEnt->GetShape() == nullptr || dpEnt->GetShape()->GetShapeType() != dpShapeType::Box) {
		Game::logger->Log("AgShipPlayerDeathTrigger", "%llu (LOT %i) has no server phantom box\n", self->GetObjectID(), self->GetLOT());
		return;
	}

	auto* box = static_cast<dpShapeBox*>(dpEnt->GetShape());
	Game::logger->Log("AgShipPlayerDeathTrigger", "%llu (LOT %i) box x %.0f..%.0f y %.0f..%.0f z %.0f..%.0f\n", self->GetObjectID(), self->GetLOT(),
		box->m_MinX, box->m_MaxX, box->m_MinY, box->m_MaxY, box->m_MinZ, box->m_MaxZ);
}

void AgShipPlayerDeathTrigger::OnCollisionPhantom(Entity* self, Entity* target) {
	if (target->GetLOT() == 1 && !target->GetIsDead()) {
		Game::logger->Log("CppScripts::AgShipPlayerDeathTrigger", "Attempting to kill %llu\n", target->GetObjectID());
		target->Smash(self->GetObjectID(), eKillType::VIOLENT, u"electro-shock-death");
	}
}