#include <iostream>
#include <string>
#include <ctime>
#include <chrono>
#include <thread>
#include <algorithm>

#include "ModularBuildComponent.h"
#include "MD5.h"

//DLU Includes:
#include "dCommonVars.h"
#include "dServer.h"
#include "Item.h"
#include "dLogger.h"
#include "Database.h"
#include "dConfig.h"
#include "dpWorld.h"
#include "dZoneManager.h"
#include "Metrics.hpp"
#include "PerformanceManager.h"
#include "Diagnostics.h"

//RakNet includes:
#include "RakNetDefines.h"
#include "RakNetworkFactory.h"
#include "RakString.h"

//World includes:
#include <csignal>

#include "AuthPackets.h"
#include "PacketUtils.h"
#include "WorldPackets.h"
#include "tinyxml2.h"
#include "GeneralUtils.h"
#include "LDFFormat.h"

// The 0.179.12 alpha has no <obj> charxml: the client restores the local character from flat LDF keys
// (reference_only/charxml). Build those keys from the server's save so missions, inventory and stats survive.
static std::vector<LDFBaseData*> BuildAlphaSaveData(const std::string& xmlData) {
	std::vector<LDFBaseData*> data;
	tinyxml2::XMLDocument doc;
	if (doc.Parse(xmlData.c_str(), xmlData.size()) != tinyxml2::XML_SUCCESS) return data;
	auto* obj = doc.FirstChildElement("obj");
	if (obj == nullptr) return data;

	const auto key = [](const std::string& k) { return GeneralUtils::ASCIIToUTF16(k); };

	// Key strings are the exact UTF-16 literals in lego_mmog.exe .rdata (0xf4f0c0..0xf4f3f8, 0xf50858); Ghidra's
	// PTR_u_ labels drop the punctuation. Missions (LWOMissionComponent::LoadConfigData 0x00cd5410): no "V"
	// (version, 0x01351c90) key, so the legacy forms: "mission.done[%d]" = id for done missions,
	// "mission.[%d]" = id and "mission.[%d].%d" = task values for active ones.
	if (auto* mis = obj->FirstChildElement("mis")) {
		int index = 0;
		if (auto* done = mis->FirstChildElement("done")) {
			for (auto* m = done->FirstChildElement("m"); m != nullptr; m = m->NextSiblingElement("m")) {
				data.push_back(new LDFData<int32_t>(key("mission.done[" + std::to_string(index++) + "]"), m->IntAttribute("id")));
			}
		}
		index = 0;
		if (auto* cur = mis->FirstChildElement("cur")) {
			for (auto* m = cur->FirstChildElement("m"); m != nullptr; m = m->NextSiblingElement("m")) {
				const auto prefix = "mission.[" + std::to_string(index) + "]";
				data.push_back(new LDFData<int32_t>(key(prefix), m->IntAttribute("id")));
				int task = 0;
				for (auto* sv = m->FirstChildElement("sv"); sv != nullptr; sv = sv->NextSiblingElement("sv")) {
					data.push_back(new LDFData<float>(key(prefix + "." + std::to_string(task++)), sv->FloatAttribute("v")));
				}
				index++;
			}
		}
	}

	// Inventory (LWOInventoryComponent::LoadConfigData 0x00cbdd30): inventory[%d].ID/type/lot/num/slot/subkey/bonded/equip.
	if (auto* inv = obj->FirstChildElement("inv")) {
		// Bag sizes: "inventoryBagSize[%d]" for bag types 0..11 (the client keeps 12 bags).
		if (auto* bags = inv->FirstChildElement("bag")) {
			for (auto* bag = bags->FirstChildElement("b"); bag != nullptr; bag = bag->NextSiblingElement("b")) {
				const int type = bag->IntAttribute("t", -1);
				if (type < 0 || type > 11) continue;
				data.push_back(new LDFData<uint32_t>(key("inventoryBagSize[" + std::to_string(type) + "]"), bag->UnsignedAttribute("m")));
			}
		}
		data.push_back(new LDFData<bool>(key("inventory.notnew"), true));
		if (auto* items = inv->FirstChildElement("items")) {
			int index = 0;
			for (auto* bag = items->FirstChildElement("in"); bag != nullptr; bag = bag->NextSiblingElement("in")) {
				const int type = bag->IntAttribute("t");
				if (type < 0 || type > 11) continue; // the client stops reading at a bag type it doesn't have
				for (auto* i = bag->FirstChildElement("i"); i != nullptr; i = i->NextSiblingElement("i")) {
					const auto prefix = "inventory[" + std::to_string(index++) + "].";
					data.push_back(new LDFData<LWOOBJID>(key(prefix + "ID"), i->Int64Attribute("id")));
					data.push_back(new LDFData<int32_t>(key(prefix + "type"), type));
					data.push_back(new LDFData<int32_t>(key(prefix + "lot"), i->IntAttribute("l")));
					data.push_back(new LDFData<int32_t>(key(prefix + "num"), i->IntAttribute("c", 1)));
					data.push_back(new LDFData<int32_t>(key(prefix + "slot"), i->IntAttribute("s")));
					data.push_back(new LDFData<LWOOBJID>(key(prefix + "subkey"), i->Int64Attribute("sk")));
					data.push_back(new LDFData<bool>(key(prefix + "bonded"), i->BoolAttribute("b")));
					// Older saves can have the Thinking Hat marked as worn; it is only worn while building.
					data.push_back(new LDFData<bool>(key(prefix + "equip"), i->BoolAttribute("eq") && !ModularBuildComponent::IsThinkingHat(i->IntAttribute("l"))));
				}
			}
		}
	}

	// Owned pets (LWOPetControlComponent load 0x00cfd090, save 0x00cfced0): "playerPet.[%d]" = pet DB ID,
	// ".PetLotID", ".PetTameness", ".PetName". The client stops at the first index missing any of the first three,
	// and an entry without a name shows as "Pet". This list is what GetNameForPetByDBID / GetLotForPetByDBID answer
	// from, e.g. for the Models tab tooltip (FillinDetailsPet 0x00cc4c40). AddPetToPlayer would also fill it, but in
	// alpha that opens the naming dialog, so it is only sent at taming. From <pet><p id l m n t/></pet>.
	if (auto* pets = obj->FirstChildElement("pet")) {
		int index = 0;
		for (auto* p = pets->FirstChildElement("p"); p != nullptr; p = p->NextSiblingElement("p")) {
			const auto prefix = "playerPet.[" + std::to_string(index++) + "]";
			data.push_back(new LDFData<LWOOBJID>(key(prefix), p->Int64Attribute("id")));
			data.push_back(new LDFData<int32_t>(key(prefix + ".PetLotID"), p->IntAttribute("l")));
			data.push_back(new LDFData<int32_t>(key(prefix + ".PetTameness"), p->IntAttribute("t")));
			const char* name = p->Attribute("n");
			if (name != nullptr && name[0] != '\0') {
				data.push_back(new LDFData<std::u16string>(key(prefix + ".PetName"), GeneralUtils::ASCIIToUTF16(name)));
			}
		}
	}

	// Character (LWOCharacterComponent::LoadConfigData 0x00c699a0) and minifig (0x00cca9a0, all 12 ints read
	// unconditionally). Key strings checked against the UTF-16 literals in lego_mmog.exe.
	if (auto* character = obj->FirstChildElement("char")) {
		const int gmLevel = character->IntAttribute("gm");
		data.push_back(new LDFData<uint64_t>(key("currency"), character->Unsigned64Attribute("cc")));
		data.push_back(new LDFData<bool>(key("gm"), gmLevel > 0));
		data.push_back(new LDFData<int32_t>(key("gmlevel"), gmLevel));
		data.push_back(new LDFData<uint32_t>(key("time"), character->UnsignedAttribute("time")));
		// "tooltip_flags" (int64 -> +0xc0): tooltip unlocks such as the minimap (flag 2); saved as "tf".
		data.push_back(new LDFData<uint64_t>(key("tooltip_flags"), character->Unsigned64Attribute("tf")));

		// "player_last_custom_build_parts" (wstring, LoadConfigData -> +0x12c): the last launched rocket, read back with
		// GetLastCustomBuild by the landing sequence. Saved as "lcbp"; older saves used 1.10's '+' separator.
		if (const char* lcbp = character->Attribute("lcbp")) {
			const std::string parts = Item::AlphaAssemblyParts(lcbp);
			data.push_back(new LDFData<std::u16string>(key("player_last_custom_build_parts"), GeneralUtils::ASCIIToUTF16(parts)));
		}

		int index = 0; // "unlockedEmote[%d]" (int), from <ue><e id/></ue>
		if (auto* emotes = character->FirstChildElement("ue")) {
			for (auto* e = emotes->FirstChildElement("e"); e != nullptr; e = e->NextSiblingElement("e")) {
				data.push_back(new LDFData<int32_t>(key("unlockedEmote[" + std::to_string(index++) + "]"), e->IntAttribute("id")));
			}
		}
		index = 0; // "Visited[%d]" (int64 zone id), from <vl><l id/></vl>
		if (auto* visited = character->FirstChildElement("vl")) {
			for (auto* l = visited->FirstChildElement("l"); l != nullptr; l = l->NextSiblingElement("l")) {
				data.push_back(new LDFData<uint64_t>(key("Visited[" + std::to_string(index++) + "]"), l->Unsigned64Attribute("id")));
			}
		}
	}
	if (auto* mf = obj->FirstChildElement("mf")) {
		// Same field mapping as CharacterComponent::Serialize (body = shirt color, legs = pants color, ChestDecal = shirt style).
		const std::pair<const char*, const char*> fields[] = {
			{ "haircolor", "hc" }, { "hairstyle", "hs" }, { "head", "hd" }, { "body", "t" }, { "legs", "l" },
			{ "HeadColor", "hdc" }, { "ChestDecal", "cd" }, { "LeftHand", "lh" }, { "RightHand", "rh" },
			{ "EyebrowStyle", "es" }, { "EyesStyle", "ess" }, { "MouthStyle", "ms" } };
		for (const auto& field : fields) data.push_back(new LDFData<int32_t>(key(field.first), mf->IntAttribute(field.second)));
	}

	// Stats (LWODestroyableComponent::LoadConfigData 0x00c836e0).
	if (auto* dest = obj->FirstChildElement("dest")) {
		data.push_back(new LDFData<int32_t>(key("health.max"), dest->IntAttribute("hm")));
		data.push_back(new LDFData<int32_t>(key("health.cur"), dest->IntAttribute("hc")));
		data.push_back(new LDFData<int32_t>(key("imagination.max"), dest->IntAttribute("im")));
		data.push_back(new LDFData<int32_t>(key("imagination.cur"), dest->IntAttribute("ic")));
		data.push_back(new LDFData<int32_t>(key("armor.max"), dest->IntAttribute("am")));
		data.push_back(new LDFData<int32_t>(key("armor.cur"), dest->IntAttribute("ac")));
	}

	return data;
}
#include "UserManager.h"
#include "dMessageIdentifiers.h"
#include "CDClientManager.h"
#include "CDClientDatabase.h"
#include "GeneralUtils.h"
#include "ObjectIDManager.h"
#include "ZoneInstanceManager.h"
#include "dChatFilter.h"
#include "ClientPackets.h"
#include "CharacterComponent.h"

