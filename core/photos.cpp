#include "photos.h"

#include <algorithm>

namespace zl {
void Photos::run() {
    constexpr int kIdleMs = 50;
    while (!quit_) {
        PhotoKey key;
        if (!next(key)) {
            sleepMs(kIdleMs);
            continue;
        }
        Picture picture;
        const bool ok = load(key, picture);
        Guard guard(lock_);
        if (ok)
            loaded_.emplace_back(key, std::move(picture));
        else if (!quit_)
            failed_.insert(key);
    }
}

void Photos::stop() {
    quit_ = true;
    http_.cancel = true;
}

bool Photos::next(PhotoKey& key) {
    Guard guard(lock_);
    for (auto& wanted : wanted_) {
        const bool waiting = std::any_of(loaded_.begin(), loaded_.end(),
                                         [&](auto& entry) { return entry.first == wanted; });
        if (waiting || failed_.count(wanted)) continue;
        key = wanted;
        return true;
    }
    return false;
}

bool Photos::load(const PhotoKey& key, Picture& picture) {
    Request request;
    request.url = key.url;
    request.origin = "";
    request.accept = "image/jpeg,image/png";
    request.maxBody = 4u << 20;
    const Response response = http_.send(request);
    if (!response.ok()) return false;
    switch (key.size) {
        case PhotoSize::Wide:
            return decodePicture(response.body, kScreenLong, kScreenShort, picture);
        case PhotoSize::Tall:
            return decodePicture(response.body, kScreenShort, kScreenLong, picture);
        default: return decodePicture(response.body, kChatWidth, kChatHeight, picture);
    }
}

void Photos::want(std::vector<PhotoKey> keys) {
    Guard guard(lock_);
    wanted_ = std::move(keys);
}

bool Photos::take(PhotoKey& key, Picture& picture) {
    Guard guard(lock_);
    if (loaded_.empty()) return false;
    key = std::move(loaded_.front().first);
    picture = std::move(loaded_.front().second);
    loaded_.erase(loaded_.begin());
    return true;
}

bool Photos::failed(const PhotoKey& key) {
    Guard guard(lock_);
    return failed_.count(key) != 0;
}

void Photos::forgetFailures() {
    Guard guard(lock_);
    failed_.clear();
}
}  // namespace zl
