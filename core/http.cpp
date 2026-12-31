#include "http.h"

#include <mbedtls/sha1.h>
#include <strings.h>
#include <sys/select.h>

#include <cstring>

namespace zl {
constexpr size_t kMaxMessage = 24u << 20;  // of the WebSocket

namespace {
// ---- Text helpers -----------------------------------------------------------

std::string trim(const std::string& s) {
    const size_t first = s.find_first_not_of(" \r\n\t");
    if (first == std::string::npos) return "";
    return s.substr(first, s.find_last_not_of(" \r\n\t") - first + 1);
}

std::vector<std::string> split(const std::string& s, char separator) {
    std::vector<std::string> parts;
    size_t start = 0;
    for (size_t end; (end = s.find(separator, start)) != std::string::npos; start = end + 1)
        parts.push_back(s.substr(start, end - start));
    parts.push_back(s.substr(start));
    return parts;
}

std::string hostOf(const std::string& url) {
    size_t start = url.find("://");
    start = start == std::string::npos ? 0 : start + 3;
    return url.substr(start, url.find_first_of(":/?", start) - start);
}

bool inDomain(const std::string& host, const std::string& domain) {
    return host == domain || endsWith(host, "." + domain);
}

std::string withoutLeadingDot(const std::string& domain) {
    return !domain.empty() && domain[0] == '.' ? domain.substr(1) : domain;
}

// Reads a "Name: value" line. False if the line has another name.
bool headerValue(const std::string& line, const std::string& name, std::string& value) {
    const std::string start = name + ":";
    if (strncasecmp(line.c_str(), start.c_str(), start.size())) return false;
    value = trim(line.substr(start.size()));
    return true;
}

// ---- curl callbacks ---------------------------------------------------------

struct Transfer {
    const Request& request;
    Response& response;
    CURL* curl;
    bool stopped = false, tooLarge = false;
    std::vector<std::string> siblingCookies;
};

size_t onBody(char* data, size_t size, size_t count, void* user) {
    auto& t = *(Transfer*)user;
    const size_t len = size * count;
    if (t.request.sink) {
        t.stopped = !t.request.sink(data, len);
        return t.stopped ? 0 : len;
    }
    t.tooLarge = t.response.body.size() + len > t.request.maxBody;
    if (t.tooLarge) return 0;
    t.response.body.append(data, len);
    return len;
}

// Zalo's login host also sets cookies for sibling hosts (Domain=chat.zalo.me).
// zca-js keeps these, curl rejects them, so add them by hand.
void keepSiblingCookie(Transfer& t, const std::string& cookie) {
    std::string lower = cookie;
    for (char& c : lower)
        c = char(tolower((unsigned char)c));
    size_t start = lower.find("domain=");
    if (start == std::string::npos) return;
    start += strlen("domain=");
    const std::string domain =
        withoutLeadingDot(trim(lower.substr(start, lower.find(';', start) - start)));

    char* url = nullptr;
    curl_easy_getinfo(t.curl, CURLINFO_EFFECTIVE_URL, &url);
    const std::string host = hostOf(url ? url : t.request.url);
    if (inDomain(host, "zalo.me") && !inDomain(host, domain) && endsWith(domain, ".zalo.me"))
        t.siblingCookies.push_back("Set-Cookie: " + cookie);
}

size_t onHeader(char* data, size_t size, size_t count, void* user) {
    const auto& t = *(Transfer*)user;
    const std::string line(data, size * count);
    std::string value;
    if (headerValue(line, "date", value)) {
        // Other servers can send an old copy, with an old date.
        if (!inDomain(hostOf(t.request.url), "zalo.me")) return size * count;
        const time_t date = curl_getdate(value.c_str(), nullptr);
        if (date > 0) calibrateClock(date);
    } else if (headerValue(line, "set-cookie", value)) {
        keepSiblingCookie(*(Transfer*)user, value);
    }
    return size * count;
}

int onProgress(void* http, curl_off_t, curl_off_t, curl_off_t, curl_off_t) {
    return ((Http*)http)->cancel ? 1 : 0;
}
}  // namespace

// ---- HTTP -------------------------------------------------------------------

Http::Http(NetConfig cfg) : cfg_(std::move(cfg)), curl_(curl_easy_init()) {
    for (auto& s : cfg_.connectTo)
        connectTo_ = curl_slist_append(connectTo_, s.c_str());
}

Http::~Http() {
    curl_easy_cleanup(curl_);
    curl_slist_free_all(connectTo_);
}

void Http::prepare(CURL* curl) {
    if (!cfg_.caFile.empty()) curl_easy_setopt(curl, CURLOPT_CAINFO, cfg_.caFile.c_str());
    curl_easy_setopt(curl, CURLOPT_SSL_VERIFYPEER, 1L);
    curl_easy_setopt(curl, CURLOPT_SSL_VERIFYHOST, 2L);
    curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
    curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 20L);
    curl_easy_setopt(curl, CURLOPT_HTTP_VERSION, CURL_HTTP_VERSION_1_1);
    curl_easy_setopt(curl, CURLOPT_USERAGENT, cfg_.userAgent.c_str());
    curl_easy_setopt(curl, CURLOPT_NOPROGRESS, 0L);
    curl_easy_setopt(curl, CURLOPT_XFERINFOFUNCTION, onProgress);
    curl_easy_setopt(curl, CURLOPT_XFERINFODATA, this);
    if (connectTo_) {
        curl_easy_setopt(curl, CURLOPT_CONNECT_TO, connectTo_);
        curl_easy_setopt(curl, CURLOPT_PROXY, "");
    }
}

