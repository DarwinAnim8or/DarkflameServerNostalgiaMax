#include "GfFirePuzzle.h"

#include "EntityManager.h"
#include "GameMessages.h"
#include "MovingPlatformComponent.h"
#include "ProximityMonitorComponent.h"
#include "RenderComponent.h"
#include "SkillComponent.h"

void GfFirePuzzle::OnStartup(Entity* self) {
	self->SetProximityRadius(m_FireRadius, "placeholder");

	SetBurning(self, true);
	SwapPirate(self, m_SwingingPirate, self->GetPosition() + NiPoint3::UNIT_Y * 8);

	// The door's own "stopPathing" trigger isn't handled by the server, so it would go up and down forever. It may
	// not have been created yet, so park it once the zone is running.
	self->AddTimer("ParkDoor", 1.0f);
}

void GfFirePuzzle::OnFireEventServerSide(Entity* self, Entity* sender, std::string args, int32_t param1, int32_t param2, int32_t param3) {
	// The client side of the campfire asks for the flames once it has loaded.
	if (args == "physicsReady" && self->GetVar<bool>(u"isBurning")) SetBurning(self, true);
}

void GfFirePuzzle::OnProximityUpdate(Entity* self, Entity* entering, std::string name, std::string status) {
	if (status != "ENTER" || !entering->IsPlayer() || self->GetVar<bool>(u"isCasting")) return;

	BurnPlayers(self);
}

void GfFirePuzzle::OnSkillEventFired(Entity* self, Entity* caster, const std::string& message) {
	if (message != "waterspray" || !self->GetVar<bool>(u"isBurning")) return;

	SetBurning(self, false);

	self->AddTimer("FireIsOut", 10.0f);
	self->AddTimer("FireRestart", 28.0f);
}

void GfFirePuzzle::OnTimerDone(Entity* self, std::string timerName) {
	if (timerName == "TimeBetweenCast") {
		self->SetVar<bool>(u"isCasting", false);

		BurnPlayers(self);
	}
	else if (timerName == "ParkDoor") {
		for (auto* door : EntityManager::Instance()->GetEntitiesInGroup("Fire_Puzzle_Mover")) {
			auto* platform = door->GetComponent<MovingPlatformComponent>();

			if (platform != nullptr) platform->SetAlphaPathState(m_DoorClosed, m_DoorClosed, true);
		}
	}
	else if (timerName == "FireIsOut") {
		MoveDoor(m_DoorOpen);

		// Down next to the stones instead of in the middle of them.
		SwapPirate(self, m_WalkingPirate, self->GetPosition() + NiPoint3::UNIT_Z * 6);
	}
	else if (timerName == "FireRestart") {
		MoveDoor(m_DoorClosed);

		const auto pirate = self->GetVar<LWOOBJID>(u"pirate");

		if (EntityManager::Instance()->GetEntity(pirate) != nullptr) {
			GameMessages::SendPlayFXEffect(pirate, 111, u"onhit", "PirateBurn");
		}

		self->AddTimer("OuchTimer", 2.0f);
	}
	else if (timerName == "OuchTimer") {
		SwapPirate(self, m_SwingingPirate, self->GetPosition() + NiPoint3::UNIT_Y * 8);
		SetBurning(self, true);
		BurnPlayers(self);
	}
}

void GfFirePuzzle::SetBurning(Entity* self, const bool burning) {
	self->SetVar<bool>(u"isBurning", burning);

	auto* render = self->GetComponent<RenderComponent>();

	if (render == nullptr) return;

	if (burning) {
		render->StopEffect("Off");
		render->PlayEffect(295, u"running", "Burn");
	}
	else {
		render->StopEffect("Burn");
		render->PlayEffect(295, u"idle", "Off");
	}
}

void GfFirePuzzle::BurnPlayers(Entity* self) {
	auto* skill = self->GetComponent<SkillComponent>();
	auto* proximity = self->GetComponent<ProximityMonitorComponent>();

	if (skill == nullptr || proximity == nullptr || !self->GetVar<bool>(u"isBurning")) return;

	for (const auto& pair : proximity->GetProximityObjects("placeholder")) {
		auto* player = EntityManager::Instance()->GetEntity(pair.first);

		if (player == nullptr || !player->IsPlayer() || player->GetIsDead()) continue;

		// The skill is an area of effect, so one cast covers everybody in the fire.
		skill->CalculateBehavior(m_FireSkill, m_FireBehavior, player->GetObjectID());

		self->SetVar<bool>(u"isCasting", true);
		self->AddTimer("TimeBetweenCast", m_FireCooldown);

		return;
	}
}

void GfFirePuzzle::MoveDoor(const uint32_t waypoint) {
	for (auto* door : EntityManager::Instance()->GetEntitiesInGroup("Fire_Puzzle_Mover")) {
		auto* platform = door->GetComponent<MovingPlatformComponent>();

		if (platform != nullptr) platform->GotoWaypoint(waypoint, true);
	}
}

void GfFirePuzzle::SwapPirate(Entity* self, const LOT lot, const NiPoint3& position) {
	auto* previous = EntityManager::Instance()->GetEntity(self->GetVar<LWOOBJID>(u"pirate"));

	if (previous != nullptr) previous->ScheduleKillAfterUpdate();

	EntityInfo info {};
	info.lot = lot;
	info.pos = position;
	info.rot = self->GetRotation();
	info.spawnerID = self->GetObjectID();

	auto* pirate = EntityManager::Instance()->CreateEntity(info);

	if (pirate == nullptr) return;

	EntityManager::Instance()->ConstructEntity(pirate);

	self->SetVar<LWOOBJID>(u"pirate", pirate->GetObjectID());
}
