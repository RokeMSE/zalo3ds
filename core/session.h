// Owns the client on a worker thread and shares a chat store with the UI thread.
#pragma once
#include <atomic>
#include <deque>
#include <map>
#include <string>
#include <vector>

#include "lock.h"
#include "zalo.h"

namespace zl {
enum class Phase { Starting, ShowQr, Scanned, LoggingIn, Online, Reconnecting, TakenOver, Failed };

struct ThreadRow {
    std::string key, name, preview;
    int64_t ts = 0;
    int unread = 0;
    bool group = false;
    bool mentioned = false;  // an unread message mentions the user
};

struct Bubble {
    std::string id, sender, text, quote;
    int64_t ts = 0;
    bool self = false, recalled = false, pending = false, failed = false;
    bool mentionsMe = false;
    Photo photo;
};

struct MemberList {
    std::vector<Contact> people;  // by name, without the user
    bool loading = false, failed = false;
    int64_t loadedAt = 0;
};

// The key of a chat is "g" and the group id, or "u" and the user id.
inline bool isGroupKey(const std::string& key) {
    return key[0] == 'g';
}

class Session {
public:
    Session(NetConfig cfg, std::string sessionFile);

    // Worker thread: returns after stop()
    void run();
    void stop();

    // UI thread
    unsigned revision() const { return revision_; }  // changes with the data below; never 0

    Phase phase();
    std::string status();  // text for the user
    std::string qrPng();
    unsigned qrId();
    std::vector<ThreadRow> threads();   // newest first
    std::vector<ThreadRow> contacts();  // by name
    std::vector<Bubble> bubbles(const std::string& key);
    std::string nameOf(const std::string& key);
    void setOpen(const std::string& key);      // "" when no chat is open. Sends read receipts.
    void loadMembers(const std::string& key);  // of a group; members() has them later
    MemberList members(const std::string& key);
    void send(const std::string& key, const std::string& text, std::vector<Mention> mentions = {});
    void retry();  // after TakenOver or Failed
    void logout();

private:
    struct Thread {
        Contact who;
        std::vector<Bubble> items;
        int unread = 0;
        bool mentioned = false;
        int64_t ts = 0;
    };

    struct Command {
        enum Kind { Send, Seen, Members } kind;

        std::string key;
        std::string text = "", localId = "";  // Send
        std::vector<Mention> mentions = {};   // Send
        std::vector<Message> seen = {};       // Seen
    };

    // Worker thread
    bool qrLogin();
    void online();
    bool serve(int& listsLoaded);
    void loadContacts(bool groups);
    bool runCommands();
    void deliver(const Command& command);
    void fetchMembers(const std::string& key);
    void save();
    void set(Phase phase, const std::string& status);
    void pause(int ms);
    void waitForUser();
    bool userActed();
    void onMessage(const Message& m, bool history);
    void onRecall(const std::string& id);

    // Call these with the lock held.
    Thread& thread(const std::string& key);
    void queueSeen(const std::string& key);
    void clearAccount();

    Client client_;
    std::string file_;
    std::atomic<bool> quit_{false};
    std::atomic<unsigned> revision_{1};

    Lock lock_;
    // Under lock_
    Phase phase_ = Phase::Starting;
    std::string status_, png_, open_;
    unsigned qrId_ = 0;
    int localId_ = 0;
    std::map<std::string, Thread> threads_;
    std::map<std::string, Contact> contacts_;
    std::map<std::string, MemberList> members_;
    std::map<std::string, std::vector<Message>> unseen_;
    std::deque<Command> commands_;
    bool retry_ = false, logout_ = false;
};
}  // namespace zl
