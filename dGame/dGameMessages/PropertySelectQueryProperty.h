#pragma once

#include "Entity.h"

/**
 * One property in PropertySelectQuery, as the alpha client reads it (Deserialize 0x00b6eae0)
 */
class PropertySelectQueryProperty final
{
public:
	void Serialize(RakNet::BitStream& stream) const;

	LWOOBJID PropertyId = LWOOBJID_EMPTY;
	LWOCLONEID CloneId = LWOCLONEID_INVALID;
	LWOOBJID OwnerId = LWOOBJID_EMPTY;
	std::string OwnerName = "";
	std::string Name = "";
	std::string Description = "";
	float Reputation = 0.0f;
	bool IsBestFriend = false;
	bool IsFriend = false;
	bool IsGuildmate = false;
	bool IsModerated = false; // false shows the property as under moderation
	uint32_t Visitors = 0;
};
