// Where things are on the screens: wide for the normal hold, tall for a book.
#pragma once
#include "hold.h"

namespace zl {
constexpr int kTabHeight = 28;  // the bar at the top of the bottom screen

struct Area {
    float x, y, w, h;
};

struct Layout {
    bool tall;  // also has the app's own keyboard, because the system's cannot turn
    int topWidth, topHeight;
    int bottomWidth, bottomHeight;
    int bubbleTextWidth;  // at most
    // Bottom screen
    Area signOut, cancel, retry;
    Area left, middle, right;  // the three buttons at the bottom
    Area tabs[3];
    Area photo, mention;  // in the bar of a chat
    Area draft;           // the text that the user writes
    Area write;           // opens the system keyboard
    Area keys;

    static const Layout& of(Hold hold);
};
}  // namespace zl
