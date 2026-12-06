// UgcConverter: 32-bit helper that turns a user-made LXFML into the .nif/.hkx pair the client wants,
// by driving the LU client's own cop.dll + LUModelPrep.dll exactly like the alpha client's debug converter
// (LEGO_MMOG FUN_0095aab0 / FUN_0095a420 / FUN_0095ae80):
//
//   SetupCOP("<dir>/copdb", true)              -> 0 on success
//   LUModelPrep_Startup()                      -> 0 on success
//   scene = CreateCOPScene()
//   ConvertModel(lxfml, len, *scene, hkx, hkxLen, colorVariance, ambientOcclusion, hiddenSurfaceRemoval) -> 0 ok
//   prep = LUModelPrep_Construct()
//   prep->Process(lxfml, len, hkx, hkxLen, scene) -> 0 ok   (vtable +4)
//   DestroyCOPScene(*scene)
//   nif = prep->GetNIF(&len)                      (vtable +8)
//   hkx = prep->GetHKX(&len)                      (vtable +0xC)
//   prep->Release()                               (vtable +0)
//
// The DLLs are x86-only, which is why this is a separate process from the (x64) server.
//
// Usage:
//   UgcConverter <clientDir> <in.lxfml> <out.nif> <out.hkx> [colorVariance=1] [ao=0] [hsr=0]
//   UgcConverter <clientDir> --stdin [colorVariance=1] [ao=0] [hsr=0]
//       reads lines "<in.lxfml>\t<out.nif>\t<out.hkx>" and answers "OK" or "ERR <message>" per line,
//       so COP's database is only loaded once.
// <clientDir> holds cop.dll, LUModelPrep.dll, res/copdb.zip and COP/Assets. Input must be plain
// (not sd0) LXFML; outputs are plain (the caller does sd0).
// Exit code: 0 ok, 1 usage, 2 setup failure, 3 conversion failure.

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>
#include <chrono>

#if !defined(_M_IX86) && !defined(__i386__)
#error "UgcConverter must be built as 32-bit x86 (cop.dll / LUModelPrep.dll are x86)"
#endif

namespace {
	struct COPScene; // opaque

	typedef unsigned (__cdecl* SetupCOP_t)(const char* copdb, bool flag);
	typedef COPScene* (__cdecl* CreateCOPScene_t)();
	typedef void (__cdecl* DestroyCOPScene_t)(COPScene& scene);
	typedef unsigned (__cdecl* ConvertModel_t)(const char* lxfml, unsigned len, COPScene& scene,
		const char*& outHkx, unsigned& outHkxLen, bool colorVariance, bool ambientOcclusion, bool hiddenSurfaceRemoval);
	typedef int (__stdcall* PrepStartup_t)();
	typedef void* (__stdcall* PrepConstruct_t)();

	// LUModelPrep object methods are __thiscall. __fastcall with a dummy edx argument has the same ABI
	// (this in ecx, remaining args on the stack, callee cleans), and is portable across compilers.
	typedef void (__fastcall* PrepRelease_t)(void* self, void* edx);
	typedef int (__fastcall* PrepProcess_t)(void* self, void* edx, const char* lxfml, unsigned lxfmlLen,
		const char* hkx, unsigned hkxLen, COPScene* scene);
	typedef const char* (__fastcall* PrepGet_t)(void* self, void* edx, unsigned* outLen);

	SetupCOP_t pSetupCOP;
	CreateCOPScene_t pCreateCOPScene;
	DestroyCOPScene_t pDestroyCOPScene;
	ConvertModel_t pConvertModel;
	PrepStartup_t pPrepStartup;
	PrepConstruct_t pPrepConstruct;

	bool colorVariance = true, ambientOcclusion = false, hiddenSurfaceRemoval = false;

	FARPROC Find(HMODULE mod, const char* a, const char* b = nullptr) {
		FARPROC p = GetProcAddress(mod, a);
		if (!p && b) p = GetProcAddress(mod, b);
		if (!p) fprintf(stderr, "missing export %s\n", a);
		return p;
	}

	bool ReadFileAll(const std::string& path, std::string& out) {
		FILE* f = fopen(path.c_str(), "rb");
		if (!f) return false;
		fseek(f, 0, SEEK_END);
		long n = ftell(f);
		fseek(f, 0, SEEK_SET);
		out.resize(n > 0 ? n : 0);
		bool ok = n <= 0 || fread(&out[0], 1, n, f) == static_cast<size_t>(n);
		fclose(f);
		return ok;
	}

