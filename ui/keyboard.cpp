#include "keyboard.h"

#include <algorithm>
#include <cctype>
#include <cstring>

#include "text.h"

namespace zl {
constexpr int kRows = 5, kKeyWidth = 24, kWideKey = 36;

static const char* const kLetterRows[] = {"1234567890", "qwertyuiop", "asdfghjkl", "zxcvbnm"};
static const char* const kSymbolRows[] = {"1234567890", "@#$%&*-+=/", "!?:;'\"()_", "~<>[]^|"};

Keyboard::Keyboard(const Area& area)
    : area_(area),
      letterKeys_(makeKeys(kLetterRows, false)),
      symbolKeys_(makeKeys(kSymbolRows, true)) {}

std::vector<Keyboard::Key> Keyboard::makeKeys(const char* const (&rows)[4], bool symbols) const {
    std::vector<Key> keys;
    const float height = area_.h / kRows;
    float x = area_.x, y = area_.y;
    const auto add = [&](char key, float width) {
        keys.push_back({key, {x, y, width, height}});
        x += width;
    };
    for (const char* row : rows) {
        x = area_.x + (area_.w - float(strlen(row) * kKeyWidth)) / 2;
        for (const char* key = row; *key; key++)
            add(*key, kKeyWidth);
        y += height;
    }
    // At the sides of the last row of letters
    y -= height;
    x = area_.x + area_.w - kWideKey;
    add(kDelete, kWideKey);
    x = area_.x;
    if (!symbols) add(kShift, kWideKey);

    y += height;
    x = area_.x;
    add(kSymbols, 40);
    add(',', kKeyWidth);
    add(' ', 88);
    add('.', kKeyWidth);
    add('?', kKeyWidth);
    add('\n', 40);
    return keys;
}

// The nearest key in the row, because the keys are small.
const Keyboard::Key* Keyboard::keyAt(int x, int y) const {
    constexpr float kTooFar = 13;
    const Key* best = nullptr;
    float bestDistance = kTooFar;
    for (auto& key : symbols_ ? symbolKeys_ : letterKeys_) {
        const Area& a = key.area;
        if (y < a.y || y >= a.y + a.h) continue;
        const float distance = std::max({a.x - x, x - (a.x + a.w - 1), 0.f});
        if (distance >= bestDistance) continue;
        best = &key;
        bestDistance = distance;
    }
    return best;
}

char Keyboard::press(char key) {
    if (key == kSymbols) {
        symbols_ = !symbols_;
        return 0;
    }
    if (key == kShift) {
        shift_ = shift_ == Shift::Off    ? Shift::Once
                 : shift_ == Shift::Once ? Shift::Locked
                                         : Shift::Off;
        return 0;
    }
    if (!isalpha((unsigned char)key) || shift_ == Shift::Off) return key;
    if (shift_ == Shift::Once) shift_ = Shift::Off;
    return char(toupper(key));
}

char Keyboard::update(bool began, bool touching, int x, int y) {
    constexpr int kRepeatDelay = 24, kRepeatEvery = 4;  // frames
    if (!touching) held_ = nullptr;
    if (began) {
        held_ = keyAt(x, y);
        heldFrames_ = 0;
        return held_ ? press(held_->key) : 0;
    }
    if (!held_ || held_->key != kDelete) return 0;
    heldFrames_++;
    const bool repeat = heldFrames_ >= kRepeatDelay && heldFrames_ % kRepeatEvery == 0;
    return repeat ? kDelete : 0;
}

std::string Keyboard::labelOf(char key) const {
    switch (key) {
        case kDelete: return "Del";
        case kShift: return shift_ == Shift::Locked ? "CAPS" : "Shift";
        case kSymbols: return symbols_ ? "abc" : "#+=";
        case ' ': return "Space";
        case '\n': return "Enter";
        default: return std::string(1, shift_ == Shift::Off ? key : char(toupper(key)));
    }
}

void Keyboard::draw(Gfx& g, const Theme& c) const {
    g.rect(area_.x, area_.y, area_.w, area_.h, c.line);
    for (auto& key : symbols_ ? symbolKeys_ : letterKeys_) {
        const Area& a = key.area;
        const bool strong = &key == held_ || (key.key == kShift && shift_ != Shift::Off);
        g.rect(a.x + 1, a.y + 1, a.w - 2, a.h - 2, strong ? c.accent : c.surface);
        drawCentered(g, a.x, a.w, a.y + (a.h - kLine) / 2, labelOf(key.key),
                     strong ? c.onAccent : c.ink);
    }
}
}  // namespace zl
