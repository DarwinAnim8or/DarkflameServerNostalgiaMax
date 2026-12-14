#include "NsConcertInstrument.h"
#include "GameMessages.h"
#include "Item.h"
#include "EntityManager.h"
#include "RebuildComponent.h"
#include "SoundTriggerComponent.h"
#include "InventoryComponent.h"
#include "MissionComponent.h"

// The client script sends every event below. The live server script used to drive the performance itself and smash
// the quickbuild together with its "stopPlaying" notify, which killed the client script before its "Unequip" timer
// popped the SetStunned it pushed on build completion: the player stayed stunned until a relog.

void NsConcertInstrument::OnStartup(Entity *self) {
    self->SetVar<LWOOBJID>(u"musicPlayer", LWOOBJID_EMPTY);
}

void NsConcertInstrument::OnFireEventServerSide(Entity *self, Entity *sender, std::string args, int32_t param1,
                                                int32_t param2, int32_t param3) {
    const auto senderID = sender != nullptr ? sender->GetObjectID() : LWOOBJID_EMPTY;

    if (args == "reset") {
        auto* rebuildComponent = self->GetComponent<RebuildComponent>();
        if (rebuildComponent != nullptr && rebuildComponent->GetState() == REBUILD_COMPLETED)
            rebuildComponent->ResetRebuild(false);
    } else if (args == "playInstrumentAnim") {
        const auto it = animations.find(param1);
        if (sender != nullptr && it != animations.end())
            GameMessages::SendPlayAnimation(sender, it->second, 4.0f);
        GameMessages::SendNotifyClientObject(self->GetObjectID(), u"checkInstrumentAnim");
    } else if (args == "playSmashAnim") {
        const auto it = smashAnimations.find(param1);
        if (sender != nullptr && it != smashAnimations.end())
            GameMessages::SendPlayAnimation(sender, it->second, 4.0f);
    } else if (args == "startMusic") {
        const auto it = music.find(param1);
        if (it != music.end())
            AlterMusic(self, it->second, true);
        self->SetVar<LWOOBJID>(u"musicPlayer", senderID);
        // The alpha zone script told the instrument when a player left; poll for that instead.
        self->AddTimer("checkMusicPlayer", 2.0f);
    } else if (args == "stopMusic") {
        const auto it = music.find(param1);
        if (it != music.end())
            AlterMusic(self, it->second, false);
        self->SetVar<LWOOBJID>(u"musicPlayer", LWOOBJID_EMPTY);
    } else if (args == "stopPlaying") {
        // The client's UpdateBeingPlayed sends an undefined senderID; the client only needs the echo.
        GameMessages::SendNotifyClientObject(self->GetObjectID(), u"stopPlaying", 0, 0, senderID);
    } else if (args == "loadEquippables") {
        GameMessages::SendNotifyClientObject(self->GetObjectID(), u"loadEquippables", 0, 0, senderID);
    } else if (args == "reequipItem") {
        if (sender != nullptr)
            ReequipInventoryItem(sender, param1);
    } else if (args == "DoAchievement") {
        // Musical Solo 1 (302) and Musical Solo 2 (602) are script tasks targeting the instrument LOTs.
        auto* missionComponent = sender != nullptr ? sender->GetComponent<MissionComponent>() : nullptr;
        if (missionComponent != nullptr)
            missionComponent->Progress(MissionTaskType::MISSION_TASK_TYPE_SCRIPT, self->GetLOT());
    }
}

void NsConcertInstrument::OnTimerDone(Entity *self, std::string name) {
    if (name != "checkMusicPlayer")
        return;

    const auto musicPlayerID = self->GetVar<LWOOBJID>(u"musicPlayer");
    if (musicPlayerID == LWOOBJID_EMPTY)
        return;

    if (EntityManager::Instance()->GetEntity(musicPlayerID) != nullptr) {
        self->AddTimer("checkMusicPlayer", 2.0f);
        return;
    }

    // The player left mid-song: stop the music and tell the clients to forget them (they reset the quickbuild).
    const auto it = music.find(self->GetLOT());
    if (it != music.end())
        AlterMusic(self, it->second, false);
    self->SetVar<LWOOBJID>(u"musicPlayer", LWOOBJID_EMPTY);
    GameMessages::SendNotifyClientObject(self->GetObjectID(), u"playerLeft", 0, 0, musicPlayerID);

    auto* rebuildComponent = self->GetComponent<RebuildComponent>();
    if (rebuildComponent != nullptr && rebuildComponent->GetState() == REBUILD_COMPLETED)
        rebuildComponent->ResetRebuild(false);
}

void NsConcertInstrument::AlterMusic(Entity *self, const std::string& cue, bool activate) {
    // Alpha group name first; "Audio-Concert" is the live map's name for the same repeaters.
    for (const auto* group : { "ConcertSoundRepeater", "Audio-Concert" }) {
        for (auto* soundBox : EntityManager::Instance()->GetEntitiesInGroup(group)) {
            auto* soundTrigger = soundBox->GetComponent<SoundTriggerComponent>();
            if (soundTrigger == nullptr)
                continue;
            if (activate)
                soundTrigger->ActivateMusicCue(cue);
            else
                soundTrigger->DeactivateMusicCue(cue);
        }
    }
}

void NsConcertInstrument::ReequipInventoryItem(Entity *player, LOT lot) {
    auto* inventory = player->GetComponent<InventoryComponent>();
    if (inventory == nullptr)
        return;

    auto* item = inventory->FindItemByLot(lot, eInventoryType::ITEMS);
    if (item != nullptr && !item->IsEquipped())
        item->Equip();
}

const std::map<LOT, std::u16string> NsConcertInstrument::animations {
    { Guitar, u"guitar" },
    { Bass, u"bass" },
    { Keyboard, u"keyboard" },
    { Drum, u"drums" }
};

// The drums have no smash animation in the alpha (the client never asks for one).
const std::map<LOT, std::u16string> NsConcertInstrument::smashAnimations {
    { Guitar, u"guitar-smash" },
    { Bass, u"bass-smash" },
    { Keyboard, u"keyboard-smash" }
};

const std::map<LOT, std::string> NsConcertInstrument::music {
    { Guitar, "Concert_Guitar" },
    { Bass, "Concert_Bass" },
    { Keyboard, "Concert_Keys" },
    { Drum, "Concert_Drums" }
};
