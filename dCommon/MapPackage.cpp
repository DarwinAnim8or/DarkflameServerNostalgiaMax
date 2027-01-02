#include "MapPackage.h"

#include "ZCompression.h"

#include <algorithm>
#include <cstring>

namespace {
	constexpr char Sd0Magic[5] = { 's', 'd', '0', '\x01', '\xFF' };
	constexpr size_t ChunkSize = 256 * 1024;
	constexpr size_t MaxNameLength = 259; // the client keeps names in a wchar[260]

	// All integers are little endian, like everything else the client and we run on.
	class Reader {
	public:
		Reader(const uint8_t* data, size_t size) : m_Data(data), m_Size(size) {}

		size_t Left() const { return m_Size - m_Position; }
		const uint8_t* Here() const { return m_Data + m_Position; }

		bool Skip(size_t count) {
			if (Left() < count) return false;
			m_Position += count;
			return true;
		}

		template<typename T>
		bool Read(T& value) {
			if (Left() < sizeof(T)) return false;
			std::memcpy(&value, Here(), sizeof(T));
			return Skip(sizeof(T));
		}

		/// [u8 length][characters], as used all over the .luz
		bool ReadShortString(std::string& value) {
			uint8_t length = 0;
			if (!Read(length) || Left() < length) return false;
			value.assign(reinterpret_cast<const char*>(Here()), length);
			return Skip(length);
		}

	private:
		const uint8_t* m_Data;
		size_t m_Size;
		size_t m_Position = 0;
	};

	template<typename T>
	void Append(std::string& out, T value) {
		out.append(reinterpret_cast<const char*>(&value), sizeof(T));
	}

	void MakeLower(std::string& text) {
		std::transform(text.begin(), text.end(), text.begin(), [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c; });
	}

	bool HasExtension(const std::string& name, const std::string& extension) {
		return name.size() > extension.size() && name.compare(name.size() - extension.size(), extension.size(), extension) == 0;
	}

	bool Decompress(const uint8_t* data, size_t size, size_t maxBytes, std::string& out, std::string& error) {
		if (size < sizeof(Sd0Magic) || std::memcmp(data, Sd0Magic, sizeof(Sd0Magic)) != 0) {
			error = "is not sd0 data";
			return false;
		}

		Reader reader(data, size);
		reader.Skip(sizeof(Sd0Magic));

		std::vector<uint8_t> chunk(ChunkSize);
		out.clear();

		while (reader.Left() > 0) {
			uint32_t length = 0;
			if (!reader.Read(length) || length > reader.Left()) {
				error = "is cut off";
				return false;
			}
			if (length == 0) continue;

			int32_t zlibError = 0;
			const auto inflated = length > INT32_MAX ? -1 : ZCompression::Decompress(reader.Here(), static_cast<int32_t>(length), chunk.data(), static_cast<int32_t>(chunk.size()), zlibError);
			if (inflated < 0) {
				error = "does not decompress";
				return false;
			}
			if (static_cast<size_t>(inflated) > maxBytes - out.size()) {
				error = "is too big";
				return false;
			}

			out.append(reinterpret_cast<const char*>(chunk.data()), inflated);
			reader.Skip(length);
		}

		return true;
	}

	std::string Compress(const std::string& data) {
		std::string out(Sd0Magic, sizeof(Sd0Magic));
		std::vector<uint8_t> chunk(ZCompression::GetMaxCompressedLength(ChunkSize) + 64);

		for (size_t at = 0; at < data.size(); at += ChunkSize) {
			const auto length = static_cast<int32_t>(std::min(ChunkSize, data.size() - at));
			const auto deflated = ZCompression::Compress(reinterpret_cast<const uint8_t*>(data.data() + at), length, chunk.data(), static_cast<int32_t>(chunk.size()));
			if (deflated <= 0) return {};
			Append<uint32_t>(out, deflated);
			out.append(reinterpret_cast<const char*>(chunk.data()), deflated);
		}

		return out;
	}

	bool ReadRecord(Reader& reader, size_t maxBytes, const char* extension, MapPackage::File& out, std::string& error) {
		uint32_t nameBytes = 0;
		uint32_t dataBytes = 0;
		if (!reader.Read(nameBytes) || !reader.Read(dataBytes) || nameBytes > reader.Left() || dataBytes > reader.Left() - nameBytes) {
			error = "The data is cut off";
			return false;
		}
		if (nameBytes < 4 || nameBytes % 2 != 0 || nameBytes / 2 > MaxNameLength + 1) {
			error = "A file has no valid name";
			return false;
		}

		// Keep what is behind the last slash
		out.name.clear();
		for (uint32_t i = 0; i < nameBytes / 2; ++i) {
			uint16_t character = 0;
			reader.Read(character);
			if (character == 0) {
				reader.Skip(nameBytes - (i + 1) * 2);
				break;
			}
			if (character == '/' || character == '\\') out.name.clear();
			else out.name.push_back(character < 0x80 ? static_cast<char>(character) : '?'); // '?' is refused below
		}
		MakeLower(out.name);

		if (!MapPackage::IsSafeName(out.name)) {
			error = "A file has no valid name";
			return false;
		}
		if (extension != nullptr && !HasExtension(out.name, extension)) {
			error = out.name + " is not a " + extension + " file";
			return false;
		}

		std::string reason;
		if (!Decompress(reader.Here(), dataBytes, maxBytes, out.data, reason)) {
			error = out.name + " " + reason;
			return false;
		}

		reader.Skip(dataBytes);
		return true;
	}