#include "EntityManager.h"
#include "Entity.h"
#include "Character.h"
#include "ChatPackets.h"
#include "GameMessageHandler.h"
#include "GameMessages.h"
#include "Mail.h"
#include "dLocale.h"
#include "TeamManager.h"
#include "SkillComponent.h"
#include "DestroyableComponent.h"
#include "ControllablePhysicsComponent.h"
#include "Game.h"
#include "MasterPackets.h"
#include "Player.h"
#include "SlashCommandHandler.h"
#include "ExhibitModeration.h"
#include "ExhibitVotes.h"
#include "BuildAreas.h"
#include "MapEditing.h"
#include "NameModeration.h"
#include "PropertyManagementComponent.h"
#include "InventoryComponent.h"
#include <sstream>

#include "ZCompression.h"

namespace Game {
	dLogger* logger;
	dServer* server;
	dZoneManager* zoneManager;
	dpWorld* physicsWorld;
	dChatFilter* chatFilter;
	dConfig* config;
	dLocale* locale;
	std::mt19937 randomEngine;

	RakPeerInterface* chatServer;
	SystemAddress chatSysAddr;
}

bool chatDisabled = false;
bool chatConnected = false;
bool worldShutdownSequenceStarted = false;
bool worldShutdownSequenceComplete = false;
void WorldShutdownSequence();

dLogger* SetupLogger(int zoneID, int instanceID);
void HandlePacketChat(Packet* packet);
void HandleMasterPacket(Packet* packet);
void HandlePacket(Packet* packet);

struct PendingValidation {
	std::string username;
	std::string sessionKey;
};

// One entry per connection that waits for master to confirm its session key
std::map<SystemAddress, PendingValidation> g_PendingValidations;
int instanceID = 0;
int g_CloneID = 0;
std::string databaseChecksum = "";

int main(int argc, char** argv) {
	Diagnostics::SetProcessName("World");
	Diagnostics::SetProcessFileName(argv[0]);
	Diagnostics::Initialize();

	// Triggers the shutdown sequence at application exit
	std::atexit(WorldShutdownSequence);
	
	signal(SIGINT, [](int){ WorldShutdownSequence(); });
	signal(SIGTERM, [](int){ WorldShutdownSequence(); });

	int zoneID = 1000;
	int cloneID = 0;
	int maxClients = 8;
	int ourPort = 2007;

	//Check our arguments:
	for (int i = 0; i < argc; ++i) {
		std::string argument(argv[i]);

		if (argument == "-zone") zoneID = atoi(argv[i + 1]);
		if (argument == "-instance") instanceID = atoi(argv[i + 1]);
		if (argument == "-clone") cloneID = atoi(argv[i + 1]);
		if (argument == "-maxclients") maxClients = atoi(argv[i + 1]);
		if (argument == "-port") ourPort = atoi(argv[i + 1]);
	}

	//Create all the objects we need to run our service:
	Game::logger = SetupLogger(zoneID, instanceID);
	if (!Game::logger) return 0;
	
	Game::logger->SetLogToConsole(true); //We want this info to always be logged.
	Game::logger->Log("WorldServer", "Starting World server...\n");
	Game::logger->Log("WorldServer", "Version: %i.%i\n", PROJECT_VERSION_MAJOR, PROJECT_VERSION_MINOR);
	Game::logger->Log("WorldServer", "Compiled on: %s\n", __TIMESTAMP__);

#ifndef _DEBUG
	Game::logger->SetLogToConsole(false); //By default, turn it back off if not in debug.
#endif

	//Read our config:
	dConfig config("worldconfig.ini");
	Game::config = &config;
	Game::logger->SetLogToConsole(bool(std::stoi(config.GetValue("log_to_console"))));
	Game::logger->SetLogDebugStatements(config.GetValue("log_debug_statements") == "1");
	if (config.GetValue("disable_chat") == "1") chatDisabled = true;

	// Connect to CDClient
    try {
        CDClientDatabase::Connect("./res/CDServer.sqlite");
    } catch (CppSQLite3Exception& e) {
        Game::logger->Log("WorldServer", "Unable to connect to CDServer SQLite Database\n");
        Game::logger->Log("WorldServer", "Error: %s\n", e.errorMessage());
        Game::logger->Log("WorldServer", "Error Code: %i\n", e.errorCode());
        return -1;
    }
	
	CDClientManager::Instance()->Initialize();

	//Connect to the MySQL Database
	std::string mysql_host = config.GetValue("mysql_host");
	std::string mysql_database = config.GetValue("mysql_database");
	std::string mysql_username = config.GetValue("mysql_username");
	std::string mysql_password = config.GetValue("mysql_password");

	Diagnostics::SetProduceMemoryDump(config.GetValue("generate_dump") == "1");

	if (!config.GetValue("dump_folder").empty())
	{
		Diagnostics::SetOutDirectory(config.GetValue("dump_folder"));
	}

	try {
        Database::Connect(mysql_host, mysql_database, mysql_username, mysql_password);
    } catch (sql::SQLException& ex) {
		Game::logger->Log("WorldServer", "Got an error while connecting to the database: %s\n", ex.what());
		return 0;
    }

	//Find out the master's IP:
	std::string masterIP = "localhost";
	int masterPort = 1000;
	sql::PreparedStatement* stmt = Database::CreatePreppedStmt("SELECT ip, port FROM servers WHERE name='master';");
	auto res = stmt->executeQuery();
	while (res->next()) {
		masterIP = res->getString(1).c_str();
		masterPort = res->getInt(2);
	}

	delete res;
	delete stmt;

	ObjectIDManager::Instance()->Initialize();
	UserManager::Instance()->Initialize();
	LootGenerator::Instance();
	Game::chatFilter = new dChatFilter("./res/chatplus_en_us", bool(std::stoi(config.GetValue("dont_generate_dcf"))));

	Game::server = new dServer(masterIP, ourPort, instanceID, maxClients, false, true, Game::logger, masterIP, masterPort, ServerType::World, zoneID);

	//Connect to the chat server:
	int chatPort = 1501;
	if (config.GetValue("chat_server_port") != "") chatPort = std::atoi(config.GetValue("chat_server_port").c_str());
	
	auto chatSock = SocketDescriptor(uint16_t(ourPort + 2), 0);
	Game::chatServer = RakNetworkFactory::GetRakPeerInterface();
	Game::chatServer->Startup(1, 30, &chatSock, 1);
	Game::chatServer->Connect(masterIP.c_str(), chatPort, "3.25 ND1", 8);

	//Set up other things:
	Game::randomEngine = std::mt19937(time(0));
	Game::locale = new dLocale();

	//Run it until server gets a kill message from Master:
	auto lastTime = std::chrono::high_resolution_clock::now();
	auto t = std::chrono::high_resolution_clock::now();

	Packet* packet = nullptr;
	int framesSinceLastFlush = 0;
	int framesSinceMasterDisconnect = 0;
	int framesSinceChatDisconnect = 0;
	int framesSinceLastUsersSave = 0;
	int framesSinceLastSQLPing = 0;
	int framesSinceLastUser = 0;
	
	const float maxPacketProcessingTime = 1.5f; //0.015f;
	const int maxPacketsToProcess = 1024;

	bool ready = false;
	int framesSinceMasterStatus = 0;
	int framesSinceShutdownSequence = 0;
	int currentFramerate = highFrameRate;

	int ghostingStepCount = 0;
	auto ghostingLastTime = std::chrono::high_resolution_clock::now();

	PerformanceManager::SelectProfile(zoneID);

	//Load our level:
	if (zoneID != 0) {
		dpWorld::Instance().Initialize(zoneID);
		Game::physicsWorld = &dpWorld::Instance(); //just in case some old code references it
		dZoneManager::Instance()->Initialize(LWOZONEID(zoneID, instanceID, cloneID));
		g_CloneID = cloneID;

		// pre calculate the FDB checksum
		if (Game::config->GetValue("check_fdb") == "1") {
				std::ifstream fileStream;

				static const std::vector<std::string> aliases = {
					"res/CDServers.fdb",
					"res/cdserver.fdb",
					"res/CDClient.fdb",
					"res/cdclient.fdb",
				};
				
				for (const auto& file : aliases) {
					fileStream.open(file, std::ios::binary | std::ios::in);
					if (fileStream.is_open()) {
						break;
					}
				}

				const int bufferSize = 1024;
				MD5* md5 = new MD5();
				
				char fileStreamBuffer[1024] = {};

				while (!fileStream.eof()) {
					memset(fileStreamBuffer, 0, bufferSize);
					fileStream.read(fileStreamBuffer, bufferSize);
					md5->update(fileStreamBuffer, fileStream.gcount());
				}

				fileStream.close();

				const char* nullTerminateBuffer = "\0";
				md5->update(nullTerminateBuffer, 1); // null terminate the data
				md5->finalize();
				databaseChecksum = md5->hexdigest();
			
				delete md5;

				Game::logger->Log("WorldServer", "FDB Checksum calculated as: %s\n", databaseChecksum.c_str());
			}
	}

	while (true) {
		Metrics::StartMeasurement(MetricVariable::Frame);
		Metrics::StartMeasurement(MetricVariable::GameLoop);

		std::clock_t metricCPUTimeStart = std::clock();

		const auto currentTime = std::chrono::high_resolution_clock::now();
		float deltaTime = std::chrono::duration<float>(currentTime - lastTime).count();
		lastTime = currentTime;

		const auto occupied = UserManager::Instance()->GetUserCount() != 0;

		if (!ready)
		{
			currentFramerate = highFrameRate;
		}
		else
		{
			currentFramerate = PerformanceManager::GetServerFramerate();
		}

		//Warning if we ran slow
		if (deltaTime > currentFramerate) {
			Game::logger->Log("WorldServer", "We're running behind, dT: %f > %f (framerate)\n", deltaTime, currentFramerate);
		}

		//Check if we're still connected to master:
		if (!Game::server->GetIsConnectedToMaster()) {
			framesSinceMasterDisconnect++;

			int framesToWaitForMaster = ready ? 10 : 200;
			if (framesSinceMasterDisconnect >= framesToWaitForMaster && !worldShutdownSequenceStarted) {
				Game::logger->Log("WorldServer", "Game loop running but no connection to master for %d frames, shutting down\n", framesToWaitForMaster);
				worldShutdownSequenceStarted = true;
			}
		}
		else framesSinceMasterDisconnect = 0;

		// Check if we're still connected to chat:
		if (!chatConnected) {
			framesSinceChatDisconnect++;

			// Attempt to reconnect every 30 seconds.
			if (framesSinceChatDisconnect >= 2000) {
				framesSinceChatDisconnect = 0;

				Game::chatServer->Connect(masterIP.c_str(), chatPort, "3.25 ND1", 8);
			}
		}
		else framesSinceChatDisconnect = 0;

		//In world we'd update our other systems here.

		if (zoneID != 0 && deltaTime > 0.0f) {
			Metrics::StartMeasurement(MetricVariable::Physics);
			dpWorld::Instance().StepWorld(deltaTime);
			Metrics::EndMeasurement(MetricVariable::Physics);

			Metrics::StartMeasurement(MetricVariable::UpdateEntities);
			EntityManager::Instance()->UpdateEntities(deltaTime);
			Metrics::EndMeasurement(MetricVariable::UpdateEntities);

			Metrics::StartMeasurement(MetricVariable::Ghosting);
			if (std::chrono::duration<float>(currentTime - ghostingLastTime).count() >= 1.0f) {
				EntityManager::Instance()->UpdateGhosting();
				ghostingLastTime = currentTime;
			}
			Metrics::EndMeasurement(MetricVariable::Ghosting);

			Metrics::StartMeasurement(MetricVariable::UpdateSpawners);
			dZoneManager::Instance()->Update(deltaTime);
			Metrics::EndMeasurement(MetricVariable::UpdateSpawners);

			ExhibitModeration::Update(deltaTime);
			ExhibitVotes::Update(deltaTime);
			BuildAreas::Update(deltaTime);
			NameModeration::Update(deltaTime);
		}

		Metrics::StartMeasurement(MetricVariable::PacketHandling);

		//Check for packets here:
		packet = Game::server->ReceiveFromMaster();
		if (packet) { //We can get messages not handle-able by the dServer class, so handle them if we returned anything.
			HandleMasterPacket(packet);
			Game::server->DeallocateMasterPacket(packet);
		}

		//Handle our chat packets:
		packet = Game::chatServer->Receive();
		if (packet) {
			HandlePacketChat(packet);
			Game::chatServer->DeallocatePacket(packet);
		}

		//Handle world-specific packets:
		float timeSpent = 0.0f;

		UserManager::Instance()->UpdateReentries();
		UserManager::Instance()->DeletePendingRemovals();

		auto t1 = std::chrono::high_resolution_clock::now();
		for (int curPacket = 0; curPacket < maxPacketsToProcess && timeSpent < maxPacketProcessingTime; curPacket++) {
			packet = Game::server->Receive();
			if (packet) {
				auto t1 = std::chrono::high_resolution_clock::now();
				HandlePacket(packet);
				auto t2 = std::chrono::high_resolution_clock::now();

				timeSpent += std::chrono::duration_cast<std::chrono::milliseconds>(t2 - t1).count();
				Game::server->DeallocatePacket(packet);
				packet = nullptr;
			}
			else {
				break;
			}
		}

		Metrics::EndMeasurement(MetricVariable::PacketHandling);

		Metrics::StartMeasurement(MetricVariable::UpdateReplica);

		//Update our replica objects:
		Game::server->UpdateReplica();

		Metrics::EndMeasurement(MetricVariable::UpdateReplica);

		//Push our log every 15s:
		if (framesSinceLastFlush >= 1000) {
			Game::logger->Flush();
			framesSinceLastFlush = 0;
		} else framesSinceLastFlush++;

		if (zoneID != 0 && !occupied)
		{
			framesSinceLastUser++;

			//If we haven't had any players for a while, time out and shut down:
			if (framesSinceLastUser == (cloneID != 0 ? 4000 : 40000))
			{
				worldShutdownSequenceStarted = true;
			}
		}
		else
		{
			framesSinceLastUser = 0;
		}

		//Save all connected users every 10 minutes:
		if (framesSinceLastUsersSave >= 40000 && zoneID != 0) {
			UserManager::Instance()->SaveAllActiveCharacters();
			framesSinceLastUsersSave = 0;

			if (PropertyManagementComponent::Instance() != nullptr) {
				PropertyManagementComponent::Instance()->Save();
			}
		}
		else framesSinceLastUsersSave++;

		//Every 10 min we ping our sql server to keep it alive hopefully:
		if (framesSinceLastSQLPing >= 40000) {
			//Find out the master's IP for absolutely no reason:
			std::string masterIP;
			int masterPort;
			sql::PreparedStatement* stmt = Database::CreatePreppedStmt("SELECT ip, port FROM servers WHERE name='master';");
			auto res = stmt->executeQuery();
			while (res->next()) {
				masterIP = res->getString(1).c_str();
				masterPort = res->getInt(2);
			}

			delete res;
			delete stmt;

			framesSinceLastSQLPing = 0;
		}
		else framesSinceLastSQLPing++;

		Metrics::EndMeasurement(MetricVariable::GameLoop);

		Metrics::StartMeasurement(MetricVariable::Sleep);

		t += std::chrono::milliseconds(currentFramerate);
		std::this_thread::sleep_until(t);
		
		Metrics::EndMeasurement(MetricVariable::Sleep);

		if (!ready && Game::server->GetIsConnectedToMaster())
		{
			// Some delay is required here or else we crash the client?
			
			framesSinceMasterStatus++;

			if (framesSinceMasterStatus >= 200)
			{
				Game::logger->Log("WorldServer", "Finished loading world with zone (%i), ready up!\n", Game::server->GetZoneID());

				MasterPackets::SendWorldReady(Game::server, Game::server->GetZoneID(), Game::server->GetInstanceID());

				ready = true;
			}
		}

		if (worldShutdownSequenceStarted && !worldShutdownSequenceComplete)
		{
			if (framesSinceShutdownSequence == 0) {

				ChatPackets::SendSystemMessage(UNASSIGNED_SYSTEM_ADDRESS, u"Server shutting down...", true);
				
				for (auto i = 0; i < Game::server->GetReplicaManager()->GetParticipantCount(); ++i)
				{
					const auto& player = Game::server->GetReplicaManager()->GetParticipantAtIndex(i);

					auto* entity = Player::GetPlayer(player);

					if (entity != nullptr && entity->GetCharacter() != nullptr)
					{
						auto* skillComponent = entity->GetComponent<SkillComponent>();

						if (skillComponent != nullptr)
						{
							skillComponent->Reset();
						}

						entity->GetCharacter()->SaveXMLToDatabase();
					}
				}

				if (PropertyManagementComponent::Instance() != nullptr) {
					ChatPackets::SendSystemMessage(UNASSIGNED_SYSTEM_ADDRESS, u"Property data saved...", true);
					PropertyManagementComponent::Instance()->Save();
				}
				
				ChatPackets::SendSystemMessage(UNASSIGNED_SYSTEM_ADDRESS, u"Character data saved...", true);
			}

			framesSinceShutdownSequence++;

			if (framesSinceShutdownSequence == 100)
			{
				while (Game::server->GetReplicaManager()->GetParticipantCount() > 0)
				{
					const auto& player = Game::server->GetReplicaManager()->GetParticipantAtIndex(0);

					Game::server->Disconnect(player, SERVER_DISCON_KICK);
				}
				
				CBITSTREAM;
				PacketUtils::WriteHeader(bitStream, MASTER, MSG_MASTER_SHUTDOWN_RESPONSE);
				Game::server->SendToMaster(&bitStream);
			}
			
			if (framesSinceShutdownSequence == 300)
			{
				break;
			}
		}

		Metrics::AddMeasurement(MetricVariable::CPUTime, (1e6 * (1000.0 * (std::clock() - metricCPUTimeStart))) / CLOCKS_PER_SEC);
		Metrics::EndMeasurement(MetricVariable::Frame);
	}
	
	//Delete our objects here:
	if (Game::physicsWorld) Game::physicsWorld = nullptr;
	if (Game::zoneManager) delete Game::zoneManager;

	Game::logger->Log("WorldServer", "Shutdown complete, zone (%i), instance (%i)\n", Game::server->GetZoneID(), instanceID);

	Metrics::Clear();
	Database::Destroy();
	delete Game::chatFilter;
	delete Game::server;
	delete Game::logger;

	worldShutdownSequenceComplete = true;

	exit(0);
}

