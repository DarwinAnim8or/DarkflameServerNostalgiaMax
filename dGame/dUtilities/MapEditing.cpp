#include "MapEditing.h"

#include "ChatPackets.h"
#include "dCommonVars.h"
#include "dConfig.h"
#include "dLogger.h"
#include "dMessageIdentifiers.h"
#include "dServer.h"
#include "dZoneManager.h"
#include "Game.h"
#include "GeneralUtils.h"
#include "MapPackage.h"
#include "PacketUtils.h"
#include "Player.h"
#include "User.h"
#include "UserManager.h"

#include <algorithm>
#include <cstdio>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <vector>

namespace {
	namespace fs = std::filesystem;
	using MapPackage::Part;

	// Results of the push and lock responses (client 0x9a94a0 and 0x9a9b10). 2 = "not assigned to this map", which we
	// have no use for. Anything above 4 shows as an unknown failure.
	constexpr uint8_t ResultOk = 0;
	constexpr uint8_t ResultLevelTooLow = 1;
	constexpr uint8_t ResultLockedByOther = 3;
	constexpr uint8_t ResultAlready = 4;
	constexpr uint8_t ResultFailed = 5;

	constexpr uint32_t AccountNameLength = 33; // wchar[33]
	constexpr size_t MaxDecompressedBytes = 512u * 1024 * 1024;
	constexpr size_t BackupsPerZone = 20;

	const fs::path MapRoot = "./res/maps";
	const fs::path BackupRoot = "./res/map_backups";

	struct Editor {
		SystemAddress address;
		uint32_t account = 0;
		std::string name;
		int32_t gmLevel = 0;
		bool allowed = false;
	};

	struct Lock {
		bool locked = false;
		uint32_t account = 0;
		std::string name;
	};

	/// The current zone's files on disk
	struct ZoneFiles {
		fs::path folder;
		std::string zone; // name of the .luz

		fs::path LockFile() const { return folder / (zone + ".lock"); }
	};

	int32_t ConfigNumber(const char* key, int32_t fallback) {
		try {
			return std::stoi(Game::config->GetValue(key));
		} catch (...) {
			return fallback;
		}
	}

	void Tell(const Editor& editor, const std::string& message) {
		ChatPackets::SendSystemMessage(editor.address, GeneralUtils::ASCIIToUTF16(message));
	}

	/// False if the packet doesn't come from a player in the world.
	bool GetEditor(Packet* packet, const char* action, Editor& editor) {
		auto* user = UserManager::Instance()->GetUser(packet->systemAddress);
		auto* player = Player::GetPlayer(packet->systemAddress);
		if (user == nullptr || player == nullptr) return false;

		editor.address = packet->systemAddress;
		editor.account = user->GetAccountID();
		editor.name = user->GetUsername();
		editor.gmLevel = player->GetGMLevel();
		// Never below the level the client asks for, whatever the config says
		editor.allowed = editor.gmLevel >= std::max<int32_t>(ConfigNumber("map_edit_gmlevel", GAME_MASTER_LEVEL_JUNIOR_DEVELOPER), GAME_MASTER_LEVEL_JUNIOR_DEVELOPER);

		Game::logger->Log("MapEditing", "%s (account %u, GM level %i): %s in zone %i%s\n", editor.name.c_str(), editor.account, editor.gmLevel,
			action, static_cast<int>(Game::server->GetZoneID()), editor.allowed ? "" : " refused");
		return true;
	}

	bool GetZoneFiles(ZoneFiles& files) {
		auto* zone = dZoneManager::Instance()->GetZone();
		if (zone == nullptr) return false;

		const fs::path path = zone->GetFilePathForZoneID(); // lower-case
		files.folder = path.parent_path();
		files.zone = path.filename().string();
		return path.extension() == ".luz" && MapPackage::IsSafeName(files.zone);
	}

	bool ReadWholeFile(const fs::path& path, std::string& data) {
		std::ifstream in(path, std::ios::binary);
		if (!in) return false;
		data.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
		return !in.bad();
	}

	Lock ReadLock(const ZoneFiles& files) {
		Lock lock;
		std::ifstream in(files.LockFile());
		if (!in) return lock;

		lock.locked = true;
		// A damaged file is still a lock, just nobody's: account 0 doesn't exist
		if (!(in >> lock.account)) lock.account = 0;
		std::getline(in >> std::ws, lock.name);
		if (lock.name.empty()) lock.name = "unknown";
		return lock;
	}

	bool IsLockedFor(const Lock& lock, const Editor& editor) {
		return lock.locked && lock.account != editor.account;
	}