Response Http::send(const Request& request) {
    Response response;
    Transfer transfer{request, response, curl_, false, false, {}};

    curl_easy_reset(curl_);                           // keeps cookies and open connections
    curl_easy_setopt(curl_, CURLOPT_COOKIEFILE, "");  // a reset turns the engine off
    prepare(curl_);
    curl_easy_setopt(curl_, CURLOPT_URL, request.url.c_str());
    curl_easy_setopt(curl_, CURLOPT_TIMEOUT, request.timeoutSeconds);
    curl_easy_setopt(curl_, CURLOPT_ACCEPT_ENCODING, "");
    curl_easy_setopt(curl_, CURLOPT_FOLLOWLOCATION, 1L);
    curl_easy_setopt(curl_, CURLOPT_MAXREDIRS, 10L);
#if LIBCURL_VERSION_NUM >= 0x075500
    curl_easy_setopt(curl_, CURLOPT_REDIR_PROTOCOLS_STR, "https");
#else
    curl_easy_setopt(curl_, CURLOPT_REDIR_PROTOCOLS, (long)CURLPROTO_HTTPS);
#endif
    curl_easy_setopt(curl_, CURLOPT_WRITEFUNCTION, onBody);
    curl_easy_setopt(curl_, CURLOPT_WRITEDATA, &transfer);
    curl_easy_setopt(curl_, CURLOPT_HEADERFUNCTION, onHeader);
    curl_easy_setopt(curl_, CURLOPT_HEADERDATA, &transfer);

    curl_easy_setopt(curl_, CURLOPT_REFERER, request.referer.c_str());
    curl_slist* headers = nullptr;
    headers = curl_slist_append(headers, ("Accept: " + request.accept).c_str());
    headers = curl_slist_append(headers, "Accept-Language: vi-VN,vi;q=0.9,en-US;q=0.6,en;q=0.5");
    if (!request.origin.empty())
        headers = curl_slist_append(headers, ("Origin: " + request.origin).c_str());
    headers = curl_slist_append(headers, "Expect:");
    curl_easy_setopt(curl_, CURLOPT_HTTPHEADER, headers);

    std::string body;
    if (request.form) {
        body = formEncode(*request.form);
        curl_easy_setopt(curl_, CURLOPT_POST, 1L);
        curl_easy_setopt(curl_, CURLOPT_POSTFIELDSIZE, (long)body.size());
        curl_easy_setopt(curl_, CURLOPT_POSTFIELDS, body.c_str());
    }

    const CURLcode rc = curl_easy_perform(curl_);
    curl_easy_getinfo(curl_, CURLINFO_RESPONSE_CODE, &response.status);
    if (transfer.tooLarge)
        response.error = "response too large";
    else if (rc == CURLE_ABORTED_BY_CALLBACK)
        response.error = "cancelled";
    else if (rc != CURLE_OK && !transfer.stopped)
        response.error = curl_easy_strerror(rc);

    for (auto& cookie : transfer.siblingCookies)
        curl_easy_setopt(curl_, CURLOPT_COOKIELIST, cookie.c_str());
    curl_easy_setopt(curl_, CURLOPT_HTTPHEADER, nullptr);
    curl_slist_free_all(headers);
    return response;
}

