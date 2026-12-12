#pragma once
// Minimal S3 (AWS Signature Version 4) helpers for the Master's UGC uploader: SHA-256, HMAC-SHA-256 and the
// Authorization header for one request. Self-contained so the server needs no OpenSSL.

#include <cstdint>
#include <cstring>
#include <map>
#include <string>

namespace S3Upload {

class Sha256 {
public:
	Sha256() { Reset(); }

	void Reset() {
		static const uint32_t init[8] = { 0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a, 0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19 };
		std::memcpy(h, init, sizeof(h));
		len = 0;
		used = 0;
	}

	void Update(const void* data, size_t n) {
		const auto* p = static_cast<const uint8_t*>(data);
		len += static_cast<uint64_t>(n);
		while (n > 0) {
			const size_t take = (64 - used < n) ? 64 - used : n;
			std::memcpy(buf + used, p, take);
			used += take;
			p += take;
			n -= take;
			if (used == 64) {
				Block(buf);
				used = 0;
			}
		}
	}

	// 32 raw bytes.
	std::string Final() {
		const uint64_t bits = len * 8;
		const uint8_t pad = 0x80;
		Update(&pad, 1);
		const uint8_t zero = 0;
		while (used != 56) Update(&zero, 1);
		uint8_t lenBytes[8];
		for (int i = 0; i < 8; ++i) lenBytes[i] = static_cast<uint8_t>(bits >> (56 - 8 * i));
		Update(lenBytes, 8);
		std::string out(32, '\0');
		for (int i = 0; i < 8; ++i) {
			out[4 * i] = static_cast<char>(h[i] >> 24);
			out[4 * i + 1] = static_cast<char>(h[i] >> 16);
			out[4 * i + 2] = static_cast<char>(h[i] >> 8);
			out[4 * i + 3] = static_cast<char>(h[i]);
		}
		Reset();
		return out;
	}

private:
	static uint32_t Rotr(uint32_t x, int n) { return (x >> n) | (x << (32 - n)); }

	void Block(const uint8_t* b) {
		static const uint32_t k[64] = {
			0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5,
			0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
			0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
			0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
			0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
			0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
			0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3,
			0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2 };
		uint32_t w[64];
		for (int i = 0; i < 16; ++i)
			w[i] = (uint32_t(b[4 * i]) << 24) | (uint32_t(b[4 * i + 1]) << 16) | (uint32_t(b[4 * i + 2]) << 8) | uint32_t(b[4 * i + 3]);
		for (int i = 16; i < 64; ++i) {
			const uint32_t s0 = Rotr(w[i - 15], 7) ^ Rotr(w[i - 15], 18) ^ (w[i - 15] >> 3);
			const uint32_t s1 = Rotr(w[i - 2], 17) ^ Rotr(w[i - 2], 19) ^ (w[i - 2] >> 10);
			w[i] = w[i - 16] + s0 + w[i - 7] + s1;
		}
		uint32_t a = h[0], bb = h[1], c = h[2], d = h[3], e = h[4], f = h[5], g = h[6], hh = h[7];
		for (int i = 0; i < 64; ++i) {
			const uint32_t S1 = Rotr(e, 6) ^ Rotr(e, 11) ^ Rotr(e, 25);
			const uint32_t ch = (e & f) ^ (~e & g);
			const uint32_t t1 = hh + S1 + ch + k[i] + w[i];
			const uint32_t S0 = Rotr(a, 2) ^ Rotr(a, 13) ^ Rotr(a, 22);
			const uint32_t maj = (a & bb) ^ (a & c) ^ (bb & c);
			const uint32_t t2 = S0 + maj;
			hh = g; g = f; f = e; e = d + t1; d = c; c = bb; bb = a; a = t1 + t2;
		}
		h[0] += a; h[1] += bb; h[2] += c; h[3] += d; h[4] += e; h[5] += f; h[6] += g; h[7] += hh;
	}

	uint32_t h[8];
	uint8_t buf[64];
	uint64_t len;
	size_t used;
};

inline std::string Sha256Raw(const std::string& data) {
	Sha256 s;
	s.Update(data.data(), data.size());
	return s.Final();
}

inline std::string Hex(const std::string& raw) {
	static const char* digits = "0123456789abcdef";
	std::string out;
	out.reserve(raw.size() * 2);
	for (unsigned char c : raw) {
		out.push_back(digits[c >> 4]);
		out.push_back(digits[c & 15]);
	}
	return out;
}

inline std::string HmacSha256(const std::string& key, const std::string& msg) {
	std::string k = key.size() > 64 ? Sha256Raw(key) : key;
	k.resize(64, '\0');
	std::string ipad(64, '\0'), opad(64, '\0');
	for (int i = 0; i < 64; ++i) {
		ipad[i] = static_cast<char>(k[i] ^ 0x36);
		opad[i] = static_cast<char>(k[i] ^ 0x5c);
	}
	return Sha256Raw(opad + Sha256Raw(ipad + msg));
}

// Authorization header value for one SigV4 request. `headers` holds every header to sign, keys already lower-case
// and including host, x-amz-date and x-amz-content-sha256 (std::map keeps them sorted as SigV4 requires).
// `uri` must already be URI-encoded; `query` is the canonical query string (empty for a plain PUT).
inline std::string AuthorizationV4(const std::string& method, const std::string& uri, const std::string& query,
	const std::map<std::string, std::string>& headers, const std::string& payloadHashHex,
	const std::string& region, const std::string& service, const std::string& accessKey, const std::string& secretKey) {
	const std::string amzDate = headers.at("x-amz-date"); // yyyymmddThhmmssZ
	const std::string day = amzDate.substr(0, 8);

	std::string canonicalHeaders, signedHeaders;
	for (const auto& kv : headers) {
		canonicalHeaders += kv.first + ":" + kv.second + "\n";
		if (!signedHeaders.empty()) signedHeaders += ";";
		signedHeaders += kv.first;
	}

	const std::string canonicalRequest = method + "\n" + uri + "\n" + query + "\n" + canonicalHeaders + "\n" + signedHeaders + "\n" + payloadHashHex;
	const std::string scope = day + "/" + region + "/" + service + "/aws4_request";
	const std::string stringToSign = "AWS4-HMAC-SHA256\n" + amzDate + "\n" + scope + "\n" + Hex(Sha256Raw(canonicalRequest));

	const std::string kDate = HmacSha256("AWS4" + secretKey, day);
	const std::string kRegion = HmacSha256(kDate, region);
	const std::string kService = HmacSha256(kRegion, service);
	const std::string kSigning = HmacSha256(kService, "aws4_request");
	const std::string signature = Hex(HmacSha256(kSigning, stringToSign));

	return "AWS4-HMAC-SHA256 Credential=" + accessKey + "/" + scope + ", SignedHeaders=" + signedHeaders + ", Signature=" + signature;
}

} // namespace S3Upload
