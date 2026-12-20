#include "GeneralUtils.h"

// C++
#include <cstdint>
#include <cassert>
#include <algorithm>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <unistd.h>
#ifdef __APPLE__
#include <sys/random.h>
#endif
#endif

#ifdef _WIN32
// Declared by hand: thirdparty/libbcrypt/include/bcrypt is on the include path, so <bcrypt.h> finds that header and
// not the one of the Windows SDK. Linked from bcrypt.lib, see CMakeLists.txt.
extern "C" __declspec(dllimport) LONG WINAPI BCryptGenRandom(void* hAlgorithm, PUCHAR pbBuffer, ULONG cbBuffer, ULONG dwFlags);
#endif

template <typename T>
inline size_t MinSize(size_t size, const std::basic_string<T>& string) {
    if (size == size_t(-1) || size > string.size()) {
        return string.size();
    } else {
        return size;
    }
}

inline bool IsLeadSurrogate(char16_t c) {
    return (0xD800 <= c) && (c <= 0xDBFF);
}

inline bool IsTrailSurrogate(char16_t c) {
    return (0xDC00 <= c) && (c <= 0xDFFF);
}

inline void PushUTF8CodePoint(std::string& ret, char32_t cp) {
    if (cp <= 0x007F) {
        ret.push_back(cp);
    } else if (cp <= 0x07FF) {
        ret.push_back(0xC0 | (cp >> 6));
        ret.push_back(0x80 | (cp & 0x3F));
    } else if (cp <= 0xFFFF) {
        ret.push_back(0xE0 | (cp >> 12));
        ret.push_back(0x80 | ((cp >> 6) & 0x3F));
        ret.push_back(0x80 | (cp & 0x3F));
    } else if (cp <= 0x10FFFF) {
        ret.push_back(0xF0 | (cp >> 18));
        ret.push_back(0x80 | ((cp >> 12) & 0x3F));
        ret.push_back(0x80 | ((cp >> 6) & 0x3F));
        ret.push_back(0x80 | (cp & 0x3F));
    } else {
        assert(false);
    }
}

//! Converts an std::string (ASCII) to UCS-2 / UTF-16
std::u16string GeneralUtils::ASCIIToUTF16(const std::string& string, size_t size) {
    size_t newSize = MinSize(size, string);
    std::u16string ret;
    ret.reserve(newSize);

    for (size_t i = 0; i < newSize; i++) {
        char c = string[i];
        assert(c > 0 && c <= 127);
        ret.push_back(static_cast<char16_t>(c));
    }

    return ret;
}

//! Converts a (potentially-ill-formed) UTF-16 string to UTF-8
//! See: <http://simonsapin.github.io/wtf-8/#decoding-ill-formed-utf-16>
std::string GeneralUtils::UTF16ToWTF8(const std::u16string& string, size_t size) {
    size_t newSize = MinSize(size, string);
    std::string ret;
    ret.reserve(newSize);

    for (size_t i = 0; i < newSize; i++) {
        char16_t u = string[i];
        if (IsLeadSurrogate(u) && (i + 1) < newSize) {
            char16_t next = string[i + 1];
            if (IsTrailSurrogate(next)) {
                i += 1;
                char32_t cp = 0x10000
                    + ((static_cast<char32_t>(u) - 0xD800) << 10)
                    + (static_cast<char32_t>(next) - 0xDC00);
                PushUTF8CodePoint(ret, cp);
            } else {
                PushUTF8CodePoint(ret, u);
            }
        } else {
            PushUTF8CodePoint(ret, u);
        }
    }

    return ret;
}

bool GeneralUtils::CaseInsensitiveStringCompare(const std::string& a, const std::string& b) {
    return std::equal(a.begin(), a.end (), b.begin(), b.end(),[](char a, char b) { return tolower(a) == tolower(b); });
}

// MARK: Bits

//! Sets a specific bit in a signed 64-bit integer
int64_t GeneralUtils::SetBit(int64_t value, uint32_t index) {
    return value |= 1ULL << index;
}

//! Clears a specific bit in a signed 64-bit integer
int64_t GeneralUtils::ClearBit(int64_t value, uint32_t index) {
    return value &= ~(1ULL << index);
}

//! Checks a specific bit in a signed 64-bit integer
bool GeneralUtils::CheckBit(int64_t value, uint32_t index) {
    return value & (1ULL << index);
}

bool GeneralUtils::ReplaceInString(std::string& str, const std::string& from, const std::string& to) {
    size_t start_pos = str.find(from);
    if(start_pos == std::string::npos)
        return false;
    str.replace(start_pos, from.length(), to);
    return true;
}

std::vector<std::wstring> GeneralUtils::SplitString(std::wstring& str, wchar_t delimiter)
{
    std::vector<std::wstring> vector = std::vector<std::wstring>();
    std::wstring current;

    for (const auto& c : str) {
        if (c == delimiter) {
            vector.push_back(current);
            current = L"";
        } else {
            current += c;
        }
    }

    vector.push_back(current);
    return vector;
}

std::vector<std::u16string> GeneralUtils::SplitString(std::u16string& str, char16_t delimiter)
{
    std::vector<std::u16string> vector = std::vector<std::u16string>();
    std::u16string current;

    for (const auto& c : str) {
        if (c == delimiter) {
            vector.push_back(current);
            current = u"";
        } else {
            current += c;
        }
    }

    vector.push_back(current);
    return vector;
}

std::vector<std::string> GeneralUtils::SplitString(const std::string& str, char delimiter)
{
	std::vector<std::string> vector = std::vector<std::string>();
	std::string current = "";

	for (size_t i = 0; i < str.length(); i++)
	{
		char c = str[i];

		if (c == delimiter)
		{
			vector.push_back(current);
			current = "";
		}
		else
		{
			current += c;
		}
	}

	vector.push_back(current);

	return vector;
}

std::u16string GeneralUtils::ReadWString(RakNet::BitStream *inStream) {
    uint32_t length = 0;
    std::u16string string;

    // The length comes from the client: stop at the end of the packet
    if (!inStream->Read<uint32_t>(length)) return string;
    for (uint32_t i = 0; i < length; i++) {
        uint16_t c = 0;
        if (!inStream->Read(c)) break;
        string.push_back(c);
    }

    return string;
}

bool GeneralUtils::GenerateSecureRandomBytes(uint8_t* out, size_t size) {
#ifdef _WIN32
    constexpr ULONG useSystemPreferredRng = 0x00000002; // BCRYPT_USE_SYSTEM_PREFERRED_RNG
    return BCryptGenRandom(nullptr, out, static_cast<ULONG>(size), useSystemPreferredRng) >= 0;
#else
    // getentropy fills at most 256 bytes per call
    for (size_t offset = 0; offset < size; offset += 256) {
        if (getentropy(out + offset, std::min<size_t>(256, size - offset)) != 0) return false;
    }
    return true;
#endif
}

bool GeneralUtils::TimingSafeEquals(const std::string& left, const std::string& right) {
    // The length of a key isn't secret, only its contents
    if (left.size() != right.size()) return false;

    volatile uint8_t difference = 0;
    for (size_t i = 0; i < left.size(); ++i) {
        difference = difference | static_cast<uint8_t>(left[i] ^ right[i]);
    }

    return difference == 0;
}
