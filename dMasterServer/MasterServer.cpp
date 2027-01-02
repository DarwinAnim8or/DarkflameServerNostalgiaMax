#include <chrono>
#include <cstdlib>
#include <ctime>
#include <iostream>
#include <map>
#include <string>
#include <thread>
#include <fstream>

#ifdef _WIN32
#include <bcrypt/BCrypt.hpp>
#else
#include <bcrypt.h>
#endif

#include <csignal>

//DLU Includes:
#include "CDClientDatabase.h"
#include "CDClientManager.h"
#include "Database.h"
#include "Diagnostics.h"
#include "dCommonVars.h"
#include "dConfig.h"
#include "dLogger.h"
#include "dServer.h"

//RakNet includes:
#include "RakNetDefines.h"

//Packet includes:

#include "AuthPackets.h"
#include "Game.h"
#include "InstanceManager.h"
#include "MasterPackets.h"
#include "ObjectIDManager.h"
#include "PacketUtils.h"
#include "dMessageIdentifiers.h"
#include "../thirdparty/cpp-httplib/httplib.h"

#include <regex>
#include <filesystem>
#include <mutex>
#include <condition_variable>
#include <set>
#include <cstring>
#include <algorithm>
#include <vector>
#include <sstream>
#include <iomanip>
#include "ZCompression.h"
#include "S3Upload.h"
#include "MD5.h"
#include <cctype>
#include <ctime>

#ifndef _WIN32
#include <spawn.h>
#include <sys/wait.h>
extern char** environ;
#endif

namespace Game {
	dLogger* logger;
	dServer* server;
	InstanceManager* im;
	dConfig* config;
} //namespace Game

bool shutdownSequenceStarted = false;
void ShutdownSequence();
dLogger* SetupLogger();
void StartAuthServer();
void StartChatServer();
void HandlePacket(Packet* packet);
void HandlePackets();

struct ActiveSession {
	std::string key;
	std::chrono::steady_clock::time_point expiresAt;
};

constexpr auto sessionLifetime = std::chrono::hours(24);
std::map<std::string, ActiveSession> activeSessions; // by username, lower case

