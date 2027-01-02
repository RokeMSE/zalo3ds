// What the user can change, and the colours to choose from.
#pragma once
#include <cstdint>
#include <string>

#include "hold.h"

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
    bool telex = true;
    size_t theme = 0;
    Hold hold = Hold::Normal;

    const Theme& colors() const;
    void nextTheme();
    const char* holdName() const;
    void nextHold();
    void load(const std::string& path);
    void save(const std::string& path) const;
};
}  // namespace zl
