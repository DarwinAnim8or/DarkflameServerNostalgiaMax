#include "ZoneGfSurvival.h"

// Values from the alpha L_ZONE_GF_SURVIVAL_INSTANCE.lua gConstants.
// returnZone/returnLoc are in GetReturnLocation; SendPlayerToReturnZone still picks the saved last non-instance zone.
Constants ZoneGfSurvival::GetConstants() {
    return Constants {
        2,      // acceptedDelay
        2,      // startDelay
        5,      // waveTime
        5,      // rewardInterval
        10,     // coolDownTime
        5,      // startMobSet2
        6,      // startMobSet3
        10,     // unlockNetwork3
        0,      // lotPhase
        false,  // useMobLots: GF lists no mob LOTs, the spawners keep the LOTs placed in the .luz
        std::vector<uint32_t> {8, 18, 28},  // baseMobsStartTierAt
        std::vector<uint32_t> {5, 10, 20}   // randMobsStartTierAt
    };
}

MobSets ZoneGfSurvival::GetMobSets() {
    return MobSets {
        {},
        std::map<std::string, std::vector<std::vector<std::vector<uint32_t>>>> {
            { BaseMobSet, {
                { {3, 0, 1}, },
                { {3, 0, 2}, },
                { {1, 1, 3}, },
            }},
            { RandMobSet, {
                { {1, 0, 0}, {2, 0, 0}, {3, 0, 0}, {0, 1, 0}, {1, 1, 0}, {0, 0, 1}, {1, 0, 1}, {0, 1, 1}, {1, 1, 1} },
                { {1, 0, 1}, {2, 0, 1}, {3, 0, 1}, {0, 1, 1}, {1, 1, 1}, {0, 0, 2}, {1, 0, 2}, {0, 1, 2}, {1, 1, 2} },
                { {1, 1, 2}, {2, 1, 2}, {3, 1, 2}, {0, 2, 2}, {1, 2, 2}, {0, 1, 3}, {1, 1, 3}, {0, 2, 3}, {1, 2, 3} },
            }}
        }
    };
}

// Same network layout as AG; nd_gf_survival_battle.luz has all of these paths.
SpawnerNetworks ZoneGfSurvival::GetSpawnerNetworks() {
    return SpawnerNetworks {
        SpawnerNetworkCollection {
            BaseMobSet,
            {
                SpawnerNetwork { std::vector<std::string> { "Base_MobA", "Base_MobB", "Base_MobC" }, "", false, false },
            }
        },
        SpawnerNetworkCollection {
            RandMobSet,
            {
                SpawnerNetwork { std::vector<std::string> { "MobA_", "MobB_", "MobC_" }, "01", false, false },
                SpawnerNetwork { std::vector<std::string> { "MobA_", "MobB_", "MobC_" }, "02", false, false },
                SpawnerNetwork { std::vector<std::string> { "MobA_", "MobB_", "MobC_" }, "03", true, false },
            }
        },
        SpawnerNetworkCollection {
            "",
            { SpawnerNetwork { std::vector<std::string> { "Rewards_" }, "01", false, false } }
        },
        SpawnerNetworkCollection {
            "",
            { SpawnerNetwork { std::vector<std::string> { "Smash_" }, "01", false, false } }
        }
    };
}

// No alpha mission targets GF survival.
std::map<uint32_t, uint32_t> ZoneGfSurvival::GetMissionsToUpdate() {
    return {};
}

// gConstants returnZone = 1300, returnLoc = { x = -431.59, y = 315.01, z = 53.03 }: beside the IdolShowcase pedestal (y lowered from 315.01: the terrain there is ~307.7-308.2, 315 left players standing on a mesh)
std::pair<LWOMAPID, NiPoint3> ZoneGfSurvival::GetReturnLocation() {
    return { 1300, NiPoint3(-431.59f, 308.5f, 53.03f) };
}
