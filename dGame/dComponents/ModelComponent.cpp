#include "ModelComponent.h"
#include "Entity.h"

ModelComponent::ModelComponent(uint32_t componentID, Entity* parent) : Component(parent)
{
	m_Position = m_Parent->GetDefaultPosition();
	m_Rotation = m_Parent->GetDefaultRotation();

	m_userModelID = m_Parent->GetVarAs<LWOOBJID>(u"userModelID");

	/*
	for (auto set : m_Parent->GetInfo().settings) {
		if (set && set->GetKey() == u"userModelID") {
			m_userModelID = std::stoull(set->GetValueAsString());
		}
	}
	*/
}

ModelComponent::~ModelComponent() {
}

void ModelComponent::Serialize(RakNet::BitStream* outBitStream, bool bIsInitialUpdate, unsigned int& flags) {
	// Alpha 0.179.12: id 42 is LWOB3BehaviorsComponent; slot-5 Unserialize (0x00c439c0) reads
	// a hasState flag bit, then behaviorState as 32 bits. (The old 1.10.64 BBB block below is kept
	// for reference but is NOT the alpha wire format.)
	//
	// legacy 1.10.64 body:
	//   outBitStream->Write1();
	//   outBitStream->Write<LWOOBJID>(m_userModelID);
	//   outBitStream->Write<int>(0);
	//   outBitStream->Write0();
	//   outBitStream->Write1(); outBitStream->Write0(); outBitStream->Write<int>(2);
	//   outBitStream->Write(m_Position); outBitStream->Write(m_Rotation);
	//   outBitStream->Write1(); outBitStream->Write<int>(0); outBitStream->Write1(); outBitStream->Write0();

	const bool hasState = bIsInitialUpdate || m_IsDirty;
	outBitStream->Write(hasState);
	if (hasState) {
		outBitStream->Write(m_BehaviorState);
		m_IsDirty = false;
	}
}
