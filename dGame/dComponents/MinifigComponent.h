#ifndef MINIFIGCOMPONENT_H
#define MINIFIGCOMPONENT_H

#include "BitStream.h"
#include "dCommonVars.h"
#include "RakNetTypes.h"
#include "Component.h"

class Entity;

/**
 * Alpha id 35 (LWOMinifigComponent). Minifig appearance; empty slot-5 (appearance is serialized by CHARACTER in the alpha).
 */
class MinifigComponent : public Component {
public:
    static const uint32_t ComponentType = COMPONENT_TYPE_MINIFIG;

    MinifigComponent(Entity* parent);
    ~MinifigComponent() override;

    void Serialize(RakNet::BitStream* outBitStream, bool bIsInitialUpdate, unsigned int& flags);

    int32_t GetHairColor() const { return m_HairColor; }
    void SetHairColor(int32_t value) { m_HairColor = value; }

    int32_t GetHairStyle() const { return m_HairStyle; }
    void SetHairStyle(int32_t value) { m_HairStyle = value; }

    int32_t GetHeadType() const { return m_HeadType; }
    void SetHeadType(int32_t value) { m_HeadType = value; }

    int32_t GetHeadColor() const { return m_HeadColor; }
    void SetHeadColor(int32_t value) { m_HeadColor = value; }

    int32_t GetBody() const { return m_Body; }
    void SetBody(int32_t value) { m_Body = value; }

    int32_t GetLegs() const { return m_Legs; }
    void SetLegs(int32_t value) { m_Legs = value; }

    int32_t GetChestDecal() const { return m_ChestDecal; }
    void SetChestDecal(int32_t value) { m_ChestDecal = value; }

    int32_t GetEyebrowStyle() const { return m_EyebrowStyle; }
    void SetEyebrowStyle(int32_t value) { m_EyebrowStyle = value; }

    int32_t GetEyesStyle() const { return m_EyesStyle; }
    void SetEyesStyle(int32_t value) { m_EyesStyle = value; }

    int32_t GetMouthStyle() const { return m_MouthStyle; }
    void SetMouthStyle(int32_t value) { m_MouthStyle = value; }
private:
    int32_t m_HairColor = -1;
    int32_t m_HairStyle = -1;
    int32_t m_HeadType = -1;
    int32_t m_HeadColor = -1;
    int32_t m_Body = -1;
    int32_t m_Legs = -1;
    int32_t m_ChestDecal = -1;
    int32_t m_EyebrowStyle = -1;
    int32_t m_EyesStyle = -1;
    int32_t m_MouthStyle = -1;
};

#endif // MINIFIGCOMPONENT_H
