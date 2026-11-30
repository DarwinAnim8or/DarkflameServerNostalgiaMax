#ifndef ARCADECOMPONENT_H
#define ARCADECOMPONENT_H

#include "BitStream.h"
#include "dCommonVars.h"
#include "RakNetTypes.h"
#include "Component.h"

class Entity;

/**
 * Alpha id 29 (LWOLWOArcadeComponent). Arcade cabinet; empty slot-5 (0 replica bits).
 */
class ArcadeComponent : public Component {
public:
    static const uint32_t ComponentType = COMPONENT_TYPE_ARCADE;

    ArcadeComponent(Entity* parent);
    ~ArcadeComponent() override;

    void Serialize(RakNet::BitStream* outBitStream, bool bIsInitialUpdate, unsigned int& flags);

    bool GetStarted() const { return m_Started; }
    void SetStarted(bool value) { m_Started = value; }
private:
    bool m_Started = false;
};

#endif // ARCADECOMPONENT_H
