#include "CharacterComponent.h"
#include <BitStream.h>
#include <cmath>
#include "tinyxml2.h"
#include "Game.h"
#include "dLogger.h"
#include "GeneralUtils.h"
#include "dServer.h"
#include "dZoneManager.h"
#include "CDClientManager.h"
#include "InventoryComponent.h"
#include "Item.h"
#include <algorithm>
#include "ControllablePhysicsComponent.h"
#include "EntityManager.h"
#include "PossessorComponent.h"
#include "VehiclePhysicsComponent.h"
#include "GameMessages.h"
#include "Database.h"

CharacterComponent::CharacterComponent(Entity* parent, Character* character) : Component(parent) {
	m_Character = character;

	m_IsRacing = false;
	m_IsGM = false;
	m_IsLanding = false;
	m_IsLEGOClubMember = true;
	m_Level = 1;

	m_DirtyCurrentActivity = false;
	m_DirtyGMInfo = false;
	m_DirtySocialInfo = false;
	m_GuildID = LWOOBJID_EMPTY;
	LoadGuildFromDatabase();

	m_PvpEnabled = false;
	m_GMLevel = character->GetGMLevel();

	m_EditorEnabled = false;
	m_EditorLevel = m_GMLevel;

	m_CurrentActivity = 0;
	m_CountryCode = 0;
	m_LastUpdateTimestamp = std::time(nullptr);

	LoadFromXML();

	//Check to see if we're landing:
	if (character->GetZoneID() != Game::server->GetZoneID()) {
		m_IsLanding = true;
	}
    
	if (LandingAnimDisabled(character->GetZoneID()) || LandingAnimDisabled(Game::server->GetZoneID()) || m_LastRocketConfig.empty()) {
		m_IsLanding = false; //Don't make us land on VE/minigames lol
	}
}

bool CharacterComponent::LandingAnimDisabled(int zoneID) {
	switch (zoneID) {
	case 0:
	case 556:
	case 1001:
	case 1101:
	case 1202:
	case 1203:
	case 1204:
	case 1301:
	case 1302:
	case 1303:
	case 1401:
	case 1402:
	case 1403:
	case 1603:
	case 2001:
		return true;

	default:
		return false;
	}

	return false;
}

CharacterComponent::~CharacterComponent() {
}