dLogger * SetupLogger(int zoneID, int instanceID) {
	std::string logPath = "./logs/WorldServer_" + std::to_string(zoneID) + "_" + std::to_string(instanceID) + "_" + std::to_string(time(nullptr)) + ".log";
	bool logToConsole = false;
	bool logDebugStatements = false;
#ifdef _DEBUG
	logToConsole = true;
	logDebugStatements = true;
#endif

	return new dLogger(logPath, logToConsole, logDebugStatements);
}

// Tells chat a player is in this world (friends, guilds, teams and the activity log go by this).
void NotifyChatPlayerAdded(Entity* player) {
	if (player == nullptr || player->GetCharacter() == nullptr || player->GetParentUser() == nullptr) return;
	const auto& playerName = player->GetCharacter()->GetName();

	CBITSTREAM;
	PacketUtils::WriteHeader(bitStream, CHAT_INTERNAL, MSG_CHAT_INTERNAL_PLAYER_ADDED_NOTIFICATION);
	bitStream.Write(player->GetObjectID());
	bitStream.Write<uint16_t>(playerName.size());
	for (size_t i = 0; i < playerName.size(); i++)
	{
		bitStream.Write(playerName[i]);
	}

	auto zone = dZoneManager::Instance()->GetZone()->GetZoneID();
	bitStream.Write(zone.GetMapID());
	bitStream.Write(zone.GetInstanceID());
	bitStream.Write(zone.GetCloneID());
	bitStream.Write(player->GetParentUser()->GetMuteExpire());

	Game::chatServer->Send(&bitStream, SYSTEM_PRIORITY, RELIABLE, 0, Game::chatSysAddr, false);
}

void NotifyChatPlayerRemoved(LWOOBJID playerID) {
	CBITSTREAM;
	PacketUtils::WriteHeader(bitStream, CHAT_INTERNAL, MSG_CHAT_INTERNAL_PLAYER_REMOVED_NOTIFICATION);
	bitStream.Write(playerID);
	Game::chatServer->Send(&bitStream, SYSTEM_PRIORITY, RELIABLE, 0, Game::chatSysAddr, false);
}

