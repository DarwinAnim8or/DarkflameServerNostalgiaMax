#pragma once

#include <string>
#include <vector>

#include "BitStream.h"

#include "NiPoint3.h"
#include "dCommonVars.h"

namespace GameMessages
{
	class PropertyDataMessage final
	{
	public:
	    explicit PropertyDataMessage(uint32_t mapID);

		void Serialize(RakNet::BitStream& stream) const;

		LWOOBJID PropertyId = LWOOBJID_EMPTY;
		std::string OwnerName = "";
		LWOOBJID OwnerId = LWOOBJID_EMPTY;

		// Temporary values
		uint64_t TemplateID = 25166;
		uint16_t ZoneId = 1150;
		uint16_t VendorMapId = 1100;
		uint32_t CloneId = 1;
		std::string SpawnName = "AGSmallProperty";

		std::string Name = "";
		std::string Description = "";

		uint32_t RentDuration = 1;
		uint32_t DurationType = 0;
		uint64_t ClaimedTime = 0;

		uint32_t ModerationStatus = 0;
		std::string ModerationText = "";

		NiPoint3 ZonePosition = { 548.0f, 406.0f, 178.0f };
		char PrivacyOption = 0;
		float MaxBuildHeight = 128.0f;
		std::vector<NiPoint3> Paths = {};
	};
}