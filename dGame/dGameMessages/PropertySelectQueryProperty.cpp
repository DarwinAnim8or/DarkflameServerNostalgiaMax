#include "PropertySelectQueryProperty.h"

static void WriteWString(RakNet::BitStream& stream, const std::string& value)
{
	stream.Write(static_cast<uint32_t>(value.size()));
	for (const auto character : value) {
		// Player text can hold UTF-8, which ASCIIToUTF16 asserts on.
		const auto byte = static_cast<uint8_t>(character);
		stream.Write(static_cast<uint16_t>(byte < 0x80 ? byte : '?'));
	}
}

void PropertySelectQueryProperty::Serialize(RakNet::BitStream& stream) const
{
	stream.Write(PropertyId);
	stream.Write(CloneId);
	stream.Write(OwnerId);
	WriteWString(stream, OwnerName);
	WriteWString(stream, Name);
	WriteWString(stream, Description);
	stream.Write(Reputation);
	stream.Write(IsBestFriend);
	stream.Write(IsFriend);
	stream.Write(IsGuildmate);
	stream.Write(IsModerated);
	stream.Write(Visitors);
}