// Account names are not case sensitive (MySQL collation), so neither is the session of an account
static std::string SessionName(std::string username) {
	std::transform(username.begin(), username.end(), username.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
	return username;
}

bool shouldShutdown = false;
SystemAddress chatServerMasterPeerSysAddr;

// sd0 container: "sd0" 0x01 0xFF, then chunks of [u32 compressed size][zlib stream], each inflating to <= 256 KiB.
namespace Sd0 {
	constexpr size_t kChunk = 0x40000;
	static const char kMagic[5] = { 's', 'd', '0', 0x01, static_cast<char>(0xFF) };

	static bool IsSd0(const std::string& in) {
		return in.size() >= 5 && std::memcmp(in.data(), kMagic, 5) == 0;
	}

	static bool Decode(const std::string& in, std::string& out) {
		if (!IsSd0(in)) return false;
		out.clear();
		std::vector<uint8_t> buf(kChunk);
		size_t p = 5;
		while (p + 4 <= in.size()) {
			uint32_t len;
			std::memcpy(&len, in.data() + p, 4);
			p += 4;
			if (len > in.size() - p) return false;
			int32_t err = 0;
			int32_t n = ZCompression::Decompress(reinterpret_cast<const uint8_t*>(in.data() + p), len, buf.data(), static_cast<int32_t>(buf.size()), err);
			if (n < 0) return false;
			out.append(reinterpret_cast<const char*>(buf.data()), n);
			p += len;
		}
		return p == in.size();
	}

	static std::string Encode(const std::string& in) {
		std::string out(kMagic, 5);
		std::vector<uint8_t> buf(ZCompression::GetMaxCompressedLength(kChunk) + 64);
		for (size_t p = 0; p < in.size(); p += kChunk) {
			const int32_t len = static_cast<int32_t>(std::min(kChunk, in.size() - p));
			int32_t n = ZCompression::Compress(reinterpret_cast<const uint8_t*>(in.data() + p), len, buf.data(), static_cast<int32_t>(buf.size()));
			if (n < 0) return {};
			const uint32_t n32 = static_cast<uint32_t>(n);
			out.append(reinterpret_cast<const char*>(&n32), 4);
			out.append(reinterpret_cast<const char*>(buf.data()), n);
		}
		return out;
	}
}

// On-demand .nif/.hkx generation for user-made blueprints. The x86 helper tools/UgcConverter drives the client's own
// cop.dll + LUModelPrep.dll (the same calls the alpha client's debug converter makes), with AO/HSR off by default.
// Results are cached in ugc_cache_dir as <id>.nif/<id>.hkx plus <id>.key (hash of the source blob, so a re-saved
// blueprint gets regenerated). Concurrency is capped by ugc_convert_threads (default 1, small hosts).
namespace UgcConvert {
	static std::mutex mtx;
	static std::condition_variable cv;
	static std::set<uint64_t> inFlight;
	static int running = 0;

	static std::string Cfg(const char* key, const char* def) {
		std::string v = Game::config->GetValue(key);
		return v.empty() ? def : v;
	}

	static bool ReadAll(const std::filesystem::path& p, std::string& out) {
		std::ifstream f(p, std::ios::binary);
		if (!f) return false;
		std::ostringstream ss;
		ss << f.rdbuf();
		out = ss.str();
		return true;
	}

	static bool WriteAll(const std::filesystem::path& p, const std::string& data) {
		std::ofstream f(p, std::ios::binary | std::ios::trunc);
		f.write(data.data(), data.size());
		return static_cast<bool>(f);
	}

	static int RunProcess(const std::vector<std::string>& args) {
#ifdef _WIN32
		std::string cmd;
		for (const auto& a : args) {
			if (!cmd.empty()) cmd += ' ';
			cmd += '"' + a + '"';
		}
		STARTUPINFOA si{};
		si.cb = sizeof(si);
		PROCESS_INFORMATION pi{};
		if (!CreateProcessA(nullptr, cmd.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi)) {
			Game::logger->Log("UgcConvert", "CreateProcess failed (%lu): %s\n", GetLastError(), cmd.c_str());
			return -1;
		}
		WaitForSingleObject(pi.hProcess, 120000);
		DWORD code = static_cast<DWORD>(-1);
		if (!GetExitCodeProcess(pi.hProcess, &code) || code == STILL_ACTIVE) {
			TerminateProcess(pi.hProcess, 1);
			code = static_cast<DWORD>(-1);
		}
		CloseHandle(pi.hThread);
		CloseHandle(pi.hProcess);
		return static_cast<int>(code);
#else
		std::vector<char*> argv;
		for (const auto& a : args) argv.push_back(const_cast<char*>(a.c_str()));
		argv.push_back(nullptr);
		pid_t pid;
		if (posix_spawnp(&pid, argv[0], nullptr, nullptr, argv.data(), environ) != 0) return -1;
		int status = 0;
		if (waitpid(pid, &status, 0) < 0) return -1;
		return WIFEXITED(status) ? WEXITSTATUS(status) : -1;
#endif
	}

	// Ensures <cache>/<id>.nif and .hkx exist and match the given sd0 lxfml blob. Returns false on failure.
	static bool Ensure(uint64_t id, const std::string& sd0Blob, std::filesystem::path& nifOut, std::filesystem::path& hkxOut) {
		namespace fs = std::filesystem;
		const std::string clientDir = Game::config->GetValue("ugc_client_dir");
		if (clientDir.empty()) return false;

		const fs::path cache = fs::absolute(Cfg("ugc_cache_dir", "ugc_cache"));
		const std::string base = std::to_string(id);
		nifOut = cache / (base + ".nif");
		hkxOut = cache / (base + ".hkx");
		const fs::path keyPath = cache / (base + ".key");

		std::ostringstream keySs;
		keySs << std::hex << std::setw(16) << std::setfill('0') << std::hash<std::string>{}(sd0Blob) << ':' << std::dec << sd0Blob.size();
		const std::string key = keySs.str();

		const int maxThreads = std::max(1, std::atoi(Cfg("ugc_convert_threads", "1").c_str()));

		std::unique_lock<std::mutex> lock(mtx);
		cv.wait(lock, [&] { return inFlight.count(id) == 0 && running < maxThreads; });
		{
			std::string have;
			std::error_code ec;
			if (ReadAll(keyPath, have) && have == key && fs::exists(nifOut, ec) && fs::exists(hkxOut, ec)) return true;
		}
		inFlight.insert(id);
		++running;
		lock.unlock();

		bool ok = false;
		std::string lxfml;
		std::error_code ec;
		fs::create_directories(cache, ec);
		if (!Sd0::Decode(sd0Blob, lxfml)) {
			if (Sd0::IsSd0(sd0Blob)) Game::logger->Log("UgcConvert", "ugc %llu: bad sd0 blob\n", id);
			else lxfml = sd0Blob; // tolerate rows stored as plain lxfml
		}
		if (!lxfml.empty()) {
			const fs::path in = cache / (base + ".lxfml");
			const fs::path tmpNif = cache / (base + ".nif.tmp");
			const fs::path tmpHkx = cache / (base + ".hkx.tmp");
			if (WriteAll(in, lxfml)) {
				std::vector<std::string> args;
				const std::string wrapper = Game::config->GetValue("ugc_converter_wrapper");
				if (!wrapper.empty()) args.push_back(wrapper);
				args.push_back(fs::absolute(Cfg("ugc_converter_exe", "UgcConverter.exe")).string());
				args.push_back(clientDir);
				args.push_back(in.string());
				args.push_back(tmpNif.string());
				args.push_back(tmpHkx.string());
				args.push_back(Cfg("ugc_convert_color_variance", "1"));
				args.push_back(Cfg("ugc_convert_ao", "0"));
				args.push_back(Cfg("ugc_convert_hsr", "0"));

				const auto t0 = std::chrono::steady_clock::now();
				const int code = RunProcess(args);
				const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count();
				if (code == 0 && fs::exists(tmpNif, ec) && fs::exists(tmpHkx, ec)) {
					fs::rename(tmpNif, nifOut, ec);
					if (!ec) fs::rename(tmpHkx, hkxOut, ec);
					ok = !ec && WriteAll(keyPath, key);
					Game::logger->Log("UgcConvert", "ugc %llu: converted in %lld ms (%s)\n", id, static_cast<long long>(ms), ok ? "ok" : "rename failed");
				} else {
					Game::logger->Log("UgcConvert", "ugc %llu: UgcConverter exited %d after %lld ms\n", id, code, static_cast<long long>(ms));
				}
				fs::remove(tmpNif, ec);
				fs::remove(tmpHkx, ec);
			}
		}

		lock.lock();
		inFlight.erase(id);
		--running;
		lock.unlock();
		cv.notify_all();
		return ok;
	}
}

// Built-in UGC HTTP file server (lives on the Master, which is a singleton — WorldServer spawns per instance).
// The alpha client fetches exhibit/blueprint display models over HTTP from the CDN host (port 80) at paths
// like BrickModels/UserMade/<id%1000>/<id zero-padded to 20>.lxfml (path built by FUN_009bb5b0; downloader
// FUN_0113f300 uses port 80). We serve the sd0 lxfml blob straight from the `ugc` table; the client then
// generates the .nif/.hkx locally (lumodelprep). Point the client here with e.g. `-ipforcdn 127.0.0.1`.
static void StartUgcHttpServer() {
	if (Game::config->GetValue("ugc_http") == "0") return;

	int port = 80;
	if (!Game::config->GetValue("ugc_http_port").empty()) port = std::stoi(Game::config->GetValue("ugc_http_port"));

	auto* svr = new httplib::Server();

	svr->Get(".*", [](const httplib::Request& req, httplib::Response& res) {
		Game::logger->Log("UgcHttp", "REQ %s %s from %s\n", req.method.c_str(), req.path.c_str(), req.remote_addr.c_str());
		std::string path = req.path;
		for (auto& c : path) if (c == '\\') c = '/';

		std::smatch m;
		// <prefix>/UserMade/<seg>/<id>.<ext>[.sd0]  (client asks for /lwoclient/UserBrickModels/BrickModels/UserMade/<seg>/<id>.lxfml.sd0;
		// id is the blueprint subkey zero-padded to 20 digits; the ugc blob is already sd0-compressed, so it is served as-is)
		if (!std::regex_search(path, m, std::regex("usermade/[0-9]+/([0-9]{1,20})\\.(lxfml|nif|hkx)(\\.sd0)?$", std::regex::icase))) {
			res.status = 404;
			return;
		}

		std::string ext = m[2].str();
		for (auto& c : ext) c = tolower(c);
		const uint64_t ugcId = std::stoull(m[1].str()) & ~((1ULL << 32) | (1ULL << 60));

		Game::logger->Log("UgcHttp", "GET %s (ugc id %llu, ext %s)\n", req.path.c_str(), ugcId, ext.c_str());

		const bool wantSd0 = m[3].matched;

		std::string blob;
		bool found = false;
		try {
			auto* stmt = Database::CreatePreppedStmt("SELECT `lxfml` FROM `ugc` WHERE `id` = ? LIMIT 1;");
			stmt->setUInt64(1, ugcId);
			auto* rs = stmt->executeQuery();
			if (rs->next()) {
				blob = rs->getString(1);
				found = true;
			}
			delete rs;
			delete stmt;
		} catch (sql::SQLException& e) {
			Game::logger->Log("UgcHttp", "  DB error: %s\n", e.what());
			res.status = 500;
			return;
		}
		if (!found) {
			res.status = 404;
			Game::logger->Log("UgcHttp", "  no ugc row for %llu\n", ugcId);
			return;
		}

		if (ext == "lxfml") {
			// The ugc blob is stored sd0-compressed already.
			std::string body = blob;
			if (!wantSd0 && Sd0::IsSd0(blob) && !Sd0::Decode(blob, body)) body = blob;
			res.set_content(body, "application/octet-stream");
			Game::logger->Log("UgcHttp", "  served %zu bytes for ugc %llu\n", body.size(), ugcId);
			return;
		}

		// .nif / .hkx: generate (or reuse) via UgcConverter.
		std::filesystem::path nifPath, hkxPath;
		if (!UgcConvert::Ensure(ugcId, blob, nifPath, hkxPath)) {
			res.status = 404;
			Game::logger->Log("UgcHttp", "  no %s for ugc %llu (converter disabled or failed; see ugc_client_dir)\n", ext.c_str(), ugcId);
			return;
		}
		std::string body;
		if (!UgcConvert::ReadAll(ext == "nif" ? nifPath : hkxPath, body) || body.empty()) {
			res.status = 500;
			return;
		}
		if (wantSd0) body = Sd0::Encode(body);
		res.set_content(body, "application/octet-stream");
		Game::logger->Log("UgcHttp", "  served %zu bytes of %s for ugc %llu\n", body.size(), ext.c_str(), ugcId);
	});

	std::thread([svr, port]() {
		Game::logger->Log("UgcHttp", "UGC HTTP file server listening on 0.0.0.0:%d (client: -ipforcdn 127.0.0.1)\n", port);
		if (!svr->listen("0.0.0.0", port)) {
			Game::logger->Log("UgcHttp", "Failed to listen on port %d (already in use?) — UGC downloads will 404\n", port);
		}
	}).detach();
}

// Pushes user-made blueprints to an S3 bucket for clients whose PATCHSERVERIP is that bucket. The alpha client builds
// its UGC download URL as http://<PATCHSERVERIP>/ + lwoclient/UserBrickModels/BrickModels/UserMade/%03u/%020llu.<ext>.sd0
// (FUN_008092f0 reads PATCHSERVERIP; FUN_009bb5b0 builds the BrickModels part from the blueprint subkey), so the
// built-in HTTP server above is never asked. The main loop polls `ugc` (the DB connection is not thread-safe) and hands
// changed rows to one worker thread, which converts them (UgcConvert) and uploads .lxfml/.nif/.hkx, sd0-wrapped.
// <cache>/<id>.s3 remembers the MD5 of the blob last uploaded plus the ACL it was sent with, so each blueprint is
// uploaded once per save, and again when ugc_s3_acl changes (a private object 403s for the client).
namespace UgcS3 {
	struct Job { uint64_t id; std::string blob; std::string md5; bool verifyOnly = false; };

	static std::mutex mtx;
	static std::condition_variable cv;
	static std::vector<Job> queue;
	static std::set<uint64_t> pending;                                   // queued or uploading
	static std::map<uint64_t, std::chrono::steady_clock::time_point> retryAfter;
	// Ids whose objects were seen in the bucket recently. The local marker alone is not trusted:
	// objects can disappear from the bucket (e.g. a patch re-sync that deletes unknown keys).
	static std::map<uint64_t, std::chrono::steady_clock::time_point> verifiedUntil;
	static bool started = false;

	static std::string Cfg(const char* key, const char* def = "") {
		std::string v = Game::config->GetValue(key);
		return v.empty() ? def : v;
	}

	static bool Enabled() {
		return Cfg("ugc_s3", "0") == "1" && !Cfg("ugc_s3_bucket").empty() && !Cfg("ugc_s3_access_key").empty() && !Cfg("ugc_s3_secret_key").empty();
	}

	static std::filesystem::path MarkerPath(uint64_t id) {
		return std::filesystem::absolute(Cfg("ugc_cache_dir", "ugc_cache")) / (std::to_string(id) + ".s3");
	}

	static std::string MarkerValue(const std::string& md5) {
		return md5 + ":" + Cfg("ugc_s3_acl", "public-read");
	}

	// Object key without the leading '/', e.g. lwoclient/UserBrickModels/BrickModels/UserMade/142/01152921510806741142.nif.sd0
	static std::string ObjectKey(uint64_t ugcId, const char* ext) {
		// ugc.id is the blueprint subkey without the OBJECT_BIT_PERSISTENT (32) / OBJECT_BIT_CHARACTER (60) bits.
		const uint64_t subKey = ugcId | (1ULL << 32) | (1ULL << 60);
		char name[96];
		std::snprintf(name, sizeof(name), "BrickModels/UserMade/%03u/%020llu.%s.sd0",
			static_cast<unsigned>(subKey % 1000), static_cast<unsigned long long>(subKey), ext);
		return Cfg("ugc_s3_prefix", "lwoclient/UserBrickModels/") + name;
	}

	static bool Put(const std::string& key, const std::string& body) {
		const std::string bucket = Cfg("ugc_s3_bucket");
		const std::string region = Cfg("ugc_s3_region", "fr-par");
		const std::string host = bucket + "." + Cfg("ugc_s3_endpoint", "s3.fr-par.scw.cloud");
		const std::string acl = Cfg("ugc_s3_acl", "public-read");

		char amzDate[17];
		const std::time_t now = std::time(nullptr);
		std::tm utc{};
#ifdef _WIN32
		gmtime_s(&utc, &now);
#else
		gmtime_r(&now, &utc);
#endif
		std::strftime(amzDate, sizeof(amzDate), "%Y%m%dT%H%M%SZ", &utc);

		const std::string payloadHash = S3Upload::Hex(S3Upload::Sha256Raw(body));
		std::map<std::string, std::string> signedHeaders = {
			{ "host", host }, { "x-amz-content-sha256", payloadHash }, { "x-amz-date", amzDate } };
		if (acl != "none") signedHeaders["x-amz-acl"] = acl;

		const std::string uri = "/" + key; // keys are [A-Za-z0-9/._], nothing to encode
		const std::string auth = S3Upload::AuthorizationV4("PUT", uri, "", signedHeaders, payloadHash, region, "s3",
			Cfg("ugc_s3_access_key"), Cfg("ugc_s3_secret_key"));

		httplib::Headers headers;
		for (const auto& kv : signedHeaders) headers.emplace(kv.first, kv.second);
		headers.emplace("Authorization", auth);

		httplib::Client cli(host, 80);
		cli.set_connection_timeout(15);
		cli.set_write_timeout(60);
		cli.set_read_timeout(60);
		auto res = cli.Put(uri.c_str(), headers, body, "application/octet-stream");
		if (!res || res->status != 200) {
			Game::logger->Log("UgcS3", "PUT %s failed: %s\n", key.c_str(),
				res ? ("HTTP " + std::to_string(res->status) + " " + res->body.substr(0, 300)).c_str() : "no response");
			return false;
		}
		return true;
	}

	// Anonymous HEAD, exactly what the client will be able to fetch.
	static bool PubliclyReadable(const std::string& key) {
		httplib::Client cli(Cfg("ugc_s3_bucket") + "." + Cfg("ugc_s3_endpoint", "s3.fr-par.scw.cloud"), 80);
		cli.set_connection_timeout(15);
		cli.set_read_timeout(30);
		auto res = cli.Head(("/" + key).c_str());
		return res && res->status == 200;
	}

	static bool Upload(const Job& job) {
		// lxfml first: it is the blueprint itself and does not depend on the converter.
		const std::string lxfml = Sd0::IsSd0(job.blob) ? job.blob : Sd0::Encode(job.blob);
		if (lxfml.empty() || !Put(ObjectKey(job.id, "lxfml"), lxfml)) return false;

		std::filesystem::path nifPath, hkxPath;
		if (!UgcConvert::Ensure(job.id, job.blob, nifPath, hkxPath)) {
			Game::logger->Log("UgcS3", "ugc %llu: no .nif/.hkx (converter disabled or failed; see ugc_client_dir)\n", job.id);
			return false;
		}
		std::string nif, hkx;
		if (!UgcConvert::ReadAll(nifPath, nif) || nif.empty() || !UgcConvert::ReadAll(hkxPath, hkx) || hkx.empty()) return false;
		return Put(ObjectKey(job.id, "nif"), Sd0::Encode(nif)) && Put(ObjectKey(job.id, "hkx"), Sd0::Encode(hkx));
	}

	static void Worker() {
		while (true) {
			Job job;
			{
				std::unique_lock<std::mutex> lock(mtx);
				cv.wait(lock, [] { return !queue.empty(); });
				job = std::move(queue.front());
				queue.erase(queue.begin());
			}

			if (job.verifyOnly) {
				const bool present = PubliclyReadable(ObjectKey(job.id, "lxfml")) && PubliclyReadable(ObjectKey(job.id, "nif")) && PubliclyReadable(ObjectKey(job.id, "hkx"));
				if (present) {
					std::lock_guard<std::mutex> lock(mtx);
					pending.erase(job.id);
					verifiedUntil[job.id] = std::chrono::steady_clock::now() + std::chrono::minutes(30);
					continue;
				}
				Game::logger->Log("UgcS3", "ugc %llu: missing or not public in the bucket, uploading again\n", job.id);
			}

			const bool ok = Upload(job);
			if (ok) {
				std::error_code ec;
				std::filesystem::create_directories(MarkerPath(job.id).parent_path(), ec);
				UgcConvert::WriteAll(MarkerPath(job.id), MarkerValue(job.md5));
				Game::logger->Log("UgcS3", "ugc %llu: uploaded to %s\n", job.id, ObjectKey(job.id, "*").c_str());
			}

			std::lock_guard<std::mutex> lock(mtx);
			pending.erase(job.id);
			if (ok) verifiedUntil[job.id] = std::chrono::steady_clock::now() + std::chrono::minutes(30);
			if (!ok) retryAfter[job.id] = std::chrono::steady_clock::now() + std::chrono::minutes(5);
		}
	}

	// Main-thread only (uses the shared DB connection). Cheap when nothing changed: one MD5 per row.
	static void Poll() {
		if (!Enabled()) return;
		if (!started) {
			started = true;
			std::thread(Worker).detach();
			Game::logger->Log("UgcS3", "Uploading user-made models to bucket %s (prefix %s)\n", Cfg("ugc_s3_bucket").c_str(), Cfg("ugc_s3_prefix", "lwoclient/UserBrickModels/").c_str());
		}

		struct Todo { uint64_t id; std::string md5; bool verifyOnly; };
		std::vector<Todo> changed;
		try {
			auto* stmt = Database::CreatePreppedStmt("SELECT `id`, MD5(`lxfml`) FROM `ugc`;");
			auto* rs = stmt->executeQuery();
			const auto now = std::chrono::steady_clock::now();
			std::lock_guard<std::mutex> lock(mtx);
			while (rs->next()) {
				const uint64_t id = rs->getUInt64(1);
				const std::string md5 = rs->getString(2).c_str();
				if (pending.count(id)) continue;
				auto retry = retryAfter.find(id);
				if (retry != retryAfter.end() && retry->second > now) continue;
				std::string have;
				const bool markerOk = UgcConvert::ReadAll(MarkerPath(id), have) && have == MarkerValue(md5);
				if (markerOk) {
					auto v = verifiedUntil.find(id);
					if (v != verifiedUntil.end() && v->second > now) continue;
				}
				changed.push_back({ id, md5, markerOk });
			}
			delete rs;
			delete stmt;
		} catch (sql::SQLException& e) {
			Game::logger->Log("UgcS3", "DB error: %s\n", e.what());
			return;
		}

		for (const auto& c : changed) {
			std::string blob;
			try {
				auto* stmt = Database::CreatePreppedStmt("SELECT `lxfml` FROM `ugc` WHERE `id` = ? LIMIT 1;");
				stmt->setUInt64(1, c.id);
				auto* rs = stmt->executeQuery();
				if (rs->next()) blob = rs->getString(1);
				delete rs;
				delete stmt;
			} catch (sql::SQLException& e) {
				Game::logger->Log("UgcS3", "DB error: %s\n", e.what());
				return;
			}
			if (blob.empty()) continue;
			std::lock_guard<std::mutex> lock(mtx);
			pending.insert(c.id);
			retryAfter.erase(c.id);
			queue.push_back({ c.id, std::move(blob), c.md5, c.verifyOnly });
		}
		if (!changed.empty()) cv.notify_one();
	}
}

// Keeps ./res/maps in step with the client patch, so server and clients load the same zones. Reads trunk.txt from
// map_sync_url (the patch root, e.g. http://mop.s3.fr-par.scw.cloud/lwoclient/) and, for every client/res/maps/
// .luz/.lvl/.lutriggers entry, fetches <url>/<md5[0]>/<md5[1]>/<md5>.sd0 into res/maps/<lower-case path> when the
// local file is missing or is an unmodified copy of what was published at the previous sync. A file matching neither
// is a local edit (e.g. a server-side fix not pushed to the patch yet): it is kept and logged, never overwritten.
// The first sync has no previous publish to compare with. Old server copies are usually stale originals (mop-hel had the
// 2021 Pet Ranch .luz while the patch has the cinematic-path fix), so it takes the patch version for every differing
// file and keeps the old one next to it as <file>.pre_mapsync.
// State (published md5 per file + a size/mtime hash cache) is in res/maps/.map_sync_state.
// Config: map_sync=1 to enable, map_sync_url, map_sync_interval_minutes (0 = only at startup).
// Runs on its own thread; files are swapped in with a rename, so a world that starts mid-sync reads a whole file.
namespace MapSync {
	struct Entry { std::string published; uint64_t size = 0; int64_t mtime = 0; std::string localMd5; };

	static const std::filesystem::path kRoot = "./res/maps";
	static const std::filesystem::path kState = kRoot / ".map_sync_state";

	static std::string Lower(std::string s) {
		std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
		return s;
	}

	static bool Wanted(const std::string& relLower) {
		for (const char* ext : { ".luz", ".lvl", ".lutriggers" }) {
			const size_t n = std::strlen(ext);
			if (relLower.size() > n && relLower.compare(relLower.size() - n, n, ext) == 0) return true;
		}
		return false;
	}

	static std::map<std::string, Entry> LoadState() {
		std::map<std::string, Entry> state;
		std::ifstream in(kState);
		std::string line;
		while (std::getline(in, line)) {
			std::istringstream ss(line);
			std::string rel, published, size, mtime, localMd5;
			if (!std::getline(ss, rel, '\t') || !std::getline(ss, published, '\t') || !std::getline(ss, size, '\t')
				|| !std::getline(ss, mtime, '\t') || !std::getline(ss, localMd5, '\t')) continue;
			try {
				state[rel] = Entry{ published, std::stoull(size), std::stoll(mtime), localMd5 };
			} catch (...) {}
		}
		return state;
	}

	static void SaveState(const std::map<std::string, Entry>& state) {
		const auto tmp = kState.string() + ".tmp";
		{
			std::ofstream out(tmp, std::ios::trunc);
			for (const auto& kv : state)
				out << kv.first << '\t' << kv.second.published << '\t' << kv.second.size << '\t' << kv.second.mtime << '\t' << kv.second.localMd5 << '\n';
		}
		std::error_code ec;
		std::filesystem::rename(tmp, kState, ec);
	}

	static int64_t MTime(const std::filesystem::path& p) {
		std::error_code ec;
		const auto t = std::filesystem::last_write_time(p, ec);
		return ec ? 0 : static_cast<int64_t>(t.time_since_epoch().count());
	}

	static std::string Md5File(const std::filesystem::path& p) {
		std::ifstream in(p, std::ios::binary);
		if (!in) return {};
		MD5 md5;
		std::vector<char> buf(1 << 20);
		while (in) {
			in.read(buf.data(), buf.size());
			if (in.gcount() > 0) md5.update(buf.data(), static_cast<MD5::size_type>(in.gcount()));
		}
		return md5.finalize().hexdigest();
	}

	// md5 of the local file, re-hashed only when its size or mtime changed since the last sync.
	static std::string LocalMd5(const std::filesystem::path& p, Entry& e) {
		std::error_code ec;
		const uint64_t size = std::filesystem::file_size(p, ec);
		if (ec) return {};
		const int64_t mtime = MTime(p);
		if (e.localMd5.empty() || e.size != size || e.mtime != mtime) {
			e.localMd5 = Md5File(p);
			e.size = size;
			e.mtime = mtime;
		}
		return e.localMd5;
	}

	static bool Fetch(httplib::Client& cli, const std::string& base, const std::string& md5, const std::filesystem::path& dest) {
		auto res = cli.Get((base + md5.substr(0, 1) + "/" + md5.substr(1, 1) + "/" + md5 + ".sd0").c_str());
		if (!res || res->status != 200) return false;
		std::string data;
		if (!Sd0::Decode(res->body, data)) data = res->body;
		if (MD5(data).hexdigest() != md5) return false;

		std::error_code ec;
		std::filesystem::create_directories(dest.parent_path(), ec);
		const auto tmp = dest.string() + ".sync_tmp";
		{
			std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
			out.write(data.data(), static_cast<std::streamsize>(data.size()));
			if (!out) return false;
		}
		std::filesystem::rename(tmp, dest, ec);
		if (ec) {
			std::filesystem::remove(tmp, ec);
			return false;
		}
		return true;
	}

	static void Run(const std::string& url) {
		// url = http://host[:port]/prefix/ ; httplib wants the scheme+host apart from the path.
		const auto hostEnd = url.find('/', url.find("://") + 3);
		const std::string hostPart = url.substr(0, hostEnd);
		std::string base = hostEnd == std::string::npos ? "/" : url.substr(hostEnd);
		if (base.back() != '/') base += '/';

		httplib::Client cli(hostPart);
		cli.set_connection_timeout(15);
		cli.set_read_timeout(120);
		auto res = cli.Get((base + "trunk.txt").c_str());
		if (!res || res->status != 200) {
			Game::logger->Log("MapSync", "Could not fetch %strunk.txt (%s)\n", url.c_str(), res ? std::to_string(res->status).c_str() : "no response");
			return;
		}

		auto state = LoadState();
		const bool firstSync = state.empty();
		size_t checked = 0, updated = 0, kept = 0, failed = 0;

		std::istringstream manifest(res->body);
		std::string line;
		bool inFiles = false;
		while (std::getline(manifest, line)) {
			if (!line.empty() && line.back() == '\r') line.pop_back();
			if (line == "[files]") { inFiles = true; continue; }
			if (!inFiles || line.empty() || line[0] == '[') continue;

			// path,size,md5,compressedSize,compressedMd5,...
			std::istringstream ss(line);
			std::string path, size, md5;
			if (!std::getline(ss, path, ',') || !std::getline(ss, size, ',') || !std::getline(ss, md5, ',')) continue;
			std::replace(path.begin(), path.end(), '\\', '/');
			const std::string prefix = "client/res/maps/";
			const std::string pathLower = Lower(path);
			if (pathLower.compare(0, prefix.size(), prefix) != 0) continue;
			const std::string rel = pathLower.substr(prefix.size());
			if (!Wanted(rel) || md5.size() != 32) continue;
			++checked;

			auto& entry = state[rel];
			const auto dest = kRoot / rel;
			const bool exists = std::filesystem::exists(dest);
			const std::string local = exists ? LocalMd5(dest, entry) : std::string();

			// "*" = never synced (first-sync download failed): still take the patch version, with a backup.
			const bool adopt = firstSync || entry.published == "*";
			if (local != md5) {
				const bool unmodified = !exists || adopt || (!entry.published.empty() && local == entry.published);
				if (exists && adopt) {
					std::error_code ec;
					std::filesystem::copy_file(dest, dest.string() + ".pre_mapsync", std::filesystem::copy_options::skip_existing, ec);
					if (ec) {
						Game::logger->Log("MapSync", "Could not back up %s, leaving it alone\n", rel.c_str());
						++kept;
						entry.published = md5;
						continue;
					}
				}
				if (!unmodified) {
					if (entry.published != md5) {
						Game::logger->Log("MapSync", "Keeping local edit of %s (local %s, published %s)\n", rel.c_str(), local.c_str(), md5.c_str());
					}
					++kept;
				} else if (Fetch(cli, base, md5, dest)) {
					Game::logger->Log("MapSync", "Updated %s to %s\n", rel.c_str(), md5.c_str());
					entry.localMd5.clear();
					LocalMd5(dest, entry);
					++updated;
				} else {
					Game::logger->Log("MapSync", "Failed to download %s (%s)\n", rel.c_str(), md5.c_str());
					++failed;
					if (adopt) entry.published = "*";
					continue; // keep the old published md5 so the next sync still sees the file as unmodified
				}
			}
			entry.published = md5;
		}

		SaveState(state);
		Game::logger->Log("MapSync", "Checked %zu map files: %zu updated, %zu local edits kept, %zu failed\n", checked, updated, kept, failed);
	}

	static void Start() {
		if (Game::config->GetValue("map_sync") != "1") return;
		std::string url = Game::config->GetValue("map_sync_url");
		if (url.empty()) url = "http://mop.s3.fr-par.scw.cloud/lwoclient/";
		int minutes = 0;
		try { minutes = std::stoi(Game::config->GetValue("map_sync_interval_minutes")); } catch (...) {}

		std::thread([url, minutes]() {
			while (true) {
				Run(url);
				if (minutes <= 0) return;
				std::this_thread::sleep_for(std::chrono::minutes(minutes));
			}
		}).detach();
	}
}

int main(int argc, char** argv) {
	Diagnostics::SetProcessName("Master");
	Diagnostics::SetProcessFileName(argv[0]);
	Diagnostics::Initialize();

	//Triggers the shutdown sequence at application exit
	std::atexit(ShutdownSequence);
	signal(SIGINT, [](int) { ShutdownSequence(); });
	signal(SIGTERM, [](int) { ShutdownSequence(); });

	//Create all the objects we need to run our service:
	Game::logger = SetupLogger();
	if (!Game::logger) return 0;

	Game::logger->Log("MasterServer", "Starting Master server...\n");
	Game::logger->Log("MasterServer", "Version: %i.%i\n", PROJECT_VERSION_MAJOR, PROJECT_VERSION_MINOR);
	Game::logger->Log("MasterServer", "Compiled on: %s\n", __TIMESTAMP__);

	//Read our config:
	dConfig config("masterconfig.ini");
	Game::config = &config;
	Game::logger->SetLogToConsole(bool(std::stoi(config.GetValue("log_to_console"))));
	Game::logger->SetLogDebugStatements(config.GetValue("log_debug_statements") == "1");

	//Check CDClient exists
	const std::string cdclient_path = "./res/CDServer.sqlite";
	std::ifstream cdclient_fd(cdclient_path);
	if (!cdclient_fd.good()) {
		Game::logger->Log("WorldServer", "%s could not be opened\n", cdclient_path.c_str());
		return -1;
	}
	cdclient_fd.close();

	//Connect to CDClient
	try {
		CDClientDatabase::Connect(cdclient_path);
	} catch (CppSQLite3Exception& e) {
		Game::logger->Log("WorldServer", "Unable to connect to CDServer SQLite Database\n");
		Game::logger->Log("WorldServer", "Error: %s\n", e.errorMessage());
		Game::logger->Log("WorldServer", "Error Code: %i\n", e.errorCode());
		return -1;
	}

	//Get CDClient initial information
	try {
		CDClientManager::Instance()->Initialize();
	} catch (CppSQLite3Exception& e) {
		Game::logger->Log("WorldServer", "Failed to initialize CDServer SQLite Database\n");
		Game::logger->Log("WorldServer", "May be caused by corrupted file: %s\n", cdclient_path.c_str());
		Game::logger->Log("WorldServer", "Error: %s\n", e.errorMessage());
		Game::logger->Log("WorldServer", "Error Code: %i\n", e.errorCode());
		return -1;
	}

	//Connect to the MySQL Database
	std::string mysql_host = config.GetValue("mysql_host");
	std::string mysql_database = config.GetValue("mysql_database");
	std::string mysql_username = config.GetValue("mysql_username");
	std::string mysql_password = config.GetValue("mysql_password");

	try {
		Database::Connect(mysql_host, mysql_database, mysql_username, mysql_password);
	} catch (sql::SQLException& ex) {
		Game::logger->Log("MasterServer", "Got an error while connecting to the database: %s\n", ex.what());
		return 0;
	}

	StartUgcHttpServer();
	MapSync::Start();

	//If the first command line argument is -a or --account then make the user
	//input a username and password, with the password being hidden.
	if (argc > 1 &&
		(strcmp(argv[1], "-a") == 0 || strcmp(argv[1], "--account") == 0)) {
		std::string username;
		std::string password;

		std::cout << "Enter a username: ";
		std::cin >> username;

		//Read the password from the console without echoing it.
#ifdef __linux__
		//This function is obsolete, but it only meant to be used by the
		//sysadmin to create their first account.
		password = getpass("Enter a password: ");
#else
		std::cout << "Enter a password: ";
		std::cin >> password;
#endif

		//Generate new hash for bcrypt

		char salt[BCRYPT_HASHSIZE];
		char hash[BCRYPT_HASHSIZE];

		int32_t bcryptState = ::bcrypt_gensalt(12, salt);

		assert(bcryptState == 0);

		bcryptState = ::bcrypt_hashpw(password.c_str(), salt, hash);

		assert(bcryptState == 0);

		//Create account

		auto* statement = Database::CreatePreppedStmt("INSERT INTO accounts (name, password, ""gm_level) VALUES (?, ?, ?);");
		statement->setString(1, username);
		statement->setString(2, std::string(hash, BCRYPT_HASHSIZE).c_str());
		statement->setInt(3, 9);

		statement->execute();

		delete statement;

		std::cout << "Account created successfully!\n";
		return 0;
	}

	int maxClients = 999;
	int ourPort = 1000;
	if (config.GetValue("max_clients") != "") maxClients = std::stoi(config.GetValue("max_clients"));
	if (config.GetValue("port") != "") ourPort = std::stoi(config.GetValue("port"));

	Game::server = new dServer(config.GetValue("external_ip"), ourPort, 0, maxClients, true, false, Game::logger, "", 0, ServerType::Master);

	//Query for the database for a server labeled "master"
	auto* masterLookupStatement = Database::CreatePreppedStmt("SELECT id FROM `servers` WHERE `name` = 'master'");
	auto* result = masterLookupStatement->executeQuery();

	auto master_server_ip = config.GetValue("master_ip");

	if (master_server_ip == "") {
		master_server_ip = Game::server->GetIP();
	}

	//If we found a server, update it's IP and port to the current one.
	if (result->next()) {
		auto* updateStatement = Database::CreatePreppedStmt("UPDATE `servers` SET `ip` = ?, `port` = ? WHERE `id` = ?");
		updateStatement->setString(1, master_server_ip);
		updateStatement->setInt(2, Game::server->GetPort());
		updateStatement->setInt(3, result->getInt("id"));
		updateStatement->execute();
		delete updateStatement;
	}
	else {
		//If we didn't find a server, create one.
		auto* insertStatement = Database::CreatePreppedStmt("INSERT INTO `servers` (`name`, `ip`, `port`, `state`, `version`) VALUES ('master', ?, ?, 0, 171023)");
		insertStatement->setString(1, master_server_ip);
		insertStatement->setInt(2, Game::server->GetPort());
		insertStatement->execute();
		delete insertStatement;
	}

	//Create additional objects here:
	ObjectIDManager::Instance()->Initialize(Game::logger);
	Game::im = new InstanceManager(Game::logger, Game::server->GetIP());

	//Depending on the config, start up servers:
	if (config.GetValue("prestart_servers") != "" && config.GetValue("prestart_servers") == "1") {
		StartChatServer();

		//Game::im->GetInstance(0, false, 0)->SetIsReady(true);
		//Game::im->GetInstance(1000, false, 0)->SetIsReady(true);

		StartAuthServer();
	}

	auto t = std::chrono::high_resolution_clock::now();
	int framesSinceLastFlush = 0;
	int framesSinceLastSQLPing = 0;
	int framesSinceKillUniverseCommand = 0;
	auto nextUgcS3Poll = std::chrono::steady_clock::now();

	while (true) {
		//In world we'd update our other systems here.

		// New or re-saved blueprints reach the S3 bucket within ~10 s (no-op unless ugc_s3=1).
		if (std::chrono::steady_clock::now() >= nextUgcS3Poll) {
			UgcS3::Poll();
			nextUgcS3Poll = std::chrono::steady_clock::now() + std::chrono::seconds(10);
		}

		//Check for packets here:
		HandlePackets();

		//Push our log every 15s:
		if (framesSinceLastFlush >= 900) {
			Game::logger->Flush();
			framesSinceLastFlush = 0;
		}
		else
			framesSinceLastFlush++;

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
		else
			framesSinceLastSQLPing++;

		//10m shutdown for universe kill command
		if (shouldShutdown) {
			if (framesSinceKillUniverseCommand >= 40000) {
				std::exit(0);
			}
			else
				framesSinceKillUniverseCommand++;
		}

		const auto instances = Game::im->GetInstances();

		for (auto* instance : instances) {
			if (instance == nullptr) {
				break;
			}

			auto affirmTimeout = instance->GetAffirmationTimeout();

			if (!instance->GetPendingAffirmations().empty()) {
				affirmTimeout++;
			}
			else {
				affirmTimeout = 0;
			}

			instance->SetAffirmationTimeout(affirmTimeout);

			if (affirmTimeout == 1000) {
				instance->Shutdown();
				instance->SetShutdownComplete(true);

				Game::im->RedirectPendingRequests(instance);
			}
		}

		//Remove dead instances
		for (auto* instance : instances) {
			if (instance == nullptr) {
				break;
			}

			if (instance->GetShutdownComplete()) {
				Game::im->RemoveInstance(instance);
			}
		}

		t += std::chrono::milliseconds(highFrameRate);
		std::this_thread::sleep_until(t);
	}

	//Delete our objects here:
	Database::Destroy();
	delete Game::im;
	delete Game::server;
	delete Game::logger;

	return 0;
}

dLogger* SetupLogger() {
	std::string logPath =
		"./logs/MasterServer_" + std::to_string(time(nullptr)) + ".log";
	bool logToConsole = false;
	bool logDebugStatements = false;
#ifdef _DEBUG
	logToConsole = true;
	logDebugStatements = true;
#endif

	return new dLogger(logPath, logToConsole, logDebugStatements);
}

// Handles what is waiting, within limits so the loop always gets on with the rest. One packet a frame let a single
// world server that sends a lot hold up every login and zone transfer.
void HandlePackets() {
	const auto start = std::chrono::steady_clock::now();

	for (int i = 0; i < 1024; i++) {
		Packet* packet = Game::server->Receive();
		if (packet == nullptr) return;

		HandlePacket(packet);
		Game::server->DeallocatePacket(packet);

		if (std::chrono::steady_clock::now() - start > std::chrono::milliseconds(1500)) return;
	}
}

void HandlePacket(Packet* packet) {
	if (packet->length < 1) return;

	if (packet->data[0] == ID_DISCONNECTION_NOTIFICATION) {
		Game::logger->Log("MasterServer", "A server has disconnected\n");

		//Since this disconnection is intentional, we'll just delete it as
		//we'll start a new one anyway if needed:
		Instance* instance =
			Game::im->GetInstanceBySysAddr(packet->systemAddress);
		if (instance) {
			Game::im->RemoveInstance(instance); //Delete the old
		}

		if (packet->systemAddress == chatServerMasterPeerSysAddr && !shouldShutdown) {
			StartChatServer();
		}
	}

	if (packet->data[0] == ID_CONNECTION_LOST) {
		Game::logger->Log("MasterServer", "A server has lost the connection\n");

		Instance* instance =
			Game::im->GetInstanceBySysAddr(packet->systemAddress);
		if (instance) {
			LWOZONEID zoneID = instance->GetZoneID(); //Get the zoneID so we can recreate a server
			Game::im->RemoveInstance(instance); //Delete the old
			//Game::im->GetInstance(zoneID.GetMapID(), false, 0); //Create the new
		}

		if (packet->systemAddress == chatServerMasterPeerSysAddr && !shouldShutdown) {
			StartChatServer();
		}
	}

	if (packet->length < 4) return; // data[1] and data[3] are read below

	if (packet->data[1] == MASTER) {
		switch (packet->data[3]) {
		case MSG_MASTER_REQUEST_PERSISTENT_ID: {
			Game::logger->Log("MasterServer", "A persistent ID req\n");
			RakNet::BitStream inStream(packet->data, packet->length, false);
			uint64_t header = inStream.Read(header);
			uint64_t requestID = 0;
			inStream.Read(requestID);

			uint32_t objID = ObjectIDManager::Instance()->GeneratePersistentID();
			MasterPackets::SendPersistentIDResponse(Game::server, packet->systemAddress, requestID, objID);
			break;
		}

		case MSG_MASTER_REQUEST_ZONE_TRANSFER: {
			Game::logger->Log("MasterServer","Received zone transfer req\n");
			RakNet::BitStream inStream(packet->data, packet->length, false);
			uint64_t header = inStream.Read(header);
			uint64_t requestID = 0;
			uint8_t mythranShift = false;
			uint32_t zoneID = 0;
			uint32_t zoneClone = 0;

			inStream.Read(requestID);
			inStream.Read(mythranShift);
			inStream.Read(zoneID);
			inStream.Read(zoneClone);

			Instance* in = Game::im->GetInstance(zoneID, false, zoneClone);

			for (auto* instance : Game::im->GetInstances()) {
				Game::logger->Log("MasterServer", "Instance: %i/%i/%i -> %i\n",instance->GetMapID(), instance->GetCloneID(),instance->GetInstanceID(), instance == in);
			}

			if (!in->GetIsReady()) //Instance not ready, make a pending request
			{
				in->GetPendingRequests().push_back({ requestID, static_cast<bool>(mythranShift), packet->systemAddress });
				Game::logger->Log("MasterServer", "Server not ready, adding pending request %llu %i %i\n", requestID, zoneID, zoneClone);
				break;
			}

			//Instance is ready, transfer
			Game::logger->Log("MasterServer", "Responding to transfer request %llu for zone %i %i\n", requestID, zoneID, zoneClone);
			Game::im->RequestAffirmation(in, { requestID, static_cast<bool>(mythranShift), packet->systemAddress });
			break;
		}

		case MSG_MASTER_SERVER_INFO: {
			//MasterPackets::HandleServerInfo(packet);

			//This is here because otherwise we'd have to include IM in
			//non-master servers. This packet allows us to add World
			//servers back if master crashed
			RakNet::BitStream inStream(packet->data, packet->length, false);
			uint64_t header = inStream.Read(header);

			uint32_t theirPort = 0;
			uint32_t theirZoneID = 0;
			uint32_t theirInstanceID = 0;
			ServerType theirServerType;
			std::string theirIP = "";

			inStream.Read(theirPort);
			inStream.Read(theirZoneID);
			inStream.Read(theirInstanceID);
			inStream.Read(theirServerType);
			theirIP = PacketUtils::ReadString(24, packet, false); //24 is the current offset

			if (theirServerType == ServerType::World && !Game::im->IsPortInUse(theirPort)) {
				Instance* in = new Instance(theirIP, theirPort, theirZoneID, theirInstanceID, 0, 12, 12);

				SystemAddress copy;
				copy.binaryAddress = packet->systemAddress.binaryAddress;
				copy.port = packet->systemAddress.port;

				in->SetSysAddr(copy);
				Game::im->AddInstance(in);
			}
			else {
				auto instance = Game::im->FindInstance(
					theirZoneID, static_cast<uint16_t>(theirInstanceID));
				if (instance) {
					instance->SetSysAddr(packet->systemAddress);
				}
			}

			if (theirServerType == ServerType::Chat) {
				SystemAddress copy;
				copy.binaryAddress = packet->systemAddress.binaryAddress;
				copy.port = packet->systemAddress.port;

				chatServerMasterPeerSysAddr = copy;
			}

			Game::logger->Log("MasterServer", "Received server info, instance: %i port: %i\n", theirInstanceID, theirPort);

			break;
		}

		case MSG_MASTER_SET_SESSION_KEY: {
			const std::string sessionKey = PacketUtils::ReadString(8, packet, false).substr(0, 32);
			const std::string username = PacketUtils::ReadString(41, packet, false);

			if (sessionKey.empty() || username.empty()) break;

			const auto now = std::chrono::steady_clock::now();
			for (auto it = activeSessions.begin(); it != activeSessions.end();) {
				if (it->second.expiresAt <= now) it = activeSessions.erase(it);
				else ++it;
			}

			const auto name = SessionName(username);
			if (activeSessions.find(name) != activeSessions.end()) {
				CBITSTREAM;
				PacketUtils::WriteHeader(bitStream, MASTER, MSG_MASTER_NEW_SESSION_ALERT);
				PacketUtils::WriteString(bitStream, sessionKey, 33);
				PacketUtils::WriteString(bitStream, username, 66);
				SEND_PACKET_BROADCAST;
			}

			activeSessions[name] = { sessionKey, now + sessionLifetime };
			Game::logger->Log("MasterServer", "Got a session key for user %s\n", username.c_str());
			break;
		}

		case MSG_MASTER_REQUEST_SESSION_KEY: {
			// The client's address comes back in the answer, so the world knows which connection it is about
			const uint32_t clientAddress = PacketUtils::ReadPacketU32(8, packet);
			const uint16_t clientPort = PacketUtils::ReadPacketU16(12, packet);
			const std::string username = PacketUtils::ReadString(14, packet, false);

			// Always answer: an empty key means there is no session, and the world then refuses the client
			std::string sessionKey;
			const auto it = activeSessions.find(SessionName(username));
			if (it != activeSessions.end() && it->second.expiresAt > std::chrono::steady_clock::now()) sessionKey = it->second.key;

			CBITSTREAM;
			PacketUtils::WriteHeader(bitStream, MASTER, MSG_MASTER_SESSION_KEY_RESPONSE);
			bitStream.Write<uint32_t>(clientAddress);
			bitStream.Write<uint16_t>(clientPort);
			PacketUtils::WriteString(bitStream, sessionKey, 33);
			PacketUtils::WriteString(bitStream, username, 64);
			Game::server->Send(&bitStream, packet->systemAddress, false);
			break;
		}

		case MSG_MASTER_PLAYER_ADDED: {
			RakNet::BitStream inStream(packet->data, packet->length, false);
			uint64_t header = inStream.Read(header);

			LWOMAPID theirZoneID = 0;
			LWOINSTANCEID theirInstanceID = 0;

			inStream.Read(theirZoneID);
			inStream.Read(theirInstanceID);

			auto instance =
				Game::im->FindInstance(theirZoneID, theirInstanceID);
			if (instance) {
				instance->AddPlayer(Player());
			}
			else {
				printf("Instance missing? What?\n");
			}
			break;
		}

		case MSG_MASTER_PLAYER_REMOVED: {
			RakNet::BitStream inStream(packet->data, packet->length, false);
			uint64_t header = inStream.Read(header);

			LWOMAPID theirZoneID = 0;
			LWOINSTANCEID theirInstanceID = 0;

			inStream.Read(theirZoneID);
			inStream.Read(theirInstanceID);

			auto instance =
				Game::im->FindInstance(theirZoneID, theirInstanceID);
			if (instance) {
				instance->RemovePlayer(Player());
			}
			break;
		}

		case MSG_MASTER_CREATE_PRIVATE_ZONE: {
			RakNet::BitStream inStream(packet->data, packet->length, false);
			uint64_t header = inStream.Read(header);

			uint32_t mapId;
			LWOCLONEID cloneId;
			RakNet::RakString password;

			inStream.Read(mapId);
			inStream.Read(cloneId);
			inStream.Read(password);

			Game::im->CreatePrivateInstance(mapId, cloneId,
				password.C_String());

			break;
		}

		case MSG_MASTER_REQUEST_PRIVATE_ZONE: {
			RakNet::BitStream inStream(packet->data, packet->length, false);
			uint64_t header = inStream.Read(header);

			uint64_t requestID = 0;
			uint8_t mythranShift = false;

			RakNet::RakString password;

			inStream.Read(requestID);
			inStream.Read(mythranShift);
			inStream.Read(password);

			auto* instance = Game::im->FindPrivateInstance(password.C_String());

			Game::logger->Log( "MasterServer", "Join private zone: %llu %d %s %p\n", requestID, mythranShift, password.C_String(), instance);

			if (instance == nullptr) {
				return;
			}

			const auto& zone = instance->GetZoneID();

			MasterPackets::SendZoneTransferResponse(Game::server, packet->systemAddress, requestID,(bool)mythranShift, zone.GetMapID(),instance->GetInstanceID(), zone.GetCloneID(),instance->GetIP(), instance->GetPort());

			break;
		}

		case MSG_MASTER_WORLD_READY: {
			RakNet::BitStream inStream(packet->data, packet->length, false);
			uint64_t header = inStream.Read(header);

			LWOMAPID zoneID;
			LWOINSTANCEID instanceID;

			inStream.Read(zoneID);
			inStream.Read(instanceID);

			Game::logger->Log("MasterServer", "Got world ready %i %i\n",zoneID, instanceID);

			auto* instance = Game::im->FindInstance(zoneID, instanceID);

			if (instance == nullptr) {
				Game::logger->Log("MasterServer","Failed to find zone to ready\n");
				return;
			}

			Game::logger->Log("MasterServer", "Ready zone %i\n", zoneID);
			Game::im->ReadyInstance(instance);
			break;
		}

		case MSG_MASTER_PREP_ZONE: {
			RakNet::BitStream inStream(packet->data, packet->length, false);
			uint64_t header = inStream.Read(header);

			int zoneID;
			inStream.Read(zoneID);

			Game::logger->Log("MasterServer", "Prepping zone %i\n", zoneID);
			Game::im->GetInstance(zoneID, false, 0);
			break;
		}

		case MSG_MASTER_AFFIRM_TRANSFER_RESPONSE: {
			RakNet::BitStream inStream(packet->data, packet->length, false);
			uint64_t header = inStream.Read(header);

			uint64_t requestID;

			inStream.Read(requestID);

			Game::logger->Log("MasterServer","Got affirmation of transfer %llu\n",requestID);

			auto* instance =Game::im->GetInstanceBySysAddr(packet->systemAddress);

			if (instance == nullptr)
				return;

			Game::im->AffirmTransfer(instance, requestID);
			Game::logger->Log("MasterServer", "Affirmation complete %llu\n",requestID);
			break;
		}

		case MSG_MASTER_SHUTDOWN_RESPONSE: {
			RakNet::BitStream inStream(packet->data, packet->length, false);
			uint64_t header = inStream.Read(header);

			auto* instance =Game::im->GetInstanceBySysAddr(packet->systemAddress);

			if (instance == nullptr) {
				return;
			}

			Game::logger->Log("MasterServer", "Got shutdown response\n");
			instance->SetShutdownComplete(true);
			break;
		}

		case MSG_MASTER_RELOAD_ZONE: {
			RakNet::BitStream inStream(packet->data, packet->length, false);
			uint64_t header = inStream.Read(header);

			LWOMAPID mapID;
			if (Game::im->GetInstanceBySysAddr(packet->systemAddress) == nullptr || !inStream.Read(mapID))
				return;

			// Zone files are read once, when a world starts. The next player to enter gets a new instance.
			Game::logger->Log("MasterServer", "Shutting down every instance of map %i to reload it\n", static_cast<int>(mapID));
			for (auto* instance : Game::im->GetInstances()) {
				if (instance != nullptr && instance->GetMapID() == mapID && instance->GetIsReady()) instance->Shutdown();
			}
			break;
		}

		case MSG_MASTER_SHUTDOWN_UNIVERSE: {
			Game::logger->Log("MasterServer","Received shutdown universe command, shutting down in 10 minutes.\n");
			shouldShutdown = true;
			break;
		}

		default:
			Game::logger->Log("MasterServer","Unknown master packet ID from server: %i\n",packet->data[3]);
		}
	}
}

void StartChatServer() {
#ifdef __APPLE__
		//macOS doesn't need sudo to run on ports < 1024
		system("./ChatServer&");
#elif _WIN32
		system("start ./ChatServer.exe");
#else
		if (std::atoi(Game::config->GetValue("use_sudo_chat").c_str())) {
			system("sudo ./ChatServer&");
		}
		else {
			system("./ChatServer&");
		}
#endif
}

void StartAuthServer() {
#ifdef __APPLE__
		system("./AuthServer&");
#elif _WIN32
		system("start ./AuthServer.exe");
#else
		if (std::atoi(Game::config->GetValue("use_sudo_auth").c_str())) {
			system("sudo ./AuthServer&");
		}
		else {
			system("./AuthServer&");
		}
#endif
}

void ShutdownSequence() {
	if (shutdownSequenceStarted) {
		return;
	}

	shutdownSequenceStarted = true;

	if (Game::im) {
		for (auto* instance : Game::im->GetInstances()) {
			if (instance == nullptr) {
				continue;
			}

			instance->Shutdown();
		}
	}

	auto* objIdManager = ObjectIDManager::TryInstance();
	if (objIdManager != nullptr) {
		objIdManager->SaveToDatabase();
		Game::logger->Log("MasterServer", "Saved ObjectIDTracker to DB\n");
	}

	auto t = std::chrono::high_resolution_clock::now();
	auto ticks = 0;

	if (!Game::im) {
		exit(0);
	}

	Game::logger->Log("MasterServer", "Attempting to shutdown instances, max 60 seconds...\n");

	while (true) {
		auto done = true;

		for (auto* instance : Game::im->GetInstances()) {
			if (instance == nullptr) {
				continue;
			}

			if (!instance->GetShutdownComplete()) {
				done = false;
			}
		}

		if (done) {
			break;
		}

		t += std::chrono::milliseconds(highFrameRate);
		std::this_thread::sleep_until(t);

		ticks++;

		if (ticks == 600 * 6) {
			break;
		}
	}

	exit(0);
}
