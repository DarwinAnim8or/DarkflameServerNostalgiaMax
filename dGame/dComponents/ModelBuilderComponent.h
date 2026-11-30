#ifndef MODELBUILDERCOMPONENT_H
#define MODELBUILDERCOMPONENT_H

#include "BitStream.h"
#include "dCommonVars.h"
#include "RakNetTypes.h"
#include "Component.h"

class Entity;

/**
 * Alpha id 38 (LWOModelBuilderComponent). Model builder; empty slot-5 (0 replica bits).
 */
class ModelBuilderComponent : public Component {
public:
    static const uint32_t ComponentType = COMPONENT_TYPE_MODEL_BUILDER;

    ModelBuilderComponent(Entity* parent);
    ~ModelBuilderComponent() override;

    void Serialize(RakNet::BitStream* outBitStream, bool bIsInitialUpdate, unsigned int& flags);

    float GetBuildProgress() const { return m_BuildProgress; }
    void SetBuildProgress(float value) { m_BuildProgress = value; }

    int32_t GetActiveModelId() const { return m_ActiveModelId; }
    void SetActiveModelId(int32_t value) { m_ActiveModelId = value; }
private:
    float m_BuildProgress = -1.0f;
    int32_t m_ActiveModelId = -1;
};

#endif // MODELBUILDERCOMPONENT_H
