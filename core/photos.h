// Downloads photos on a thread of its own, so that messages do not wait for them.
#pragma once
#include <atomic>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "http.h"
#include "lock.h"
#include "picture.h"

namespace zl {
// For the chat, or for the whole screen: normal, or turned like a book.
enum class PhotoSize { Chat, Wide, Tall };

struct PhotoKey {
    std::string url;
    PhotoSize size = PhotoSize::Chat;

    bool operator==(const PhotoKey& other) const { return url == other.url && size == other.size; }

    bool operator<(const PhotoKey& other) const {
        return size != other.size ? size < other.size : url < other.url;
    }
};

class Photos {
public:
    // A photo becomes smaller to fit into these sizes.
    static constexpr int kChatWidth = 200, kChatHeight = 128;
    static constexpr int kScreenLong = 400, kScreenShort = 240;

    explicit Photos(NetConfig cfg) : http_(std::move(cfg)) {}

    // Worker thread: returns after stop()
    void run();
    void stop();

    // UI thread
    void want(std::vector<PhotoKey> keys);  // the first one comes first; replaces the last list
    bool take(PhotoKey& key, Picture& picture);  // false: nothing new
    bool failed(const PhotoKey& key);
    void forgetFailures();

private:
    bool next(PhotoKey& key);
    bool load(const PhotoKey& key, Picture& picture);

    Http http_;  // has no cookies: other servers than Zalo's API must not get them
    std::atomic<bool> quit_{false};

    Lock lock_;
    // Under lock_
    std::vector<PhotoKey> wanted_;
    std::vector<std::pair<PhotoKey, Picture>> loaded_;
    std::set<PhotoKey> failed_;
};
}  // namespace zl
