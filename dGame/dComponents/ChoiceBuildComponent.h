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
 * Replica: hasData flag; if set: stateId i32, selectedBuildID i64, builder i64.
 *
 * Flow (client side from LWOChoiceBuildComponent, 0x00c73e20 and friends):
 *  1. The player uses the activator (RequestUse). The server names the player as builder (replica +0x50) and sends
 *     EnableActivity(true), which opens choicebuild.gfx (DisplayChoiceWindow 0x00c74c10).
 *  2. The player confirms a choice: ChoiceBuildSelectionConfirmed (915) {u32 index (0-based), u64 builder}.
 *  3. The server spawns selections[index] as a child of the activator, replicates it as selectedBuildID and sets
 *     state 1 (hides the activator model). When the child renders, the client sends RebuildStart (185) to it.
 *  4. When the spawned quick build is gone (reset after its reset_time, or cancelled), state goes back to 0.
 */
class ChoiceBuildComponent : public Component {
public:
    static const uint32_t ComponentType = COMPONENT_TYPE_CHOICE_BUILD;

    ChoiceBuildComponent(Entity* parent, int32_t componentId = 0);
    ~ChoiceBuildComponent() override;

    void Serialize(RakNet::BitStream* outBitStream, bool bIsInitialUpdate, unsigned int& flags);
    void Update(float deltaTime) override;
    void OnUse(Entity* originator) override;

    /** ChoiceBuildSelectionConfirmed (915) from the builder's client. */
    void HandleSelectionConfirmed(Entity* player, uint32_t index);

    /** TerminateInteraction (339): the player closed the choice window without picking. */
    void HandleTerminateInteraction(Entity* player);

    int32_t GetBuildState() const { return m_BuildState; }
    void SetBuildState(int32_t state);

    LWOOBJID GetSelectedBuildID() const { return m_SelectedBuildID; }
    void SetSelectedBuildID(const LWOOBJID& id);

    const std::vector<int32_t>& GetSelections() const { return m_Selections; }

private:
    /** Back to the idle state: no selection, no builder, activator model shown. */
    void ResetChoice();

    int32_t m_BuildState = 0;
    LWOOBJID m_SelectedBuildID = LWOOBJID_EMPTY;
    LWOOBJID m_Builder = LWOOBJID_EMPTY;
    int32_t m_SelectedIndex = -1;
    int32_t m_ImaginationOverride = -1;
    std::vector<int32_t> m_Selections;
    bool m_IsDirty = false;

    /** Seconds the window has been open without a pick; frees the activator if the player walked away. */
    float m_PendingTime = 0.0f;
};

#endif // CHOICEBUILDCOMPONENT_H