std::vector<std::string> Http::exportCookies() {
    std::vector<std::string> lines;
    curl_slist* list = nullptr;
    curl_easy_getinfo(curl_, CURLINFO_COOKIELIST, &list);
    for (auto* i = list; i; i = i->next)
        lines.push_back(i->data);
    curl_slist_free_all(list);
    return lines;
}

void Http::importCookies(const std::vector<std::string>& lines) {
    for (auto& line : lines)
        curl_easy_setopt(curl_, CURLOPT_COOKIELIST, line.c_str());
}

void Http::clearCookies() {
    curl_easy_setopt(curl_, CURLOPT_COOKIELIST, "ALL");
}

std::string Http::cookieHeader(const std::string& host) {
    enum Field { Domain, Subdomains, Path, Secure, Expires, Name, Value, FieldCount };

    const std::string httpOnly = "#HttpOnly_";
    std::string header;
    for (std::string line : exportCookies()) {
        if (!line.compare(0, httpOnly.size(), httpOnly)) line.erase(0, httpOnly.size());
        const auto field = split(line, '\t');
        if (field.size() < FieldCount || field[Path] != "/") continue;
        const std::string domain = withoutLeadingDot(field[Domain]);
        const bool matches = field[Subdomains] == "TRUE" ? inDomain(host, domain) : host == domain;
        if (!matches) continue;
        if (!header.empty()) header += "; ";
        header += field[Name] + "=" + field[Value];
    }
    return header;
}

// ---- WebSocket (RFC 6455), without extensions -------------------------------

enum Opcode { Continuation = 0, Binary = 2, CloseFrame = 8, Ping = 9, Pong = 10 };

struct WebSocket::FrameHeader {
    bool last, reserved, masked;
    int opcode;
    size_t size;      // of the header itself
    uint64_t length;  // of the payload
};

static void waitSocket(CURL* curl, bool write, int ms) {
    curl_socket_t s = CURL_SOCKET_BAD;
    curl_easy_getinfo(curl, CURLINFO_ACTIVESOCKET, &s);
    if (s == CURL_SOCKET_BAD || s >= FD_SETSIZE) {
        sleepMs(ms);
        return;
    }
    fd_set set;
    FD_ZERO(&set);
    FD_SET(s, &set);
    timeval timeout{ms / 1000, (ms % 1000) * 1000};
    select(int(s) + 1, write ? nullptr : &set, write ? &set : nullptr, nullptr, &timeout);
}

static std::string acceptKeyFor(const std::string& key) {
    const std::string seed = key + "258EAFA5-E914-47DA-95CA-C5AB0DC85B11";
    std::string hash(20, '\0');
    mbedtls_sha1_ret((const unsigned char*)seed.data(), seed.size(), (unsigned char*)&hash[0]);
    return base64(hash);
}

void WebSocket::drop() {
    if (curl_) curl_easy_cleanup(curl_);
    curl_ = nullptr;
    open_ = false;
    in_.clear();
    message_.clear();
    fragmented_ = false;
}

