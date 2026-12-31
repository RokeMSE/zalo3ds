// Encoding, hashing and AES helpers. Mirrors zca-js utils.ts.
#pragma once
#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace zl {
using Params = std::vector<std::pair<std::string, std::string>>;

// Platform hook. Must fill the buffer with cryptographic random bytes.
using RandomFn = bool (*)(void* out, size_t len);
void setRandom(RandomFn fn);
bool randomBytes(void* out, size_t len);
std::string randomHex(size_t chars);

void sleepMs(int ms);

// Milliseconds since the epoch, in UTC. The 3DS clock holds local time, so the
// HTTP layer calibrates this from the server's Date header.
int64_t nowMs();
void calibrateClock(int64_t serverSeconds);
int64_t localOffsetSeconds();  // device local time minus UTC
void setLocalOffsetSeconds(int64_t seconds);

std::string readFile(const std::string& path);  // "" if the file is missing
void replaceFile(const std::string& path, const std::string& content);
std::string backupOf(const std::string& path);  // has the content if a replacement was cut short
bool endsWith(const std::string& s, const std::string& ending);
// Decodes the UTF-8 character at s[i] and returns the index after it. A bad or
// cut-off sequence gives U+FFFD and advances by one byte.
size_t nextCodepoint(const std::string& s, size_t i, unsigned& codepoint);

std::string hex(const std::string& in, bool upper = false);
std::string base64(const std::string& in);
bool unbase64(const std::string& in, std::string& out);
std::string urlEncode(const std::string& in);
std::string urlDecode(const std::string& in);  // decodeURIComponent: '+' stays '+'
std::string formEncode(const Params& params);
std::string withQuery(const std::string& url, const Params& params);

std::string md5(const std::string& in);
std::string md5hex(const std::string& in);
// CBC, zero IV, PKCS7. Key length selects AES-128, 192 or 256.
bool aesEncrypt(const std::string& key, const std::string& in, std::string& out);
bool aesDecrypt(const std::string& key, const std::string& in, std::string& out);
bool gcmDecrypt(const std::string& key, const std::string& iv, const std::string& aad,
                const std::string& cipherAndTag, std::string& out);
bool inflateAny(const std::string& in, std::string& out);  // zlib or gzip

std::string signKey(const std::string& type, Params params);
std::string uuidFor(const std::string& userAgent);  // Zalo's "imei"

// The one-off key that protects getLoginInfo.
struct ParamsEncryptor {
    std::string zcid, zcidExt, key;
    ParamsEncryptor(int type, const std::string& imei, int64_t firstLaunch, std::string ext = "");
};
}  // namespace zl
