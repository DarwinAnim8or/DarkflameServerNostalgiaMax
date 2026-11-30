#ifndef PATHFINDINGCONTROLCOMPONENT_H
#define PATHFINDINGCONTROLCOMPONENT_H

#include "BitStream.h"
#include "dCommonVars.h"
#include "RakNetTypes.h"
#include "Component.h"

class Entity;

/**
 * Alpha id 86 (LWOPathfindingControlComponent). AI pathfinding control; empty slot-5 (0 replica bits).
 */
class PathfindingControlComponent : public Component {
public:
    static const uint32_t ComponentType = COMPONENT_TYPE_PATHFINDING_CONTROL;

    PathfindingControlComponent(Entity* parent);
    ~PathfindingControlComponent() override;

    void Serialize(RakNet::BitStream* outBitStream, bool bIsInitialUpdate, unsigned int& flags);

    float GetTetherRadius() const { return m_TetherRadius; }
    void SetTetherRadius(float value) { m_TetherRadius = value; }
private:
    float m_TetherRadius = -1.0f;
};

#endif // PATHFINDINGCONTROLCOMPONENT_H
