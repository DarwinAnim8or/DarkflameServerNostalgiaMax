#pragma once
#include "CppScripts.h"

// Alpha scripts\ai\AG\L_AG_BUFF_STATION.lua: a built station drops powerups for its builder, then dies.
class AgSurvivalBuffStation : public CppScripts::Script
{
public:
    void OnRebuildComplete(Entity* self, Entity* target) override;
    void OnTimerDone(Entity* self, std::string timerName) override;
};
