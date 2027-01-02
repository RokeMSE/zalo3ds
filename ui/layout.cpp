#include "layout.h"

#include "gfx.h"

namespace zl {
static Layout widePages() {
    Layout p{};
    p.topWidth = kTopWidth;
    p.topHeight = kScreenHeight;
    p.bottomWidth = kBottomWidth;
    p.bottomHeight = kScreenHeight;
    p.bubbleTextWidth = 260;
    p.signOut = {20, 170, 130, 38};
    p.cancel = {170, 170, 130, 38};
    p.retry = {80, 170, 160, 38};
    p.left = {8, 194, 96, 38};
    p.middle = {112, 194, 96, 38};
    p.right = {216, 194, 96, 38};
    p.tabs[0] = {0, 0, 110, kTabHeight};
    p.tabs[1] = {110, 0, 120, kTabHeight};
    p.tabs[2] = {230, 0, 90, kTabHeight};
    p.photo = {156, 0, 73, kTabHeight};
    p.mention = {230, 0, 90, kTabHeight};
    p.draft = {8, 36, 304, 150};
    p.write = {0, kTabHeight, kBottomWidth, 158};
    return p;
}

static Layout tallPages() {
    Layout p{};
    p.tall = true;
    p.topWidth = kScreenHeight;
    p.topHeight = kTopWidth;
    p.bottomWidth = kScreenHeight;
    p.bottomHeight = kBottomWidth;
    p.bubbleTextWidth = 200;
    p.signOut = {8, 270, 108, 38};
    p.cancel = {124, 270, 108, 38};
    p.retry = {40, 230, 160, 38};
    p.left = {4, 279, 76, 38};
    p.middle = {82, 279, 76, 38};
    p.right = {160, 279, 76, 38};
    p.tabs[0] = {0, 0, 76, kTabHeight};
    p.tabs[1] = {76, 0, 90, kTabHeight};
    p.tabs[2] = {166, 0, 74, kTabHeight};
    p.photo = {76, 0, 73, kTabHeight};
    p.mention = {150, 0, 90, kTabHeight};
    p.draft = {8, 32, 224, 76};
    p.keys = {0, 112, kScreenHeight, 165};
    return p;
}

const Layout& Layout::of(Hold hold) {
    static const Layout kWide = widePages(), kTall = tallPages();
    return hold == Hold::Normal ? kWide : kTall;
}
}  // namespace zl