/*
charactercomponent (in alpha)
    no claim codes
    no lego score
    no f2p
    after property last display time, flagged size 2 bytes size wstring player last custom build parts
    after the above flagged wstring, flagged object ID of some kind
    no lego club member bit
*/
void CharacterComponent::Serialize(RakNet::BitStream* outBitStream, bool bIsInitialUpdate, unsigned int& flags) {
    if (bIsInitialUpdate) {
        outBitStream->Write(m_Character->GetHairColor());
        outBitStream->Write(m_Character->GetHairStyle());
        outBitStream->Write<uint32_t>(0); // Default "head"
        outBitStream->Write(m_Character->GetShirtColor());
        outBitStream->Write(m_Character->GetPantsColor());
        outBitStream->Write(m_Character->GetShirtStyle());
        outBitStream->Write<uint32_t>(0); // Default "head color"
        outBitStream->Write(m_Character->GetEyebrows());
        outBitStream->Write(m_Character->GetEyes());
        outBitStream->Write(m_Character->GetMouth());
        outBitStream->Write<uint64_t>(0);                 // AccountID, trying out if 0 works.
        outBitStream->Write(m_Character->GetLastLogin()); // Last login
        outBitStream->Write<uint64_t>(0);                 //"prop mod last display time"

        // Alpha LWOCharacterComponent::Unserialize (0x00c6acb0): a bit stored at +0x230 (the landing flag), then if set a
        // u16 length and that many wchars stored at +0x12c, the last custom build the client reads back with
        // GetLastCustomBuild. LWORocketLandingComponent::CreateTempRocket (0x00d44e50) builds the landing rocket
        // (LOT 6416) from that string. Always writing 0 meant the landing never played after a rocket trip.
        const bool landing = m_IsLanding && !m_LastRocketConfig.empty();
        outBitStream->Write(landing);
        if (landing) {
            const auto count = static_cast<uint16_t>(std::min<size_t>(m_LastRocketConfig.size(), 0xFFFF));
            outBitStream->Write(count);
            for (uint16_t i = 0; i < count; i++) outBitStream->Write(static_cast<uint16_t>(m_LastRocketConfig[i]));
        }

        LWOOBJID possessedObjectMaybe = LWOOBJID_EMPTY; //Init to empty.
        outBitStream->Write(possessedObjectMaybe != LWOOBJID_EMPTY); // writes 0
        if (possessedObjectMaybe != LWOOBJID_EMPTY)
            outBitStream->Write(possessedObjectMaybe);
    }

    outBitStream->Write(m_DirtyGMInfo || bIsInitialUpdate);
    if (m_DirtyGMInfo || bIsInitialUpdate) {
        outBitStream->Write(m_PvpEnabled);
        outBitStream->Write(m_IsGM);
        outBitStream->Write<uint8_t>(static_cast<uint8_t>(m_GMLevel)); // 8 bits, NOT 32!
        outBitStream->Write(m_EditorEnabled);
        outBitStream->Write<uint8_t>(static_cast<uint8_t>(m_EditorLevel)); // 8 bits, NOT 32!
        m_DirtyGMInfo = false;
    }

    outBitStream->Write(m_DirtyCurrentActivity);
    if (m_DirtyCurrentActivity)
        outBitStream->Write(m_CurrentActivity);

    // Only send the guild block when there is something to say: on the initial update a guildless
    // player keeps the old behaviour (flag 0), which is what the client saw before guilds existed.
    const bool writeSocial = m_DirtySocialInfo || (bIsInitialUpdate && m_GuildID != LWOOBJID_EMPTY);
    outBitStream->Write(writeSocial);
    if (writeSocial) {
        outBitStream->Write(m_GuildID);
        const auto length = static_cast<unsigned char>(std::min<size_t>(m_GuildName.size(), 0xFF));
        outBitStream->Write<unsigned char>(length);
        for (unsigned char i = 0; i < length; i++) outBitStream->Write<uint16_t>(static_cast<uint16_t>(m_GuildName[i]));
        m_DirtySocialInfo = false;
    }
}

bool CharacterComponent::GetPvpEnabled() const
{
	return m_PvpEnabled;
}

void CharacterComponent::SetPvpEnabled(const bool value)
{
	m_DirtyGMInfo = true;
	
	m_PvpEnabled = value;
}

void CharacterComponent::HandleLevelUp()
{
    //level rewards like items or speed boosts don't exist in alpha


	//auto* rewardsTable = CDClientManager::Instance()->GetTable<CDRewar>("Rewards");

	//const auto& rewards = rewardsTable->GetByLevelID(m_Level);
 //   bool rewardingItem = rewards.size() > 0;

	//auto* parent = m_Character->GetEntity();

	//if (parent == nullptr)
	//{
	//	return;
	//}

	//auto* inventoryComponent = parent->GetComponent<InventoryComponent>();
	//auto* controllablePhysicsComponent = parent->GetComponent<ControllablePhysicsComponent>();

	//if (inventoryComponent == nullptr || controllablePhysicsComponent == nullptr)
	//{
	//	return;
	//}
 //   // Tell the client we beginning to send level rewards.
 //   if(rewardingItem) GameMessages::NotifyLevelRewards(parent->GetObjectID(), parent->GetSystemAddress(), m_Level, rewardingItem);

	//for (auto* reward : rewards)
	//{
	//	switch (reward->rewardType)
	//	{
	//	case 0:
	//		inventoryComponent->AddItem(reward->value, reward->count);
	//		break;
	//	case 4:
	//		{
	//			auto* items = inventoryComponent->GetInventory(ITEMS);
	//			items->SetSize(items->GetSize() + reward->value);
	//		}
	//		break;
	//	case 9:
	//		controllablePhysicsComponent->SetSpeedMultiplier(static_cast<float>(reward->value) / 500.0f);
	//		break;
	//	case 11:
	//	case 12:
	//		break;
	//	default:
	//		break;
	//	}
 //   }
 //   // Tell the client we have finished sending level rewards.
 //   if(rewardingItem) GameMessages::NotifyLevelRewards(parent->GetObjectID(), parent->GetSystemAddress(), m_Level, !rewardingItem);
}

