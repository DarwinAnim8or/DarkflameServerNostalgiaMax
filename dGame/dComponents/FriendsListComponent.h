#ifndef FRIENDSLISTCOMPONENT_H
#define FRIENDSLISTCOMPONENT_H

#include "BitStream.h"
#include "dCommonVars.h"
#include "RakNetTypes.h"
#include "Component.h"

class Entity;

/**
 * Alpha id 81 (LWOFriendsListComponent). Player-local friends list; empty slot-5 (0 replica bits).
 */
class FriendsListComponent : public Component {
public:
    static const uint32_t ComponentType = COMPONENT_TYPE_FRIENDS_LIST;

    FriendsListComponent(Entity* parent);
    ~FriendsListComponent() override;

    void Serialize(RakNet::BitStream* outBitStream, bool bIsInitialUpdate, unsigned int& flags);


private:

};

#endif // FRIENDSLISTCOMPONENT_H
