#pragma once
#include "CppScripts.h"
#include "BaseSurvivalServer.h"

class ZoneAgSurvival : public BaseSurvivalServer {
    Constants GetConstants() override;
    SpawnerNetworks GetSpawnerNetworks() override;
    MobSets GetMobSets() override;
    std::map<uint32_t, uint32_t> GetMissionsToUpdate() override;
    // Alpha mission 479 "Earn your Sentinel Stamp" targets LOT 6475 "AG - Waves Instancer", not this zone object (8304).
    LOT GetMissionTargetLOT() override { return 6475; };
    std::pair<LWOMAPID, NiPoint3> GetReturnLocation() override;
};