void CharacterComponent::SetGMLevel(int gmlevel) {
	m_DirtyGMInfo = true;
	if (gmlevel > 0) m_IsGM = true;
	else m_IsGM = false;
	m_GMLevel = gmlevel;
}

void CharacterComponent::SetGuild(LWOOBJID guildID, const std::u16string& guildName) {
	m_GuildID = guildName.empty() ? LWOOBJID_EMPTY : guildID;
	m_GuildName = guildName;
	m_DirtySocialInfo = true;
}

void CharacterComponent::LoadGuildFromDatabase() {
	if (!m_Character) return;

	try {
		auto* stmt = Database::CreatePreppedStmt(
			"SELECT g.id, g.name FROM guild_members m JOIN guilds g ON g.id = m.guild_id WHERE m.character_id = ? LIMIT 1");
		stmt->setInt64(1, static_cast<int64_t>(m_Character->GetID()));
		auto* res = stmt->executeQuery();
		if (res->next()) {
			SetGuild(res->getInt64(1), GeneralUtils::ASCIIToUTF16(std::string(res->getString(2).c_str())));
		}
		delete res;
		delete stmt;
	} catch (sql::SQLException& ex) {
		// Tables missing until the 3_guilds migration has run; carry on without a guild.
		Game::logger->Log("CharacterComponent", "Could not load guild: %s\n", ex.what());
	}
}

void CharacterComponent::LoadFromXML() {
    if (!m_Character) return;
    
    tinyxml2::XMLDocument* doc = m_Character->GetXMLDoc();
    if (!doc) return;
    
	tinyxml2::XMLElement* character = doc->FirstChildElement("obj")->FirstChildElement("char");
	if (!character) {
		Game::logger->Log("CharacterComponent", "Failed to find char tag while loading XML!\n");
		return;
	}

	character->QueryInt64Attribute("ls", &m_Uscore);

	// Load the statistics
    const auto* statisticsAttribute = character->FindAttribute("stt");
    if (statisticsAttribute) {
        InitializeStatisticsFromString(std::string(statisticsAttribute->Value()));
    } else {
        InitializeEmptyStatistics();
    }

    // Load the zone statistics
    m_ZoneStatistics = {};
    auto zoneStatistics = character->FirstChildElement("zs");

    if (zoneStatistics) {
        auto child = zoneStatistics->FirstChildElement();
        while (child) {
            ZoneStatistics statistics = {};

            child->QueryUnsigned64Attribute("ac", &statistics.m_AchievementsCollected);
            child->QueryUnsigned64Attribute("bc", &statistics.m_BricksCollected);
            child->QueryUnsigned64Attribute("cc", &statistics.m_CoinsCollected);
            child->QueryUnsigned64Attribute("es", &statistics.m_EnemiesSmashed);
            child->QueryUnsigned64Attribute("qbc", &statistics.m_QuickBuildsCompleted);

            uint32_t mapID;
            child->QueryAttribute("map", &mapID);

            m_ZoneStatistics.insert({ (LWOMAPID) mapID, statistics });

            child = child->NextSiblingElement();
        }
    }

	const tinyxml2::XMLAttribute *rocketConfig = character->FindAttribute("lcbp");
	if (rocketConfig) {
		m_LastRocketConfig = GeneralUtils::ASCIIToUTF16(Item::AlphaAssemblyParts(std::string(rocketConfig->Value())));
	}
	else
	{
		m_LastRocketConfig = u"";
	}

    //
    // Begin custom attributes
    //

    // Load the last rocket item ID
    const tinyxml2::XMLAttribute *lastRocketItemID = character->FindAttribute("lrid");
    if (lastRocketItemID) {
        m_LastRocketItemID = lastRocketItemID->Int64Value();
    }

    //
    // End custom attributes
    //

	if (m_GMLevel > 0) {
		m_IsGM = true;
		m_DirtyGMInfo = true;
		m_EditorLevel = m_GMLevel;
		m_EditorEnabled = false; //We're not currently in HF if we're loading in
	}

	// Guild membership lives in the guilds/guild_members tables (owned by the chat server), not in the
	// char XML; see LoadGuildFromDatabase.

	tinyxml2::XMLElement* level = doc->FirstChildElement("obj")->FirstChildElement("lvl");
	if (!level) {
		Game::logger->Log("CharacterComponent", "Failed to find lvl tag while loading XML!\n");
		return;
	}

	level->QueryAttribute("l", &m_Level);

	if (character->FindAttribute("time")) {
	     character->QueryUnsigned64Attribute("time", &m_TotalTimePlayed);
	} else {
	    m_TotalTimePlayed = 0;
	}
}

