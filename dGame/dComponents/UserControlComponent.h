#ifndef USERCONTROLCOMPONENT_H
#define USERCONTROLCOMPONENT_H

#include "BitStream.h"
#include "dCommonVars.h"
#include "RakNetTypes.h"
#include "Component.h"

class Entity;

/**
 * Alpha id 95 (LWOUserControlComponent). Player-local input control; empty slot-5 (0 replica bits).
 */
class UserControlComponent : public Component {
public:
    static const uint32_t ComponentType = COMPONENT_TYPE_USER_CONTROL;

    UserControlComponent(Entity* parent);
    ~UserControlComponent() override;

    void Serialize(RakNet::BitStream* outBitStream, bool bIsInitialUpdate, unsigned int& flags);

    bool GetFreeCamera() const { return m_FreeCamera; }
    void SetFreeCamera(bool value) { m_FreeCamera = value; }

    bool GetCameraLocked() const { return m_CameraLocked; }
    void SetCameraLocked(bool value) { m_CameraLocked = value; }
private:
    bool m_FreeCamera = true;
    bool m_CameraLocked = true;
};

#endif // USERCONTROLCOMPONENT_H
