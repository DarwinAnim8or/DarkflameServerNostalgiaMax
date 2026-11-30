#ifndef PETTAMINGCOMPONENT_H
#define PETTAMINGCOMPONENT_H

#include "BitStream.h"
#include "dCommonVars.h"
#include "RakNetTypes.h"
#include "Component.h"

class Entity;

/**
 * Alpha id 87 (LWOPlayerPetTamingComponent). Player-local pet taming minigame; empty slot-5 (0 replica bits).
 */
class PetTamingComponent : public Component {
public:
    static const uint32_t ComponentType = COMPONENT_TYPE_PLAYER_PET_TAMING;

    PetTamingComponent(Entity* parent);
    ~PetTamingComponent() override;

    void Serialize(RakNet::BitStream* outBitStream, bool bIsInitialUpdate, unsigned int& flags);

    const LWOOBJID& GetTargetPetId() const { return m_TargetPetId; }
    void SetTargetPetId(LWOOBJID value) { m_TargetPetId = value; }

    int32_t GetTamingState() const { return m_TamingState; }
    void SetTamingState(int32_t value) { m_TamingState = value; }
private:
    LWOOBJID m_TargetPetId = LWOOBJID_EMPTY;
    int32_t m_TamingState = -1;
};

#endif // PETTAMINGCOMPONENT_H
