// What the user can change, and the colours to choose from.
#pragma once
#include <cstdint>
#include <string>

#include "../core/telex.h"

namespace zl {
struct Theme {
    const char* name;
    uint32_t accent, onAccent, softOnAccent;  // bars and buttons, and the text on them
    uint32_t paper, surface, line;            // background, rows and boxes, inactive tabs
    uint32_t ink, gray, sender;               // text, less important text, names in a group
    uint32_t mine, picked;                    // my messages, the selected row
    uint32_t alert, onAlert;                  // unread count
    uint32_t error;                           // text of a failure
};

struct Settings {
    Typing typing = Typing::Telex;
    size_t theme = 0;

    const Theme& colors() const;
    void nextTheme();
    const char* typingName() const;
    void nextTyping();
    void load(const std::string& path);
    void save(const std::string& path) const;
};
}  // namespace zl
