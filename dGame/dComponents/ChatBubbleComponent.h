#ifndef CHATBUBBLECOMPONENT_H
#define CHATBUBBLECOMPONENT_H

#include "BitStream.h"
#include "dCommonVars.h"
#include "RakNetTypes.h"
#include "Component.h"

class Entity;

/**
 * Alpha id 80 (LWOChatBubbleComponent). Player-local chat bubble; empty slot-5 (0 replica bits).
 */
class ChatBubbleComponent : public Component {
public:
    static const uint32_t ComponentType = COMPONENT_TYPE_CHAT_BUBBLE;

    ChatBubbleComponent(Entity* parent);
    ~ChatBubbleComponent() override;

    void Serialize(RakNet::BitStream* outBitStream, bool bIsInitialUpdate, unsigned int& flags);


private:

};

#endif // CHATBUBBLECOMPONENT_H
