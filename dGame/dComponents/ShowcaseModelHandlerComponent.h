#ifndef SHOWCASEMODELHANDLERCOMPONENT_H
#define SHOWCASEMODELHANDLERCOMPONENT_H

#include "BitStream.h"
#include "dCommonVars.h"
#include "RakNetTypes.h"
#include "Component.h"

class Entity;

/**
 * Alpha id 62 (LWOShowcaseModelHandlerComponent). Showcase model handler; empty slot-5 (0 replica bits).
 */
class ShowcaseModelHandlerComponent : public Component {
public:
    static const uint32_t ComponentType = COMPONENT_TYPE_SHOWCASE_MODEL_HANDLER;

    ShowcaseModelHandlerComponent(Entity* parent);
    ~ShowcaseModelHandlerComponent() override;

    void Serialize(RakNet::BitStream* outBitStream, bool bIsInitialUpdate, unsigned int& flags);

    int32_t GetShowcaseMissionID() const { return m_ShowcaseMissionID; }
    void SetShowcaseMissionID(int32_t value) { m_ShowcaseMissionID = value; }

    bool GetMissionResolved() const { return m_MissionResolved; }
    void SetMissionResolved(bool value) { m_MissionResolved = value; }
private:
    int32_t m_ShowcaseMissionID = -1;
    bool m_MissionResolved = false;
};

#endif // SHOWCASEMODELHANDLERCOMPONENT_H
