#include "CommonCxxTests.h"
#include "MapPackage.h"

#include <cstdint>
#include <string>

namespace {
	const uint8_t* Bytes(const std::string& text) { return reinterpret_cast<const uint8_t*>(text.data()); }

	template<typename T>
	void Append(std::string& out, T value) { out.append(reinterpret_cast<const char*>(&value), sizeof(T)); }

	void AppendShortString(std::string& out, const std::string& text) {
		out.push_back(static_cast<char>(text.size()));
		out += text;
	}

	std::string MakeLuz(const std::string& sceneFile, const std::string& terrain) {
		std::string luz;
		Append<uint32_t>(luz, 0x24);
		Append<uint32_t>(luz, 1); // revision
		Append<uint32_t>(luz, 1200); // world id
		luz.push_back(1); // scenes
		AppendShortString(luz, sceneFile);
		Append<uint32_t>(luz, 7); // id
		Append<uint32_t>(luz, 0); // layer
		AppendShortString(luz, "Global");
		luz.append(3, '\0');
		AppendShortString(luz, "");
		AppendShortString(luz, terrain);
		return luz;
	}

	/// A file record with a name as the client sends it. The data stays as WriteFile made it.
	std::string WithName(const std::string& name) {
		const auto record = MapPackage::WriteFile({ "a.lvl", "scene" });
		std::string out;
		Append<uint32_t>(out, static_cast<uint32_t>((name.size() + 1) * 2));
		out += record.substr(4, 4);
		for (const char character : name) Append<uint16_t>(out, static_cast<uint8_t>(character));
		Append<uint16_t>(out, 0);
		return out + record.substr(8 + 12);
	}
}

/**
 * @brief Test reading and writing the client's map push and pull payloads
 *
 * @param argc Number of command line arguments for this test
 * @param argv Command line arguments
 * @return 0 on success, non-zero on failure
 */
int TestMapPackage(int argc, char* *const argv) {
	constexpr size_t limit = 8 * 1024 * 1024;
	std::string error;

	MapPackage::Map map;
	map.zone = { "zone.luz", MakeLuz("Zone.LVL", "Zone.raw") };
	map.terrain = { "zone.raw", std::string(256 * 1024 * 2 + 5, 'x') }; // more than one sd0 chunk
	map.scenes.push_back({ "zone.lvl", "scene" });
	map.triggers.push_back({ "zone.lutriggers", "<triggers/>" });

	// A whole map survives the round trip
	const auto payload = MapPackage::WriteMap(map);
	MapPackage::Map read;
	ASSERT_EQ(MapPackage::ReadMap(Bytes(payload), payload.size(), limit, read, error), true);
	ASSERT_EQ(read.zone.name, "zone.luz");
	ASSERT_EQ(read.zone.data, map.zone.data);
	ASSERT_EQ(read.terrain.data, map.terrain.data);
	ASSERT_EQ(read.scenes.size(), 1);
	ASSERT_EQ(read.scenes[0].data, "scene");
	ASSERT_EQ(read.triggers.size(), 1);
	ASSERT_EQ(read.triggers[0].name, "zone.lutriggers");

	// Every shorter payload is refused, as is a longer one or one that unpacks to too much
	for (size_t size = 0; size < payload.size(); ++size) {
		ASSERT_EQ(MapPackage::ReadMap(Bytes(payload), size, limit, read, error), false);
	}
	const auto longer = payload + "x";
	ASSERT_EQ(MapPackage::ReadMap(Bytes(longer), longer.size(), limit, read, error), false);
	ASSERT_EQ(MapPackage::ReadMap(Bytes(payload), payload.size(), 1000, read, error), false);

	// Only the file name of a client path counts, in lower case
	MapPackage::File file;
	auto record = WithName("..\\..\\res/maps\\Test\\Scene_1.LVL");
	ASSERT_EQ(MapPackage::ReadFile(Bytes(record), record.size(), limit, file, error), true);
	ASSERT_EQ(file.name, "scene_1.lvl");
	ASSERT_EQ(file.data, "scene");
	for (const char* name : { "", "..", "maps\\", "a:b.lvl", ".hidden", "a.lvl." }) {
		record = WithName(name);
		ASSERT_EQ(MapPackage::ReadFile(Bytes(record), record.size(), limit, file, error), false);
	}

	// Zone info
	MapPackage::ZoneInfo info;
	ASSERT_EQ(MapPackage::ReadZoneInfo(map.zone.data, info, error), true);
	ASSERT_EQ(info.terrain, "zone.raw");
	ASSERT_EQ(info.HasScene("zone.lvl"), true);
	ASSERT_NE(info.FindScene(7), nullptr);
	ASSERT_EQ(info.FindScene(8), nullptr);
	ASSERT_EQ(MapPackage::TriggersFor("zone.lvl"), "zone.lutriggers");
	for (size_t size = 0; size < map.zone.data.size(); ++size) {
		ASSERT_EQ(MapPackage::ReadZoneInfo(map.zone.data.substr(0, size), info, error), false);
	}
	ASSERT_EQ(MapPackage::ReadZoneInfo(MakeLuz("../zone.lvl", "zone.raw"), info, error), false);
	ASSERT_EQ(MapPackage::ReadZoneInfo(MakeLuz("zone.lvl", "..\\zone.raw"), info, error), false);

	return 0;
}
