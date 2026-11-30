#ifndef CHANGELINGBUILDCOMPONENT_H
#define CHANGELINGBUILDCOMPONENT_H

#include "BitStream.h"
#include "dCommonVars.h"
#include "RakNetTypes.h"
#include "Component.h"

class Entity;

/**
 * Alpha id 51 (LWOChangelingBuildComponent). Changeling build; empty slot-5 (0 replica bits).
 */
class ChangelingBuildComponent : public Component {
public:
    static const uint32_t ComponentType = COMPONENT_TYPE_CHANGELING_BUILD;

    ChangelingBuildComponent(Entity* parent);
    ~ChangelingBuildComponent() override;

    void Serialize(RakNet::BitStream* outBitStream, bool bIsInitialUpdate, unsigned int& flags);

    int32_t GetBuildState() const { return m_BuildState; }
    void SetBuildState(int32_t value) { m_BuildState = value; }

private:
    int32_t m_BuildState = 0;
};

#endif // CHANGELINGBUILDCOMPONENT_H