	void SendPushResponse(const Editor& editor, uint8_t result, uint8_t type, uint32_t scene, const std::string& lockedBy) {
		CBITSTREAM;
		PacketUtils::WriteHeader(bitStream, CLIENT, MSG_CLIENT_SLASH_PUSH_MAP_RESPONSE);
		bitStream.Write(result);
		bitStream.Write(type); // the client copies these two into its push
		bitStream.Write(scene);
		PacketUtils::WritePacketWString(lockedBy.substr(0, AccountNameLength - 1), AccountNameLength, &bitStream);
		Game::server->Send(&bitStream, editor.address, false);
	}

	void SendLockResponse(const Editor& editor, uint8_t result, bool lock, const std::string& lockedBy) {
		CBITSTREAM;
		PacketUtils::WriteHeader(bitStream, CLIENT, MSG_CLIENT_SLASH_LOCK_MAP_RESPONSE);
		bitStream.Write(result);
		PacketUtils::WritePacketWString(lockedBy.substr(0, AccountNameLength - 1), AccountNameLength, &bitStream);
		bitStream.Write<uint8_t>(lock ? 1 : 0);
		Game::server->Send(&bitStream, editor.address, false);
	}

	void SendPullResponse(const Editor& editor, uint8_t type, uint32_t scene, const std::string& payload) {
		CBITSTREAM;
		PacketUtils::WriteHeader(bitStream, CLIENT, MSG_CLIENT_SLASH_PULL_MAP_RESPONSE);
		bitStream.Write(type);
		bitStream.Write(scene);
		// Without files the client says "Map Pull Failed..."
		if (!payload.empty()) bitStream.Write(payload.data(), static_cast<unsigned int>(payload.size()));
		Game::server->Send(&bitStream, editor.address, false);
	}

	/// Files to put in the zone folder, and files to take away from it
	struct Changes {
		std::vector<MapPackage::File> write;
		std::vector<std::string> remove;
	};

	/// Reads a push and checks that every file belongs to this zone.
	bool ReadPush(const ZoneFiles& files, Part part, const uint8_t* data, size_t size, Changes& changes, std::string& error) {
		if (part == Part::Map) {
			MapPackage::Map map;
			MapPackage::ZoneInfo info;
			if (!MapPackage::ReadMap(data, size, MaxDecompressedBytes, map, error)) return false;
			if (map.zone.name != files.zone) {
				error = "That is " + map.zone.name + ", but this zone is " + files.zone;
				return false;
			}
			if (!MapPackage::ReadZoneInfo(map.zone.data, info, error)) return false;
			if (map.terrain.name != info.terrain || map.terrain.data.empty()) {
				error = "The terrain should be " + info.terrain + ", not " + map.terrain.name;
				return false;
			}

			for (const auto& scene : map.scenes) {
				if (!info.HasScene(scene.name) || scene.data.empty()) {
					error = scene.name + " is empty or not a scene of this zone";
					return false;
				}
			}
			for (const auto& scene : info.scenes) {
				if (std::none_of(map.scenes.begin(), map.scenes.end(), [&](const auto& file) { return file.name == scene.file; })) {
					error = scene.file + " is missing";
					return false;
				}
			}
			for (const auto& triggers : map.triggers) {
				if (std::none_of(info.scenes.begin(), info.scenes.end(), [&](const auto& scene) { return MapPackage::TriggersFor(scene.file) == triggers.name; })) {
					error = triggers.name + " does not belong to a scene of this zone";
					return false;
				}
			}

			// A scene that came without triggers has none any more. A pull does the same on the client.
			for (const auto& scene : info.scenes) {
				const auto name = MapPackage::TriggersFor(scene.file);
				if (std::none_of(map.triggers.begin(), map.triggers.end(), [&](const auto& file) { return file.name == name; })) changes.remove.push_back(name);
			}

			changes.write.push_back(std::move(map.zone));
			changes.write.push_back(std::move(map.terrain));
			std::move(map.scenes.begin(), map.scenes.end(), std::back_inserter(changes.write));
			std::move(map.triggers.begin(), map.triggers.end(), std::back_inserter(changes.write));
			return true;
		}

		MapPackage::File file;
		if (!MapPackage::ReadFile(data, size, MaxDecompressedBytes, file, error)) return false;
		if (file.data.empty() && part != Part::Triggers) {
			error = file.name + " is empty";
			return false;
		}

		MapPackage::ZoneInfo info;
		if (part == Part::Zone) {
			if (file.name != files.zone) {
				error = "That is " + file.name + ", but this zone is " + files.zone;
				return false;
			}
			if (!MapPackage::ReadZoneInfo(file.data, info, error)) return false;
			for (const auto& scene : info.scenes) {
				if (!fs::exists(files.folder / scene.file)) {
					error = "The server does not have " + scene.file + " yet. Use /pushmap to send everything";
					return false;
				}
			}
			changes.write.push_back(std::move(file));
			return true;
		}

		std::string luz;
		if (!ReadWholeFile(files.folder / files.zone, luz)) {
			error = "Could not read " + files.zone + " on the server";
			return false;
		}
		if (!MapPackage::ReadZoneInfo(luz, info, error)) return false;

		bool belongs = false;
		if (part == Part::Scene) belongs = info.HasScene(file.name);
		else if (part == Part::Terrain) belongs = info.terrain == file.name;
		else belongs = std::any_of(info.scenes.begin(), info.scenes.end(), [&](const auto& scene) { return MapPackage::TriggersFor(scene.file) == file.name; });

		if (!belongs) {
			error = file.name + " is not part of this zone on the server. Use /pushmap to send everything";
			return false;
		}
		changes.write.push_back(std::move(file));
		return true;
	}

