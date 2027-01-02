// How the user holds the console. As a book, the screens are two tall pages side by side.
#pragma once

namespace zl {
struct Input;

enum class Hold {
    Normal,
    RightHand,  // the console is turned to the left: the touch screen is the right page
    LeftHand,   // turned to the right: the touch screen is the left page
};

struct Point {
    float x, y;
};

// From a place on a page to the same place on its screen, which is `screenWidth` wide.
Point toScreen(Hold hold, float screenWidth, Point page);

// Touch, the D-pad and the Circle Pad, as the user sees them: up is always up.
Input turned(const Input& in, Hold hold);
}  // namespace zl
