#include "util.h"

#include <mbedtls/aes.h>
#include <mbedtls/base64.h>
#include <mbedtls/gcm.h>
#include <mbedtls/md5.h>
#include <sys/time.h>
#include <zlib.h>

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <optional>
#ifdef __3DS__
#include <3ds.h>
#else
#include <unistd.h>
#endif

namespace zl {
static const unsigned char* bytes(const std::string& s) {
    return (const unsigned char*)s.data();
}

static unsigned char* bytes(std::string& s) {
    return (unsigned char*)&s[0];
}

// ---- Platform ---------------------------------------------------------------

static RandomFn g_random = nullptr;

void setRandom(RandomFn fn) {
    g_random = fn;
}

bool randomBytes(void* out, size_t len) {
    return g_random && g_random(out, len);
}

std::string randomHex(size_t chars) {
    std::string raw((chars + 1) / 2, '\0');
    if (!randomBytes(&raw[0], raw.size())) return "";
    return hex(raw).substr(0, chars);
}

void sleepMs(int ms) {
#ifdef __3DS__
    svcSleepThread(s64(ms) * 1000000);
#else
    usleep(useconds_t(ms) * 1000);
#endif
}

std::string readFile(const std::string& path) {
    std::string content;
    FILE* file = fopen(path.c_str(), "rb");
    if (!file) return content;
    char buf[4096];
    for (size_t n; (n = fread(buf, 1, sizeof buf, file)) > 0;)
        content.append(buf, n);
    fclose(file);
    return content;
}

std::string backupOf(const std::string& path) {
    return path + ".tmp";
}

void replaceFile(const std::string& path, const std::string& content) {
    // Write a new file first: a power loss must not destroy the old content.
    const std::string backup = backupOf(path);
    FILE* file = fopen(backup.c_str(), "wb");
    if (!file) return;
    const bool written = fwrite(content.data(), 1, content.size(), file) == content.size();
    if (fclose(file) || !written) {
        remove(backup.c_str());
        return;
    }
    remove(path.c_str());  // FAT rename does not replace
    rename(backup.c_str(), path.c_str());
}

// ---- Clock ------------------------------------------------------------------

// The network thread sets this while the UI thread reads it.
static std::atomic<int64_t> g_clockErrorMs{0};  // device clock minus UTC
static std::optional<int64_t> g_localOffset;

static int64_t deviceMs() {
    timeval tv{};
    gettimeofday(&tv, nullptr);
    return int64_t(tv.tv_sec) * 1000 + tv.tv_usec / 1000;
}

int64_t nowMs() {
    return deviceMs() - g_clockErrorMs;
}

void calibrateClock(int64_t serverSeconds) {
    if (serverSeconds <= 1600000000) return;
    const int64_t error = deviceMs() - serverSeconds * 1000;
    // The header has a resolution of one second. Ignore smaller changes.
    if (std::abs(error - g_clockErrorMs) > 2000) g_clockErrorMs = error;
}

void setLocalOffsetSeconds(int64_t seconds) {
    g_localOffset = seconds;
}

int64_t localOffsetSeconds() {
    if (g_localOffset) return *g_localOffset;
    // Time zones are multiples of 15 minutes. Round the clock error to the nearest one.
    const int64_t quarter = 15 * 60, error = g_clockErrorMs / 1000;
    return (error + (error >= 0 ? quarter / 2 : -quarter / 2)) / quarter * quarter;
}

// ---- Text and encodings -----------------------------------------------------

bool endsWith(const std::string& s, const std::string& ending) {
    return s.size() >= ending.size() && !s.compare(s.size() - ending.size(), ending.size(), ending);
}

size_t nextCodepoint(const std::string& s, size_t i, unsigned& codepoint) {
    const unsigned char lead = s[i];
    size_t length = 0;
    if (lead < 0x80)
        length = 1;
    else if (lead >> 5 == 0b110)
        length = 2;
    else if (lead >> 4 == 0b1110)
        length = 3;
    else if (lead >> 3 == 0b11110)
        length = 4;

    if (length == 0 || i + length > s.size()) {
        codepoint = 0xfffd;
        return i + 1;
    }
    codepoint = length == 1 ? lead : lead & (0xff >> (length + 1));
    for (size_t k = 1; k < length; k++)
        codepoint = codepoint << 6 | (s[i + k] & 0x3f);
    return i + length;
}

std::string hex(const std::string& in, bool upper) {
    const char* digits = upper ? "0123456789ABCDEF" : "0123456789abcdef";
    std::string out;
    out.reserve(in.size() * 2);
    for (unsigned char c : in) {
        out += digits[c >> 4];
        out += digits[c & 15];
    }
    return out;
}

std::string base64(const std::string& in) {
    size_t n = 0;
    std::string out((in.size() + 2) / 3 * 4 + 1, '\0');
    if (mbedtls_base64_encode(bytes(out), out.size(), &n, bytes(in), in.size())) return "";
    out.resize(n);
    return out;
}

bool unbase64(const std::string& raw, std::string& out) {
    std::string in;
    in.reserve(raw.size() + 3);
    for (char c : raw) {
        if (c == '\r' || c == '\n' || c == ' ') continue;
        if (c == '-') c = '+';  // the URL-safe alphabet
        if (c == '_') c = '/';
        in += c;
    }
    while (in.size() % 4)
        in += '=';
    out.assign(in.size() / 4 * 3 + 1, '\0');
    size_t n = 0;
    const bool ok = !mbedtls_base64_decode(bytes(out), out.size(), &n, bytes(in), in.size());
    out.resize(ok ? n : 0);
    return ok;
}

std::string urlEncode(const std::string& in) {
    std::string out;
    out.reserve(in.size() + in.size() / 4);
    for (char c : in) {
        const bool safe = (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') ||
                          (c >= 'A' && c <= 'Z') || c == '-' || c == '_' || c == '.' || c == '*';
        if (safe)
            out += c;
        else
            out += '%' + hex(std::string(1, c), true);
    }
    return out;
}

static int hexValue(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

std::string urlDecode(const std::string& in) {
    std::string out;
    out.reserve(in.size());
    for (size_t i = 0; i < in.size(); i++) {
        const bool escape = in[i] == '%' && i + 2 < in.size() && hexValue(in[i + 1]) >= 0 &&
                            hexValue(in[i + 2]) >= 0;
        if (escape) {
            out += char(hexValue(in[i + 1]) * 16 + hexValue(in[i + 2]));
            i += 2;
        } else {
            out += in[i];
        }
    }
    return out;
}

std::string formEncode(const Params& params) {
    std::string out;
    for (auto& [name, value] : params) {
        if (!out.empty()) out += '&';
        out += urlEncode(name) + '=' + urlEncode(value);
    }
    return out;
}

std::string withQuery(const std::string& url, const Params& params) {
    if (params.empty()) return url;
    const char* separator = "&";
    if (url.find('?') == std::string::npos)
        separator = "?";
    else if (url.back() == '?' || url.back() == '&')
        separator = "";
    return url + separator + formEncode(params);
}

// ---- Hashes, ciphers and compression ----------------------------------------

std::string md5(const std::string& in) {
    std::string out(16, '\0');
    mbedtls_md5_ret(bytes(in), in.size(), bytes(out));
    return out;
}

std::string md5hex(const std::string& in) {
    return hex(md5(in));
}

static bool validKey(const std::string& key) {
    return key.size() == 16 || key.size() == 24 || key.size() == 32;
}

bool aesEncrypt(const std::string& key, const std::string& in, std::string& out) {
    if (!validKey(key)) return false;
    const size_t pad = 16 - in.size() % 16;
    out = in + std::string(pad, char(pad));
    unsigned char iv[16] = {};
    mbedtls_aes_context aes;
    mbedtls_aes_init(&aes);
    const bool ok =
        !mbedtls_aes_setkey_enc(&aes, bytes(key), key.size() * 8) &&
        !mbedtls_aes_crypt_cbc(&aes, MBEDTLS_AES_ENCRYPT, out.size(), iv, bytes(out), bytes(out));
    mbedtls_aes_free(&aes);
    return ok;
}

bool aesDecrypt(const std::string& key, const std::string& in, std::string& out) {
    if (!validKey(key) || in.empty() || in.size() % 16) return false;
    out.assign(in.size(), '\0');
    unsigned char iv[16] = {};
    mbedtls_aes_context aes;
    mbedtls_aes_init(&aes);
    const bool ok =
        !mbedtls_aes_setkey_dec(&aes, bytes(key), key.size() * 8) &&
        !mbedtls_aes_crypt_cbc(&aes, MBEDTLS_AES_DECRYPT, in.size(), iv, bytes(in), bytes(out));
    mbedtls_aes_free(&aes);
    if (!ok) return false;

    const char last = out.back();
    const size_t pad = (unsigned char)last;
    if (pad == 0 || pad > 16) return false;
    if (out.compare(out.size() - pad, pad, std::string(pad, last))) return false;
    out.resize(out.size() - pad);
    return true;
}

bool gcmDecrypt(const std::string& key, const std::string& iv, const std::string& aad,
                const std::string& cipherAndTag, std::string& out) {
    constexpr size_t kTag = 16;
    if (!validKey(key) || cipherAndTag.size() < kTag) return false;
    const size_t n = cipherAndTag.size() - kTag;
    out.assign(n + 1, '\0');  // never pass a null output pointer
    mbedtls_gcm_context gcm;
    mbedtls_gcm_init(&gcm);
    const bool ok =
        !mbedtls_gcm_setkey(&gcm, MBEDTLS_CIPHER_ID_AES, bytes(key), key.size() * 8) &&
        !mbedtls_gcm_auth_decrypt(&gcm, n, bytes(iv), iv.size(), bytes(aad), aad.size(),
                                  bytes(cipherAndTag) + n, kTag, bytes(cipherAndTag), bytes(out));
    mbedtls_gcm_free(&gcm);
    out.resize(ok ? n : 0);
    return ok;
}

bool inflateAny(const std::string& in, std::string& out) {
    constexpr size_t kLimit = 32u << 20;
    constexpr int kZlibOrGzip = 15 + 32;
    out.clear();
    z_stream z{};
    if (inflateInit2(&z, kZlibOrGzip) != Z_OK) return false;
    z.next_in = (Bytef*)in.data();
    z.avail_in = in.size();
    std::vector<char> buf(16384);
    int status = Z_OK;
    while (status == Z_OK) {
        z.next_out = (Bytef*)buf.data();
        z.avail_out = buf.size();
        status = inflate(&z, Z_NO_FLUSH);
        out.append(buf.data(), buf.size() - z.avail_out);
        const bool cutOff = status == Z_OK && z.avail_in == 0 && z.avail_out != 0;
        if (cutOff || out.size() > kLimit) break;
    }
    inflateEnd(&z);
    if (status == Z_STREAM_END) return true;
    out.clear();
    return false;
}

// ---- Zalo keys --------------------------------------------------------------

std::string signKey(const std::string& type, Params params) {
    std::sort(params.begin(), params.end(), [](auto& a, auto& b) { return a.first < b.first; });
    std::string text = "zsecure" + type;
    for (auto& param : params)
        text += param.second;
    return md5hex(text);
}

std::string uuidFor(const std::string& userAgent) {
    std::string raw(16, '\0');
    if (!randomBytes(&raw[0], raw.size())) return "";
    raw[6] = char((raw[6] & 0x0f) | 0x40);  // version 4
    raw[8] = char((raw[8] & 0x3f) | 0x80);  // RFC 4122 variant
    const std::string h = hex(raw);
    return h.substr(0, 8) + "-" + h.substr(8, 4) + "-" + h.substr(12, 4) + "-" + h.substr(16, 4) +
           "-" + h.substr(20) + "-" + md5hex(userAgent);
}

ParamsEncryptor::ParamsEncryptor(int type, const std::string& imei, int64_t firstLaunch,
                                 std::string ext) {
    std::string cipher;
    aesEncrypt("3FC4F0D2AB50057BCE0D90D9187A22B1",
               std::to_string(type) + "," + imei + "," + std::to_string(firstLaunch), cipher);
    zcid = hex(cipher, true);
    if (ext.empty()) {
        unsigned char r = 0;
        randomBytes(&r, 1);
        ext = randomHex(6 + r % 7);
    }
    zcidExt = ext;

    // The key mixes characters from the hash of zcidExt and from both halves of zcid.
    const std::string hash = hex(md5(zcidExt), true);
    std::string hashEven, even, odd;
    for (size_t i = 0; i < hash.size(); i += 2)
        hashEven += hash[i];
    for (size_t i = 0; i < zcid.size(); i++)
        (i % 2 ? odd : even) += zcid[i];
    std::reverse(odd.begin(), odd.end());
    key = hashEven.substr(0, 8) + even.substr(0, 12) + odd.substr(0, 12);
}
}  // namespace zl
