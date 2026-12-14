#include "NsGetFactionMissionServer.h"
#include "GameMessages.h"
#include "MissionComponent.h"
#include "Character.h"
#include "EntityManager.h"

void NsGetFactionMissionServer::OnRespondToMission(Entity* self, int missionID, Entity* player, int reward)
{
	if (missionID != 474) return;

	if (reward != LOT_NULL) {
		// Alpha L_NS_GET_FACTION_MISSION.lua (client) fires "doMission" for each of: joining prereq, join
		// achievement and the three rank 1 achievements. Those events are not handled here; see the delay below.
		std::vector<int> factionMissions;
		int celebrationID = -1;
		int flagID = -1;

		if (reward == 6980) {
			// Venture League
			factionMissions = { 555, 556, 557, 560, 563 };
			celebrationID = 14;
			flagID = 46;
		}
		else if (reward == 6979) {
			// Assembly
			factionMissions = { 544, 545, 546, 549, 552 };
			celebrationID = 15;
			flagID = 47;
		}
		else if (reward == 6981) {
			// Paradox
			factionMissions = { 577, 578, 579, 582, 585 };
			celebrationID = 16;
			flagID = 48;
		}
		else if (reward == 6978) {
			// Sentinel
			factionMissions = { 566, 567, 568, 571, 574 };
			celebrationID = 17;
			flagID = 49;
		}

		// Alpha: mission 778 does not exist in the 0.179.12 CDClient, and the alpha has no StartCelebrationEffect
		// message (SendStartCelebrationEffect writes the out-of-range id 1210), so neither is used here.
		(void)celebrationID;

		if (flagID != -1) {
			player->GetCharacter()->SetPlayerFlag(ePlayerFlags::JOINED_A_FACTION, true);
			player->GetCharacter()->SetPlayerFlag(flagID, true);
		}

		// Alpha: while the reward dialog is still open, the client adds the selected choice reward to its own
		// inventory again for every mission that reaches REWARDING. Completing both faction missions in the same
		// tick as 474 showed 3 helmets (the database had 1). Wait until the dialog has closed.
		const auto playerID = player->GetObjectID();
		self->AddCallbackTimer(1.5f, [playerID, factionMissions]() {
			auto* player = EntityManager::Instance()->GetEntity(playerID);
			if (player == nullptr) return;

			auto* mis = static_cast<MissionComponent*>(player->GetComponent(COMPONENT_TYPE_MISSION));
			if (mis == nullptr) return;

			for (int mission : factionMissions) {
				mis->AcceptMission(mission);
				mis->CompleteMission(mission);
			}

			// The client offers the next faction mission (588-591) right away and the player may already have
			// accepted it before its prerequisite above was done; HandleRespondToMission kept that accept pending.
			const auto pending = player->GetVar<int32_t>(u"pendingMissionAccept");
			if (pending != 0) {
				player->SetVar<int32_t>(u"pendingMissionAccept", 0);
				mis->AcceptMission(pending);
			}
		});
	}
}
