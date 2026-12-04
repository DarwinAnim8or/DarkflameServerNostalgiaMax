#include "PropertyDataMessage.h"

#include "GeneralUtils.h"

#include "Game.h"
#include "dLogger.h"
#include "CDClientManager.h"

void GameMessages::PropertyDataMessage::Serialize(RakNet::BitStream& stream) const
{
	// Alpha DownloadPropertyData (652, Deserialize 0x00b4a6f0 -> FUN_00d1cdf0).
	// Wire order matches the alpha client's Deserialize (all 40 fields, including R-only fields
	// that the client's stubbed Serialize omits). See reference_only/gamemessages/serialization/0500-0749.md.
	auto writeWString = [&stream](const std::string& value) {
		const auto utf16 = GeneralUtils::ASCIIToUTF16(value);
		stream.Write<uint32_t>(static_cast<uint32_t>(utf16.size()));
		for (uint32_t i = 0; i < utf16.size(); ++i) {
			stream.Write<uint16_t>(static_cast<uint16_t>(utf16[i]));
		}
	};

	stream.Write<uint64_t>(PropertyId);                                //  1: +0x00 u64 property id
	stream.Write<uint64_t>(TemplateID);                                //  2: +0x08 u64 template id (u64 in alpha)
	stream.Write<uint16_t>(ZoneId);                                    //  3: +0x10 u16 map id
	stream.Write<uint16_t>(VendorMapId);                               //  4: +0x12 u16 vendor map id
	stream.Write<uint32_t>(CloneId);                                   //  5: +0x14 u32 clone id

	writeWString(Name);                                                //  6: +0x18 wstring name
	writeWString(Description);                                         //  7: +0x40 wstring description
	writeWString(OwnerName);                                           //  8: +0x68 wstring owner name

	stream.Write<LWOOBJID>(OwnerId);                                   //  9: +0x90 u64 owner id

	stream.Write<uint32_t>(0);                                         // 10: +0xa0 u32 type
	stream.Write<uint32_t>(0);                                         // 11: +0xa4 u32 sizecode / zone code
	stream.Write<uint32_t>(0);                                         // 12: +0xa8 u32 minimum price
	stream.Write<uint32_t>(RentDuration);                              // 13: +0xac u32 rent duration

	stream.Write<uint64_t>(ClaimedTime);                               // 14: +0xb8 u64 timestamp / rent due
	stream.Write<uint64_t>(0);                                         // 15: +0xc8 u64
	stream.Write<uint32_t>(1);                                         // 16: +0xd0 u32
	stream.Write<uint64_t>(0);                                         // 17: +0xd8 u64

	writeWString(SpawnName);                                           // 18: +0xfc wstring spawn name
	writeWString("");                                                  // 19: +0x130 wstring
	writeWString("");                                                  // 20: +0x158 wstring

	stream.Write<uint32_t>(DurationType);                              // 21: +0xb0 u32 duration type
	stream.Write<uint32_t>(1);                                         // 22: +0xd4 u32
	stream.Write<uint32_t>(1);                                         // 23: +0xe0 u32
	stream.Write<uint8_t>(static_cast<uint8_t>(PrivacyOption));        // 24: +0xe4 u8 privacy option

	stream.Write<uint32_t>(0);                                         // 25: +0x180 u32
	stream.Write<uint32_t>(0);                                         // 26: +0x184 u32
	stream.Write<uint32_t>(1);                                         // 27: +0x188 u32 (R-only)
	stream.Write<uint64_t>(0);                                         // 28: +0x98  u64 (R-only)
	stream.Write<uint32_t>(ModerationStatus);                          // 29: +0x18c u32 (R-only, moderation status)
	writeWString(ModerationText);                                      // 30: +0x190 wstring (moderation text)
	stream.Write<uint32_t>(0);                                         // 31: +0x1b8 u32 (R-only)
	stream.Write<uint64_t>(0);                                         // 32: +0x1c0 u64 (R-only)
	stream.Write<uint32_t>(1);                                         // 33: +0xc0  u32 (R-only)
	stream.Write<uint32_t>(1);                                         // 34: +0xe8  u32 (R-only)

	stream.Write<float>(ZonePosition.x);                               // 35: +0xec  f32 (R-only)
	stream.Write<float>(ZonePosition.y);                               // 36: +0xf0  f32 (R-only)
	stream.Write<float>(ZonePosition.z);                               // 37: +0xf4  f32 (R-only)
	stream.Write<float>(MaxBuildHeight);                               // 38: +0xf8  f32 (R-only)

	stream.Write<uint64_t>(ClaimedTime);                               // 39: +0x1c8 u64 (R-only)

	stream.Write<uint32_t>(static_cast<uint32_t>(Paths.size()));       // 40: vector @+0x124 count

	for (const auto& path : Paths)
	{
		stream.Write<float>(path.x);
		stream.Write<float>(path.y);
		stream.Write<float>(path.z);
	}
}

GameMessages::PropertyDataMessage::PropertyDataMessage(uint32_t mapID) {
	ZoneId = static_cast<uint16_t>(mapID);

	auto entries = CDClientManager::Instance()->GetTable<CDPropertyTemplateTable>("PropertyTemplate")->GetEntries();

	for (const auto& en : entries) {
		if (en.mapID != mapID) continue;

		TemplateID = en.id;
		ZoneId = static_cast<uint16_t>(en.mapID);
		VendorMapId = static_cast<uint16_t>(en.vendorMapID);
		SpawnName = en.spawnName;
		Name = en.name;
		Description = en.description;
		RentDuration = en.rentDuration > 0 ? static_cast<uint32_t>(en.rentDuration) : 1;
		DurationType = static_cast<uint32_t>(en.durationType);
		ZonePosition = { en.zoneX, en.zoneY, en.zoneZ };
		if (en.maxBuildHeight > 0.0f) {
			MaxBuildHeight = en.maxBuildHeight;
		}

		break;
	}
}
