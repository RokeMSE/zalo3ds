// Zalo Web protocol for a personal account. A C++ port of the parts of zca-js
// (MIT, RFS-ADRENO) that a chat client needs. No threads, no platform code.
#pragma once
#include <functional>
#include <map>
#include <string>
#include <vector>

#include "../third_party/json.hpp"
#include "http.h"
#include "mention.h"

namespace zl {
using Json = nlohmann::json;

struct Photo {
    std::string thumb, full, caption;  // thumb and full are URLs; "" if there is no photo
    int width = 0, height = 0;         // of the full one; 0 if not known
};

struct Message {
    std::string id, clientId, thread, senderName, text, type, quote;
    std::string rawFrom, rawTo;  // as Zalo sent them; the read receipt needs them
    int64_t ts = 0;
    bool group = false, self = false;
    bool mentionsMe = false;  // by name or with @All
    Photo photo;
};

struct Contact {
    std::string id, name;
    bool group = false;
};

enum class Result { Ok, Network, Rejected, Expired, Declined, Cancelled };

struct Handlers {
    std::function<void(const Message&, bool history)> message;
    std::function<void(const std::string& msgId)> recall;
    std::function<void()> ready;  // the socket has its key
};

class Client {
public:
    explicit Client(NetConfig cfg) : http(std::move(cfg)) {}

    // QR login. Call in this order.
    Result qrStart(std::string& png);
    Result qrWaitScan(std::string& displayName);
    Result qrWaitConfirm();
    Result qrFinish();

    // Session login, with cookies from the QR login or from saveSession().
    Result login();
    Result friends(std::vector<Contact>& out);
    Result groups(std::vector<Contact>& out);
    // The other people in a group, as far as Zalo gives their names.
    Result members(const std::string& groupId, std::vector<Contact>& out);
    // Mentions are for groups only.
    Result sendText(const Contact& to, const std::string& text,
                    const std::vector<Mention>& mentions, std::string& msgId);
    Result sendSeen(const std::vector<Message>& messages);

    Result connect();       // opens the message socket
    void pump(int waitMs);  // reads events, sends pings
    void requestHistory(bool group);
    void disconnect();

    bool connected() const { return ws_.isOpen(); }

    bool takenOver() const;  // the socket was closed for another Zalo Web session

    std::string saveSession();
    bool loadSession(const std::string& json);
    void forget();

    Handlers on;
    std::string error;  // text of the last failure
    std::string uid;
    std::string unknownPage;  // the login page, if qrStart() could not read it
    Http http;

    // Public for the tests.
    static bool decodeEvent(const Json& envelope, const std::string& cipherKey, Json& out);
    static bool parseMessage(const Json& m, bool group, const std::string& uid, Message& out);

private:
    Result fail(Result result, const std::string& text);
    Result fetch(const Request& request, Response& response);

    Result postId(const std::string& path, const Params& form, Json& out, long timeout = 30);
    Result qrPoll(const std::string& path, const Params& form, Json& out);

    void detectVersion();
    Params versioned(Params params) const;
    Result requestLoginInfo(Json& info);
    Result readServers(const Json& info);
    void fetchPingInterval();

    Result call(const std::string& service, const std::string& path, const Json& params, bool post,
                Json& out, Params query = {});
    Result groupDetails(const std::vector<std::string>& ids, Json& out);
    Result callChat(bool group, const std::string& path, const Json& params, Json& out);

    void sendCommand(int command, const Json& data);
    void onFrame(const std::string& frame);

    WebSocket ws_;
    std::string imei_, secretKey_, cipherKey_, loginVersion_, qrCode_;
    std::map<std::string, std::string> services_;
    std::vector<std::string> sockets_;
    size_t socketIndex_ = 0;
    int requestId_ = 0;
    int64_t pingEvery_ = 60000, nextPing_ = 0, qrDeadline_ = 0;
    int apiType_ = 30, apiVersion_ = 695;  // replaced by detectVersion()
    bool versionKnown_ = false;
};

std::string jsonText(const Json& j, const char* key);  // numbers become text; missing is ""
std::string dumpJson(const Json& j);
}  // namespace zl
