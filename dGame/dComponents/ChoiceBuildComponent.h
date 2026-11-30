#ifndef CHOICEBUILDCOMPONENT_H
#define CHOICEBUILDCOMPONENT_H

#include "BitStream.h"
#include "dCommonVars.h"
#include "RakNetTypes.h"
#include "Component.h"

#include <vector>

class Entity;

/**
 * Alpha component id 52 (LWOChoiceBuildComponent). Choice-build objects (pick one of several builds).
 * Replica: hasData flag; if set: stateId i32, selectedBuildID i64, reserved i64.
 */
class ChoiceBuildComponent : public Component {
public:
    static const uint32_t ComponentType = COMPONENT_TYPE_CHOICE_BUILD;

    ChoiceBuildComponent(Entity* parent, int32_t componentId = 0);
    ~ChoiceBuildComponent() override;

    void Serialize(RakNet::BitStream* outBitStream, bool bIsInitialUpdate, unsigned int& flags);

    int32_t GetBuildState() const { return m_BuildState; }
    void SetBuildState(int32_t state);

    LWOOBJID GetSelectedBuildID() const { return m_SelectedBuildID; }
    void SetSelectedBuildID(const LWOOBJID& id);

    const std::vector<int32_t>& GetSelections() const { return m_Selections; }

private:
    int32_t m_BuildState = 0;
    LWOOBJID m_SelectedBuildID = LWOOBJID_EMPTY;
    int64_t m_Reserved = 0;
    std::vector<int32_t> m_Selections;
    bool m_IsDirty = false;
};

#endif // CHOICEBUILDCOMPONENT_H