	bool ReadRecords(Reader& reader, size_t& bytesLeft, const char* extension, std::vector<MapPackage::File>& out, std::string& error) {
		uint16_t count = 0;
		if (!reader.Read(count)) {
			error = "The data is cut off";
			return false;
		}

		for (uint16_t i = 0; i < count; ++i) {
			MapPackage::File file;
			if (!ReadRecord(reader, bytesLeft, extension, file, error)) return false;
			bytesLeft -= file.data.size();

			for (const auto& other : out) {
				if (other.name == file.name) {
					error = file.name + " is in there twice";
					return false;
				}
			}
			out.push_back(std::move(file));
		}
		return true;
	}
}

const MapPackage::ZoneInfo::Scene* MapPackage::ZoneInfo::FindScene(uint32_t id) const {
	const Scene* found = nullptr;
	for (const auto& scene : scenes) {
		if (scene.id == id && (found == nullptr || scene.layer < found->layer)) found = &scene;
	}
	return found;
}

bool MapPackage::ZoneInfo::HasScene(const std::string& file) const {
	return std::any_of(scenes.begin(), scenes.end(), [&](const Scene& scene) { return scene.file == file; });
}

bool MapPackage::ReadFile(const uint8_t* data, size_t size, size_t maxBytes, File& out, std::string& error) {
	Reader reader(data, size);
	if (!ReadRecord(reader, maxBytes, nullptr, out, error)) return false;
	if (reader.Left() != 0) {
		error = "There is data behind the file";
		return false;
	}
	return true;
}

bool MapPackage::ReadMap(const uint8_t* data, size_t size, size_t maxBytes, Map& out, std::string& error) {
	Reader reader(data, size);
	out = {};

	if (!ReadRecord(reader, maxBytes, ".luz", out.zone, error)) return false;
	maxBytes -= out.zone.data.size();
	if (!ReadRecord(reader, maxBytes, nullptr, out.terrain, error)) return false;
	maxBytes -= out.terrain.data.size();
	if (!ReadRecords(reader, maxBytes, ".lvl", out.scenes, error)) return false;
	if (!ReadRecords(reader, maxBytes, ".lutriggers", out.triggers, error)) return false;

	if (reader.Left() != 0) {
		error = "There is data behind the last file";
		return false;
	}
	return true;
}

std::string MapPackage::WriteFile(const File& file) {
	const auto data = Compress(file.data);

	std::string out;
	Append<uint32_t>(out, static_cast<uint32_t>((file.name.size() + 1) * 2));
	Append<uint32_t>(out, static_cast<uint32_t>(data.size()));
	for (const char character : file.name) Append<uint16_t>(out, static_cast<uint8_t>(character));
	Append<uint16_t>(out, 0);
	out += data;
	return out;
}

std::string MapPackage::WriteMap(const Map& map) {
	std::string out = WriteFile(map.zone);
	out += WriteFile(map.terrain);
	for (const auto* files : { &map.scenes, &map.triggers }) {
		Append<uint16_t>(out, static_cast<uint16_t>(files->size()));
		for (const auto& file : *files) out += WriteFile(file);
	}
	return out;
}

bool MapPackage::ReadZoneInfo(const std::string& luz, ZoneInfo& out, std::string& error) {
	Reader reader(reinterpret_cast<const uint8_t*>(luz.data()), luz.size());
	out = {};
	error = "The zone file is damaged or has an unknown version";

	// Same layout as Zone::LoadZoneIntoMemory
	uint32_t version = 0;
	if (!reader.Read(version) || version < 0x20 || version > 0x29) return false;
	if (version >= 0x24 && !reader.Skip(4)) return false; // revision
	if (!reader.Skip(4)) return false; // world id
	if (version >= 0x26 && !reader.Skip(7 * sizeof(float))) return false; // spawn point

	uint32_t sceneCount = 0;
	if (version <= 0x25) {
		uint8_t count = 0;
		if (!reader.Read(count)) return false;
		sceneCount = count;
	} else if (!reader.Read(sceneCount)) return false;

	for (uint32_t i = 0; i < sceneCount; ++i) {
		ZoneInfo::Scene scene;
		std::string title;
		if (!reader.ReadShortString(scene.file) || !reader.Read(scene.id) || !reader.Read(scene.layer) || !reader.ReadShortString(title) || !reader.Skip(3)) return false;

		MakeLower(scene.file);
		if (!IsSafeName(scene.file) || !HasExtension(scene.file, ".lvl")) {
			error = "The zone file has a scene without a valid .lvl name";
			return false;
		}
		out.scenes.push_back(std::move(scene));
	}

	std::string folder;
	if (!reader.ReadShortString(folder) || !reader.ReadShortString(out.terrain)) return false;

	MakeLower(out.terrain);
	if (!IsSafeName(out.terrain)) {
		error = "The zone file has no valid terrain name";
		return false;
	}

	error.clear();
	return true;
}

std::string MapPackage::TriggersFor(const std::string& sceneFile) {
	return sceneFile.substr(0, sceneFile.rfind('.')) + ".lutriggers";
}

bool MapPackage::IsSafeName(const std::string& name) {
	if (name.empty() || name.size() > MaxNameLength || name.front() == '.' || name.front() == ' ' || name.back() == '.' || name.back() == ' ') return false;
	return std::all_of(name.begin(), name.end(), [](char c) {
		return c >= 0x20 && c < 0x7F && !(c >= 'A' && c <= 'Z') && std::strchr("/\\:*?\"<>|", c) == nullptr;
	});
}
