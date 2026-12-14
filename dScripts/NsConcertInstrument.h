#pragma once
#include "CppScripts.h"

enum InstrumentLot {
    Guitar = 4039,
    Bass = 4040,
    Keyboard = 4041,
    Drum = 4042
};

// Port of the alpha server script scripts\ai\NS\L_NS_CONCERT_INSTRUMENT_QB.lua.
// In the alpha the client script (L_NS_CONCERT_INSTRUMENT_QB_CLIENT.lua) runs the whole performance: it stuns the
// player, plays the cinematic, loads the equippables, watches for movement keys, drains imagination, plays the smash
// animation and finally restores control. The server only answers its FireEventServerSide calls.
class NsConcertInstrument : public CppScripts::Script {
public:
    void OnStartup(Entity* self) override;
    void OnFireEventServerSide(Entity *self, Entity *sender, std::string args, int32_t param1, int32_t param2,
                               int32_t param3) override;
    void OnTimerDone(Entity* self, std::string name) override;
private:
    static void AlterMusic(Entity* self, const std::string& cue, bool activate);
    static void ReequipInventoryItem(Entity* player, LOT lot);

    static const std::map<LOT, std::u16string> animations;
    static const std::map<LOT, std::u16string> smashAnimations;
    static const std::map<LOT, std::string> music;
};