	/// Folder for the old files of one push, e.g. res/map_backups/max/tiki_restored/zone.luz/20261231-154501
	fs::path NewBackupFolder(const ZoneFiles& files) {
		const auto now = std::time(nullptr);
		char stamp[32] = {};
		std::strftime(stamp, sizeof(stamp), "%Y%m%d-%H%M%S", std::gmtime(&now));

		const auto parent = BackupRoot / files.folder.lexically_relative(MapRoot) / files.zone;
		auto folder = parent / stamp;
		for (int i = 1; fs::exists(folder); ++i) folder = parent / (std::string(stamp) + "-" + std::to_string(i));
		return folder;
	}

	/// Deletes the oldest backups of a zone. Only touches folders with the names NewBackupFolder gives.
	void PruneBackups(const fs::path& parent) {
		std::vector<fs::path> backups;
		std::error_code ec;
		for (const auto& entry : fs::directory_iterator(parent, ec)) {
			const auto name = entry.path().filename().string();
			if (entry.is_directory(ec) && name.size() >= 15 && name[8] == '-' && std::all_of(name.begin(), name.end(), [](char c) { return c == '-' || (c >= '0' && c <= '9'); })) {
				backups.push_back(entry.path());
			}
		}
		if (backups.size() <= BackupsPerZone) return;

		std::sort(backups.begin(), backups.end());
		backups.resize(backups.size() - BackupsPerZone);
		for (const auto& folder : backups) fs::remove_all(folder, ec);
	}

	/// Backs up and swaps in the files. All or nothing: a failure halfway puts the old files back.
	/// `changed` counts the files that were different.
	bool Apply(const ZoneFiles& files, Changes& changes, size_t& changed, std::string& error) {
		const std::string tempSuffix = ".push_tmp" + std::to_string(Game::server->GetInstanceID());
		fs::path backup;
		std::vector<std::string> done;
		changed = 0;

		// Leave files alone that are the same already
		changes.write.erase(std::remove_if(changes.write.begin(), changes.write.end(), [&](const auto& file) {
			std::string current;
			return ReadWholeFile(files.folder / file.name, current) && current == file.data;
		}), changes.write.end());
		changes.remove.erase(std::remove_if(changes.remove.begin(), changes.remove.end(), [&](const auto& name) {
			return !fs::exists(files.folder / name);
		}), changes.remove.end());
		if (changes.write.empty() && changes.remove.empty()) return true;

		try {
			for (const auto& file : changes.write) {
				std::ofstream out(files.folder / (file.name + tempSuffix), std::ios::binary | std::ios::trunc);
				out.write(file.data.data(), static_cast<std::streamsize>(file.data.size()));
				out.close();
				if (!out) throw std::runtime_error("Could not write " + file.name);
			}

			backup = NewBackupFolder(files);
			fs::create_directories(backup);
			for (const auto& file : changes.write) {
				if (fs::exists(files.folder / file.name)) fs::copy_file(files.folder / file.name, backup / file.name);
			}
			for (const auto& name : changes.remove) fs::copy_file(files.folder / name, backup / name);

			for (const auto& file : changes.write) {
				fs::rename(files.folder / (file.name + tempSuffix), files.folder / file.name);
				done.push_back(file.name);
			}
			for (const auto& name : changes.remove) {
				fs::remove(files.folder / name);
				done.push_back(name);
			}
		} catch (const std::exception& e) {
			error = e.what();
			std::error_code ec;
			for (const auto& name : done) {
				if (fs::exists(backup / name, ec)) fs::copy_file(backup / name, files.folder / name, fs::copy_options::overwrite_existing, ec);
				else fs::remove(files.folder / name, ec);
				if (ec) Game::logger->Log("MapEditing", "Could not put %s back; the old one is in %s\n", name.c_str(), backup.string().c_str());
			}
			for (const auto& file : changes.write) fs::remove(files.folder / (file.name + tempSuffix), ec);
			return false;
		}

		changed = done.size();
		Game::logger->Log("MapEditing", "Replaced %zu files in %s, old ones are in %s\n", changed, files.folder.string().c_str(), backup.string().c_str());
		PruneBackups(backup.parent_path());
		return true;
	}

