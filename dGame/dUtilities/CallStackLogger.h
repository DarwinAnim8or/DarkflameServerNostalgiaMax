#pragma once

namespace CallStackLogger {
	// Logs the calling functions (Windows builds with a PDB) under the given logger tag.
	void Log(const char* tag);
}
