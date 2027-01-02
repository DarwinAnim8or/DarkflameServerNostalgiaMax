#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

/**
 * The payload of the alpha client's /pushmap, /pullmap and the per-file variants (client PushMap.cpp).
 *
 * File record: [u32 name bytes, terminator included][u32 data bytes][UTF-16 name][data]. The name is a path on the
 * client; only the file name counts. The data is sd0: "sd0" 01 FF, then chunks of [u32 size][zlib stream], each
 * inflating to at most 256 KiB.
 * Whole map: zone (.luz) record, terrain (.raw) record, [u16 count] scene (.lvl) records, [u16 count] .lutriggers records.
 *
 * Nothing in here touches the disk or the game; see MapEditing for that.
 */
namespace MapPackage {
	/// The client's "type" byte.
	enum class Part : uint8_t {
		Map = 0,
		Scene = 1,
		Terrain = 2,
		Zone = 3,
		Triggers = 4
	};

	struct File {
		std::string name; // lower-case file name, no folders
		std::string data; // decompressed
	};

	struct Map {
		File zone;
		File terrain;
		std::vector<File> scenes;
		std::vector<File> triggers;
	};

	/// What a .luz says about the files that belong to it. Names are lower-case.
	struct ZoneInfo {
		struct Scene {
			std::string file;
			uint32_t id = 0;
			uint32_t layer = 0;
		};

		std::vector<Scene> scenes;
		std::string terrain;

		/// The scene with this id, the lowest layer if several share it. Null if there is none.
		const Scene* FindScene(uint32_t id) const;
		bool HasScene(const std::string& file) const;
	};

	/// Reads exactly one file record. `maxBytes` limits the decompressed size. On failure `error` says why.
	bool ReadFile(const uint8_t* data, size_t size, size_t maxBytes, File& out, std::string& error);

	/// Reads a whole-map payload. `maxBytes` limits the decompressed size of all files together.
	bool ReadMap(const uint8_t* data, size_t size, size_t maxBytes, Map& out, std::string& error);

	std::string WriteFile(const File& file);
	std::string WriteMap(const Map& map);

	/// Reads the scene list and terrain name of a .luz. Fails on a cut-off file or on names that aren't plain file names.
	bool ReadZoneInfo(const std::string& luz, ZoneInfo& out, std::string& error);

	/// "a.lvl" -> "a.lutriggers"
	std::string TriggersFor(const std::string& sceneFile);

	/// True if `name` is a plain, lower-case ASCII file name that is safe to put behind a folder.
	bool IsSafeName(const std::string& name);
}
