#ifndef TEAMSCOMPONENT_H
#define TEAMSCOMPONENT_H

#include "BitStream.h"
#include "dCommonVars.h"
#include "RakNetTypes.h"
#include "Component.h"

class Entity;

/**
 * Alpha id 92 (LWOTeamsComponent). Player-local teams; empty slot-5 (0 replica bits).
 */
class TeamsComponent : public Component {
public:
    static const uint32_t ComponentType = COMPONENT_TYPE_TEAMS;

    TeamsComponent(Entity* parent);
    ~TeamsComponent() override;

    void Serialize(RakNet::BitStream* outBitStream, bool bIsInitialUpdate, unsigned int& flags);

    bool GetTeamLootEnabled() const { return m_TeamLootEnabled; }
    void SetTeamLootEnabled(bool value) { m_TeamLootEnabled = value; }
private:
    bool m_TeamLootEnabled = true;
};

#endif // TEAMSCOMPONENT_H
