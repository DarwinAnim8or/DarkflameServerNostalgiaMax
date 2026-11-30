#include "BlueprintComponent.h"
#include "Entity.h"

BlueprintComponent::BlueprintComponent(Entity* parent) : Component(parent) {
    m_Subkey = parent->GetVarAs<LWOOBJID>(u"u_subkey");
    m_Owner = parent->GetVarAs<LWOOBJID>(u"u_owner");
}

BlueprintComponent::~BlueprintComponent() {
}

// Alpha ReadWString (FUN_00d843f0): u32 length + wchar chars.
static void WriteWString32(RakNet::BitStream* outBitStream, const std::wstring& str) {
    outBitStream->Write(static_cast<uint32_t>(str.size()));
    for (const auto c : str) {
        outBitStream->Write(static_cast<uint16_t>(c));
    }
}


void BlueprintComponent::Serialize(RakNet::BitStream* outBitStream, bool bIsInitialUpdate, unsigned int& flags) {
    // LWOBlueprintComponent::Unserialize (0x00c5c4b0, Ghidra-verified): construction-only, no leading flag.
    // Strings (FUN_00d843f0) are a u32 length + UTF-16 chars; vec3 (FUN_00d920a0) is 96 bits.
    if (!bIsInitialUpdate) return;

    outBitStream->Write(m_Subkey);          // 64
    outBitStream->Write(m_MetadataFlagsA);  // 32
    outBitStream->Write(m_MetadataFlagsB);  // 32
    outBitStream->Write(m_MetadataFlagsC);  // 32
    WriteWString32(outBitStream, m_StrA);
    WriteWString32(outBitStream, m_StrB);
    outBitStream->Write(m_MetadataValA);    // 64
    outBitStream->Write(m_MetadataValB);    // 64
    outBitStream->Write(m_MetadataValC);    // 64
    outBitStream->Write(m_MetadataValD);    // 64
    outBitStream->Write(m_MetadataValE);    // 64
    outBitStream->Write(m_InstanceCount);   // 64
    outBitStream->Write(m_BoolA);           // 1
    outBitStream->Write(m_BoolB);           // 1
    outBitStream->Write(m_MetadataValF);    // 64 (FUN_00d92060)
    outBitStream->Write(m_MetadataValG);    // 64 (FUN_00d92060)
    outBitStream->Write(m_MetadataFloatA);  // 32 (FUN_00c3e810)
    outBitStream->Write(m_MetadataFloatB);  // 32
    outBitStream->Write(m_MetadataFloatC);  // 32
    outBitStream->Write(m_BoolC);           // 1
    WriteWString32(outBitStream, m_StrE);
    WriteWString32(outBitStream, m_StrF);
    outBitStream->Write(m_Vec3A.x);
    outBitStream->Write(m_Vec3A.y);
    outBitStream->Write(m_Vec3A.z);
    outBitStream->Write(m_Vec3B.x);
    outBitStream->Write(m_Vec3B.y);
    outBitStream->Write(m_Vec3B.z);
    WriteWString32(outBitStream, m_TailStrA);
    WriteWString32(outBitStream, m_TailStrB);
    outBitStream->Write(m_BoolD);           // 1
    outBitStream->Write(m_TailValue);       // 32 (FUN_00c3e810)
}
