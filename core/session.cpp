#include "session.h"

#include <algorithm>
#include <cstdio>

#include "telex.h"

namespace zl {
constexpr size_t kMaxBubbles = 200, kMaxUnseen = 50;  // for each chat

static std::string keyOf(bool group, const std::string& id) {
    return (group ? "g" : "u") + id;
}

static Contact contactOf(const std::string& key) {
    return {key.substr(1), "", isGroupKey(key)};
}

static std::string displayName(const Contact& contact) {
    if (!contact.name.empty()) return contact.name;
    return (contact.group ? "Group " : "User ") + contact.id;
}

Session::Session(NetConfig cfg, std::string sessionFile)
    : client_(std::move(cfg)), file_(std::move(sessionFile)) {
    client_.on.message = [this](const Message& m, bool history) { onMessage(m, history); };
    client_.on.recall = [this](const std::string& id) { onRecall(id); };
    client_.on.ready = [this] {
        client_.requestHistory(false);
        client_.requestHistory(true);
    };
}

// ---- Worker thread ----------------------------------------------------------

void Session::run() {
    std::string saved = readFile(file_);
    if (saved.empty()) saved = readFile(backupOf(file_));
    bool signedIn = !saved.empty() && client_.loadSession(saved);
    while (!quit_) {
        {
            Guard guard(lock_);
            retry_ = false;
            if (logout_) {
                clearAccount();
                signedIn = false;
            }
        }
        if (!signedIn) {
            if (!qrLogin()) continue;
            signedIn = true;
            save();
        }
        set(Phase::LoggingIn, "Signing in...");
        const Result r = client_.login();
        if (r == Result::Ok) {
            save();
            online();
        } else if (r == Result::Rejected) {
            // Keep the file: the user decides whether to sign out.
            set(Phase::Failed, client_.error);
            waitForUser();
        } else {
            set(Phase::Reconnecting, client_.error + ". Trying again...");
            pause(8000);
        }
    }
    client_.disconnect();
}

void Session::stop() {
    quit_ = true;
    client_.http.cancel = true;
}

// Shows a QR code until the user has signed in. False: start again.
bool Session::qrLogin() {
    set(Phase::Starting, "Getting a QR code...");
    std::string png, name;
    Result r = client_.qrStart(png);
    if (r == Result::Ok) {
        {
            Guard guard(lock_);
            png_ = png;
            qrId_++;
        }
        set(Phase::ShowQr, "Scan with Zalo on your phone");
        r = client_.qrWaitScan(name);
    }
    if (r == Result::Ok) {
        set(Phase::Scanned, "Hi " + composeVietnamese(name) + "! Confirm on your phone.");
        r = client_.qrWaitConfirm();
    }
    if (r == Result::Ok) {
        set(Phase::LoggingIn, "Signing in...");
        r = client_.qrFinish();
    }
    if (r == Result::Ok) return true;
    if (r == Result::Expired || r == Result::Cancelled) return false;  // a new code
    std::string status = client_.error;
    if (!client_.unknownPage.empty()) {
        const std::string name = "login-page.html";
        const size_t folder = file_.rfind('/') + 1;  // 0 without a folder
        replaceFile(file_.substr(0, folder) + name, client_.unknownPage);
        client_.unknownPage.clear();
        status += ". It is saved as " + name + " in the folder of the app on the SD card.";
    }
    set(Phase::Failed, status);
    waitForUser();
    return false;
}

// Keeps the socket connected. Returns when the client must sign in again.
void Session::online() {
    constexpr int kStableMs = 60000, kAttemptsBeforeLogin = 4, kRetryStepMs = 3000;
    int listsLoaded = 0;
    int failures = 0;
    while (!quit_) {
        if (failures)
            set(Phase::Reconnecting, "Reconnecting...");
        else
            set(Phase::LoggingIn, "Connecting...");

        if (client_.connect() == Result::Ok) {
            set(Phase::Online, "Online");
            const int64_t since = nowMs();
            if (!serve(listsLoaded)) {
                client_.disconnect();
                return;
            }
            if (quit_) return;
            if (nowMs() - since > kStableMs) failures = 0;
            if (client_.takenOver()) {
                // Do not fight the other client for the connection.
                set(Phase::TakenOver, "Zalo Web is open somewhere else");
                waitForUser();
                return;
            }
        }

        if (++failures % kAttemptsBeforeLogin == 0) return;  // the servers can change
        set(Phase::Reconnecting, "Connection lost. Reconnecting...");
        pause(failures * kRetryStepMs);
        Guard guard(lock_);
        if (logout_) return;
        retry_ = false;
    }
}

// Handles events and commands while the socket is open. False: the user signs out.
bool Session::serve(int& listsLoaded) {
    while (!quit_ && client_.connected()) {
        client_.pump(50);
        if (!runCommands()) return false;
        // One list in each pass, so that messages do not wait for both.
        if (listsLoaded < 2) loadContacts(listsLoaded++ == 1);
    }
    return true;
}

void Session::loadContacts(bool groups) {
    std::vector<Contact> list;
    if (groups)
        client_.groups(list);
    else
        client_.friends(list);

    Guard guard(lock_);
    for (auto& contact : list) {
        contact.name = composeVietnamese(contact.name);
        const std::string key = keyOf(contact.group, contact.id);
        contacts_[key] = contact;
        const auto t = threads_.find(key);
        if (t != threads_.end() && !contact.name.empty()) t->second.who.name = contact.name;
    }
    revision_++;
}

// False: the user signs out.
bool Session::runCommands() {
    for (;;) {
        Command command;
        {
            Guard guard(lock_);
            if (logout_) return false;
            if (commands_.empty()) return true;
            command = std::move(commands_.front());
            commands_.pop_front();
        }
        switch (command.kind) {
            case Command::Send: deliver(command); break;
            case Command::Seen: client_.sendSeen(command.seen); break;
            case Command::Members: fetchMembers(command.key); break;
        }
    }
}

void Session::deliver(const Command& command) {
    std::string id;
    const Result r = client_.sendText(contactOf(command.key), command.text, command.mentions, id);

    Guard guard(lock_);
    auto& items = threads_[command.key].items;
    const auto withId = [&](const std::string& wanted) {
        return std::find_if(items.begin(), items.end(), [&](auto& b) { return b.id == wanted; });
    };
    const auto local = withId(command.localId);
    // The socket can deliver our own message before the reply.
    const bool echoed = !id.empty() && withId(id) != items.end();
    if (local != items.end() && echoed) {
        items.erase(local);
    } else if (local != items.end()) {
        local->pending = false;
        local->failed = r != Result::Ok;
        if (!id.empty()) local->id = id;
    }
    if (r != Result::Ok) status_ = "Not sent: " + client_.error;
    revision_++;
}

void Session::fetchMembers(const std::string& key) {
    std::vector<Contact> people;
    const Result r = client_.members(contactOf(key).id, people);
    for (auto& person : people)
        person.name = composeVietnamese(person.name);
    std::sort(people.begin(), people.end(), [](auto& a, auto& b) { return a.name < b.name; });

    Guard guard(lock_);
    MemberList& list = members_[key];
    list.loading = false;
    list.failed = r != Result::Ok;
    if (r == Result::Ok) list.loadedAt = nowMs();
    if (!people.empty()) list.people = std::move(people);
    revision_++;
}

void Session::save() {
    replaceFile(file_, client_.saveSession());
}

void Session::set(Phase phase, const std::string& status) {
    Guard guard(lock_);
    phase_ = phase;
    status_ = status;
    if (phase != Phase::ShowQr) png_.clear();
    revision_++;
}

bool Session::userActed() {
    Guard guard(lock_);
    return retry_ || logout_;
}

void Session::pause(int ms) {
    for (; ms > 0 && !quit_ && !userActed(); ms -= 100)
        sleepMs(100);
}

void Session::waitForUser() {
    while (!quit_ && !userActed())
        sleepMs(100);
}

void Session::onMessage(const Message& m, bool history) {
    Guard guard(lock_);
    const std::string key = keyOf(m.group, m.thread);
    Thread& t = thread(key);
    if (t.who.name.empty() && !m.group && !m.self) t.who.name = composeVietnamese(m.senderName);
    for (auto& known : t.items)
        if (known.id == m.id) return;

    Bubble b;
    b.id = m.id;
    b.sender = composeVietnamese(m.senderName);
    b.text = composeVietnamese(m.text);
    b.quote = composeVietnamese(m.quote);
    b.photo = m.photo;
    b.photo.caption = composeVietnamese(m.photo.caption);
    b.ts = m.ts;
    b.self = m.self;
    b.mentionsMe = m.mentionsMe;
    auto position = t.items.end();
    while (position != t.items.begin() && (position - 1)->ts > b.ts)
        --position;
    t.items.insert(position, b);
    if (t.items.size() > kMaxBubbles) t.items.erase(t.items.begin());
    t.ts = std::max(t.ts, b.ts);

    if (!history && !m.self) {
        auto& unseen = unseen_[key];
        unseen.push_back(m);
        if (unseen.size() > kMaxUnseen) unseen.erase(unseen.begin());
        if (open_ == key) {
            queueSeen(key);
        } else {
            t.unread++;
            t.mentioned |= m.mentionsMe;
        }
    }
    revision_++;
}

void Session::onRecall(const std::string& id) {
    Guard guard(lock_);
    for (auto& [key, t] : threads_)
        for (auto& b : t.items)
            if (b.id == id) b.recalled = true;
    revision_++;
}

// ---- Under the lock ---------------------------------------------------------

Session::Thread& Session::thread(const std::string& key) {
    Thread& t = threads_[key];
    if (t.who.id.empty()) {
        t.who = contactOf(key);
        const auto known = contacts_.find(key);
        if (known != contacts_.end()) t.who.name = known->second.name;
    }
    return t;
}

void Session::queueSeen(const std::string& key) {
    const auto unseen = unseen_.find(key);
    if (unseen == unseen_.end()) return;
    Command command{Command::Seen, key};
    command.seen = std::move(unseen->second);
    commands_.push_back(std::move(command));
    unseen_.erase(unseen);
}

void Session::clearAccount() {
    logout_ = false;
    threads_.clear();
    contacts_.clear();
    members_.clear();
    unseen_.clear();
    commands_.clear();
    open_.clear();
    client_.forget();
    remove(file_.c_str());
    remove(backupOf(file_).c_str());
}

// ---- UI thread --------------------------------------------------------------

Phase Session::phase() {
    Guard guard(lock_);
    return phase_;
}

std::string Session::status() {
    Guard guard(lock_);
    return status_;
}

std::string Session::qrPng() {
    Guard guard(lock_);
    return png_;
}

unsigned Session::qrId() {
    Guard guard(lock_);
    return qrId_;
}

static std::string previewOf(const Bubble& b, bool group) {
    if (b.recalled) return "Message recalled";
    if (b.self) return "You: " + b.text;
    return group ? b.sender + ": " + b.text : b.text;
}

std::vector<ThreadRow> Session::threads() {
    Guard guard(lock_);
    std::vector<ThreadRow> rows;
    for (auto& [key, t] : threads_) {
        if (t.items.empty()) continue;
        const std::string preview = previewOf(t.items.back(), t.who.group);
        rows.push_back(
            {key, displayName(t.who), preview, t.ts, t.unread, t.who.group, t.mentioned});
    }
    std::sort(rows.begin(), rows.end(), [](auto& a, auto& b) { return a.ts > b.ts; });
    return rows;
}

std::vector<ThreadRow> Session::contacts() {
    Guard guard(lock_);
    std::vector<ThreadRow> rows;
    for (auto& [key, contact] : contacts_)
        rows.push_back(
            {key, displayName(contact), contact.group ? "Group" : "Friend", 0, 0, contact.group});
    std::sort(rows.begin(), rows.end(), [](auto& a, auto& b) { return a.name < b.name; });
    return rows;
}

std::vector<Bubble> Session::bubbles(const std::string& key) {
    Guard guard(lock_);
    const auto t = threads_.find(key);
    return t == threads_.end() ? std::vector<Bubble>{} : t->second.items;
}

std::string Session::nameOf(const std::string& key) {
    if (key.empty()) return "";
    Guard guard(lock_);
    const auto t = threads_.find(key);
    if (t != threads_.end() && !t->second.who.name.empty()) return t->second.who.name;
    const auto contact = contacts_.find(key);
    if (contact != contacts_.end()) return displayName(contact->second);
    return t != threads_.end() ? displayName(t->second.who) : key.substr(1);
}

void Session::setOpen(const std::string& key) {
    Guard guard(lock_);
    open_ = key;
    const auto t = threads_.find(key);
    if (t != threads_.end()) {
        t->second.unread = 0;
        t->second.mentioned = false;
    }
    queueSeen(key);
    revision_++;
}

void Session::loadMembers(const std::string& key) {
    constexpr int64_t kKeepMs = 10 * 60000;
    if (key.size() < 2 || !isGroupKey(key)) return;
    Guard guard(lock_);
    MemberList& list = members_[key];
    const bool fresh = list.loadedAt && nowMs() - list.loadedAt < kKeepMs;
    if (list.loading || fresh) return;
    list.loading = true;
    commands_.push_back({Command::Members, key});
    revision_++;
}

MemberList Session::members(const std::string& key) {
    Guard guard(lock_);
    const auto list = members_.find(key);
    return list == members_.end() ? MemberList{} : list->second;
}

void Session::send(const std::string& key, const std::string& text, std::vector<Mention> mentions) {
    if (key.size() < 2 || text.empty()) return;
    Guard guard(lock_);
    Bubble b;
    b.id = "local" + std::to_string(++localId_);
    b.text = text;
    b.ts = nowMs();
    b.self = b.pending = true;
    Thread& t = thread(key);
    t.items.push_back(b);
    t.ts = b.ts;
    commands_.push_back({Command::Send, key, text, b.id, std::move(mentions)});
    revision_++;
}

void Session::retry() {
    Guard guard(lock_);
    retry_ = true;
}

void Session::logout() {
    Guard guard(lock_);
    logout_ = true;
}
}  // namespace zl
