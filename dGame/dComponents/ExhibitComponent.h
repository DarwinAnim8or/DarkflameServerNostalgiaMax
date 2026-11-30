#ifndef EXHIBITCOMPONENT_H
#define EXHIBITCOMPONENT_H

#include "BitStream.h"
#include "dCommonVars.h"
#include "RakNetTypes.h"
#include "Component.h"

class Entity;

/**
 * Alpha id 32 (LWOExhibitComponent). Model exhibit pedestal; empty slot-5 (0 replica bits).
 */
class ExhibitComponent : public Component {
public:
    static const uint32_t ComponentType = COMPONENT_TYPE_EXHIBIT;

    ExhibitComponent(Entity* parent);
    ~ExhibitComponent() override;

    void Serialize(RakNet::BitStream* outBitStream, bool bIsInitialUpdate, unsigned int& flags);

    int32_t GetDisplayRangeByRank() const { return m_DisplayRangeByRank; }
    void SetDisplayRangeByRank(int32_t value) { m_DisplayRangeByRank = value; }

    float GetResetTime() const { return m_ResetTime; }
    void SetResetTime(float value) { m_ResetTime = value; }

    bool GetVotingAllowed() const { return m_VotingAllowed; }
    void SetVotingAllowed(bool value) { m_VotingAllowed = value; }
private:
    int32_t m_DisplayRangeByRank = 100;
    float m_ResetTime = 30.0f;
    bool m_VotingAllowed = false;
};

#endif // EXHIBITCOMPONENT_H
