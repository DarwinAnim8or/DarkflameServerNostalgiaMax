#include "CallStackLogger.h"

#include "Game.h"
#include "dLogger.h"

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <Windows.h>
#include <DbgHelp.h>
#pragma comment(lib, "dbghelp.lib")
#endif

// Diagnostic: log the calling functions (resolved from the PDB) under the given tag.
void CallStackLogger::Log(const char* tag) {
#ifdef _WIN32
	static const bool symInit = SymInitialize(GetCurrentProcess(), nullptr, TRUE) == TRUE;
	if (!symInit) return;

	void* frames[14];
	const auto frameCount = CaptureStackBackTrace(1, 14, frames, nullptr);

	char symbolBuffer[sizeof(SYMBOL_INFO) + 256] = {};
	auto* symbol = reinterpret_cast<SYMBOL_INFO*>(symbolBuffer);
	symbol->SizeOfStruct = sizeof(SYMBOL_INFO);
	symbol->MaxNameLen = 255;

	for (USHORT i = 0; i < frameCount; ++i) {
		DWORD64 displacement = 0;
		if (SymFromAddr(GetCurrentProcess(), reinterpret_cast<DWORD64>(frames[i]), &displacement, symbol)) {
			Game::logger->Log(tag, "    %s\n", symbol->Name);
		}
	}
#endif
}
