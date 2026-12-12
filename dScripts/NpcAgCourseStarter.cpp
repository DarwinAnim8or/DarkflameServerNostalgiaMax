#include "NpcAgCourseStarter.h"
#include "EntityManager.h"
#include "GeneralUtils.h"
#include "ScriptedActivityComponent.h"
#include "GameMessages.h"
#include "LeaderboardManager.h"
#include "Game.h"
#include "dLogger.h"
#include "MissionComponent.h"
#include "PacketUtils.h"
#include "dServer.h"
#include "dMessageIdentifiers.h"
#include <ctime>
#include <cstring>

// The 0.179.12 alpha course starter (scripts\ai\AG\L_NPC_AG_COURSE_STARTER.lua + client
// L_NPC_AG_COURSE_STARTER_CLIENT.lua) drives its dialogs with the Help game message (alpha 416, single u32
// dwHelpId, Serialize 0x00af7b30), not the live NotifyClientObject "start"/"exit":
//   0 = offer exit, 1 = offer start (MonumentIntro cinematic + message box), 2 = canceled tooltip, 3 = finished tooltip.
// The client runs the countdown, freeze and on-screen timer itself after the "player_dialog_start_course" box.
namespace {
	enum CourseHelp : uint32_t { HELP_OFFER_EXIT = 0, HELP_OFFER_START = 1, HELP_CANCELED = 2, HELP_FINISHED = 3 };
	constexpr int32_t AG_COURSE_ACTIVITY_ID = 1; // Activities row "AG Obstacle course"

	void SendCourseHelp(Entity* self, Entity* player, uint32_t helpID) {
		if (self == nullptr || player == nullptr) return;
		const auto& sysAddr = player->GetSystemAddress();

		CBITSTREAM;
		CMSGHEADER;
		bitStream.Write(self->GetObjectID());
		bitStream.Write(GAME_MSG::GAME_MSG_HELP);
		bitStream.Write(helpID);
		SEND_PACKET;
	}

	uint32_t GetCourseActivityID(ScriptedActivityComponent* sac) {
		const auto id = sac->GetActivityID();
		return id > 0 ? static_cast<uint32_t>(id) : AG_COURSE_ACTIVITY_ID;
	}
}

void NpcAgCourseStarter::OnStartup(Entity* self) {

}

void NpcAgCourseStarter::OnUse(Entity* self, Entity* user) {
	auto* scriptedActivityComponent = self->GetComponent<ScriptedActivityComponent>();

	if (scriptedActivityComponent == nullptr) {
		return;
	}

	if (scriptedActivityComponent->GetActivityPlayerData(user->GetObjectID()) != nullptr) {
		SendCourseHelp(self, user, HELP_OFFER_EXIT);
	}
	else {
		SendCourseHelp(self, user, HELP_OFFER_START);
	}
}

