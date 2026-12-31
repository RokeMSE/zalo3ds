// Blocking HTTPS client with one cookie jar, and a WebSocket on the same jar.
#pragma once
#include <curl/curl.h>

#include <atomic>
#include <functional>
#include <string>
#include <vector>

#include "util.h"

namespace zl {
struct NetConfig {
    std::string caFile;
    std::string userAgent =
        "Mozilla/5.0 (Windows NT 10.0; Win64; x64; rv:133.0) Gecko/20100101 Firefox/133.0";
    std::vector<std::string> connectTo;  // tests only: "host:443:127.0.0.1:port"
};

struct Request {
    std::string url;
    const Params* form = nullptr;  // null: GET
    std::string referer = "https://chat.zalo.me/";
    std::string origin = "https://chat.zalo.me";
    std::string accept = "application/json, text/plain, */*";
    long timeoutSeconds = 30;
    size_t maxBody = 24u << 20;
    // Optional. Gets the body in parts. Return false to stop early (not an error).
    std::function<bool(const char*, size_t)> sink;
};

struct Response {
    long status = 0;
    std::string body, error;

    bool ok() const { return error.empty() && status >= 200 && status < 300; }
};

class Http {
public:
    explicit Http(NetConfig cfg);
    ~Http();
    Http(const Http&) = delete;
    Http& operator=(const Http&) = delete;

    Response send(const Request& request);
    std::string cookieHeader(const std::string& host);
    std::vector<std::string> exportCookies();  // Netscape lines
    void importCookies(const std::vector<std::string>& lines);
    void clearCookies();
    void prepare(CURL* curl);  // TLS and address options

    const NetConfig& config() const { return cfg_; }

    std::atomic<bool> cancel{false};

private:
    NetConfig cfg_;
    CURL* curl_;
    curl_slist* connectTo_ = nullptr;
};

class WebSocket {
public:
    using OnMessage = std::function<void(const std::string&)>;

    // Close codes
    static constexpr int kNormal = 1000, kProtocolError = 1002, kNoCode = 1005, kLost = 1006,
                         kTooBig = 1009;

    ~WebSocket() { drop(); }

    // Blocking connect and handshake.
    bool open(Http& http, const std::string& wssUrl, const std::string& origin, std::string& err);
    bool sendBinary(const std::string& data);
    // Reads what has arrived. Calls back once for each full message. Does not block.
    void poll(const OnMessage& onMessage);
    // Waits until the socket has data or the time is over.
    void wait(int ms);
    void close(int code);

    bool isOpen() const { return open_; }

    int closeCode() const { return closeCode_; }

private:
    struct FrameHeader;
    static bool parseHeader(const std::string& in, size_t pos, FrameHeader& header);
    bool readHandshake(const Http& http, std::string& head);
    bool receive();
    bool handleFrame(const FrameHeader& header, const std::string& payload,
                     const OnMessage& onMessage);
    bool sendFrame(int opcode, const std::string& payload);
    bool sendAll(const std::string& bytes);
    void drop();

    CURL* curl_ = nullptr;
    bool open_ = false;
    int closeCode_ = kLost;
    std::string in_, message_;
    bool fragmented_ = false;
};
}  // namespace zl