void CharacterComponent::UpdateXml(tinyxml2::XMLDocument* doc) {
    tinyxml2::XMLElement* minifig = doc->FirstChildElement("obj")->FirstChildElement("mf");
	if (!minifig) {
		Game::logger->Log("CharacterComponent", "Failed to find mf tag while updating XML!\n");
		return;
	}

    // write minifig information that might have been changed by commands 

    minifig->SetAttribute("es", m_Character->GetEyebrows());
    minifig->SetAttribute("ess", m_Character->GetEyes());
    minifig->SetAttribute("hc", m_Character->GetHairColor());
    minifig->SetAttribute("hs", m_Character->GetHairStyle());
    minifig->SetAttribute("l", m_Character->GetPantsColor());
    minifig->SetAttribute("lh", m_Character->GetLeftHand());
    minifig->SetAttribute("ms", m_Character->GetMouth());
    minifig->SetAttribute("rh", m_Character->GetRightHand());
    minifig->SetAttribute("t", m_Character->GetShirtColor());

    // done with minifig

	tinyxml2::XMLElement* character = doc->FirstChildElement("obj")->FirstChildElement("char");
	if (!character) {
		Game::logger->Log("CharacterComponent", "Failed to find char tag while updating XML!\n");
		return;
	}

	character->SetAttribute("ls", m_Uscore);
	character->SetAttribute("stt", StatisticsToString().c_str());

	// Set the zone statistics of the form <zs><s/> ... <s/></zs>
	auto zoneStatistics = character->FirstChildElement("zs");
	if (!zoneStatistics) zoneStatistics = doc->NewElement("zs");
	zoneStatistics->DeleteChildren();

	for (auto pair : m_ZoneStatistics) {
	    auto zoneStatistic = doc->NewElement("s");

	    zoneStatistic->SetAttribute("map", pair.first);
	    zoneStatistic->SetAttribute("ac", pair.second.m_AchievementsCollected);
	    zoneStatistic->SetAttribute("bc", pair.second.m_BricksCollected);
	    zoneStatistic->SetAttribute("cc", pair.second.m_CoinsCollected);
	    zoneStatistic->SetAttribute("es", pair.second.m_EnemiesSmashed);
	    zoneStatistic->SetAttribute("qbc", pair.second.m_QuickBuildsCompleted);

	    zoneStatistics->LinkEndChild(zoneStatistic);
	}

	character->LinkEndChild(zoneStatistics);

	if (!m_LastRocketConfig.empty()) {
		std::string config = GeneralUtils::UTF16ToWTF8(m_LastRocketConfig);
		character->SetAttribute("lcbp", config.c_str());
	}
	else
	{
		character->DeleteAttribute("lcbp");
	}

    //
    // Begin custom attributes
    //

    // Store last rocket item ID
    character->SetAttribute("lrid", m_LastRocketItemID);

    //
    // End custom attributes
    //

	tinyxml2::XMLElement* level = doc->FirstChildElement("obj")->FirstChildElement("lvl");
	if (!level) {
		Game::logger->Log("CharacterComponent", "Failed to find lvl tag while updating XML!\n");
		return;
	}

	level->SetAttribute("l", m_Level);

	auto newUpdateTimestamp = std::time(nullptr);
	Game::logger->Log("TotalTimePlayed", "Time since last save: %d\n", newUpdateTimestamp - m_LastUpdateTimestamp);

	m_TotalTimePlayed += newUpdateTimestamp - m_LastUpdateTimestamp;
	character->SetAttribute("time", m_TotalTimePlayed);

	m_LastUpdateTimestamp = newUpdateTimestamp;
}

void CharacterComponent::SetLastRocketConfig(std::u16string config) {
	m_IsLanding = !config.empty();
	m_LastRocketConfig = config;
}