bool WebSocket::open(Http& http, const std::string& wssUrl, const std::string& origin,
                     std::string& err) {
    drop();
    closeCode_ = kLost;
    const auto fail = [&](const std::string& why) {
        err = why;
        drop();
        return false;
    };

    const std::string scheme = "wss://";
    if (wssUrl.compare(0, scheme.size(), scheme)) return fail("not a wss address");
    const std::string address = wssUrl.substr(scheme.size());
    const size_t pathStart = address.find_first_of("/?");
    const std::string authority = address.substr(0, pathStart);
    std::string path = pathStart == std::string::npos ? "/" : address.substr(pathStart);
    if (path[0] == '?') path = "/" + path;

    curl_ = curl_easy_init();
    http.prepare(curl_);
    curl_easy_setopt(curl_, CURLOPT_URL, ("https://" + authority + "/").c_str());
    curl_easy_setopt(curl_, CURLOPT_CONNECT_ONLY, 1L);
    const CURLcode rc = curl_easy_perform(curl_);
    if (rc != CURLE_OK) return fail(curl_easy_strerror(rc));

    std::string nonce(16, '\0');
    if (!randomBytes(&nonce[0], nonce.size())) return fail("no random source");
    const std::string key = base64(nonce);
    const std::string request =
        "GET " + path + " HTTP/1.1\r\n" + "Host: " + authority + "\r\n" + "Upgrade: websocket\r\n" +
        "Connection: Upgrade\r\n" + "Sec-WebSocket-Version: 13\r\n" + "Sec-WebSocket-Key: " + key +
        "\r\n" + "Origin: " + origin + "\r\n" + "User-Agent: " + http.config().userAgent + "\r\n" +
        "Cache-Control: no-cache\r\n" + "Pragma: no-cache\r\n" +
        "Cookie: " + http.cookieHeader(hostOf(origin)) + "\r\n\r\n";
    if (!sendAll(request)) return fail("handshake send failed");

    std::string head;
    if (!readHandshake(http, head)) return fail("no handshake reply");
    const std::string statusLine = head.substr(0, head.find("\r\n"));
    const size_t status = head.find(" 101");
    if (status == std::string::npos || status > strlen("HTTP/1.1") + 4)
        return fail("handshake refused: " + statusLine);
    std::string accept;
    for (auto& line : split(head, '\n'))
        headerValue(line, "sec-websocket-accept", accept);
    if (accept != acceptKeyFor(key)) return fail("bad handshake key");
    open_ = true;
    return true;
}

// Reads the headers of the reply. What follows them stays in in_.
bool WebSocket::readHandshake(const Http& http, std::string& head) {
    constexpr int kPolls = 150;
    constexpr size_t kMaxHead = 32768;
    for (int i = 0; i < kPolls && !http.cancel; i++) {
        char buf[2048];
        size_t n = 0;
        const CURLcode rc = curl_easy_recv(curl_, buf, sizeof buf, &n);
        if (rc == CURLE_AGAIN) {
            waitSocket(curl_, false, 100);
            continue;
        }
        if (rc != CURLE_OK || n == 0) return false;
        head.append(buf, n);
        const size_t end = head.find("\r\n\r\n");
        if (end != std::string::npos) {
            in_ = head.substr(end + 4);
            head.resize(end + 2);
            return true;
        }
        if (head.size() > kMaxHead) return false;
    }
    return false;
}

bool WebSocket::sendAll(const std::string& bytes) {
    size_t sent = 0;
    for (int tries = 0; sent < bytes.size();) {
        size_t n = 0;
        const CURLcode rc = curl_easy_send(curl_, bytes.data() + sent, bytes.size() - sent, &n);
        sent += n;
        if (rc == CURLE_AGAIN) {
            if (++tries > 100) return false;
            waitSocket(curl_, true, 100);
        } else if (rc != CURLE_OK) {
            return false;
        }
    }
    return true;
}

