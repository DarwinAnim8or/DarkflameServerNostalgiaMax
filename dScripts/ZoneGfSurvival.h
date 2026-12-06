#pragma once
#include "CppScripts.h"
#include "BaseSurvivalServer.h"

// Alpha GF survival (zone 1301): scripts\zone\GF\L_ZONE_GF_SURVIVAL_INSTANCE.lua
class ZoneGfSurvival : public BaseSurvivalServer {
    Constants GetConstants() override;
    SpawnerNetworks GetSpawnerNetworks() override;
    MobSets GetMobSets() override;
    std::map<uint32_t, uint32_t> GetMissionsToUpdate() override;
    std::pair<LWOMAPID, NiPoint3> GetReturnLocation() override;
};