void CharacterComponent::TrackMissionCompletion(bool isAchievement) {
    UpdatePlayerStatistic(MissionsCompleted);

    // Achievements are tracked separately for the zone
    if (isAchievement) {
        const auto mapID = dZoneManager::Instance()->GetZoneID().GetMapID();
        GetZoneStatisticsForMap(mapID).m_AchievementsCollected++;
    }
}

void CharacterComponent::TrackLOTCollection(LOT lot) {
    switch (lot) {
        // Handle all the imagination powerup lots
        case 935:   // 1 point
        case 4035:  // 2 points
        case 11910: // 3 points
        case 11911: // 5 points
        case 11918: // 10 points
            UpdatePlayerStatistic(ImaginationPowerUpsCollected);
            break;
        // Handle all the armor powerup lots
        case 6431:  // 1 point
        case 11912: // 2 points
        case 11913: // 3 points
        case 11914: // 5 points
        case 11919: // 10 points
            UpdatePlayerStatistic(ArmorPowerUpsCollected);
            break;
        // Handle all the life powerup lots
        case 177:   // 1 point
        case 11915: // 2 points
        case 11916: // 3 points
        case 11917: // 5 points
        case 11920: // 10 points
            UpdatePlayerStatistic(LifePowerUpsCollected);
            break;
        default:
            break;
    }
}

void CharacterComponent::TrackHealthDelta(int32_t health) {
    if (health > 0) {
        UpdatePlayerStatistic(TotalDamageHealed, health);
    } else {
        UpdatePlayerStatistic(TotalDamageTaken, -health);
    }
}

void CharacterComponent::TrackImaginationDelta(int32_t imagination) {
    if (imagination > 0) {
        UpdatePlayerStatistic(TotalImaginationRestored, imagination);
    } else {
        UpdatePlayerStatistic(TotalImaginationUsed, -imagination);
    }
}

void CharacterComponent::TrackArmorDelta(int32_t armor) {
    if (armor > 0) {
        UpdatePlayerStatistic(TotalArmorRepaired, armor);
    }
}

void CharacterComponent::TrackRebuildComplete() {
    UpdatePlayerStatistic(QuickBuildsCompleted);

    const auto mapID = dZoneManager::Instance()->GetZoneID().GetMapID();
    GetZoneStatisticsForMap(mapID).m_QuickBuildsCompleted++;
}

void CharacterComponent::TrackRaceCompleted(bool won) {
    m_RacesFinished++;
    if (won)
        m_FirstPlaceRaceFinishes++;
}

void CharacterComponent::TrackPositionUpdate(const NiPoint3& newPosition) {
    const auto distance = NiPoint3::Distance(newPosition, m_Parent->GetPosition());
    // Skip teleports and garbage: a huge float cast to uint64 overflows the statistic.
    if (!std::isfinite(distance) || distance < 0.0f || distance > 1000.0f) return;

    if (m_IsRacing) {
        UpdatePlayerStatistic(DistanceDriven, (uint64_t) distance);
    } else {
        UpdatePlayerStatistic(MetersTraveled, (uint64_t) distance);
    }
}

void CharacterComponent::HandleZoneStatisticsUpdate(LWOMAPID zoneID, const std::u16string &name, int32_t value) {
    auto zoneStatistics = &GetZoneStatisticsForMap(zoneID);

    if (name == u"BricksCollected") {
        m_BricksCollected += value;
        zoneStatistics->m_BricksCollected += value;
    } else if (name == u"CoinsCollected") {
        m_CurrencyCollected += value;
        zoneStatistics->m_CoinsCollected += value;
    } else if (name == u"EnemiesSmashed") {
        m_EnemiesSmashed += value;
        zoneStatistics->m_EnemiesSmashed += value;
    }
}

