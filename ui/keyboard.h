// The keyboard on the touch screen while the console is a book.
#pragma once
#include <string>
#include <vector>

#include "gfx.h"
#include "layout.h"
#include "settings.h"

namespace zl {
class Keyboard {
public:
    static constexpr char kDelete = '\b';

    explicit Keyboard(const Area& area);

    // `began`: the stylus touches the screen since this frame.
    // Returns a letter, '\n' or kDelete. 0: nothing to do.
    char update(bool began, bool touching, int x, int y);
    void draw(Gfx& g, const Theme& colors) const;

private:
    enum class Shift { Off, Once, Locked };

    // Keys that change the keyboard
    static constexpr char kShift = 1, kSymbols = 2;

    struct Key {
        char key;
        Area area;
    };

    std::vector<Key> makeKeys(const char* const (&rows)[4], bool symbols) const;
    const Key* keyAt(int x, int y) const;
    std::string labelOf(char key) const;
    char press(char key);

    Area area_;
    std::vector<Key> letterKeys_, symbolKeys_;
    bool symbols_ = false;
    Shift shift_ = Shift::Off;
    const Key* held_ = nullptr;
    int heldFrames_ = 0;
};
}  // namespace zl
