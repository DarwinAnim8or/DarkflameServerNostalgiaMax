#ifndef OVERHEADICONCOMPONENT_H
#define OVERHEADICONCOMPONENT_H

#include "BitStream.h"
#include "dCommonVars.h"
#include "RakNetTypes.h"
#include "Component.h"

class Entity;

/**
 * Alpha id 33 (LWOOverheadIconComponent). Overhead icon; client-side auto-add, empty slot-5 (0 replica bits).
 */
class OverheadIconComponent : public Component {
public:
    static const uint32_t ComponentType = COMPONENT_TYPE_OVERHEAD_ICON;

    OverheadIconComponent(Entity* parent);
    ~OverheadIconComponent() override;

    void Serialize(RakNet::BitStream* outBitStream, bool bIsInitialUpdate, unsigned int& flags);

    int32_t GetPickType() const { return m_PickType; }
    void SetPickType(int32_t value) { m_PickType = value; }

    float GetOffset() const { return m_Offset; }
    void SetOffset(float value) { m_Offset = value; }

    bool GetIsClickable() const { return m_IsClickable; }
    void SetIsClickable(bool value) { m_IsClickable = value; }

    bool GetRotateToFace() const { return m_RotateToFace; }
    void SetRotateToFace(bool value) { m_RotateToFace = value; }
private:
    int32_t m_PickType = -1;
    float m_Offset = 0.0f;
    bool m_IsClickable = true;
    bool m_RotateToFace = false;
};

#endif // OVERHEADICONCOMPONENT_H