void CharacterComponent::UpdatePlayerStatistic(StatisticID updateID, uint64_t updateValue) {
    switch (updateID) {
        case CurrencyCollected:
            m_CurrencyCollected += updateValue;
            break;
        case BricksCollected:
            m_BricksCollected += updateValue;
            break;
        case SmashablesSmashed:
            m_SmashablesSmashed += updateValue;
            break;
        case QuickBuildsCompleted:
            m_QuickBuildsCompleted += updateValue;
            break;
        case EnemiesSmashed:
            m_EnemiesSmashed += updateValue;
            break;
        case RocketsUsed:
            m_RocketsUsed += updateValue;
            break;
        case MissionsCompleted:
            m_MissionsCompleted += updateValue;
            break;
        case PetsTamed:
            m_PetsTamed += updateValue;
            break;
        case ImaginationPowerUpsCollected:
            m_ImaginationPowerUpsCollected += updateValue;
            break;
        case LifePowerUpsCollected:
            m_LifePowerUpsCollected += updateValue;
            break;
        case ArmorPowerUpsCollected:
            m_ArmorPowerUpsCollected += updateValue;
            break;
        case MetersTraveled:
            m_MetersTraveled += updateValue;
            break;
        case TimesSmashed:
            m_TimesSmashed += updateValue;
            break;
        case TotalDamageTaken:
            m_TotalDamageTaken += updateValue;
            break;
        case TotalDamageHealed:
            m_TotalDamageHealed += updateValue;
            break;
        case TotalArmorRepaired:
            m_TotalArmorRepaired += updateValue;
            break;
        case TotalImaginationRestored:
            m_TotalImaginationRestored += updateValue;
            break;
        case TotalImaginationUsed:
            m_TotalImaginationUsed += updateValue;
            break;
        case DistanceDriven:
            m_DistanceDriven += updateValue;
            break;
        case TimeAirborneInCar:
            m_TimeAirborneInCar += updateValue;
            break;
        case RacingImaginationPowerUpsCollected:
            m_RacingImaginationPowerUpsCollected += updateValue;
            break;
        case RacingImaginationCratesSmashed:
            m_RacingImaginationCratesSmashed += updateValue;
            break;
        case RacingCarBoostsActivated:
            m_RacingCarBoostsActivated += updateValue;
            break;
        case RacingTimesWrecked:
            m_RacingTimesWrecked += updateValue;
            break;
        case RacingSmashablesSmashed:
            m_RacingSmashablesSmashed += updateValue;
            break;
        case RacesFinished:
            m_RacesFinished += updateValue;
            break;
        case FirstPlaceRaceFinishes:
            m_FirstPlaceRaceFinishes += updateValue;
            break;
        default:
            break;
    }
}

void CharacterComponent::InitializeStatisticsFromString(const std::string &statisticsString) {
    auto split = GeneralUtils::SplitString(statisticsString, ';');

    m_CurrencyCollected = GetStatisticFromSplit(split, 0);
    m_BricksCollected = GetStatisticFromSplit(split, 1);
    m_SmashablesSmashed = GetStatisticFromSplit(split, 2);
    m_QuickBuildsCompleted = GetStatisticFromSplit(split, 3);
    m_EnemiesSmashed = GetStatisticFromSplit(split, 4);
    m_RocketsUsed = GetStatisticFromSplit(split, 5);
    m_MissionsCompleted = GetStatisticFromSplit(split, 6);
    m_PetsTamed = GetStatisticFromSplit(split, 7);
    m_ImaginationPowerUpsCollected = GetStatisticFromSplit(split, 8);
    m_LifePowerUpsCollected = GetStatisticFromSplit(split, 9);
    m_ArmorPowerUpsCollected = GetStatisticFromSplit(split, 10);
    m_MetersTraveled = GetStatisticFromSplit(split, 11);
    m_TimesSmashed = GetStatisticFromSplit(split, 12);
    m_TotalDamageTaken = GetStatisticFromSplit(split, 13);
    m_TotalDamageHealed = GetStatisticFromSplit(split, 14);
    m_TotalArmorRepaired = GetStatisticFromSplit(split, 15);
    m_TotalImaginationRestored = GetStatisticFromSplit(split, 16);
    m_TotalImaginationUsed = GetStatisticFromSplit(split, 17);
    m_DistanceDriven = GetStatisticFromSplit(split, 18);
    m_TimeAirborneInCar = GetStatisticFromSplit(split, 19); // WONTFIX
    m_RacingImaginationPowerUpsCollected = GetStatisticFromSplit(split, 20);
    m_RacingImaginationCratesSmashed = GetStatisticFromSplit(split, 21);
    m_RacingCarBoostsActivated = GetStatisticFromSplit(split, 22);
    m_RacingTimesWrecked = GetStatisticFromSplit(split, 23);
    m_RacingSmashablesSmashed = GetStatisticFromSplit(split, 24);
    m_RacesFinished = GetStatisticFromSplit(split, 25);
    m_FirstPlaceRaceFinishes = GetStatisticFromSplit(split, 26);
}