void HandlePacketChat(Packet* packet) {
	if (packet->data[0] == ID_DISCONNECTION_NOTIFICATION || packet->data[0] == ID_CONNECTION_LOST) {
        Game::logger->Log("WorldServer", "Lost our connection to chat, zone(%i), instance(%i)\n", Game::server->GetZoneID(), Game::server->GetInstanceID());
		
		chatConnected = false;
	}

	if (packet->data[0] == ID_CONNECTION_REQUEST_ACCEPTED) {
		Game::logger->Log("WorldServer", "Established connection to chat, zone(%i), instance (%i)\n",Game::server -> GetZoneID(), Game::server -> GetInstanceID());
		Game::chatSysAddr = packet->systemAddress;

		chatConnected = true;

		// After a chat restart, chat knows nobody: tell it who is here.
		for (auto* player : Player::GetAllPlayers()) NotifyChatPlayerAdded(player);
	}

	if (packet->data[0] == ID_USER_PACKET_ENUM) {
		if (packet->data[1] == CHAT_INTERNAL) {
			switch (packet->data[3]) {
			case MSG_CHAT_INTERNAL_ROUTE_TO_PLAYER: {
				CINSTREAM;
				LWOOBJID playerID;
				inStream.Read(playerID);
				inStream.Read(playerID);

				auto player = EntityManager::Instance()->GetEntity(playerID);
				if (!player) return;

				auto sysAddr = player->GetSystemAddress();

				//Write our stream outwards:
				CBITSTREAM;
				if (packet->length > 16) {
					bitStream.Write(reinterpret_cast<const char*>(packet->data + 16), packet->length - 16); //16 bytes == header + playerID to skip
				}

				SEND_PACKET; //send routed packet to player

				break;
			}

			case MSG_CHAT_INTERNAL_ANNOUNCEMENT: {
				CINSTREAM;
				LWOOBJID header;
				inStream.Read(header);

				RakNet::RakString title;
				RakNet::RakString msg;

				inStream.Read(title);
				inStream.Read(msg);

				//Send to our clients:
				SlashCommandHandler::ShowAnnouncementToLocalPlayers(title.C_String(), msg.C_String());

				break;
			}

			case MSG_CHAT_INTERNAL_MUTE_UPDATE: {
				CINSTREAM;
				LWOOBJID playerId;
				time_t expire = 0;
				inStream.Read(playerId);
				inStream.Read(playerId);
				inStream.Read(expire);
				
				auto* entity = EntityManager::Instance()->GetEntity(playerId);

				if (entity != nullptr)
				{
					entity->GetParentUser()->SetMuteExpire(expire);

					entity->GetCharacter()->SendMuteNotice();
				}

				break;
			}

			case MSG_CHAT_INTERNAL_TEAM_UPDATE: {
				CINSTREAM;
				LWOOBJID header;
				inStream.Read(header);

				LWOOBJID teamID = 0;
				char lootOption = 0;
				char memberCount = 0;
				std::vector<LWOOBJID> members;

				inStream.Read(teamID);
				bool deleteTeam = false;
				inStream.Read(deleteTeam);

				if (deleteTeam)
				{
					TeamManager::Instance()->DeleteTeam(teamID);

					Game::logger->Log("WorldServer", "Deleting team (%llu)\n", teamID);

					break;
				}

				inStream.Read(lootOption);
				inStream.Read(memberCount);
				Game::logger->Log("WorldServer", "Updating team (%llu), (%i), (%i)\n", teamID, lootOption, memberCount);
				for (char i = 0; i < memberCount; i++)
				{
					LWOOBJID member = LWOOBJID_EMPTY;
					inStream.Read(member);
					members.push_back(member);

					Game::logger->Log("WorldServer", "Updating team member (%llu)\n", member);
				}

				TeamManager::Instance()->UpdateTeam(teamID, lootOption, members);

				break;
			}

			case MSG_CHAT_INTERNAL_GUILD_UPDATE: {
				CINSTREAM;
				LWOOBJID playerID = LWOOBJID_EMPTY;
				int64_t guildID = 0;
				uint16_t nameLength = 0;
				inStream.Read(playerID); // header
				inStream.Read(playerID);
				inStream.Read(guildID);
				inStream.Read(nameLength);

				std::u16string guildName;
				for (uint16_t i = 0; i < nameLength; i++) {
					uint16_t c = 0;
					if (!inStream.Read(c)) break;
					guildName.push_back(static_cast<char16_t>(c));
				}

				auto* entity = EntityManager::Instance()->GetEntity(playerID);
				if (entity == nullptr) break;

				auto* character = entity->GetComponent<CharacterComponent>();
				if (character == nullptr) break;

				character->SetGuild(static_cast<LWOOBJID>(guildID), guildName);
				EntityManager::Instance()->SerializeEntity(entity);
				break;
			}

			case MSG_CHAT_INTERNAL_PULL_PLAYER: {
				CINSTREAM;
				uint64_t header = 0;
				LWOOBJID targetPlayerID = LWOOBJID_EMPTY;
				RakNet::RakString gmName;
				uint32_t zoneID = 0;
				uint32_t zoneInstance = 0;
				uint32_t zoneClone = 0;
				uint16_t serverPort = 0;
				RakNet::RakString serverIP;

				const bool readOk = inStream.Read(header)
					&& inStream.Read(targetPlayerID)
					&& inStream.Read(gmName)
					&& inStream.Read(zoneID)
					&& inStream.Read(zoneInstance)
					&& inStream.Read(zoneClone)
					&& inStream.Read(serverPort)
					&& inStream.Read(serverIP);

				if (!readOk) break;

				auto* targetEntity = EntityManager::Instance()->GetEntity(targetPlayerID);
				if (targetEntity == nullptr || !targetEntity->IsPlayer()) break;

				auto* targetChar = targetEntity->GetCharacter();
				const auto targetSysAddr = targetEntity->GetSystemAddress();

				// If the player somehow landed in this exact instance right as the pull was routed, teleport locally.
				if (dZoneManager::Instance()->GetZone() != nullptr) {
					const auto currentZone = dZoneManager::Instance()->GetZone()->GetZoneID();
					if (zoneID == currentZone.GetMapID()
						&& zoneInstance == currentZone.GetInstanceID()
						&& zoneClone == currentZone.GetCloneID()
						&& serverPort == static_cast<uint16_t>(Game::server->GetPort())) {
						NiPoint3 pullPos;
						NiQuaternion pullRot;
						if (targetChar != nullptr && SlashCommandHandler::ConsumePendingPull(targetChar->GetName(), pullPos, pullRot)) {
							GameMessages::SendTeleport(targetEntity->GetObjectID(), pullPos, pullRot, targetSysAddr, true);
							ChatPackets::SendSystemMessage(targetSysAddr, u"You were pulled to " + GeneralUtils::ASCIIToUTF16(gmName.C_String()) + u".");
						}
						break;
					}
				}

				ChatPackets::SendSystemMessage(targetSysAddr, u"You are being pulled to " + GeneralUtils::ASCIIToUTF16(gmName.C_String()) + u"'s map...");

				if (targetChar != nullptr) {
					Game::logger->Log("WorldServer", "Pulling %s (%llu) to Zone %u (Instance %u | Clone %u) at %s:%u by GM %s\n",
						targetChar->GetName().c_str(), targetPlayerID, zoneID, zoneInstance, zoneClone, serverIP.C_String(), serverPort, gmName.C_String());

					targetChar->SetZoneID(zoneID);
					targetChar->SetZoneInstance(zoneInstance);
					targetChar->SetZoneClone(zoneClone);
					targetChar->SetTargetScene("");

					if (auto* charComp = targetEntity->GetComponent<CharacterComponent>()) {
						charComp->SetLastRocketConfig(u"");
					}

					targetChar->SaveXMLToDatabase();
				}

				GameMessages::StopAll2DAmbientSounds(targetEntity);
				WorldPackets::SendTransferToWorld(targetSysAddr, serverIP.C_String(), serverPort, false);
				break;
			}

			case MSG_CHAT_INTERNAL_PULL_PLAYER_RESULT: {
				CINSTREAM;
				uint64_t header = 0;
				LWOOBJID gmObjectID = LWOOBJID_EMPTY;
				bool success = false;
				RakNet::RakString targetName;
				RakNet::RakString message;

				const bool readOk = inStream.Read(header)
					&& inStream.Read(gmObjectID)
					&& inStream.Read(success)
					&& inStream.Read(targetName)
					&& inStream.Read(message);

				if (!readOk) break;

				if (!success) {
					SlashCommandHandler::CancelPendingPull(targetName.C_String());
				}

				if (auto* gmEntity = EntityManager::Instance()->GetEntity(gmObjectID)) {
					ChatPackets::SendSystemMessage(gmEntity->GetSystemAddress(), GeneralUtils::ASCIIToUTF16(message.C_String()));
				}
				break;
			}

			default:
				Game::logger->Log("WorldServer", "Received an unknown chat internal: %i\n", int(packet->data[3]));
			}
		}
	}
}

/**
 * Alpha brick-by-brick save (MSG_WORLD_CLIENT_BLUEPRINT_SAVE_REQUEST = 27), built by B3Saver::requestBlueprintSave
 * (0x0095c1c0). Payload offsets (after the 8-byte header):
 *   0x00 u32 autosave, 0x04 u64 requestID (B3Saver +0x288, echoed back), 0x14 u32 isNew, 0x41 u16 name bytes, 0x43 u16 description bytes,
 *   0x45 u32 lxfml bytes, 0x65 name (UTF-16), description (UTF-16), lxfml.
 * The reply is MSG_CLIENT_BLUEPRINT_SAVE_RESPONSE (20), parsed by FUN_0095c9d0:
 *   u64 requestID, u64 blueprintID, u64 (unused), u32 mode (0 = new blueprint text, 1 = silent, else "Save succeeded"),
 *   u32 result (0 ok; 1-7 = BBB_COULD_NOT_BEGIN_TRANSACTION .. BBB_SAVE_INVENTORY_FULL).
 * On success the client renames its local .lxfml to the blueprint id and, when saving to exit, leaves BBB.
 */
