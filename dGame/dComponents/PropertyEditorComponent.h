#ifndef PROPERTYEDITORCOMPONENT_H
#define PROPERTYEDITORCOMPONENT_H

#include "BitStream.h"
#include "dCommonVars.h"
#include "RakNetTypes.h"
#include "Component.h"

class Entity;

/**
 * Alpha id 88 (LWOPropertyEditorComponent). Player-local property editor; empty slot-5 (0 replica bits).
 */
class PropertyEditorComponent : public Component {
public:
    static const uint32_t ComponentType = COMPONENT_TYPE_PROPERTY_EDITOR;

    PropertyEditorComponent(Entity* parent);
    ~PropertyEditorComponent() override;

    void Serialize(RakNet::BitStream* outBitStream, bool bIsInitialUpdate, unsigned int& flags);

    const LWOOBJID& GetPropertyObjId() const { return m_PropertyObjId; }
    void SetPropertyObjId(LWOOBJID value) { m_PropertyObjId = value; }
private:
    LWOOBJID m_PropertyObjId = LWOOBJID_EMPTY;
};

#endif // PROPERTYEDITORCOMPONENT_H
