#include "settings.h"

#include <iterator>

#include "../core/zalo.h"

namespace zl {
// clang-format off
static const Theme kThemes[] = {
    {"Blue",
     0x0068ffff, 0xffffffff, 0xcfe2ffff,
     0xf0f3f7ff, 0xffffffff, 0xdde3eaff,
     0x14202cff, 0x66727fff, 0x0068ffff,
     0xd5e8ffff, 0xe3efffff,
     0xd92d20ff, 0xffffffff, 0xd92d20ff},
    {"Green",
     0x0b7a4bff, 0xffffffff, 0xe0f5eaff,
     0xf0f6f2ff, 0xffffffff, 0xdbe7e0ff,
     0x14241cff, 0x56665eff, 0x0b7a4bff,
     0xd0f0dfff, 0xe0f5eaff,
     0xd92d20ff, 0xffffffff, 0xc4281cff},
    {"Pink",
     0xc2255cff, 0xffffffff, 0xffe9f0ff,
     0xfbf1f4ff, 0xffffffff, 0xf0dde3ff,
     0x2c1420ff, 0x755b64ff, 0xc2255cff,
     0xffdce8ff, 0xffe9f0ff,
     0xb42318ff, 0xffffffff, 0xb42318ff},
    {"Dark",
     0x1f5fbfff, 0xffffffff, 0xcfe2ffff,
     0x12161cff, 0x1e252eff, 0x2a333eff,
     0xe8edf2ff, 0xa6b2beff, 0x8ab8ffff,
     0x1d3f6eff, 0x2b3a4eff,
     0xd92d20ff, 0xffffffff, 0xff8a80ff},
};
// clang-format on

// In the order of Typing
static const char* const kTypingNames[] = {"Telex", "VNI", "English"};

const Theme& Settings::colors() const {
    return kThemes[theme];
}

void Settings::nextTheme() {
    theme = (theme + 1) % std::size(kThemes);
}

const char* Settings::typingName() const {
    return kTypingNames[size_t(typing)];
}

void Settings::nextTyping() {
    typing = Typing((size_t(typing) + 1) % std::size(kTypingNames));
}

void Settings::load(const std::string& path) {
    const Json saved = Json::parse(readFile(path), nullptr, false);
    if (jsonText(saved, "telex") == "0") typing = Typing::English;  // version 1.0.0
    const std::string savedTyping = jsonText(saved, "typing");
    for (size_t i = 0; i < std::size(kTypingNames); i++)
        if (savedTyping == kTypingNames[i]) typing = Typing(i);
    const std::string name = jsonText(saved, "theme");
    for (size_t i = 0; i < std::size(kThemes); i++)
        if (name == kThemes[i].name) theme = i;
}

void Settings::save(const std::string& path) const {
    replaceFile(path, dumpJson({{"typing", typingName()}, {"theme", colors().name}}));
}
}  // namespace zl