static void HandleAlphaBlueprintSaveRequest(Packet* packet) {
	constexpr uint32_t payload = 8;
	constexpr uint32_t stringsStart = payload + 0x65;

	const auto sendResponse = [packet](LWOOBJID requestId, LWOOBJID blueprintId, uint32_t mode, uint32_t result) {
		CBITSTREAM;
		PacketUtils::WriteHeader(bitStream, CLIENT, MSG_CLIENT_BLUEPRINT_SAVE_RESPONSE);
		bitStream.Write<LWOOBJID>(requestId);
		bitStream.Write<LWOOBJID>(blueprintId);
		bitStream.Write<LWOOBJID>(0);
		bitStream.Write<uint32_t>(mode);
		bitStream.Write<uint32_t>(result);
		// The client (FUN_0095c9d0) accepts the response only if payload+0 u64 == B3Saver+0x278; log the exact
		// bytes so the request/response echo can be compared against the raw request below.
		std::string hex;
		for (uint32_t i = 12; i < 20 && i < packet->length; i++) { // requestId = payload+0x04 = packet bytes 12..19
			char buf[4];
			snprintf(buf, sizeof(buf), "%02x ", packet->data[i]);
			hex += buf;
		}
		Game::logger->Log("BlueprintSave", "Save response: requestId %llu (request bytes @12..19: %s) blueprint %llu mode %u result %u\n",
			requestId, hex.c_str(), blueprintId, mode, result);
		Game::server->Send(&bitStream, packet->systemAddress, false);
	};

	if (packet->length < stringsStart) {
		Game::logger->Log("BlueprintSave", "Save request too short (%u bytes)\n", packet->length);
		return;
	}

	const LWOOBJID requestId = PacketUtils::ReadPacketU64(payload + 0x04, packet);
	{
		std::string hex;
		for (uint32_t i = payload; i < payload + 0x50 && i < packet->length; i++) {
			char buf[4];
			snprintf(buf, sizeof(buf), "%02x ", packet->data[i]);
			hex += buf;
		}
		Game::logger->Log("BlueprintSave", "Save request raw (first 0x50 bytes after header): %s\n", hex.c_str());
	}
	const uint32_t isNew = PacketUtils::ReadPacketU32(payload + 0x14, packet);
	// payload+0x0c (u64) carries the blueprint id being edited, 0 for a fresh model (client builder writes
	// B3Saver+0x290 here). Re-saving an existing model must UPDATE its ugc row and echo the same id back.
	const LWOOBJID existingBlueprint = PacketUtils::ReadPacketU64(payload + 0x0c, packet);
	const uint16_t nameBytes = PacketUtils::ReadPacketU16(payload + 0x41, packet);
	const uint16_t descriptionBytes = PacketUtils::ReadPacketU16(payload + 0x43, packet);
	const uint32_t lxfmlBytes = PacketUtils::ReadPacketU32(payload + 0x45, packet);
	const uint32_t mode = isNew != 0 ? 0 : 2;

	const uint64_t lxfmlStart = uint64_t(stringsStart) + nameBytes + descriptionBytes;
	if (lxfmlStart + lxfmlBytes > packet->length) {
		Game::logger->Log("BlueprintSave", "Save request sizes don't fit: name %u desc %u lxfml %u, packet %u\n", nameBytes, descriptionBytes, lxfmlBytes, packet->length);
		sendResponse(requestId, LWOOBJID_EMPTY, mode, 5); // BBB_BAD_INPUT
		return;
	}

	// payload+0x00 is 1 for an autosave (B3Saver::doAutosave: every 5 minutes, and when the builder closes) and 0 for a
	// save by the player. Autosaves are not models: storing them gave players a " " item on every unsaved exit, or an
	// empty model when no bricks were left. Mode 1 keeps the reply silent, and any result but 0 makes the client delete
	// its temporary file without resetting the workspace (0x0095c9d0, 0x009710f0). The client doesn't wait for it to close.
	if (PacketUtils::ReadPacketU32(payload, packet) == 1) {
		Game::logger->Log("BlueprintSave", "Ignored autosave: request %llu, %u bytes lxfml\n", requestId, lxfmlBytes);
		sendResponse(requestId, LWOOBJID_EMPTY, 1, 5);
		return;
	}

	if (lxfmlBytes == 0) {
		Game::logger->Log("BlueprintSave", "Refused empty save: request %llu, isNew %u, existing %llu\n", requestId, isNew, existingBlueprint);
		sendResponse(requestId, LWOOBJID_EMPTY, mode, 5); // BBB_BAD_INPUT
		return;
	}

	auto* user = UserManager::Instance()->GetUser(packet->systemAddress);
	auto* player = user != nullptr ? EntityManager::Instance()->GetEntity(user->GetLoggedInChar()) : nullptr;
	auto* inventory = player != nullptr ? player->GetComponent<InventoryComponent>() : nullptr;
	if (inventory == nullptr || player->GetCharacter() == nullptr) {
		sendResponse(requestId, LWOOBJID_EMPTY, mode, 1);
		return;
	}

	std::u16string name;
	for (uint32_t i = 0; i + 1 < nameBytes; i += 2) {
		name.push_back(PacketUtils::ReadPacketU16(stringsStart + i, packet));
	}

	LWOOBJID blueprintId = LWOOBJID_EMPTY;
	bool isUpdate = false;
	if (existingBlueprint != LWOOBJID_EMPTY && isNew == 0) {
		// Only the maker's account may save over a model: the id comes from the client, and anyone can see the ids of
		// models on exhibits and properties. Someone else's model is stored as a new one.
		uint32_t ownerAccount = 0;
		try {
			auto* stmt = Database::CreatePreppedStmt("SELECT `account_id` FROM `ugc` WHERE `id` = ? LIMIT 1;");
			stmt->setUInt64(1, existingBlueprint & ~((1ULL << 32) | (1ULL << 60)));
			auto* res = stmt->executeQuery();
			if (res->next()) ownerAccount = res->getUInt(1);
			delete res;
			delete stmt;
		}
		catch (sql::SQLException& e) {
			Game::logger->Log("BlueprintSave", "Failed to look up the owner of blueprint %llu: %s\n", existingBlueprint, e.what());
			sendResponse(requestId, LWOOBJID_EMPTY, mode, 2); // BBB_COULD_NOT_SAVE_BP
			return;
		}

		if (ownerAccount == user->GetAccountID()) {
			blueprintId = existingBlueprint;
			isUpdate = true;
		} else {
			Game::logger->Log("BlueprintSave", "Blueprint %llu belongs to account %u, not %u: saving as a new model\n", existingBlueprint, ownerAccount, user->GetAccountID());
		}
	}
	if (!isUpdate) {
		const auto blueprintIdSmall = ObjectIDManager::GenerateRandomObjectID();
		blueprintId = blueprintIdSmall;
		blueprintId = GeneralUtils::SetBit(blueprintId, OBJECT_BIT_CHARACTER);
		blueprintId = GeneralUtils::SetBit(blueprintId, OBJECT_BIT_PERSISTENT);
	}
	const uint64_t blueprintIdSmall = blueprintId & ~((1ULL << 32) | (1ULL << 60));

	try {
		std::istringstream lxfml(std::string(reinterpret_cast<const char*>(packet->data + lxfmlStart), lxfmlBytes));
		if (isUpdate) {
			auto* upd = Database::CreatePreppedStmt("UPDATE `ugc` SET `lxfml` = ?, `filename` = ? WHERE `id` = ?;");
			upd->setBlob(1, &lxfml);
			upd->setString(2, GeneralUtils::UTF16ToWTF8(name));
			upd->setUInt64(3, blueprintIdSmall);
			upd->execute();
			delete upd;
			ExhibitModeration::OnBlueprintEdited(blueprintIdSmall, player);
		} else {
			auto* insert = Database::CreatePreppedStmt("INSERT INTO `ugc`(`id`, `account_id`, `character_id`, `is_optimized`, `lxfml`, `bake_ao`, `filename`) VALUES (?,?,?,?,?,?,?)");
			insert->setUInt(1, blueprintIdSmall);
			insert->setInt(2, user->GetAccountID());
			insert->setInt(3, player->GetCharacter()->GetID());
			insert->setInt(4, 0);
			insert->setBlob(5, &lxfml);
			insert->setBoolean(6, false);
			insert->setString(7, GeneralUtils::UTF16ToWTF8(name));
			insert->execute();
			delete insert;
		}
	}
	catch (sql::SQLException& e) {
		Game::logger->Log("BlueprintSave", "Failed to store blueprint: %s\n", e.what());
		sendResponse(requestId, LWOOBJID_EMPTY, mode, 2); // BBB_COULD_NOT_SAVE_BP
		return;
	}

	Game::logger->Log("BlueprintSave", "Saved blueprint %llu (\"%s\", %u bytes lxfml, starts %02x %02x %02x %02x) for %llu, request %llu, isNew %u, update %i (existing %llu)\n",
		blueprintId, GeneralUtils::UTF16ToWTF8(name).c_str(), lxfmlBytes,
		lxfmlBytes > 0 ? packet->data[lxfmlStart] : 0, lxfmlBytes > 1 ? packet->data[lxfmlStart + 1] : 0,
		lxfmlBytes > 2 ? packet->data[lxfmlStart + 2] : 0, lxfmlBytes > 3 ? packet->data[lxfmlStart + 3] : 0,
		player->GetObjectID(), requestId, isNew, int(isUpdate), existingBlueprint);

	sendResponse(requestId, blueprintId, mode, 0);

	// LOT 6662 "FreeBuild Model": the free-build model item (also the target LOT of the alpha showcase missions).
	// Its subkey is the blueprint id (LWOBlueprintComponent u_subkey). Don't add a duplicate item when
	// re-saving an existing model — the item with this subkey is already in the MODELS inventory.
	if (inventory->FindItemBySubKey(blueprintId, eInventoryType::MODELS) == nullptr) {
		inventory->AddItem(6662, 1, eInventoryType::MODELS, {}, LWOOBJID_EMPTY, true, false, blueprintId);
	} else {
		Game::logger->Log("BlueprintSave", "Blueprint %llu already has a MODELS item; not adding a duplicate\n", blueprintId);
	}
}

// Only for packets from our own connection to the master server. Clients can send any bytes they like, so nothing that
// arrives through Game::server->Receive() may get here.
void HandleMasterPacket(Packet* packet) {
	if (packet->length < 4 || packet->data[0] != ID_USER_PACKET_ENUM) return;

	if (packet->data[1] == MASTER) {
		switch (packet->data[3]) {
			case MSG_MASTER_REQUEST_PERSISTENT_ID_RESPONSE: {
				uint64_t requestID = PacketUtils::ReadPacketU64(8, packet);
				uint32_t objectID = PacketUtils::ReadPacketU32(16, packet);
				ObjectIDManager::Instance()->HandleRequestPersistentIDResponse(requestID, objectID);
				break;
			}

			case MSG_MASTER_REQUEST_ZONE_TRANSFER_RESPONSE: {
				uint64_t requestID = PacketUtils::ReadPacketU64(8, packet);
				ZoneInstanceManager::Instance()->HandleRequestZoneTransferResponse(requestID, packet);
				break;
			}

			case MSG_MASTER_SESSION_KEY_RESPONSE: {
				//Read our session key, to which connection and to which user it belongs:
				SystemAddress clientAddress;
				clientAddress.binaryAddress = PacketUtils::ReadPacketU32(8, packet);
				clientAddress.port = PacketUtils::ReadPacketU16(12, packet);
				const std::string sessionKey = PacketUtils::ReadString(14, packet, false).substr(0, 32);
				const std::string username = PacketUtils::ReadString(47, packet, false);

				//Find them:
				const auto it = g_PendingValidations.find(clientAddress);
				if (it == g_PendingValidations.end()) return; // Disconnected while master was answering

				//Take the entry out first, so every path below leaves nothing behind:
				const PendingValidation validation = it->second;
				g_PendingValidations.erase(it);

				//Verify it. An empty key means master knows no session for this user:
				if (validation.username != username || sessionKey.empty() || !GeneralUtils::TimingSafeEquals(sessionKey, validation.sessionKey)) {
					Game::logger->Log("WorldServer", "Session key mismatch for user %s at %s\n", validation.username.c_str(), clientAddress.ToString());
					Game::server->Disconnect(clientAddress, SERVER_DISCON_INVALID_SESSION_KEY);
					return;
				}
				else {
					Game::logger->Log("WorldServer", "User %s authenticated with correct key.\n", username.c_str());

					UserManager::Instance()->DeleteUser(clientAddress);

					//Create our user and send them in:
					UserManager::Instance()->CreateUser(clientAddress, username, sessionKey);

					WorldPackets::SendLoadCurrentZone(clientAddress);

					if (Game::server->GetZoneID() == 0) {
						//Since doing this reroute breaks the client's request, we have to call this manually.
						UserManager::Instance()->RequestCharacterList(clientAddress);
					}

					//Notify master:
					{
						CBITSTREAM;
						PacketUtils::WriteHeader(bitStream, MASTER, MSG_MASTER_PLAYER_ADDED);
						bitStream.Write((LWOMAPID)Game::server->GetZoneID());
						bitStream.Write((LWOINSTANCEID)instanceID);
						Game::server->SendToMaster(&bitStream);
					}
				}

				break;
			}
			case MSG_MASTER_AFFIRM_TRANSFER_REQUEST: {
				const uint64_t requestID = PacketUtils::ReadPacketU64(8, packet);

				Game::logger->Log("MasterServer", "Got affirmation request of transfer %llu\n", requestID);

				CBITSTREAM

				PacketUtils::WriteHeader(bitStream, MASTER, MSG_MASTER_AFFIRM_TRANSFER_RESPONSE);
				bitStream.Write(requestID);
				Game::server->SendToMaster(&bitStream);

				break;
			}

			case MSG_MASTER_SHUTDOWN: {
				worldShutdownSequenceStarted = true;
				Game::logger->Log("WorldServer", "Got shutdown request from master, zone (%i), instance (%i)\n", Game::server->GetZoneID(), Game::server->GetInstanceID());
				break;
			}

			case MSG_MASTER_NEW_SESSION_ALERT: {
				const std::string sessionKey = PacketUtils::ReadString(8, packet, false).substr(0, 32);
				const std::string username = PacketUtils::ReadString(41, packet, false);

				//Find them:
				User* user = UserManager::Instance()->GetUser(username);
				if (!user) {
					Game::logger->Log("WorldServer", "Got new session alert for user %s, but they're not logged in.\n", username.c_str());
					return;
				}

				//Check the key:
				if (!GeneralUtils::TimingSafeEquals(sessionKey, user->GetSessionKey())) {
					Game::logger->Log("WorldServer", "Got new session alert for user %s, but the session key is invalid.\n", username.c_str());
					Game::server->Disconnect(user->GetSystemAddress(), SERVER_DISCON_INVALID_SESSION_KEY);
					return;
				}
				break;
			}

			default:
				Game::logger->Log("WorldServer", "Unknown packet ID from master %i\n", int(packet->data[3]));
		}
	}
}

