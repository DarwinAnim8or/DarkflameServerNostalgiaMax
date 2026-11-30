#ifndef BLUEPRINTCOMPONENT_H
#define BLUEPRINTCOMPONENT_H

#include "BitStream.h"
#include "dCommonVars.h"
#include "RakNetTypes.h"
#include "NiPoint3.h"
#include "Component.h"

#include <string>

class Entity;

/**
 * Alpha component id 24 (LWOBlueprintComponent). Blueprint/UGC models.
 * Replica: whole payload is construction-only (single isConstruction guard, no leading flag bit) —
 * subkey, 3 flag ints, 2 strings, 6 int64 metadata, 2 bits, 2 strings + 3 objIds, 1 bit + 2 strings + 2 vec3,
 * 2 strings + 1 bit + owner objId (see .cpp for the exact order).
 */
class BlueprintComponent : public Component {
public:
    static const uint32_t ComponentType = COMPONENT_TYPE_BLUEPRINT;

    BlueprintComponent(Entity* parent);
    ~BlueprintComponent() override;

    void Serialize(RakNet::BitStream* outBitStream, bool bIsInitialUpdate, unsigned int& flags);

    LWOOBJID GetSubkey() const { return m_Subkey; }
    void SetSubkey(const LWOOBJID& subkey) { m_Subkey = subkey; }

    LWOOBJID GetOwner() const { return m_Owner; }
    void SetOwner(const LWOOBJID& owner) { m_Owner = owner; }

    bool HasMetadata() const { return m_HasMetadata; }
    void SetHasMetadata(bool has) { m_HasMetadata = has; }

    int32_t GetMetadataFlagsA() const { return m_MetadataFlagsA; }
    int32_t GetMetadataFlagsB() const { return m_MetadataFlagsB; }
    int32_t GetMetadataFlagsC() const { return m_MetadataFlagsC; }
    void SetMetadataFlags(int32_t a, int32_t b, int32_t c) { m_MetadataFlagsA = a; m_MetadataFlagsB = b; m_MetadataFlagsC = c; m_HasMetadata = true; }

private:
    LWOOBJID m_Subkey = LWOOBJID_EMPTY;
    LWOOBJID m_Owner = LWOOBJID_EMPTY;
    bool m_HasMetadata = false;

    int32_t m_MetadataFlagsA = 0;
    int32_t m_MetadataFlagsB = 0;
    int32_t m_MetadataFlagsC = 0;
    std::wstring m_StrA;
    std::wstring m_StrB;
    int64_t m_MetadataValA = 0;
    int64_t m_MetadataValB = 0;
    int64_t m_MetadataValC = 0;
    int64_t m_MetadataValD = 0;
    int64_t m_MetadataValE = 0;
    int64_t m_InstanceCount = 0;
    bool m_BoolA = false;
    bool m_BoolB = false;
    // 0x00c5c4b0 reads these two with FUN_00d92060 = 64-bit raw reads (not strings).
    int64_t m_MetadataValF = 0;
    int64_t m_MetadataValG = 0;
    // FUN_00c3e810 = 32-bit float reads (not object ids).
    float m_MetadataFloatA = 0.0f;
    float m_MetadataFloatB = 0.0f;
    float m_MetadataFloatC = 0.0f;
    bool m_BoolC = false;
    std::wstring m_StrE;
    std::wstring m_StrF;
    NiPoint3 m_Vec3A;
    NiPoint3 m_Vec3B;
    std::wstring m_TailStrA;
    std::wstring m_TailStrB;
    bool m_BoolD = false;
    float m_TailValue = 0.0f; // trailing 32-bit read (FUN_00c3e810); not the owner id
};

#endif // BLUEPRINTCOMPONENT_H
