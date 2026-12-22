#pragma once
#include "CppScripts.h"

// Alpha scripts\ai\AG\L_AG_SHIELD_GENERATOR.lua: a built generator casts its shield every second, then dies.
class AgSurvivalShieldGenerator : public CppScripts::Script
{
public:
    void OnRebuildComplete(Entity* self, Entity* target) override;
    void OnTimerDone(Entity* self, std::string timerName) override;
private:
    void CastShield(Entity* self);
};