	bool WriteFileAll(const std::string& path, const char* data, unsigned len) {
		FILE* f = fopen(path.c_str(), "wb");
		if (!f) return false;
		bool ok = len == 0 || fwrite(data, 1, len, f) == len;
		ok = fclose(f) == 0 && ok;
		return ok;
	}

	bool Setup(const std::string& clientDir) {
		// Resolve cop.dll's own dependencies (msvcr80, stlport, COP/NxPhysics...) from the client folder,
		// and let COP find COP/Assets and res/copdb relative to it like it does inside the client.
		SetDllDirectoryA(clientDir.c_str());
		SetCurrentDirectoryA(clientDir.c_str());

		HMODULE cop = LoadLibraryExA((clientDir + "\\cop.dll").c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
		if (!cop) { fprintf(stderr, "LoadLibrary cop.dll failed (%lu)\n", GetLastError()); return false; }
		HMODULE prep = LoadLibraryExA((clientDir + "\\LUModelPrep.dll").c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
		if (!prep) { fprintf(stderr, "LoadLibrary LUModelPrep.dll failed (%lu)\n", GetLastError()); return false; }

		pSetupCOP = (SetupCOP_t)Find(cop, "?SetupCOP@@YAIPBD_N@Z");
		pCreateCOPScene = (CreateCOPScene_t)Find(cop, "?CreateCOPScene@@YAPAUCOPScene@LEGO@@XZ");
		pDestroyCOPScene = (DestroyCOPScene_t)Find(cop, "?DestroyCOPScene@@YAXAAUCOPScene@LEGO@@@Z");
		pConvertModel = (ConvertModel_t)Find(cop, "?ConvertModel@@YAIPBDIAAUCOPScene@LEGO@@AAPBDAAI_N44@Z");
		pPrepStartup = (PrepStartup_t)Find(prep, "_LUModelPrep_Startup@0", "LUModelPrep_Startup");
		pPrepConstruct = (PrepConstruct_t)Find(prep, "_LUModelPrep_Construct@0", "LUModelPrep_Construct");
		if (!pSetupCOP || !pCreateCOPScene || !pDestroyCOPScene || !pConvertModel || !pPrepStartup || !pPrepConstruct) return false;

		const std::string copdb = clientDir + "/res/copdb"; // client: <res dir> + "/copdb" (COP opens copdb.zip)
		unsigned r = pSetupCOP(copdb.c_str(), true);
		if (r != 0) { fprintf(stderr, "SetupCOP(%s) failed: %u\n", copdb.c_str(), r); return false; }
		int s = pPrepStartup();
		if (s != 0) { fprintf(stderr, "LUModelPrep_Startup failed: %d\n", s); return false; }
		return true;
	}

	// Returns empty string on success, else an error message.
	std::string Convert(const std::string& inPath, const std::string& nifPath, const std::string& hkxPath) {
		std::string lxfml;
		if (!ReadFileAll(inPath, lxfml) || lxfml.empty()) return "cannot read " + inPath;

		COPScene* scene = pCreateCOPScene();
		if (!scene) return "CreateCOPScene failed";

		const char* hkx = nullptr;
		unsigned hkxLen = 0;
		unsigned r = pConvertModel(lxfml.data(), static_cast<unsigned>(lxfml.size()), *scene, hkx, hkxLen,
			colorVariance, ambientOcclusion, hiddenSurfaceRemoval);
		if (r != 0 || !hkx || hkxLen == 0) {
			pDestroyCOPScene(*scene);
			return "ConvertModel failed: " + std::to_string(r);
		}
		std::string hkxCopy(hkx, hkxLen); // COP-owned buffer; keep our own copy

		void* obj = pPrepConstruct();
		if (!obj) { pDestroyCOPScene(*scene); return "LUModelPrep_Construct failed"; }
		void** vt = *reinterpret_cast<void***>(obj);
		auto release = reinterpret_cast<PrepRelease_t>(vt[0]);
		auto process = reinterpret_cast<PrepProcess_t>(vt[1]);
		auto getNif = reinterpret_cast<PrepGet_t>(vt[2]);
		auto getHkx = reinterpret_cast<PrepGet_t>(vt[3]);

		int pr = process(obj, nullptr, lxfml.data(), static_cast<unsigned>(lxfml.size()),
			hkxCopy.data(), static_cast<unsigned>(hkxCopy.size()), scene);
		pDestroyCOPScene(*scene);
		if (pr != 0) { release(obj, nullptr); return "LUModelPrep Process failed: " + std::to_string(pr); }

		unsigned nifLen = 0, outHkxLen = 0;
		const char* nif = getNif(obj, nullptr, &nifLen);
		if (!nif || nifLen == 0) { release(obj, nullptr); return "no NIF data"; }
		if (!WriteFileAll(nifPath, nif, nifLen)) { release(obj, nullptr); return "cannot write " + nifPath; }
		const char* outHkx = getHkx(obj, nullptr, &outHkxLen);
		if (!outHkx || outHkxLen == 0) { release(obj, nullptr); return "no HKX data"; }
		if (!WriteFileAll(hkxPath, outHkx, outHkxLen)) { release(obj, nullptr); return "cannot write " + hkxPath; }
		release(obj, nullptr);
		return {};
	}

	std::string Absolute(const char* p) {
		char buf[MAX_PATH * 2];
		DWORD n = GetFullPathNameA(p, sizeof(buf), buf, nullptr);
		return (n > 0 && n < sizeof(buf)) ? std::string(buf, n) : std::string(p);
	}

	void ParseFlags(int argc, char** argv, int first) {
		if (argc > first) colorVariance = atoi(argv[first]) != 0;
		if (argc > first + 1) ambientOcclusion = atoi(argv[first + 1]) != 0;
		if (argc > first + 2) hiddenSurfaceRemoval = atoi(argv[first + 2]) != 0;
	}
}

int main(int argc, char** argv) {
	if (argc < 3) {
		fprintf(stderr, "usage: %s <clientDir> <in.lxfml> <out.nif> <out.hkx> [colorVariance=1] [ao=0] [hsr=0]\n"
			"       %s <clientDir> --stdin [colorVariance=1] [ao=0] [hsr=0]\n", argv[0], argv[0]);
		return 1;
	}
	const bool stdinMode = strcmp(argv[2], "--stdin") == 0;
	if (!stdinMode && argc < 5) return 1;

	// Paths are made absolute before Setup() changes the working directory.
	const std::string clientDir = Absolute(argv[1]);
	std::string inPath, nifPath, hkxPath;
	if (!stdinMode) {
		inPath = Absolute(argv[2]); nifPath = Absolute(argv[3]); hkxPath = Absolute(argv[4]);
		ParseFlags(argc, argv, 5);
	} else {
		ParseFlags(argc, argv, 3);
	}

	const auto t0 = std::chrono::steady_clock::now();
	if (!Setup(clientDir)) return 2;
	const auto t1 = std::chrono::steady_clock::now();
	fprintf(stderr, "setup %lld ms\n", (long long)std::chrono::duration_cast<std::chrono::milliseconds>(t1 - t0).count());

	if (!stdinMode) {
		std::string err = Convert(inPath, nifPath, hkxPath);
		const auto t2 = std::chrono::steady_clock::now();
		fprintf(stderr, "convert %lld ms\n", (long long)std::chrono::duration_cast<std::chrono::milliseconds>(t2 - t1).count());
		if (!err.empty()) { fprintf(stderr, "%s\n", err.c_str()); return 3; }
		return 0;
	}

	printf("READY\n");
	fflush(stdout);
	char line[4096];
	while (fgets(line, sizeof(line), stdin)) {
		std::string s(line);
		while (!s.empty() && (s.back() == '\n' || s.back() == '\r')) s.pop_back();
		if (s.empty()) continue;
		if (s == "QUIT") break;
		size_t a = s.find('\t'), b = a == std::string::npos ? a : s.find('\t', a + 1);
		std::string err;
		if (b == std::string::npos) err = "bad request line";
		else err = Convert(s.substr(0, a), s.substr(a + 1, b - a - 1), s.substr(b + 1));
		if (err.empty()) printf("OK\n"); else printf("ERR %s\n", err.c_str());
		fflush(stdout);
	}
	return 0;
}
