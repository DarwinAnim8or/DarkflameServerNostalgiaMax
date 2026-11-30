#ifndef MINIGAMECOMPONENT_H
#define MINIGAMECOMPONENT_H

#include "BitStream.h"
#include "dCommonVars.h"
#include "RakNetTypes.h"
#include "Component.h"

#include <map>
#include <vector>

class Entity;

/**
 * Alpha component id 50 (LWOMinigameComponent / LWOMiniGameControlComponent; also the zone-control id).
 * Extends the activity base client-side: replica is the activity user block
 * (hasUsers flag; if set: count u32; per user: objId 64 + 10x f32 user data).
 */
class MinigameComponent : public Component {
public:
    static const uint32_t ComponentType = COMPONENT_TYPE_MINIGAME_CONTROL;

    MinigameComponent(Entity* parent);
    ~MinigameComponent() override;

    void Serialize(RakNet::BitStream* outBitStream, bool bIsInitialUpdate, unsigned int& flags);

    void AddUser(const LWOOBJID& playerID);
    void RemoveUser(const LWOOBJID& playerID);
    bool HasUser(const LWOOBJID& playerID) const;
    void SetUserData(const LWOOBJID& playerID, int slot, float value);
    float GetUserData(const LWOOBJID& playerID, int slot) const;
    const std::vector<LWOOBJID>& GetUsers() const { return m_Users; }

private:
    std::vector<LWOOBJID> m_Users;
    std::map<LWOOBJID, std::vector<float>> m_UserData;
};

#endif // MINIGAMECOMPONENT_H
