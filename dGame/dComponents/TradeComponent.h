#ifndef TRADECOMPONENT_H
#define TRADECOMPONENT_H

#include "BitStream.h"
#include "dCommonVars.h"
#include "RakNetTypes.h"
#include "Component.h"

class Entity;

/**
 * Alpha id 94 (LWOTradeComponent). Player-local trade; empty slot-5 (0 replica bits).
 */
class TradeComponent : public Component {
public:
    static const uint32_t ComponentType = COMPONENT_TYPE_TRADE;

    TradeComponent(Entity* parent);
    ~TradeComponent() override;

    void Serialize(RakNet::BitStream* outBitStream, bool bIsInitialUpdate, unsigned int& flags);

    bool GetTradeActive() const { return m_TradeActive; }
    void SetTradeActive(bool value) { m_TradeActive = value; }

    const LWOOBJID& GetPartnerObjId() const { return m_PartnerObjId; }
    void SetPartnerObjId(LWOOBJID value) { m_PartnerObjId = value; }
private:
    bool m_TradeActive = false;
    LWOOBJID m_PartnerObjId = LWOOBJID_EMPTY;
};

#endif // TRADECOMPONENT_H