	bool ReadPull(const ZoneFiles& files, Part part, uint32_t sceneId, std::string& payload, std::string& error) {
		const auto load = [&](const std::string& name, MapPackage::File& file) {
			file.name = name;
			if (ReadWholeFile(files.folder / name, file.data) && !file.data.empty()) return true;
			error = "The server does not have " + name;
			return false;
		};

		MapPackage::Map map;
		MapPackage::ZoneInfo info;
		if (!load(files.zone, map.zone) || !MapPackage::ReadZoneInfo(map.zone.data, info, error)) return false;

		if (part == Part::Map) {
			if (!load(info.terrain, map.terrain)) return false;
			for (const auto& scene : info.scenes) {
				MapPackage::File file;
				if (!load(scene.file, file)) return false;
				map.scenes.push_back(std::move(file));

				// Most scenes have no triggers, and the client can't unpack an empty file
				MapPackage::File triggers;
				if (load(MapPackage::TriggersFor(scene.file), triggers)) map.triggers.push_back(std::move(triggers));
			}
			error.clear();
			payload = MapPackage::WriteMap(map);
			return true;
		}

		MapPackage::File file;
		if (part == Part::Zone) file = std::move(map.zone);
		else if (part == Part::Terrain) {
			if (!load(info.terrain, file)) return false;
		} else {
			const auto* scene = info.FindScene(sceneId);
			if (scene == nullptr) {
				error = "This zone has no scene " + std::to_string(sceneId);
				return false;
			}
			if (!load(part == Part::Scene ? scene->file : MapPackage::TriggersFor(scene->file), file)) return false;
		}
		payload = MapPackage::WriteFile(file);
		return true;
	}

	// [8 byte header][u8 type][u32 scene]
	constexpr uint32_t PartHeaderSize = 13;

	bool ReadPartHeader(Packet* packet, uint8_t& type, uint32_t& scene) {
		if (packet->length < PartHeaderSize) return false;
		type = packet->data[8];
		scene = PacketUtils::ReadPacketU32(9, packet);
		return type <= static_cast<uint8_t>(Part::Triggers);
	}
}

void MapEditing::HandleReload(Packet* packet) {
	Editor editor;
	if (!GetEditor(packet, "reload map", editor)) return;
	if (!editor.allowed) {
		Tell(editor, "Your GM level is too low to reload the map.");
		return;
	}

	{
		CBITSTREAM;
		PacketUtils::WriteHeader(bitStream, CLIENT, MSG_CLIENT_IMPENDING_RELOAD_NOTIFY);
		Game::server->Send(&bitStream, UNASSIGNED_SYSTEM_ADDRESS, true);
	}

	// Master shuts down this instance too, which saves everyone first
	CBITSTREAM;
	PacketUtils::WriteHeader(bitStream, MASTER, MSG_MASTER_RELOAD_ZONE);
	bitStream.Write(static_cast<LWOMAPID>(Game::server->GetZoneID()));
	Game::server->SendToMaster(&bitStream);
}

void MapEditing::HandlePushRequest(Packet* packet) {
	Editor editor;
	uint8_t type = 0;
	uint32_t scene = 0;
	if (!ReadPartHeader(packet, type, scene) || !GetEditor(packet, "push request", editor)) return;

	if (!editor.allowed) {
		SendPushResponse(editor, ResultLevelTooLow, type, scene, "");
		return;
	}

	ZoneFiles files;
	if (!GetZoneFiles(files)) {
		Tell(editor, "This zone has no map files on the server.");
		return;
	}

	const auto lock = ReadLock(files);
	if (IsLockedFor(lock, editor)) SendPushResponse(editor, ResultLockedByOther, type, scene, lock.name);
	else SendPushResponse(editor, ResultOk, type, scene, "");
}