void NpcAgCourseStarter::OnMessageBoxResponse(Entity* self, Entity* sender, int32_t button, const std::u16string& identifier, const std::u16string& userData) {
	auto* scriptedActivityComponent = self->GetComponent<ScriptedActivityComponent>();

	if (scriptedActivityComponent == nullptr) {
		return;
	}

	if (identifier == u"player_dialog_cancel_course" && button == 1) {
		Game::logger->Log("OnMessageBoxResponse", "Removing player %llu\n", sender->GetObjectID());

		// Alpha client clears its own timer UI on this box; the server only drops the activity user.
		scriptedActivityComponent->RemoveActivityPlayerData(sender->GetObjectID());

		EntityManager::Instance()->SerializeEntity(self);
	}
	else if (identifier == u"player_dialog_start_course" && button == 1) {
		if (scriptedActivityComponent->GetActivityPlayerData(sender->GetObjectID()) != nullptr) return;

		// The alpha client shows the countdown, freezes the player and runs the clock itself.
		auto* data = scriptedActivityComponent->AddActivityPlayerData(sender->GetObjectID());
		if (data == nullptr) return;

		// Start time (s) incl. the client's countdown, stored bit-wise in a float slot.
		const uint32_t startTime = static_cast<uint32_t>(std::time(0)) + 4;
		std::memcpy(&data->values[1], &startTime, sizeof(startTime));

		Game::logger->Log("NpcAgCourseStarter", "Start time: %u\n", startTime);

		EntityManager::Instance()->SerializeEntity(self);
	}
	else if (identifier == u"FootRaceCancel") {
		GameMessages::SendNotifyClientObject(self->GetObjectID(), u"stop_timer", 0, 0, LWOOBJID_EMPTY, "", sender->GetSystemAddress());

		if (scriptedActivityComponent->GetActivityPlayerData(sender->GetObjectID()) != nullptr) {
			GameMessages::SendNotifyClientObject(self->GetObjectID(), u"exit", 0, 0, LWOOBJID_EMPTY, "", sender->GetSystemAddress());
		}
		else {
			GameMessages::SendNotifyClientObject(self->GetObjectID(), u"start", 0, 0, LWOOBJID_EMPTY, "", sender->GetSystemAddress());
		}

		scriptedActivityComponent->RemoveActivityPlayerData(sender->GetObjectID());
	}
}

void NpcAgCourseStarter::OnFireEventServerSide(Entity *self, Entity *sender, std::string args, int32_t param1, int32_t param2,
                               int32_t param3) {
	auto* scriptedActivityComponent = self->GetComponent<ScriptedActivityComponent>();
	if (scriptedActivityComponent == nullptr)
		return;

	auto* data = scriptedActivityComponent->GetActivityPlayerData(sender->GetObjectID());
    if (data == nullptr)
        return;

	if (args == "course_cancel") {
		// Alpha L_NPC_AG_COURSE_STARTER.lua: stop_timer, remove user, Help 2 ("out of range" tooltip).
		GameMessages::SendNotifyClientObject(self->GetObjectID(), u"stop_timer", 1, 0,
                                       LWOOBJID_EMPTY, "", sender->GetSystemAddress());
        scriptedActivityComponent->RemoveActivityPlayerData(sender->GetObjectID());
		EntityManager::Instance()->SerializeEntity(self);
		SendCourseHelp(self, sender, HELP_CANCELED);
	} else if (args == "course_finish") {
        const uint32_t endTime = static_cast<uint32_t>(std::time(0));
        uint32_t startTime = 0;
        std::memcpy(&startTime, &data->values[1], sizeof(startTime));
        const int32_t finish = endTime > startTime ? static_cast<int32_t>(endTime - startTime) : 0;

        Game::logger->Log("NpcAgCourseStarter", "End time: %u, start time %u, finish: %i\n", endTime, startTime, finish);

        data->values[2] = static_cast<float>(endTime);
        data->values[0] = static_cast<float>(finish);

        const auto activityID = GetCourseActivityID(scriptedActivityComponent);

        auto *missionComponent = sender->GetComponent<MissionComponent>();
        if (missionComponent != nullptr) {
            // Alpha mission 286 "Complete the Obstacle Course" (script task, target 6011); live used 1884.
            missionComponent->ForceProgressTaskType(286, 1, 1, false);
            // Alpha missions 179/180/181: performact_time on activity 1, negated time.
            missionComponent->Progress(MissionTaskType::MISSION_TASK_TYPE_MINIGAME, -finish, self->GetObjectID(),
                                       "performact_time");
        }

        LeaderboardManager::SaveScore(sender->GetObjectID(), activityID, 0, static_cast<uint32_t>(finish));

        GameMessages::SendNotifyClientObject(self->GetObjectID(), u"stop_timer", 1, finish, LWOOBJID_EMPTY, "",
                                             sender->GetSystemAddress());

        scriptedActivityComponent->RemoveActivityPlayerData(sender->GetObjectID());
        EntityManager::Instance()->SerializeEntity(self);

        SendCourseHelp(self, sender, HELP_FINISHED);
	}
}
