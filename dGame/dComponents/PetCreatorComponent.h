#ifndef PETCREATORCOMPONENT_H
#define PETCREATORCOMPONENT_H

#include "BitStream.h"
#include "dCommonVars.h"
#include "RakNetTypes.h"
#include "Component.h"

class Entity;

/**
 * Alpha id 37 (LWOPetCreatorComponent). Pet nest; empty slot-5 (0 replica bits).
 */
class PetCreatorComponent : public Component {
public:
    static const uint32_t ComponentType = COMPONENT_TYPE_PET_CREATOR;

    PetCreatorComponent(Entity* parent);
    ~PetCreatorComponent() override;

    void Serialize(RakNet::BitStream* outBitStream, bool bIsInitialUpdate, unsigned int& flags);

    uint32_t GetElementalType() const { return m_ElementalType; }
    void SetElementalType(uint32_t value) { m_ElementalType = value; }
private:
    uint32_t m_ElementalType = 0;
};

#endif // PETCREATORCOMPONENT_H
