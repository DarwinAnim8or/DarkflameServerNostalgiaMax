#pragma once
#include "BaseWavesGenericEnemy.h"

// Alpha GF survival enemies (LOTs 6974-6976). Only the pirate's script defines
// onGetActivityPoints (100); the admiral and ape use AG's tier values.
class GfSurvivalPirate : public BaseWavesGenericEnemy {
    uint32_t GetPoints() override { return 100; }
};

class GfSurvivalAdmiral : public BaseWavesGenericEnemy {
    uint32_t GetPoints() override { return 200; }
};

class GfSurvivalApe : public BaseWavesGenericEnemy {
    uint32_t GetPoints() override { return 300; }
};