// Chat messages a client may have forwarded to the chat server, which can't tell them from messages of a world server:
// everything the alpha client routes itself. Guild creation comes in through TMP_GUILD_CREATE.
static bool IsRoutableChatMessage(uint32_t id) {
	switch (id) {
		case MSG_CHAT_GENERAL_CHAT_MESSAGE:
		case MSG_CHAT_PRIVATE_CHAT_MESSAGE:
		case MSG_CHAT_ADD_FRIEND:
		case MSG_CHAT_REMOVE_FRIEND:
		case MSG_CHAT_GET_FRIENDS_LIST:
		case MSG_CHAT_ADD_IGNORE:
		case MSG_CHAT_REMOVE_IGNORE:
		case MSG_CHAT_GET_IGNORE_LIST:
		case MSG_CHAT_TEAM_INVITE:
		case MSG_CHAT_TEAM_INVITE_RESPONSE:
		case MSG_CHAT_TEAM_KICK:
		case MSG_CHAT_TEAM_LEAVE:
		case MSG_CHAT_TEAM_SET_LOOT:
		case MSG_CHAT_TEAM_SET_LEADER:
		case MSG_CHAT_TEAM_GET_STATUS:
		case MSG_CHAT_GUILD_INVITE:
		case MSG_CHAT_GUILD_INVITE_RESPONSE:
		case MSG_CHAT_GUILD_LEAVE:
		case MSG_CHAT_GUILD_KICK:
		case MSG_CHAT_GUILD_GET_STATUS:
		case MSG_CHAT_GUILD_GET_ALL:
		case MSG_CHAT_REQUEST_MINIMUM_CHAT_MODE:
		case MSG_CHAT_REQUEST_MINIMUM_CHAT_MODE_PRIVATE:
			return true;
		default:
			return false;
	}
}

