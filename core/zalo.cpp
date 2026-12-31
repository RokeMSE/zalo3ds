#include "zalo.h"

#include <algorithm>
#include <cstdlib>
#include <cstring>

namespace zl {
// ---- JSON helpers -----------------------------------------------------------
// The console build has no exceptions, so these never throw on an unexpected shape.

static const Json kNull;

static const Json& at(const Json& j, const char* key) {
    if (!j.is_object()) return kNull;
    const auto i = j.find(key);
    return i == j.end() ? kNull : *i;
}

static std::string asText(const Json& v) {
    if (v.is_string()) return v.get_ref<const std::string&>();
    if (v.is_number_float()) return std::to_string((long long)v.get<double>());
    if (v.is_number()) return v.dump();
    return "";
}

std::string jsonText(const Json& j, const char* key) {
    return asText(at(j, key));
}

static long long asInt(const Json& v, long long none = 0) {
    if (v.is_number_float()) return (long long)v.get<double>();
    if (v.is_number()) return v.get<long long>();
    if (v.is_string()) return atoll(v.get_ref<const std::string&>().c_str());
    return none;
}

static Json parse(const std::string& s) {
    return Json::parse(s, nullptr, false);
}

std::string dumpJson(const Json& j) {
    return j.dump(-1, ' ', false, Json::error_handler_t::replace);
}

// "" on failure.
static std::string encryptJson(const std::string& key, const Json& j) {
    std::string cipher;
    return aesEncrypt(key, dumpJson(j), cipher) ? base64(cipher) : "";
}

// Decrypts the "data" text of a reply.
static bool decryptData(const std::string& key, const Json& reply, Json& out) {
    std::string cipher, plain;
    if (!unbase64(urlDecode(jsonText(reply, "data")), cipher)) return false;
    if (!aesDecrypt(key, cipher, plain)) return false;
    out = parse(plain);
    return true;
}

// ---- Requests ---------------------------------------------------------------

static const char* kIdReferer = "https://id.zalo.me/account?continue=https%3A%2F%2Fchat.zalo.me%2F";

static Request pageRequest(const std::string& url) {
    Request r;
    r.url = url;
    r.accept = "text/html,application/xhtml+xml,application/xml;q=0.9,*/*;q=0.8";
    r.origin.clear();
    return r;
}

static std::string httpStatus(const std::string& what, const Response& response) {
    return what + ": HTTP " + std::to_string(response.status);
}

Result Client::fail(Result result, const std::string& text) {
    error = text;
    return result;
}

Result Client::fetch(const Request& request, Response& response) {
    response = http.send(request);
    if (http.cancel) return fail(Result::Cancelled, "Cancelled");
    if (!response.error.empty()) return fail(Result::Network, response.error);
    return Result::Ok;
}

// ---- QR login ---------------------------------------------------------------

Result Client::postId(const std::string& path, const Params& form, Json& out, long timeout) {
    Request request;
    request.url = "https://id.zalo.me/account/" + path;
    request.form = &form;
    request.referer = kIdReferer;
    request.origin = "https://id.zalo.me";
    request.accept = "*/*";
    request.timeoutSeconds = timeout;
    Response response;
    const Result r = fetch(request, response);
    if (r != Result::Ok) return r;
    out = parse(response.body);
    if (!out.is_object()) return fail(Result::Network, httpStatus(path, response));
    return Result::Ok;
}

// Finds the version in the address of the login page's script. "" if it is not there.
static std::string findLoginVersion(const std::string& html) {
    const std::string prefix = "https://stc-zlogin.zdn.vn/main-";
    // Other files, such as the style sheet, can have the same prefix and come first.
    for (size_t i = 0; (i = html.find(prefix, i)) != std::string::npos;) {
        i += prefix.size();
        const size_t end = html.find_first_not_of("0123456789.", i);
        if (end == std::string::npos) break;
        const std::string version = html.substr(i, end - i);  // with the point of ".js"
        if (version.size() > 1 && version.back() == '.' && html.compare(end, 2, "js") == 0)
            return version.substr(0, version.size() - 1);
    }
    return "";
}

Result Client::qrStart(std::string& png) {
    http.clearCookies();
    imei_.clear();

    Request page = pageRequest(kIdReferer);
    Response html;
    Result r = fetch(page, html);
    if (r != Result::Ok) return r;
    if (!html.ok()) return fail(Result::Network, httpStatus("Login page", html));
    loginVersion_ = findLoginVersion(html.body);
    if (loginVersion_.empty()) {
        unknownPage = html.body;
        return fail(Result::Rejected, "The Zalo login page is not as expected (" +
                                          std::to_string(html.body.size()) + " bytes)");
    }

    const Params base{{"continue", "https://zalo.me/pc"}, {"v", loginVersion_}};
    const Params device{
        {"type", "device"}, {"continue", "https://zalo.me/pc"}, {"v", loginVersion_}};
    Json reply;
    r = postId("logininfo", base, reply);
    if (r != Result::Ok) return r;
    r = postId("verify-client", device, reply);
    if (r != Result::Ok) return r;
    r = postId("authen/qr/generate", base, reply);
    if (r != Result::Ok) return r;

    const Json& data = at(reply, "data");
    qrCode_ = jsonText(data, "code");
    std::string image = jsonText(data, "image");  // a data: address
    const std::string mark = "base64,";
    const size_t start = image.find(mark);
    if (start != std::string::npos) image.erase(0, start + mark.size());
    if (qrCode_.empty() || !unbase64(image, png) || png.empty())
        return fail(Result::Rejected, "Zalo gave no QR code: " + jsonText(reply, "error_message"));
    qrDeadline_ = nowMs() + 100000;
    return Result::Ok;
}

// Asks again until the user has acted on the phone.
Result Client::qrPoll(const std::string& path, const Params& form, Json& out) {
    constexpr int kAskAgain = 8, kMaxFailures = 4, kMinIntervalMs = 500;
    for (int failures = 0;;) {
        const int64_t start = nowMs();
        if (start > qrDeadline_) return fail(Result::Expired, "The QR code expired");
        const Result r = postId(path, form, out, 60);
        if (r == Result::Network && ++failures < kMaxFailures) continue;
        if (r != Result::Ok) return r;
        failures = 0;
        if (asInt(at(out, "error_code")) != kAskAgain) return Result::Ok;
        // The server normally holds the request. Do not spin if it replies at once.
        if (nowMs() - start < kMinIntervalMs) sleepMs(kMinIntervalMs);
    }
}

Result Client::qrWaitScan(std::string& displayName) {
    const Params form{
        {"code", qrCode_}, {"continue", "https://chat.zalo.me/"}, {"v", loginVersion_}};
    Json reply;
    const Result r = qrPoll("authen/qr/waiting-scan", form, reply);
    if (r != Result::Ok) return r;
    const Json& data = at(reply, "data");
    if (!data.is_object())
        return fail(Result::Expired, "Scan failed: " + jsonText(reply, "error_message"));
    displayName = jsonText(data, "display_name");
    return Result::Ok;
}

Result Client::qrWaitConfirm() {
    constexpr int kDeclined = -13;
    const Params form{{"code", qrCode_},
                      {"gToken", ""},
                      {"gAction", "CONFIRM_QR"},
                      {"continue", "https://chat.zalo.me/"},
                      {"v", loginVersion_}};
    Json reply;
    const Result r = qrPoll("authen/qr/waiting-confirm", form, reply);
    if (r != Result::Ok) return r;
    const long long code = asInt(at(reply, "error_code"), -1);
    if (code == kDeclined) return fail(Result::Declined, "Declined on the phone");
    if (code != 0)
        return fail(Result::Rejected, "Confirm failed: " + jsonText(reply, "error_message"));
    return Result::Ok;
}

Result Client::qrFinish() {
    Request session = pageRequest(
        "https://id.zalo.me/account/checksession?continue=https%3A%2F%2Fchat.zalo.me%2Findex.html");
    session.referer = kIdReferer;
    session.sink = [](const char*, size_t) { return true; };  // only the cookies matter
    Response response;
    const Result r = fetch(session, response);
    if (r != Result::Ok) return r;

    Request userInfo;
    userInfo.url = "https://jr.chat.zalo.me/jr/userinfo";
    userInfo.accept = "*/*";
    response = http.send(userInfo);  // not fetch(): keep a finished login on exit
    if (!response.error.empty()) return fail(Result::Network, response.error);
    const Json reply = parse(response.body);
    const Json& logged = at(at(reply, "data"), "logged");
    const bool loggedIn = logged.is_boolean() ? logged.get<bool>() : asInt(logged) != 0;
    if (!loggedIn) return fail(Result::Rejected, "Zalo did not start a session");
    imei_ = uuidFor(http.config().userAgent);
    if (imei_.empty()) return fail(Result::Rejected, "No random source");
    return Result::Ok;
}

// ---- API version ------------------------------------------------------------

// Addresses of the web client's scripts, with the most likely one first.
static std::vector<std::string> findScripts(const std::string& html) {
    constexpr size_t kMaxScripts = 3;  // each miss costs a full download
    const std::string prefix = "https://zalo-chat-static.";
    std::vector<std::string> urls;
    for (size_t i = 0; (i = html.find(prefix, i)) != std::string::npos; i += prefix.size()) {
        const std::string url = html.substr(i, html.find_first_of("\"' >", i) - i);
        if (!endsWith(url, ".js")) continue;
        const bool likely = url.find("/default-embed-render.") != std::string::npos;
        urls.insert(likely ? urls.begin() : urls.end(), url);
    }
    if (urls.size() > kMaxScripts) urls.resize(kMaxScripts);
    return urls;
}

// Reads the values from a part of the script. False if they are not in it (yet).
static bool readVersion(const std::string& script, int& version, int& type) {
    constexpr size_t kLookahead = 80;
    const std::string versionMark = "apiVersion:", typeMark = "apiType:";
    const size_t versionAt = script.find(versionMark), typeAt = script.find(typeMark);
    if (versionAt == std::string::npos || typeAt == std::string::npos) return false;
    if (script.size() <= std::max(versionAt, typeAt) + kLookahead) return false;

    version = atoi(script.c_str() + versionAt + versionMark.size());
    const std::string value = script.substr(typeAt + typeMark.size(), kLookahead);
    const size_t condition = value.find("__ZaBUNDLENAME__?");
    if (condition == std::string::npos) {
        type = atoi(value.c_str());
    } else {  // "embed"===__ZaBUNDLENAME__?31:30
        const size_t colon = value.find(':', condition);
        type = colon == std::string::npos ? 0 : atoi(value.c_str() + colon + 1);
    }
    return true;
}

// Reads the version from the web client's config script. The script is large, so
// scan it as it arrives and stop at the match.
void Client::detectVersion() {
    constexpr size_t kWindow = 65536, kOverlap = 64;
    if (versionKnown_) return;
    const Response page = http.send(pageRequest("https://chat.zalo.me/"));
    if (!page.ok()) return;
    for (auto& url : findScripts(page.body)) {
        std::string window;
        int version = 0, type = 0;
        Request script;
        script.url = url;
        script.accept = "*/*";
        script.origin.clear();
        script.sink = [&](const char* data, size_t size) {
            window.append(data, size);
            if (readVersion(window, version, type)) return false;
            const bool noMark = window.find("apiVersion:") == std::string::npos &&
                                window.find("apiType:") == std::string::npos;
            if (noMark && window.size() > kWindow) window.erase(0, window.size() - kOverlap);
            return !http.cancel;
        };
        http.send(script);
        if (version > 0 && type > 0) {
            apiVersion_ = version;
            apiType_ = type;
            versionKnown_ = true;
            return;
        }
    }
}

Params Client::versioned(Params params) const {
    params.emplace_back("zpw_ver", std::to_string(apiVersion_));
    params.emplace_back("zpw_type", std::to_string(apiType_));
    return params;
}

// ---- Session login ----------------------------------------------------------

Result Client::login() {
    if (imei_.empty()) return fail(Result::Rejected, "No session");
    detectVersion();
    if (http.cancel) return fail(Result::Cancelled, "Cancelled");
    Json info;
    Result r = requestLoginInfo(info);
    if (r != Result::Ok) return r;
    r = readServers(info);
    if (r != Result::Ok) return r;
    fetchPingInterval();
    return Result::Ok;
}

// Gets the session key, and the rest of the login data in `info`.
Result Client::requestLoginInfo(Json& info) {
    const int64_t now = nowMs();
    const ParamsEncryptor encryptor(apiType_, imei_, now);
    if (encryptor.key.size() != 32) return fail(Result::Rejected, "Could not make the login key");
    const Json device{{"computer_name", "Web"}, {"imei", imei_}, {"language", "vi"}, {"ts", now}};
    Params query{{"zcid", encryptor.zcid},
                 {"zcid_ext", encryptor.zcidExt},
                 {"enc_ver", "v2"},
                 {"params", encryptJson(encryptor.key, device)},
                 {"type", std::to_string(apiType_)},
                 {"client_version", std::to_string(apiVersion_)}};
    query.emplace_back("signkey", signKey("getlogininfo", query));
    query.emplace_back("nretry", "0");

    Request request;
    request.url = withQuery("https://wpa.chat.zalo.me/api/login/getLoginInfo", versioned(query));
    Response response;
    const Result r = fetch(request, response);
    if (r != Result::Ok) return r;
    if (response.status >= 500 || response.status == 429)
        return fail(Result::Network, httpStatus("Login", response));

    const Json outer = parse(response.body);
    Json inner;
    if (!decryptData(encryptor.key, outer, inner))
        return fail(Result::Rejected, "Login refused: " + jsonText(outer, "error_message"));
    std::string key;
    const bool accepted = asInt(at(inner, "error_code")) == 0 &&
                          unbase64(jsonText(at(inner, "data"), "zpw_enk"), key) && !key.empty();
    if (!accepted)
        return fail(Result::Rejected, "Login refused: " + jsonText(inner, "error_message"));
    secretKey_ = key;
    info = std::move(inner["data"]);
    return Result::Ok;
}

Result Client::readServers(const Json& info) {
    uid = jsonText(info, "uid");

    sockets_.clear();
    const Json& sockets = at(info, "zpw_ws");
    if (sockets.is_array())
        for (auto& url : sockets)
            if (url.is_string()) sockets_.push_back(url.get<std::string>());

    services_.clear();
    const Json& services = at(info, "zpw_service_map_v3");
    if (services.is_object())
        for (auto& [name, urls] : services.items())
            if (urls.is_array() && !urls.empty()) services_[name] = asText(urls[0]);

    if (sockets_.empty() || !services_.count("chat"))
        return fail(Result::Rejected, "The login reply has no servers");
    return Result::Ok;
}

// The default interval is good if this call fails.
void Client::fetchPingInterval() {
    constexpr long long kMinIntervalMs = 5000;
    Params query{{"imei", imei_},
                 {"type", std::to_string(apiType_)},
                 {"client_version", std::to_string(apiVersion_)},
                 {"computer_name", "Web"}};
    query.emplace_back("signkey", signKey("getserverinfo", query));
    Request request;
    request.url = withQuery("https://wpa.chat.zalo.me/api/login/getServerInfo", query);
    const Json reply = parse(http.send(request).body);
    const Json& data = at(reply, "data");
    const Json& misspelled = at(data, "setttings");  // Zalo's own spelling
    const Json& settings = misspelled.is_object() ? misspelled : at(data, "settings");
    const long long interval = asInt(at(at(at(settings, "features"), "socket"), "ping_interval"));
    if (interval >= kMinIntervalMs) pingEvery_ = interval;
}

// ---- API calls --------------------------------------------------------------

Result Client::call(const std::string& service, const std::string& path, const Json& params,
                    bool post, Json& out, Params query) {
    const auto server = services_.find(service);
    if (server == services_.end()) return fail(Result::Rejected, "No server for " + service);
    Params form;
    if (!params.is_null()) {
        const std::string cipher = encryptJson(secretKey_, params);
        if (cipher.empty()) return fail(Result::Rejected, "Encryption failed");
        (post ? form : query).emplace_back("params", cipher);
    }
    Request request;
    request.url = withQuery(server->second + path, versioned(query));
    if (post) request.form = &form;
    Response response;
    const Result r = fetch(request, response);
    if (r != Result::Ok) return r;
    if (!response.ok())
        return fail(response.status >= 500 ? Result::Network : Result::Rejected,
                    httpStatus(path, response));

    const Json outer = parse(response.body);
    if (asInt(at(outer, "error_code"), -1) != 0)
        return fail(Result::Rejected, jsonText(outer, "error_message"));
    Json inner;
    if (!decryptData(secretKey_, outer, inner))
        return fail(Result::Rejected, "Could not decrypt the reply");
    if (asInt(at(inner, "error_code"), -1) != 0)
        return fail(Result::Rejected, jsonText(inner, "error_message"));
    out = std::move(inner["data"]);
    return Result::Ok;
}

Result Client::callChat(bool group, const std::string& path, const Json& params, Json& out) {
    return call(group ? "group" : "chat", path, params, true, out, {{"nretry", "0"}});
}

Result Client::friends(std::vector<Contact>& out) {
    const Json params{{"incInvalid", 1},    {"page", 1},       {"count", 20000},
                      {"avatar_size", 120}, {"actiontime", 0}, {"imei", imei_}};
    Json list;
    const Result r = call("profile", "/api/social/friend/getfriends", params, false, list);
    if (r != Result::Ok) return r;
    if (!list.is_array()) return Result::Ok;
    for (auto& person : list) {
        Contact contact;
        contact.id = jsonText(person, "userId");
        contact.name = jsonText(person, "displayName");
        if (contact.name.empty()) contact.name = jsonText(person, "zaloName");
        if (!contact.id.empty()) out.push_back(contact);
    }
    return Result::Ok;
}

// Gives an object with the details of each group under its id.
Result Client::groupDetails(const std::vector<std::string>& ids, Json& out) {
    Json wanted = Json::object();
    for (auto& id : ids)
        wanted[id] = 0;
    Json reply;
    const Result r =
        call("group", "/api/group/getmg-v2", {{"gridVerMap", dumpJson(wanted)}}, true, reply);
    if (r == Result::Ok) out = at(reply, "gridInfoMap");
    return r;
}

Result Client::groups(std::vector<Contact>& out) {
    constexpr size_t kBatch = 50;  // small replies: a group carries its member list
    Json list;
    Result r = call("group_poll", "/api/group/getlg/v4", nullptr, false, list);
    if (r != Result::Ok) return r;
    std::vector<std::string> ids;
    const Json& versions = at(list, "gridVerMap");
    if (versions.is_object())
        for (auto& group : versions.items())
            ids.push_back(group.key());

    for (size_t start = 0; start < ids.size(); start += kBatch) {
        const size_t end = std::min(ids.size(), start + kBatch);
        Json groups;
        r = groupDetails({ids.begin() + start, ids.begin() + end}, groups);
        if (r != Result::Ok) return r;
        if (!groups.is_object()) continue;
        for (auto& [id, group] : groups.items())
            out.push_back({id, jsonText(group, "name"), true});
    }
    return Result::Ok;
}

// The name that a person chose. The other one can be the user's private name for them.
static std::string publicName(const Json& person, const char* otherName) {
    const std::string name = jsonText(person, "zaloName");
    return name.empty() ? jsonText(person, otherName) : name;
}

Result Client::members(const std::string& groupId, std::vector<Contact>& out) {
    // Each batch stops the messages for a moment, and nobody scrolls through thousands.
    constexpr size_t kMaxMembers = 300, kBatch = 50;
    Json details;
    Result r = groupDetails({groupId}, details);
    if (r != Result::Ok) return r;
    const Json& group = at(details, groupId.c_str());

    std::map<std::string, std::string> names;  // by id; "" if not known yet
    const Json &versions = at(group, "memVerList"), &ids = at(group, "memberIds"),
               &current = at(group, "currentMems");
    if (current.is_array())
        for (auto& person : current)
            names[jsonText(person, "id")] = publicName(person, "dName");
    for (const Json* list : {&versions, &ids}) {
        if (!list->is_array()) continue;
        for (auto& entry : *list) {
            const std::string id = asText(entry);  // "id_version" in memVerList
            if (names.size() < kMaxMembers) names.emplace(id.substr(0, id.find('_')), "");
        }
    }
    names.erase("");
    names.erase(uid);

    std::vector<std::string> unknown;
    for (auto& [id, name] : names)
        if (name.empty()) unknown.push_back(id + "_0");
    for (size_t start = 0; start < unknown.size() && r == Result::Ok; start += kBatch) {
        const size_t end = std::min(unknown.size(), start + kBatch);
        const std::vector<std::string> batch(unknown.begin() + start, unknown.begin() + end);
        Json reply;
        r = call("profile", "/api/social/group/members", {{"friend_pversion_map", batch}}, false,
                 reply);
        const Json& profiles = at(reply, "profiles");
        if (!profiles.is_object()) continue;
        for (auto& [id, person] : profiles.items())
            if (names.count(id)) names[id] = publicName(person, "displayName");
    }
    for (auto& [id, name] : names)
        if (!name.empty()) out.push_back({id, name, false});
    return r;
}

Result Client::sendText(const Contact& to, const std::string& text,
                        const std::vector<Mention>& mentions, std::string& msgId) {
    Json params{{"message", text}, {"clientId", nowMs()}, {"ttl", 0}};
    if (to.group) {
        params["grid"] = to.id;
        params["visibility"] = 0;
    } else {
        params["toid"] = to.id;
        params["imei"] = imei_;
    }
    const char* path = to.group ? "/api/group/sendmsg" : "/api/message/sms";
    if (to.group && !mentions.empty()) {
        path = "/api/group/mention";
        Json list = Json::array();
        for (auto& mention : mentions)
            list.push_back({{"pos", mention.start},
                            {"len", mention.length},
                            {"uid", mention.id},
                            {"type", mention.id == kEveryone ? 1 : 0}});
        params["mentionInfo"] = dumpJson(list);
    }
    Json reply;
    const Result r = callChat(to.group, path, params, reply);
    if (r == Result::Ok) msgId = jsonText(reply, "msgId");
    return r;
}

Result Client::sendSeen(const std::vector<Message>& messages) {
    constexpr size_t kMaxReceipts = 50;
    if (messages.empty()) return Result::Ok;
    const bool group = messages[0].group;
    Json receipts = Json::array();
    const size_t skipped = messages.size() - std::min(messages.size(), kMaxReceipts);
    for (size_t i = skipped; i < messages.size(); i++) {
        const Message& m = messages[i];
        receipts.push_back({{"cmi", m.clientId},
                            {"gmi", m.id},
                            {"si", m.rawFrom},
                            {"di", m.rawTo == uid ? "0" : m.rawTo},
                            {"mt", m.type},
                            {"st", 0},
                            {"at", 0},
                            {"cmd", 0},
                            {"ts", 0}});
    }
    const Json info{{"data", receipts}, {group ? "grid" : "senderId", messages[0].thread}};
    Json params{{"msgInfos", dumpJson(info)}};
    if (group) params["imei"] = imei_;
    Json reply;
    return callChat(group, group ? "/api/group/seenv2" : "/api/message/seenv2", params, reply);
}

// ---- Socket -----------------------------------------------------------------

// Frame: version, command (2 bytes, little endian), subcommand, JSON text.
constexpr size_t kFrameHead = 4;
constexpr int kFrameVersion = 1;

enum Command {
    CipherKey = 1,
    PingServer = 2,
    UserMessages = 501,
    UserHistory = 510,
    GroupHistory = 511,
    GroupMessages = 521,
    UserMessages2 = 551,  // zca-js handles it like 501
    DuplicateConnection = 3000,
};

// Close codes for "Zalo Web is open somewhere else".
constexpr int kDuplicateConnection = 3000, kKicked = 3003;

Result Client::connect() {
    if (sockets_.empty()) return fail(Result::Rejected, "Not logged in");
    cipherKey_.clear();
    const std::string server = sockets_[socketIndex_++ % sockets_.size()];
    const std::string url = withQuery(server, versioned({{"t", std::to_string(nowMs())}}));
    std::string why;
    if (!ws_.open(http, url, "https://chat.zalo.me", why)) return fail(Result::Network, why);
    nextPing_ = nowMs() + pingEvery_;
    return Result::Ok;
}

void Client::disconnect() {
    ws_.close(WebSocket::kNormal);
    cipherKey_.clear();
}

bool Client::takenOver() const {
    return ws_.closeCode() == kDuplicateConnection || ws_.closeCode() == kKicked;
}

void Client::sendCommand(int command, const Json& data) {
    const std::string head{char(kFrameVersion), char(command & 255), char(command >> 8), char(1)};
    ws_.sendBinary(head + dumpJson(data));
}

void Client::requestHistory(bool group) {
    sendCommand(group ? GroupHistory : UserHistory,
                {{"first", true},
                 {"lastId", nullptr},
                 {"preIds", Json::array()},
                 {"req_id", "req_" + std::to_string(requestId_++)}});
}

void Client::pump(int waitMs) {
    ws_.wait(waitMs);
    ws_.poll([this](const std::string& frame) { onFrame(frame); });
    if (connected() && !cipherKey_.empty() && nowMs() >= nextPing_) {
        sendCommand(PingServer, {{"eventId", nowMs()}});
        nextPing_ = nowMs() + pingEvery_;
    }
}

bool Client::decodeEvent(const Json& envelope, const std::string& cipherKey, Json& out) {
    enum Encoding { Plain = 0, Deflated = 1, EncryptedDeflated = 2, Encrypted = 3 };

    const Json &data = at(envelope, "data"), &encoding = at(envelope, "encrypt");
    if (!data.is_string() || !encoding.is_number()) return false;
    const long long kind = asInt(encoding);
    std::string text = asText(data);
    if (kind < Plain || kind > Encrypted) return false;

    if (kind != Plain) {
        std::string raw;
        if (!unbase64(kind == Deflated ? text : urlDecode(text), raw)) return false;
        text.swap(raw);
    }
    if (kind == EncryptedDeflated || kind == Encrypted) {
        constexpr size_t kIv = 16, kAad = 16, kTag = 16;
        if (cipherKey.empty() || text.size() < kIv + kAad + kTag) return false;
        std::string plain;
        if (!gcmDecrypt(cipherKey, text.substr(0, kIv), text.substr(kIv, kAad),
                        text.substr(kIv + kAad), plain))
            return false;
        text.swap(plain);
    }
    if (kind == Deflated || kind == EncryptedDeflated) {
        std::string inflated;
        if (!inflateAny(text, inflated)) return false;
        text.swap(inflated);
    }
    out = parse(text);
    return !out.is_discarded();
}

static const char* labelOf(const std::string& type) {
    static const struct {
        const char *type, *label;
    } kLabels[] = {
        {"chat.photo", "[Photo]"},
        {"chat.sticker", "[Sticker]"},
        {"chat.voice", "[Voice message]"},
        {"chat.video.msg", "[Video]"},
        {"chat.gif", "[GIF]"},
        {"share.file", "[File]"},
        {"chat.doodle", "[Drawing]"},
        {"chat.location.new", "[Location]"},
        {"chat.todo", "[To-do]"},
        {"group.poll", "[Poll]"},
        {"chat.recommended", "[Link]"},
        {"chat.link", "[Link]"},
    };

    for (auto& entry : kLabels)
        if (type == entry.type) return entry.label;
    return "[Attachment]";
}

static std::string describe(const std::string& type, const Json& content) {
    if (content.is_string()) return content.get<std::string>();
    const std::string label = labelOf(type), title = jsonText(content, "title"),
                      href = jsonText(content, "href");
    std::string text = label;
    if (!title.empty()) text += " " + title;
    if (label == "[Link]" && !href.empty() && href != title) text += " " + href;
    return text;
}

static std::string secureUrl(std::string url) {
    if (url.compare(0, 7, "http://") == 0) url.insert(4, "s");
    return url.compare(0, 8, "https://") == 0 ? url : "";
}

static Photo readPhoto(const Json& content) {
    Photo photo;
    photo.full = secureUrl(jsonText(content, "href"));
    photo.thumb = secureUrl(jsonText(content, "thumb"));
    if (photo.thumb.empty()) photo.thumb = photo.full;
    if (photo.full.empty()) photo.full = photo.thumb;
    photo.caption = jsonText(content, "title");
    const Json details = parse(jsonText(content, "params"));  // JSON in a string
    photo.width = int(asInt(at(details, "width")));
    photo.height = int(asInt(at(details, "height")));
    return photo;
}

static bool isMentioned(const Json& mentions, const std::string& uid) {
    if (!mentions.is_array()) return false;
    return std::any_of(mentions.begin(), mentions.end(), [&](const Json& mention) {
        const std::string id = jsonText(mention, "uid");
        return id == kEveryone || (!uid.empty() && id == uid);
    });
}

bool Client::parseMessage(const Json& m, bool group, const std::string& uid, Message& out) {
    if (!m.is_object()) return false;
    out.id = jsonText(m, "msgId");
    out.clientId = jsonText(m, "cliMsgId");
    out.rawFrom = jsonText(m, "uidFrom");
    out.rawTo = jsonText(m, "idTo");
    out.group = group;
    // "0" stands for this account.
    out.self = out.rawFrom == "0" || (!uid.empty() && out.rawFrom == uid);
    out.thread = group || out.self ? out.rawTo : out.rawFrom;
    if (out.rawTo == "0") out.rawTo = uid;
    out.senderName = jsonText(m, "dName");
    out.type = jsonText(m, "msgType");
    out.ts = asInt(at(m, "ts"));
    out.text = describe(out.type, at(m, "content"));
    if (out.type == "chat.photo") out.photo = readPhoto(at(m, "content"));
    out.quote = jsonText(at(m, "quote"), "msg");
    out.mentionsMe = group && !out.self && isMentioned(at(m, "mentions"), uid);
    return !out.id.empty() && !out.thread.empty();
}

void Client::onFrame(const std::string& frame) {
    if (frame.size() <= kFrameHead) return;
    const auto* head = (const unsigned char*)frame.data();
    const int version = head[0], command = head[1] | head[2] << 8, sub = head[3];
    const Json envelope = Json::parse(frame.begin() + kFrameHead, frame.end(), nullptr, false);
    if (!envelope.is_object() || version != kFrameVersion) return;

    if (command == CipherKey && sub == 1 && at(envelope, "key").is_string()) {
        if (!unbase64(jsonText(envelope, "key"), cipherKey_)) {
            ws_.close(WebSocket::kNormal);
            return;
        }
        nextPing_ = nowMs() + pingEvery_;
        if (on.ready) on.ready();
        return;
    }
    if (command == DuplicateConnection && sub == 0) {
        ws_.close(kDuplicateConnection);
        return;
    }

    const bool live = sub == 0 && (command == UserMessages || command == UserMessages2 ||
                                   command == GroupMessages);
    const bool history = sub == 1 && (command == UserHistory || command == GroupHistory);
    if (!live && !history) return;
    Json event;
    if (!decodeEvent(envelope, cipherKey_, event)) return;
    const bool group = command == GroupMessages || command == GroupHistory;
    const Json& list = at(at(event, "data"), group ? "groupMsgs" : "msgs");
    if (!list.is_array()) return;
    for (auto& item : list) {
        const Json& content = at(item, "content");
        if (content.is_object() && content.contains("deleteMsg")) {
            if (on.recall) on.recall(jsonText(content, "globalMsgId"));
            continue;
        }
        Message message;
        if (parseMessage(item, group, uid, message) && on.message) on.message(message, history);
    }
}

// ---- Saved session ----------------------------------------------------------

std::string Client::saveSession() {
    return dumpJson({{"imei", imei_}, {"cookies", http.exportCookies()}});
}

bool Client::loadSession(const std::string& json) {
    const Json saved = parse(json);
    const Json& cookies = at(saved, "cookies");
    const std::string imei = jsonText(saved, "imei");
    if (!cookies.is_array() || imei.empty()) return false;
    std::vector<std::string> lines;
    for (auto& cookie : cookies)
        if (cookie.is_string()) lines.push_back(cookie.get<std::string>());
    http.clearCookies();
    http.importCookies(lines);
    imei_ = imei;
    return !lines.empty();
}

void Client::forget() {
    disconnect();
    http.clearCookies();
    imei_.clear();
    secretKey_.clear();
    services_.clear();
    sockets_.clear();
    uid.clear();
}
}  // namespace zl
