#include "dLogger.h"

#include <cstdio>

dLogger::dLogger(const std::string& outpath, bool logToConsole, bool logDebugStatements) {
	m_logToConsole = logToConsole;
	m_logDebugStatements = logDebugStatements;
	m_outpath = outpath;

#ifdef _WIN32
	mFile = std::ofstream(m_outpath);
	if (!mFile) { printf("Couldn't open %s for writing!\n", outpath.c_str()); }
#else
	fp = fopen(outpath.c_str(), "wt");
    if (fp == NULL) { printf("Couldn't open %s for writing!\n", outpath.c_str()); }
#endif
}

dLogger::~dLogger() {
#ifdef _WIN32
	mFile.close();
#else
	if (fp != nullptr) {
		fclose(fp);
		fp = nullptr;
	}
#endif
}

// Formats into a stack buffer, falling back to the heap for long messages (e.g. leaderboard dumps).
// A fixed vsprintf buffer overflowed on those and aborted the process (glibc fortify, signal 6).
static std::string FormatLogMessage(const char* format, va_list args) {
	char stackBuffer[2048];
	va_list argsCopy;
	va_copy(argsCopy, args);
	const int length = vsnprintf(stackBuffer, sizeof(stackBuffer), format, argsCopy);
	va_end(argsCopy);

	if (length < 0) return std::string("[dLogger] Failed to format log message\n");
	if (static_cast<size_t>(length) < sizeof(stackBuffer)) return std::string(stackBuffer, length);

	std::string message(static_cast<size_t>(length) + 1, '\0');
	vsnprintf(&message[0], message.size(), format, args);
	message.resize(length);
	return message;
}

void dLogger::vLog(const char* format, va_list args) {
#ifdef _WIN32
	time_t t = time(NULL);
	struct tm time;
	localtime_s(&time, &t);
	char timeStr[70];
	strftime(timeStr, sizeof(timeStr), "%d-%m-%y %H:%M:%S", &time);
	const std::string messageStr = FormatLogMessage(format, args);
	const char* message = messageStr.c_str();

	if (m_logToConsole) std::cout << "[" << timeStr << "] " << message;
	mFile << "[" << timeStr << "] " << message;
#else
	time_t t = time(NULL);
    struct tm * time = localtime(&t);
    char timeStr[70];
    strftime(timeStr, sizeof(timeStr), "%d-%m-%y %H:%M:%S", time);
	const std::string messageStr = FormatLogMessage(format, args);
	const char* message = messageStr.c_str();

    if (m_logToConsole) {
		fputs("[", stdout);
		fputs(timeStr, stdout);
		fputs("] ", stdout);
		fputs(message, stdout);
    }
    
    if (fp != nullptr) {
		fputs("[", fp);
		fputs(timeStr, fp);
		fputs("] ", fp);
		fputs(message, fp);
    } else {
    	printf("Logger not initialized!\n");
    }
#endif
}

void dLogger::LogBasic(const char * format, ...) {
	va_list args;
	va_start(args, format);
	vLog(format, args);
	va_end(args);
}

void dLogger::LogBasic(const std::string & message) {
	LogBasic("%s", message.c_str()); // never as the format: messages can hold player text
}

void dLogger::Log(const char * className, const char * format, ...) {
	va_list args;
	std::string log = "[" + std::string(className) + "] " + std::string(format);
	va_start(args, format);
	vLog(log.c_str(), args);
	va_end(args);
}

void dLogger::Log(const std::string & className, const std::string & message) {
	Log(className.c_str(), "%s", message.c_str());
}

void dLogger::LogDebug(const char * className, const char * format, ...) {
	if (!m_logDebugStatements) return;
	va_list args;
	std::string log = "[" + std::string(className) + "] " + std::string(format);
	va_start(args, format);
	vLog(log.c_str(), args);
	va_end(args);
}

void dLogger::LogDebug(const std::string & className, const std::string & message) {
	LogDebug(className.c_str(), "%s", message.c_str());
}

void dLogger::Flush() {
#ifdef _WIN32
	mFile.flush();
#else
	if (fp != nullptr) {
		std::fflush(fp);
	}
#endif
}
