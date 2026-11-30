#ifndef GHOSTCOMPONENT_H
#define GHOSTCOMPONENT_H

#include "BitStream.h"
#include "dCommonVars.h"
#include "RakNetTypes.h"
#include "Component.h"

class Entity;

/**
 * Alpha id 8 (LWOGhostComponent). Ghosting/visibility; client-side auto-add, empty slot-5 (0 replica bits).
 */
class GhostComponent : public Component {
public:
    static const uint32_t ComponentType = COMPONENT_TYPE_GHOST;

    GhostComponent(Entity* parent);
    ~GhostComponent() override;

    void Serialize(RakNet::BitStream* outBitStream, bool bIsInitialUpdate, unsigned int& flags);

    bool GetEnabled() const { return m_Enabled; }
    void SetEnabled(bool value) { m_Enabled = value; }

    bool GetGMInvis() const { return m_GMInvis; }
    void SetGMInvis(bool value) { m_GMInvis = value; }
private:
    bool m_Enabled = true;
    bool m_GMInvis = false;
};

#endif // GHOSTCOMPONENT_H