void MapEditing::HandlePush(Packet* packet) {
	Editor editor;
	uint8_t type = 0;
	uint32_t scene = 0;
	if (!ReadPartHeader(packet, type, scene) || !GetEditor(packet, "push", editor)) return;

	// Checked again: nothing stops a client from pushing without asking first
	if (!editor.allowed) {
		SendPushResponse(editor, ResultLevelTooLow, type, scene, "");
		return;
	}

	const auto maxBytes = static_cast<size_t>(std::clamp(ConfigNumber("map_push_max_mb", 64), 1, 1024)) * 1024 * 1024;
	if (packet->length > maxBytes) {
		Tell(editor, "Push failed: that is more than map_push_max_mb allows.");
		return;
	}

	ZoneFiles files;
	if (!GetZoneFiles(files)) {
		Tell(editor, "Push failed: this zone has no map files on the server.");
		return;
	}

	const auto lock = ReadLock(files);
	if (IsLockedFor(lock, editor)) {
		SendPushResponse(editor, ResultLockedByOther, type, scene, lock.name);
		return;
	}

	Changes changes;
	std::string error;
	size_t changed = 0;
	if (!ReadPush(files, static_cast<Part>(type), packet->data + PartHeaderSize, packet->length - PartHeaderSize, changes, error) || !Apply(files, changes, changed, error)) {
		Game::logger->Log("MapEditing", "Push failed: %s\n", error.c_str());
		Tell(editor, "Push failed, nothing was changed: " + error);
		return;
	}

	if (changed == 0) Tell(editor, "The server already has these files.");
	else Tell(editor, "Push saved, " + std::to_string(changed) + (changed == 1 ? " file" : " files") + " changed. Use /reloadmap to restart the zone with it.");
}

void MapEditing::HandlePull(Packet* packet) {
	Editor editor;
	uint8_t type = 0;
	uint32_t scene = 0;
	if (!ReadPartHeader(packet, type, scene) || !GetEditor(packet, "pull", editor)) return;

	std::string payload;
	std::string error;
	ZoneFiles files;
	if (!editor.allowed) error = "Your GM level is too low to pull the map.";
	else if (!GetZoneFiles(files)) error = "This zone has no map files on the server.";
	else ReadPull(files, static_cast<Part>(type), scene, payload, error);

	if (!error.empty()) {
		Game::logger->Log("MapEditing", "Pull failed: %s\n", error.c_str());
		Tell(editor, error);
	}
	SendPullResponse(editor, type, scene, payload);
}

void MapEditing::HandleLock(Packet* packet) {
	Editor editor;
	if (packet->length < 9) return;
	const bool wantLock = packet->data[8] != 0;
	if (!GetEditor(packet, wantLock ? "lock" : "unlock", editor)) return;

	if (!editor.allowed) {
		SendLockResponse(editor, ResultLevelTooLow, wantLock, "");
		return;
	}

	ZoneFiles files;
	if (!GetZoneFiles(files)) {
		SendLockResponse(editor, ResultFailed, wantLock, "");
		return;
	}

	auto lock = ReadLock(files);

	if (wantLock) {
		if (!lock.locked) {
			// "x" fails if another instance of this zone got there first
			if (auto* out = std::fopen(files.LockFile().string().c_str(), "wx")) {
				const bool written = std::fprintf(out, "%u %s\n", editor.account, editor.name.c_str()) > 0;
				const bool closed = std::fclose(out) == 0;
				if (written && closed) {
					SendLockResponse(editor, ResultOk, true, editor.name);
					return;
				}
				std::error_code ec;
				fs::remove(files.LockFile(), ec);
			}
			lock = ReadLock(files);
		}

		if (!lock.locked) SendLockResponse(editor, ResultFailed, true, "");
		else if (IsLockedFor(lock, editor)) SendLockResponse(editor, ResultLockedByOther, true, lock.name);
		else SendLockResponse(editor, ResultAlready, true, lock.name);
		return;
	}

	if (!lock.locked) {
		SendLockResponse(editor, ResultAlready, false, "");
	} else if (IsLockedFor(lock, editor) && editor.gmLevel < GAME_MASTER_LEVEL_OPERATOR) {
		SendLockResponse(editor, ResultLockedByOther, false, lock.name);
	} else {
		std::error_code ec;
		fs::remove(files.LockFile(), ec);
		SendLockResponse(editor, ec ? ResultFailed : ResultOk, false, "");
	}
}
