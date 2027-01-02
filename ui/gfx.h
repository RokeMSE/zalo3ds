// The few drawing calls that the interface needs. platform/3ds uses citro2d,
// host/shot.cpp draws the same screens into PNG files.
#pragma once
#include <cstdint>
#include <string>

#include "../core/picture.h"

namespace zl {
// The screens in the normal hold. ui/layout.h has the sizes of the pages.
constexpr int kTopWidth = 400, kBottomWidth = 320, kScreenHeight = 240;
constexpr int kLine = 17;      // from one line of text to the next
constexpr int kBaseline = 14;  // from the top of a line to its baseline

struct Gfx {
    virtual ~Gfx() = default;
    virtual void rect(float x, float y, float w, float h, uint32_t rgba) = 0;
    // Moves the text to whole pixels.
    virtual void text(float x, float y, const std::string& s, uint32_t rgba) = 0;
    virtual float advance(unsigned codepoint) = 0;          // in whole pixels
    virtual void setQr(const uint8_t* gray, int size) = 0;  // square, up to 256
    virtual void qr(float centerX, float centerY) = 0;      // the last setQr() image

    // Pictures stay in slots. The first slot holds up to 400 x 400 pixels, the others
    // up to 200 x 128.
    static constexpr int kSlots = 16;
    virtual void setPicture(int slot, const Picture& picture) = 0;
    virtual void picture(int slot, float x, float y) = 0;
};
}  // namespace zl