void CharacterComponent::InitializeEmptyStatistics() {
    m_CurrencyCollected = 0;
    m_BricksCollected = 0;
    m_SmashablesSmashed = 0;
    m_QuickBuildsCompleted = 0;
    m_EnemiesSmashed = 0;
    m_RocketsUsed = 0;
    m_MissionsCompleted = 0;
    m_PetsTamed = 0;
    m_ImaginationPowerUpsCollected = 0;
    m_LifePowerUpsCollected = 0;
    m_ArmorPowerUpsCollected = 0;
    m_MetersTraveled = 0;
    m_TimesSmashed = 0;
    m_TotalDamageTaken = 0;
    m_TotalDamageHealed = 0;
    m_TotalArmorRepaired = 0;
    m_TotalImaginationRestored = 0;
    m_TotalImaginationUsed = 0;
    m_DistanceDriven = 0;
    m_TimeAirborneInCar = 0;
    m_RacingImaginationPowerUpsCollected = 0;
    m_RacingImaginationCratesSmashed = 0;
    m_RacingCarBoostsActivated = 0;
    m_RacingTimesWrecked = 0;
    m_RacingSmashablesSmashed = 0;
    m_RacesFinished = 0;
    m_FirstPlaceRaceFinishes = 0;
}

std::string CharacterComponent::StatisticsToString() const {
    std::stringstream result;
    result << std::to_string(m_CurrencyCollected) << ';'
        << std::to_string(m_BricksCollected) << ';'
        << std::to_string(m_SmashablesSmashed) << ';'
        << std::to_string(m_QuickBuildsCompleted) << ';'
        << std::to_string(m_EnemiesSmashed) << ';'
        << std::to_string(m_RocketsUsed) << ';'
        << std::to_string(m_MissionsCompleted) << ';'
        << std::to_string(m_PetsTamed) << ';'
        << std::to_string(m_ImaginationPowerUpsCollected) << ';'
        << std::to_string(m_LifePowerUpsCollected) << ';'
        << std::to_string(m_ArmorPowerUpsCollected) << ';'
        << std::to_string(m_MetersTraveled) << ';'
        << std::to_string(m_TimesSmashed) << ';'
        << std::to_string(m_TotalDamageTaken) << ';'
        << std::to_string(m_TotalDamageHealed) << ';'
        << std::to_string(m_TotalArmorRepaired) << ';'
        << std::to_string(m_TotalImaginationRestored) << ';'
        << std::to_string(m_TotalImaginationUsed) << ';'
        << std::to_string(m_DistanceDriven) << ';'
        << std::to_string(m_TimeAirborneInCar) << ';'
        << std::to_string(m_RacingImaginationPowerUpsCollected) << ';'
        << std::to_string(m_RacingImaginationCratesSmashed) << ';'
        << std::to_string(m_RacingCarBoostsActivated) << ';'
        << std::to_string(m_RacingTimesWrecked) << ';'
        << std::to_string(m_RacingSmashablesSmashed) << ';'
        << std::to_string(m_RacesFinished) << ';'
        << std::to_string(m_FirstPlaceRaceFinishes) << ';';

    return result.str();
}

uint64_t CharacterComponent::GetStatisticFromSplit(std::vector<std::string> split, uint32_t index) {
    if (split.size() <= index) return 0;
    // stoul is 32-bit on Windows; a corrupt (huge) value must not throw and take the world server down.
    try {
        return std::stoull(split.at(index));
    } catch (const std::exception&) {
        return 0;
    }
}

ZoneStatistics& CharacterComponent::GetZoneStatisticsForMap(LWOMAPID mapID) {
    auto stats = m_ZoneStatistics.find(mapID);
    if (stats == m_ZoneStatistics.end())
        m_ZoneStatistics.insert({ mapID, {0, 0, 0, 0, 0 } });
    return m_ZoneStatistics.at(mapID);
}
