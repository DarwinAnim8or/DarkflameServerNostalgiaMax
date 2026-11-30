#ifndef PETCONTROLCOMPONENT_H
#define PETCONTROLCOMPONENT_H

#include "BitStream.h"
#include "dCommonVars.h"
#include "RakNetTypes.h"
#include "Component.h"

class Entity;

/**
 * Alpha id 34 (LWOPetControlComponent). Player-local pet control; empty slot-5 (0 replica bits).
 */
class PetControlComponent : public Component {
public:
    static const uint32_t ComponentType = COMPONENT_TYPE_PET_CONTROL;

    PetControlComponent(Entity* parent);
    ~PetControlComponent() override;

    void Serialize(RakNet::BitStream* outBitStream, bool bIsInitialUpdate, unsigned int& flags);

    const LWOOBJID& GetSelectedPetId() const { return m_SelectedPetId; }
    void SetSelectedPetId(LWOOBJID value) { m_SelectedPetId = value; }
private:
    LWOOBJID m_SelectedPetId = LWOOBJID_EMPTY;
};

#endif // PETCONTROLCOMPONENT_H