bool WebSocket::sendFrame(int opcode, const std::string& payload) {
    if (!open_) return false;
    constexpr int kLast = 0x80, kMasked = 0x80;
    const size_t size = payload.size();
    std::string frame;
    frame += char(kLast | opcode);
    int lengthBytes = 0;
    if (size < 126) {
        frame += char(kMasked | size);
    } else if (size < 65536) {
        frame += char(kMasked | 126);
        lengthBytes = 2;
    } else {
        frame += char(kMasked | 127);
        lengthBytes = 8;
    }
    for (int i = lengthBytes - 1; i >= 0; i--)
        frame += char(uint64_t(size) >> (8 * i));

    char mask[4];
    if (!randomBytes(mask, sizeof mask)) return false;
    frame.append(mask, sizeof mask);
    for (size_t i = 0; i < size; i++)
        frame += char(payload[i] ^ mask[i % 4]);
    if (sendAll(frame)) return true;
    drop();
    return false;
}

bool WebSocket::sendBinary(const std::string& data) {
    return sendFrame(Binary, data);
}

void WebSocket::wait(int ms) {
    if (open_) waitSocket(curl_, false, ms);
}

void WebSocket::close(int code) {
    sendFrame(CloseFrame, {char(code >> 8), char(code)});
    closeCode_ = code;
    drop();
}

// Moves what has arrived into in_. False if the connection has ended.
bool WebSocket::receive() {
    std::vector<char> buf(16384);
    for (int i = 0; i < 64 && open_; i++) {
        size_t n = 0;
        const CURLcode rc = curl_easy_recv(curl_, buf.data(), buf.size(), &n);
        if (rc == CURLE_AGAIN) return true;
        if (rc != CURLE_OK || n == 0) return false;
        in_.append(buf.data(), n);
    }
    return true;
}

// False if the header has not arrived in full.
bool WebSocket::parseHeader(const std::string& in, size_t pos, FrameHeader& header) {
    const auto* b = (const unsigned char*)in.data() + pos;
    const size_t have = in.size() - pos;
    if (have < 2) return false;
    header.last = b[0] & 0x80;
    header.reserved = b[0] & 0x70;
    header.opcode = b[0] & 0x0f;
    header.masked = b[1] & 0x80;
    header.length = b[1] & 0x7f;
    header.size = 2;
    if (header.length < 126) return true;

    // 126 and 127 mean that the real length follows, in 2 or 8 bytes.
    header.size += header.length == 126 ? 2 : 8;
    if (have < header.size) return false;
    header.length = 0;
    for (size_t i = 2; i < header.size; i++)
        header.length = header.length << 8 | b[i];
    return true;
}

void WebSocket::poll(const OnMessage& onMessage) {
    const bool ended = !receive();
    size_t pos = 0;
    FrameHeader header;
    while (open_ && parseHeader(in_, pos, header)) {
        // A server must not mask, and must not set reserved bits without an extension.
        if (header.reserved || header.masked || header.length > kMaxMessage) {
            close(kProtocolError);
            return;
        }
        const size_t start = pos + header.size, end = start + size_t(header.length);
        if (in_.size() < end) break;
        const std::string payload = in_.substr(start, end - start);
        pos = end;
        if (!handleFrame(header, payload, onMessage)) return;
    }
    if (!open_) return;
    in_.erase(0, pos);
    if (ended) drop();
}

// False if the socket is closed after this frame.
bool WebSocket::handleFrame(const FrameHeader& header, const std::string& payload,
                            const OnMessage& onMessage) {
    if (header.opcode == CloseFrame) {
        sendFrame(CloseFrame, payload.substr(0, 2));
        drop();
        closeCode_ = kNoCode;
        if (payload.size() >= 2)
            closeCode_ = (unsigned char)payload[0] << 8 | (unsigned char)payload[1];
        return false;
    }
    if (header.opcode == Ping) sendFrame(Pong, payload);
    if (header.opcode > Binary) return true;

    // Data. A message can have several frames: all but the first are continuations.
    if ((header.opcode == Continuation) != fragmented_) {
        close(kProtocolError);
        return false;
    }
    message_ += payload;
    if (message_.size() > kMaxMessage) {
        close(kTooBig);
        return false;
    }
    fragmented_ = !header.last;
    if (header.last) {
        std::string message;
        message.swap(message_);
        onMessage(message);
    }
    return true;
}
}  // namespace zl
