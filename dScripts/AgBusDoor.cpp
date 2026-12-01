#include "AgBusDoor.h"
#include "Entity.h"
#include "GameMessages.h"
#include "Game.h"
#include "dLogger.h"
#include "ProximityMonitorComponent.h"
#include "MovingPlatformComponent.h"

void AgBusDoor::OnStartup(Entity* self) {
	m_Counter = 0;
	m_OuterCounter = 0;
	self->SetProximityRadius(75, "busDoor");
	self->SetProximityRadius(85, "busDoorOuter");

	// Alpha: the client moves platforms on its own as soon as it has their path, so park the door at the
	// closed waypoint (Battle_Bus_Door waypoint 0; the level's attached_path_start is 1, the open pose)
	// until a player comes close.
	if (auto* platform = self->GetComponent<MovingPlatformComponent>()) {
		platform->SetAlphaPathState(0, -1, false);
		platform->StopPathing();
	}
	self->SetVar<bool>(u"busDoorOpen", false);
}

void AgBusDoor::OnProximityUpdate(Entity* self, Entity* entering, std::string name, std::string status) {
	if (name != "busDoor" && name != "busDoorOuter") return;

	// Make sure only humans are taken into account
	if (!entering->GetCharacter()) return;

	auto* proximityMonitorComponent = self->GetComponent<ProximityMonitorComponent>();

	if (proximityMonitorComponent == nullptr) return;

	m_Counter = 0;
	m_OuterCounter = 0;

	for (const auto& pair : proximityMonitorComponent->GetProximityObjects("busDoor"))
	{
		auto* entity = EntityManager::Instance()->GetEntity(pair.first);
		if (entity != nullptr && entity->IsPlayer()) m_Counter++;
	}

	for (const auto& pair : proximityMonitorComponent->GetProximityObjects("busDoorOuter"))
	{
		auto* entity = EntityManager::Instance()->GetEntity(pair.first);
		if (entity != nullptr && entity->IsPlayer()) m_OuterCounter++;
	}

	if (status == "ENTER") {
		// move up when a player is inside both radii
		if (m_Counter > 0) {
			MoveDoor(self, true);
		}
	}
	else if (status == "LEAVE") {
		// move down when no players are inside either radii
		if (m_Counter <= 0) {
			MoveDoor(self, false);
		}
	}
}

void AgBusDoor::MoveDoor(Entity* self, bool bOpen) {
	// Every proximity enter/leave lands here, often several times in a row with the same answer. On the alpha
	// client each move restarts the platform from its start waypoint, so repeating one would snap the door back.
	if (self->HasVar(u"busDoorOpen") && self->GetVar<bool>(u"busDoorOpen") == bOpen) return;
	self->SetVar<bool>(u"busDoorOpen", bOpen);

	Game::logger->Log("AgBusDoor", "%s bus door %llu\n", bOpen ? "Opening" : "Closing", self->GetObjectID());

	// Battle_Bus_Door has two waypoints: 0 is the closed (raised) pose, 1 the open (lowered) pose. The alpha
	// client walks the path from the serialized current waypoint to the desired one, so pass the waypoint the
	// door actually rests at as the current one -- the opposite end would snap (teleport) the door there first.
	const int restWaypoint = bOpen ? 0 : 1;
	const int targetWaypoint = bOpen ? 1 : 0;
	GameMessages::SendPlatformResync(self, UNASSIGNED_SYSTEM_ADDRESS, true, restWaypoint, targetWaypoint);

	// Once the client has walked there, remember it as the current waypoint so later serializations (e.g. a
	// player entering scope) don't snap the door back to the stale one.
	if (auto* platform = self->GetComponent<MovingPlatformComponent>()) {
		self->CancelTimer("doorArrived");
		self->AddTimer("doorArrived", platform->GetTravelTime(restWaypoint, targetWaypoint) + 0.5f);
	}

	if (!bOpen) {
		self->AddTimer("dustTimer", 2.0f);
	}

	//This is currently commented out because it might be the reason that people's audio is cutting out. 
	GameMessages::SendPlayNDAudioEmitter(self, UNASSIGNED_SYSTEM_ADDRESS, "{9a24f1fa-3177-4745-a2df-fbd996d6e1e3}");
}

void AgBusDoor::OnTimerDone(Entity* self, std::string timerName) {
	if (timerName == "dustTimer") {
		GameMessages::SendPlayFXEffect(self->GetObjectID(), 642, u"create", "busDust", LWOOBJID_EMPTY, 1.0f, 1.0f, true);
	}
	else if (timerName == "doorArrived") {
		if (auto* platform = self->GetComponent<MovingPlatformComponent>())
			platform->SetCurrentWaypoint(self->GetVar<bool>(u"busDoorOpen") ? 1 : 0);
	}
}