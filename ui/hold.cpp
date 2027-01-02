#include "hold.h"

#include "gfx.h"
#include "ui.h"

namespace zl {
Point toScreen(Hold hold, float screenWidth, Point page) {
    switch (hold) {
        case Hold::RightHand: return {screenWidth - page.y, page.x};
        case Hold::LeftHand: return {page.y, float(kScreenHeight) - page.x};
        default: return page;
    }
}

static unsigned turnedKeys(unsigned keys, Hold hold) {
    static const struct {
        unsigned key, rightHand, leftHand;
    } kTurns[] = {
        {KeyUp, KeyLeft, KeyRight},
        {KeyDown, KeyRight, KeyLeft},
        {KeyLeft, KeyDown, KeyUp},
        {KeyRight, KeyUp, KeyDown},
        {KeyCircleUp, KeyCircleLeft, KeyCircleRight},
        {KeyCircleDown, KeyCircleRight, KeyCircleLeft},
        {KeyCircleLeft, KeyCircleDown, KeyCircleUp},
        {KeyCircleRight, KeyCircleUp, KeyCircleDown},
    };

    unsigned out = keys;
    for (auto& turn : kTurns)
        out &= ~turn.key;
    for (auto& turn : kTurns)
        if (keys & turn.key) out |= hold == Hold::RightHand ? turn.rightHand : turn.leftHand;
    return out;
}

Input turned(const Input& in, Hold hold) {
    if (hold == Hold::Normal) return in;
    Input out = in;
    out.down = turnedKeys(in.down, hold);
    out.repeat = turnedKeys(in.repeat, hold);
    if (hold == Hold::RightHand) {
        out.circleX = -in.circle;
        out.circle = in.circleX;
        out.x = in.y;
        out.y = kBottomWidth - 1 - in.x;
    } else {
        out.circleX = in.circle;
        out.circle = -in.circleX;
        out.x = kScreenHeight - 1 - in.y;
        out.y = in.x;
    }
    return out;
}
}  // namespace zl