void HandlePacket(Packet* packet) {
	if (packet->length < 1) return;

	if (packet->data[0] == ID_DISCONNECTION_NOTIFICATION || packet->data[0] == ID_CONNECTION_LOST) {
		// Before the user check: a connection that never finished validating has no user
		g_PendingValidations.erase(packet->systemAddress);

		auto user = UserManager::Instance()->GetUser(packet->systemAddress);
		if (!user) return;

		auto c = user->GetLastUsedChar();
		if (!c) {
			UserManager::Instance()->DeleteUser(packet->systemAddress);
			return;
		}

		auto* entity = EntityManager::Instance()->GetEntity(c->GetObjectID());

		if (!entity)
		{
			entity = Player::GetPlayer(packet->systemAddress);
		}

		if (entity) {
			auto* skillComponent = entity->GetComponent<SkillComponent>();

			if (skillComponent != nullptr)
			{
				skillComponent->Reset();
			}

			entity->GetCharacter()->SaveXMLToDatabase();

			Game::logger->Log("WorldServer", "Deleting player %llu\n", entity->GetObjectID());

			EntityManager::Instance()->DestroyEntity(entity);

			NotifyChatPlayerRemoved(c->GetObjectID());
		}

		UserManager::Instance()->DeleteUser(packet->systemAddress);

		if (PropertyManagementComponent::Instance() != nullptr) {
			PropertyManagementComponent::Instance()->Save();
		}

		CBITSTREAM;
		PacketUtils::WriteHeader(bitStream, MASTER, MSG_MASTER_PLAYER_REMOVED);
		bitStream.Write((LWOMAPID)Game::server->GetZoneID());
		bitStream.Write((LWOINSTANCEID)instanceID);
		Game::server->SendToMaster(&bitStream);
	}

	if (packet->length < 4) return; // data[1] and data[3] are read below
	if (packet->data[0] != ID_USER_PACKET_ENUM) return;
	if (packet->data[1] == SERVER) {
		if (packet->data[3] == MSG_SERVER_VERSION_CONFIRM) {
			AuthPackets::HandleHandshake(Game::server, packet);
		}
	}

	if (packet->data[1] != WORLD) return;
	
	switch (packet->data[3]) {
		case MSG_WORLD_CLIENT_SLASH_RELOAD_MAP:
			MapEditing::HandleReload(packet);
			break;

		case MSG_WORLD_CLIENT_SLASH_PUSH_MAP_REQUEST:
			MapEditing::HandlePushRequest(packet);
			break;

		case MSG_WORLD_CLIENT_SLASH_PUSH_MAP:
			MapEditing::HandlePush(packet);
			break;

		case MSG_WORLD_CLIENT_SLASH_PULL_MAP:
			MapEditing::HandlePull(packet);
			break;

		case MSG_WORLD_CLIENT_LOCK_MAP_REQUEST:
			MapEditing::HandleLock(packet);
			break;

		case MSG_WORLD_CLIENT_VALIDATION: {
			std::string username = PacketUtils::ReadString(0x08, packet, true);
			std::string sessionKey = PacketUtils::ReadString(74, packet, true).substr(0, 32);

			// Both are wchar[33] fields, and the checksum is read from the end of the packet
			if (packet->length <= 74 || username.empty() || username.size() > 33) {
				Game::logger->Log("WorldServer", "Ignoring a malformed validation from %s (%u bytes)\n", packet->systemAddress.ToString(), packet->length);
				return;
			}

			// A connection validates once. More is a client flooding master or swapping accounts.
			if (g_PendingValidations.find(packet->systemAddress) != g_PendingValidations.end() || UserManager::Instance()->GetUser(packet->systemAddress) != nullptr) {
				Game::logger->Log("WorldServer", "Ignoring a repeated validation from %s\n", packet->systemAddress.ToString());
				return;
			}

			std::string clientDatabaseChecksum = PacketUtils::ReadString(packet->length - 33, packet, false);

			// sometimes client puts a null terminator at the end of the checksum and sometimes doesn't, weird
			clientDatabaseChecksum = clientDatabaseChecksum.substr(0, 32);

			// If the check is turned on, validate the client's database checksum.
			if (Game::config->GetValue("check_fdb") == "1" && !databaseChecksum.empty()) {
				uint32_t gmLevel = 0;
				auto* stmt = Database::CreatePreppedStmt("SELECT gm_level FROM accounts WHERE name=? LIMIT 1;");
				stmt->setString(1, username.c_str());
				
				auto* res = stmt->executeQuery();
				while (res->next()) {
					gmLevel = res->getInt(1);
				}

				delete stmt;
				delete res;

				// Developers may skip this check
				if (gmLevel < 8 && clientDatabaseChecksum != databaseChecksum) {
					Game::logger->Log("WorldServer", "Client's database checksum does not match the server's, aborting connection.\n");
					Game::server->Disconnect(packet->systemAddress, SERVER_DISCON_KICK);
					return;
				}
			}
			
			//Request the session info from Master:
			CBITSTREAM;
			PacketUtils::WriteHeader(bitStream, MASTER, MSG_MASTER_REQUEST_SESSION_KEY);
			bitStream.Write<uint32_t>(packet->systemAddress.binaryAddress);
			bitStream.Write<uint16_t>(packet->systemAddress.port);
			PacketUtils::WriteString(bitStream, username, 64);
			Game::server->SendToMaster(&bitStream);

			//Insert info into our pending list
			g_PendingValidations[packet->systemAddress] = { username, sessionKey };
                            
			break;
		}

		case MSG_WORLD_CLIENT_CHARACTER_LIST_REQUEST: {
			//We need to delete the entity first, otherwise the char list could delete it while it exists in the world!
			if (Game::server->GetZoneID() != 0) {
				auto user = UserManager::Instance()->GetUser(packet->systemAddress);
				if (!user) return;
				auto* lastUsed = user->GetLastUsedChar();
				auto* playerEntity = lastUsed != nullptr ? lastUsed->GetEntity() : nullptr;
				if (playerEntity != nullptr) {
					// Back to character select: the later disconnect finds no player any more, so chat has to hear it here.
					NotifyChatPlayerRemoved(playerEntity->GetObjectID());
					EntityManager::Instance()->DestroyEntity(playerEntity);
				}
			}

			//This loops prevents users who aren't authenticated to double-request the char list, which
			//would make the login screen freeze sometimes. 
			if (g_PendingValidations.find(packet->systemAddress) != g_PendingValidations.end()) return;

			UserManager::Instance()->RequestCharacterList(packet->systemAddress);
			break;
		}

		case MSG_WORLD_CLIENT_GAME_MSG: {
            RakNet::BitStream bitStream(packet->data, packet->length, false);
                            
            uint64_t header;

			// Alpha WORLD[5] carrier: [header][u32 payload byte length][objectID][u32 gameMsgID][payload]
			// (same layout as the client-bound CLIENT[11] carrier, see dServer::Send).
			uint32_t messageLength; // byte length of the payload after the gameMsgID

            LWOOBJID objectID;
            uint32_t messageID;

            bitStream.Read(header);
            bitStream.Read(messageLength);
            bitStream.Read(objectID);
            bitStream.Read(messageID);

            RakNet::BitStream dataStream;
            const auto payloadBits = std::min<BitSize_t>(static_cast<BitSize_t>(messageLength) * 8, bitStream.GetNumberOfUnreadBits());
            bitStream.Read(dataStream, payloadBits);
                                    
            GameMessageHandler::HandleMessage(&dataStream, packet->systemAddress, objectID, GAME_MSG(messageID));
            PacketUtils::SavePacket("messageID.bin", (char*)bitStream.GetData(), bitStream.GetNumberOfBytesUsed());
            break;
        }

		case MSG_WORLD_CLIENT_CHARACTER_CREATE_REQUEST: {
			UserManager::Instance()->CreateCharacter(packet->systemAddress, packet);
			break;
		}

		case MSG_WORLD_CLIENT_LOGIN_REQUEST: {
			RakNet::BitStream inStream(packet->data, packet->length, false);
			uint64_t header = inStream.Read(header);
							
			LWOOBJID playerID = 0;
			inStream.Read(playerID);
			playerID = GeneralUtils::ClearBit(playerID, OBJECT_BIT_CHARACTER);
			playerID = GeneralUtils::ClearBit(playerID, OBJECT_BIT_PERSISTENT);

			UserManager::Instance()->LoginCharacter(packet->systemAddress, static_cast<uint32_t>(playerID));
			break;
		}

		case MSG_WORLD_CLIENT_CHARACTER_DELETE_REQUEST: {
			UserManager::Instance()->DeleteCharacter(packet->systemAddress, packet);
			//Doesn't seem like alpha uses this
			//UserManager::Instance()->RequestCharacterList(packet->systemAddress);
			break;
		}
                        
		case MSG_WORLD_CLIENT_CHARACTER_RENAME_REQUEST: {
			UserManager::Instance()->RenameCharacter(packet->systemAddress, packet);
			break;
		}

		case MSG_WORLD_CLIENT_LEVEL_LOAD_COMPLETE: {
            Game::logger->Log("WorldServer", "Received level load complete from user.\n");
            User* user = UserManager::Instance()->GetUser(packet->systemAddress);
            if (user) {
                Character* c = user->GetLastUsedChar();
                if (c != nullptr) { 
					// Once per login: a second one would make a second player for the same character.
					if (c->GetEntity() != nullptr) {
						Game::logger->Log("WorldServer", "Ignoring a repeated level load complete from %s\n", c->GetName().c_str());
						break;
					}

                    std::u16string username = GeneralUtils::ASCIIToUTF16(c->GetName());
					auto saveData = BuildAlphaSaveData(c->GetXMLData());

					// LWOCharacterComponent::LoadConfigData (0x00c699a0) reads "guildid" (int64 -> +0x98) and "guildname"
					// (wstring -> +0x104). With a guild id the client asks for the roster, and POPULATE_GUILD then shows
					// the chatbox's guild button ("PlayerInGuild").
					try {
						auto* stmt = Database::CreatePreppedStmt(
							"SELECT g.id, g.name FROM guild_members m JOIN guilds g ON g.id = m.guild_id WHERE m.character_id = ? LIMIT 1");
						stmt->setUInt(1, c->GetID());
						auto* res = stmt->executeQuery();
						if (res->next()) {
							saveData.push_back(new LDFData<uint64_t>(u"guildid", static_cast<uint64_t>(res->getInt64(1))));
							saveData.push_back(new LDFData<std::u16string>(u"guildname", GeneralUtils::ASCIIToUTF16(std::string(res->getString(2).c_str()))));
						}
						delete res;
						delete stmt;
					} catch (std::exception& ex) {
						Game::logger->Log("WorldServer", "Could not load guild for character %u: %s\n", c->GetID(), ex.what());
					}

					// LoadConfigData also reads "nVotes" (int -> +0xf4, showcase votes left today) and "reputation" (int64 ->
					// +0x158).
					ExhibitVotes::SeedTotal(c->GetID(), c->GetXMLData());
					saveData.push_back(new LDFData<int32_t>(u"nVotes", ExhibitVotes::VotesLeft(user->GetAccountID())));
					saveData.push_back(new LDFData<uint64_t>(u"reputation", ExhibitVotes::TotalOf(c->GetID())));

					// Must match where the player entity is placed: a pending GM /pull target if present,
					// otherwise the arrival point when coming from another zone, or the saved position (or zone spawn).
					NiPoint3 startPos = dZoneManager::Instance()->GetZone()->GetSpawnPos();
					NiQuaternion startRot = dZoneManager::Instance()->GetZone()->GetSpawnRot();
					const bool hasPullPos = SlashCommandHandler::ConsumePendingPull(c->GetName(), startPos, startRot);
					if (!hasPullPos && !c->GetArrivalPoint(startPos, startRot) && c->GetOriginalPos() != NiPoint3::ZERO) {
						startPos = c->GetOriginalPos();
						startRot = c->GetOriginalRot();
					}

					WorldPackets::SendCreateCharacter(packet->systemAddress, c->GetObjectID(), c->GetXMLData(), username, c->GetGMLevel(), saveData, startPos, startRot);
					for (auto* entry : saveData) delete entry;
						
                    WorldPackets::SendServerState(packet->systemAddress);

					Game::server->GetReplicaManager()->AddParticipant(packet->systemAddress);
                    
                    EntityInfo info {};
                    info.lot = 1;
					Entity* player = EntityManager::Instance()->CreateEntity(info, UserManager::Instance()->GetUser(packet->systemAddress));

					if (hasPullPos) {
						if (auto* phys = player->GetComponent<ControllablePhysicsComponent>()) {
							phys->SetPosition(startPos);
							phys->SetRotation(startRot);
						}
					}

					const auto respawnPoint = player->GetCharacter()->GetRespawnPoint(dZoneManager::Instance()->GetZone()->GetWorldID());
					
					EntityManager::Instance()->ConstructEntity(player, UNASSIGNED_SYSTEM_ADDRESS, true);
					
					if (respawnPoint != NiPoint3::ZERO)
					{
						GameMessages::SendPlayerReachedRespawnCheckpoint(player, respawnPoint, NiQuaternion::IDENTITY);
					}
					
                    EntityManager::Instance()->ConstructAllEntities(packet->systemAddress);

					player->GetComponent<CharacterComponent>()->SetLastRocketConfig(u"");
					
					c->SetRetroactiveFlags();

					player->GetCharacter()->SetTargetScene("");

					// Fix the destroyable component
					auto* destroyableComponent = player->GetComponent<DestroyableComponent>();

					if (destroyableComponent != nullptr)
					{
						destroyableComponent->FixStats();
					}

					//Tell the player to generate BBB models, if any:
					if (g_CloneID != 0) {
						const auto& worldId = dZoneManager::Instance()->GetZone()->GetZoneID();

						const auto zoneId = Game::server->GetZoneID();
						const auto cloneId = g_CloneID;

						std::stringstream query;

						query << "SELECT id FROM PropertyTemplate WHERE mapID = " << std::to_string(zoneId) << ";";

						auto result = CDClientDatabase::ExecuteQuery(query.str());

						if (result.eof() || result.fieldIsNull(0)) {
							Game::logger->Log("WorldServer", "No property templates found for zone %d, not sending BBB\n", zoneId);
							goto noBBB;
						}

						//Check for BBB models:
						auto stmt = Database::CreatePreppedStmt("SELECT ugc_id FROM properties_contents WHERE lot=14 AND property_id=?");

						int templateId = result.getIntField(0);

						result.finalize();
						
						auto* propertyLookup = Database::CreatePreppedStmt("SELECT * FROM properties WHERE template_id = ? AND clone_id = ?;");

						propertyLookup->setInt(1, templateId);
						propertyLookup->setInt64(2, g_CloneID);

						auto* propertyEntry = propertyLookup->executeQuery();
						uint64_t propertyId = 0;

						if (propertyEntry->next()) {
							propertyId = propertyEntry->getUInt64(1);
						}

						delete propertyLookup;

						stmt->setUInt64(1, propertyId);
						auto res = stmt->executeQuery();
						while (res->next()) {
							Game::logger->Log("UGC", "Getting lxfml ugcID: " + std::to_string(res->getUInt(1)) + "\n");

							//Get lxfml:
							auto stmtL = Database::CreatePreppedStmt("SELECT lxfml from ugc where id=?");
							stmtL->setUInt(1, res->getUInt(1));

							auto lxres = stmtL->executeQuery();
							
							while (lxres->next()) {
								auto lxfml = lxres->getBlob(1);

								lxfml->seekg(0, std::ios::end);
								size_t lxfmlSize = lxfml->tellg();
								lxfml->seekg(0);

								//Send message:
								{
									LWOOBJID blueprintID = res->getUInt(1);
									blueprintID = GeneralUtils::SetBit(blueprintID, OBJECT_BIT_CHARACTER);
									blueprintID = GeneralUtils::SetBit(blueprintID, OBJECT_BIT_PERSISTENT);

									CBITSTREAM;
									PacketUtils::WriteHeader(bitStream, CLIENT, MSG_CLIENT_BLUEPRINT_SAVE_RESPONSE);
									bitStream.Write<LWOOBJID>(0); //always zero so that a check on the client passes
									bitStream.Write<unsigned int>(0);
									bitStream.Write<unsigned int>(1);
									bitStream.Write(blueprintID);

									bitStream.Write<uint32_t>(lxfmlSize + 9);

									//Write a fake sd0 header:
									bitStream.Write<unsigned char>(0x73); //s
									bitStream.Write<unsigned char>(0x64); //d
									bitStream.Write<unsigned char>(0x30); //0
									bitStream.Write<unsigned char>(0x01); //1
									bitStream.Write<unsigned char>(0xFF); //end magic

									bitStream.Write<uint32_t>(lxfmlSize);

									for (size_t i = 0; i < lxfmlSize; ++i)
										bitStream.Write<uint8_t>(lxfml->get());

									SystemAddress sysAddr = packet->systemAddress;
									SEND_PACKET;
									PacketUtils::SavePacket("lxfml packet " + std::to_string(res->getUInt(1)) + ".bin", (char*)bitStream.GetData(), bitStream.GetNumberOfBytesUsed());
								}
							}

							delete stmtL;
							delete lxres;
						}

						delete stmt;
						delete res;
					}

					noBBB:

					// Tell the client it's done loading:
					GameMessages::SendInvalidZoneTransferList(player, packet->systemAddress, u"https://forms.zohopublic.eu/virtualoffice204/form/DLUInGameSurvey/formperma/kpU-IL5v2-Wt41QcB5UFnYjzlLp-j2LEisF8e11PisU", u"", false, false);
					GameMessages::SendServerDoneLoadingAllObjects(player, packet->systemAddress);


					// (A test teleport to the Venture Explorer spawn used to sit here; it reset every login to the ship spawn.
					// The start position now comes from the CreateCharacter position.x/y/z keys.)

					//Send the player it's mail count:
					//update: this might not be needed so im going to try disabling this here.
					//Mail::HandleNotificationRequest(packet->systemAddress, player->GetObjectID());

					//Notify chat that a player has loaded:
					NotifyChatPlayerAdded(player);
                }
				else {
					Game::logger->Log("WorldServer", "Couldn't find character to log in with for user %s (%i)!\n", user->GetUsername().c_str(), user->GetAccountID());
					Game::server->Disconnect(packet->systemAddress, SERVER_DISCON_CHARACTER_NOT_FOUND);
				}
            } else {
                Game::logger->Log("WorldServer", "Couldn't get user for level load complete!\n");
            }
            break;
        }

		case MSG_WORLD_CLIENT_POSITION_UPDATE: {
			ClientPackets::HandleClientPositionUpdate(packet->systemAddress, packet);
			break;
		}

		case MSG_WORLD_CLIENT_BLUEPRINT_SAVE_REQUEST: {
			HandleAlphaBlueprintSaveRequest(packet);
			break;
		}

		case MSG_WORLD_CLIENT_REQUEST_UGC_MANIFEST_INFO: {
			// UGCManifest_Client::SendManifestRequest (FUN_00839290): payload = u16 strLen + char string.
			// Answer with MSG_CLIENT_UGC_MANIFEST_RESPONSE (69), parsed by FUN_009aae80:
			// u16 strLen + string + exactly 21 bytes (u8 + u32 + 16 bytes). The handler only validates the
			// sizes and logs, so an all-zero "empty manifest" tail is accepted.
			uint16_t strLen = packet->length >= 10 ? PacketUtils::ReadPacketU16(8, packet) : 0;
			if (uint32_t(10) + strLen > packet->length) strLen = packet->length > 10 ? uint16_t(packet->length - 10) : 0;

			CBITSTREAM;
			PacketUtils::WriteHeader(bitStream, CLIENT, MSG_CLIENT_UGC_MANIFEST_RESPONSE);
			bitStream.Write<uint16_t>(strLen);
			if (strLen > 0) bitStream.Write(reinterpret_cast<const char*>(packet->data + 10), strLen);
			bitStream.Write<uint8_t>(0);
			bitStream.Write<uint32_t>(0);
			for (int i = 0; i < 16; i++) bitStream.Write<uint8_t>(0);
			Game::server->Send(&bitStream, packet->systemAddress, false);
			Game::logger->Log("BlueprintSave", "Answered UGC manifest info request (echoed %u-byte label)\n", strLen);
			break;
		}

		case MSG_WORLD_CLIENT_BLUEPRINT_LOAD_ITEM_REQUEST: {
			// Blueprint LXFML load (client fetches a model's lxfml, e.g. for the exhibit display model).
			// Request layout (FUN_009790e0 + FUN_009720a0): payload = u64 id (item or blueprint id).
			// Reply CLIENT 21 (LOAD_RESPONSE_LXFML): u64 id, u32 lxfml bytes, raw sd0 lxfml from `ugc`;
			// then CLIENT 22 (LOAD_RESPONSE_ITEMID): u64 id.
			std::string hex;
			for (uint32_t i = 8; i < packet->length && i < 8 + 0x60; i++) {
				char buf[4];
				snprintf(buf, sizeof(buf), "%02x ", packet->data[i]);
				hex += buf;
			}
			const LWOOBJID reqId = PacketUtils::ReadPacketU64(8, packet);
			Game::logger->Log("BlueprintLoad", "LOAD_ITEM_REQUEST id %llu (%u bytes): %s\n", reqId, packet->length, hex.c_str());

			if (packet->length < 16) break;

			// Resolve the id: an inventory item id maps to its subkey (the blueprint id); otherwise treat
			// the id itself as the blueprint subkey.
			LWOOBJID blueprintSubKey = reqId;
			auto* user = UserManager::Instance()->GetUser(packet->systemAddress);
			auto* player = user != nullptr ? EntityManager::Instance()->GetEntity(user->GetLoggedInChar()) : nullptr;
			auto* inv = player != nullptr ? player->GetComponent<InventoryComponent>() : nullptr;
			auto* item = inv != nullptr ? inv->FindItemById(reqId) : nullptr;
			if (item != nullptr && item->GetSubKey() != LWOOBJID_EMPTY) blueprintSubKey = item->GetSubKey();

			const uint64_t ugcId = blueprintSubKey & ~((1ULL << 32) | (1ULL << 60));

			std::string lxfml;
			bool found = false;
			try {
				auto* stmt = Database::CreatePreppedStmt("SELECT `lxfml` FROM `ugc` WHERE `id` = ? LIMIT 1;");
				stmt->setUInt64(1, ugcId);
				auto* res = stmt->executeQuery();
				if (res->next()) {
					std::istringstream blob(res->getString(1));
					lxfml.assign(std::istreambuf_iterator<char>(blob), std::istreambuf_iterator<char>());
					found = lxfml.size() > 0;
				}
				delete res;
				delete stmt;
			} catch (sql::SQLException& e) {
				Game::logger->Log("BlueprintLoad", "LOAD_ITEM_REQUEST: DB error: %s\n", e.what());
			}

			if (!found) {
				Game::logger->Log("BlueprintLoad", "LOAD_ITEM_REQUEST: no ugc row for %llu (subkey %llu)\n", ugcId, blueprintSubKey);
				// empty blob so the client gets a well-formed "not found" response
			}

			{
				CBITSTREAM;
				PacketUtils::WriteHeader(bitStream, CLIENT, MSG_CLIENT_BLUEPRINT_LOAD_RESPONSE_LXFML);
				bitStream.Write<LWOOBJID>(reqId);
				bitStream.Write<uint32_t>(static_cast<uint32_t>(lxfml.size()));
				if (!lxfml.empty()) bitStream.Write(lxfml.data(), static_cast<unsigned int>(lxfml.size()));
				Game::server->Send(&bitStream, packet->systemAddress, false);
			}
			{
				CBITSTREAM;
				PacketUtils::WriteHeader(bitStream, CLIENT, MSG_CLIENT_BLUEPRINT_LOAD_RESPONSE_ITEMID);
				bitStream.Write<LWOOBJID>(reqId);
				Game::server->Send(&bitStream, packet->systemAddress, false);
			}
			Game::logger->Log("BlueprintLoad", "LOAD_ITEM_REQUEST: sent LXFML (%zu bytes) + ITEMID for id %llu\n", lxfml.size(), reqId);
			break;
		}

		case MSG_WORLD_CLIENT_BLUEPRINT_LOAD_AUTOSAVE_REQ: {
			// Sent when brick-by-brick opens. No autosaves are kept, and the client builds fine without a reply.
			break;
		}

		case MSG_WORLD_CLIENT_MAIL: {
			// There is no mail in the alpha client, so it never sends this. Not handled: the code behind it is written
			// for the live client and lets a modified client claim, read and delete the mail of others.
			Game::logger->Log("WorldServer", "Ignoring a mail packet from %s\n", packet->systemAddress.ToString());
			break;
		}

		case MSG_WORLD_CLIENT_ROUTE_PACKET: {
			//Yeet to chat
			CINSTREAM;
			uint64_t header = 0;
			uint32_t size = 0;
			inStream.Read(header);
			inStream.Read(size);

			if (size > 20000 || packet->length < 18) {
				Game::logger->Log("WorldServer", "Tried to route a packet with an invalid size (%u / %u), ignoring.\n", size, packet->length);
				return;
			}

			CBITSTREAM;

			PacketUtils::WriteHeader(bitStream, CHAT, PacketUtils::ReadPacketU32(14, packet));

			//We need to insert the player's objectID so the chat server can find who originated this request:
			LWOOBJID objectID = 0;
			auto user = UserManager::Instance()->GetUser(packet->systemAddress);
			if (user && user->GetLastUsedChar()) {
				objectID = user->GetLastUsedChar()->GetObjectID();
			}

			if (objectID == LWOOBJID_EMPTY) break; // Not logged in to a character

			const uint32_t chatMessageID = PacketUtils::ReadPacketU32(14, packet);
			if (!IsRoutableChatMessage(chatMessageID)) {
				Game::logger->Log("WorldServer", "Player %llu tried to route chat message %u, which clients may not send\n", objectID, chatMessageID);
				break;
			}

			bitStream.Write(objectID);

			//Now write the rest of the data:
			auto data = inStream.GetData();
			if (packet->length > 23) {
				const uint32_t copyLen = std::min<uint32_t>(size, packet->length - 23);
				bitStream.Write(reinterpret_cast<const char*>(data + 23), copyLen);
			}

			Game::chatServer->Send(&bitStream, SYSTEM_PRIORITY, RELIABLE_ORDERED, 0, Game::chatSysAddr, false);
			break;
		}

		case MSG_WORLD_CLIENT_TMP_GUILD_CREATE: {
			// The alpha guild-create window (NS_UIScene_GuildCreate::CreateGuild @ 0x0091ae30) and /gcreate send
			// this straight to the world, not as a routed chat packet: 7-byte header, then wchar name[31].
			// Guilds live on the chat server, so re-wrap it there as CHAT GUILD_CREATE (+ the sender's id).
			auto user = UserManager::Instance()->GetUser(packet->systemAddress);
			if (!user || !user->GetLastUsedChar()) break;

			constexpr uint32_t nameOffset = 8;
			constexpr uint32_t nameBytes = 31 * 2;
			if (packet->length < nameOffset + 2) break;

			CBITSTREAM;
			PacketUtils::WriteHeader(bitStream, CHAT, MSG_CHAT_GUILD_CREATE);
			bitStream.Write(user->GetLastUsedChar()->GetObjectID());
			const uint32_t copyLen = std::min<uint32_t>(nameBytes, packet->length - nameOffset);
			bitStream.Write(reinterpret_cast<const char*>(packet->data + nameOffset), copyLen);
			for (uint32_t i = copyLen; i < nameBytes + 2; i++) bitStream.Write<uint8_t>(0); // keep it terminated

			Game::chatServer->Send(&bitStream, SYSTEM_PRIORITY, RELIABLE_ORDERED, 0, Game::chatSysAddr, false);
			break;
		}

		case MSG_WORLD_CLIENT_STRING_CHECK: {
			ClientPackets::HandleChatModerationRequest(packet->systemAddress, packet);
			break;
		}

		case MSG_WORLD_CLIENT_GENERAL_CHAT_MESSAGE: {
			if (chatDisabled) {
				ChatPackets::SendMessageFail(packet->systemAddress);
			}
			else {
				ClientPackets::HandleChatMessage(packet->systemAddress, packet);
			}

			break;
		}

		

	default:
		Game::server->GetLogger()->Log("HandlePacket", "Unknown world packet received: %i\n", int(packet->data[3]));
	}
}

void WorldShutdownSequence()
{
	if (worldShutdownSequenceStarted || worldShutdownSequenceComplete)
	{
		return;
	}

	worldShutdownSequenceStarted = true;

	auto t = std::chrono::high_resolution_clock::now();
	auto ticks = 0;

	Game::logger->Log("WorldServer", "Attempting to shutdown world, zone (%i), instance (%i), max 10 seconds...\n", Game::server->GetZoneID(), instanceID);

	while (true)
	{
		if (worldShutdownSequenceStarted)
		{
			break;
		}

		t += std::chrono::milliseconds(highFrameRate);
		std::this_thread::sleep_until(t);

		ticks++;

		if (ticks == 600)
		{
			break;
		}
	}
}
