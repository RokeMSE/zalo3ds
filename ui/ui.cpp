#include "ui.h"

#include <algorithm>
#include <cstdlib>
#include <ctime>

#include "../core/telex.h"
#include "qr.h"
#include "text.h"

namespace zl {
// Top screen
constexpr int kTitleHeight = 24, kPageHeight = kScreenHeight - kTitleHeight;
constexpr int kBubbleTextWidth = 260, kBubblePadding = 8;
constexpr int kQrSize = 200, kQrFrame = 240;
constexpr uint32_t kQrPaper = 0xffffffff;  // in each theme, or phones cannot read the code
// Bottom screen
constexpr int kRowHeight = 42, kTabHeight = 28, kListHeight = kScreenHeight - kTabHeight;
constexpr int kTabs = 3, kSettingsTab = 2;

const Ui::Area Ui::kSignOut{20, 170, 130, 38};
const Ui::Area Ui::kCancel{170, 170, 130, 38};
const Ui::Area Ui::kRetry{80, 170, 160, 38};
const Ui::Area Ui::kBack{8, 194, 96, 38};
const Ui::Area Ui::kTelex{112, 194, 96, 38};
const Ui::Area Ui::kSend{216, 194, 96, 38};
const Ui::Area Ui::kWriteArea{0, kTabHeight, kBottomWidth, 158};

Ui::Area Ui::rowArea(int row) {
    return {0, float(kTabHeight + row * kRowHeight), kBottomWidth, kRowHeight};
}

Ui::Area Ui::tabArea(int tab) {
    static const Area kAreas[kTabs] = {
        {0, 0, 110, kTabHeight}, {110, 0, 120, kTabHeight}, {230, 0, 90, kTabHeight}};
    return kAreas[tab];
}

// ---- Time -------------------------------------------------------------------

static int64_t localSeconds(int64_t ms) {
    return ms / 1000 + localOffsetSeconds();
}

static int64_t dayOf(int64_t ms) {
    return localSeconds(ms) / 86400;
}

static std::string formatTime(int64_t local, const char* format) {
    const time_t seconds = time_t(local);
    tm parts{};
    gmtime_r(&seconds, &parts);
    char text[48];
    strftime(text, sizeof text, format, &parts);
    return text;
}

static std::string clockText(int64_t ms) {
    return ms > 0 ? formatTime(localSeconds(ms), "%H:%M") : "";
}

static std::string clockOrDate(int64_t ms) {
    if (ms <= 0 || dayOf(ms) == dayOf(nowMs())) return clockText(ms);
    return formatTime(localSeconds(ms), "%d/%m");
}

// ---- State ------------------------------------------------------------------

Ui::Ui(Session& session, std::string settingsFile)
    : session_(session), settingsFile_(std::move(settingsFile)) {
    settings_.load(settingsFile_);
}

Ui::View Ui::view() const {
    if (confirmSignOut_) return View::SignOut;
    if (settingsOpen_) return View::Settings;
    switch (phase_) {
        case Phase::Starting:
        case Phase::ShowQr:
        case Phase::Scanned: return View::SigningIn;
        case Phase::TakenOver:
        case Phase::Failed: return View::Stopped;
        default: return open_.empty() ? View::List : View::Chat;
    }
}

void Ui::openChat(const std::string& key) {
    open_ = key;
    chatScroll_ = 0;
    session_.setOpen(key);
}

void Ui::showSettings(bool show) {
    settingsOpen_ = show;
    settingsRow_ = 0;
}

void Ui::setTyped(const std::string& text) {
    drafts_[open_] = text;
    invalidate();
}

std::string Ui::draftText() {
    return settings_.telex ? telex(typed()) : typed();
}

void Ui::refresh(Gfx& g) {
    const unsigned revision = session_.revision();
    if (revision == seen_) return;
    seen_ = revision;
    phase_ = session_.phase();
    status_ = readable(session_.status());
    if (phase_ == Phase::ShowQr) loadQr(g);
    if (open_.empty())
        loadRows();
    else
        layoutChat(g);
}

void Ui::loadQr(Gfx& g) {
    const unsigned id = session_.qrId();
    if (id == qrSeen_) return;
    qrSeen_ = id;
    std::vector<uint8_t> gray;
    int size = 0;
    haveQr_ = qrToGray(session_.qrPng(), kQrSize, gray, size);
    if (haveQr_) g.setQr(gray.data(), size);
}

void Ui::loadRows() {
    rows_ = contacts_ ? session_.contacts() : session_.threads();
    for (auto& row : rows_) {
        row.name = readable(row.name);
        row.preview = readable(row.preview);
    }
    // The list order changes with each message. Keep the same chat selected.
    for (size_t i = 0; i < rows_.size(); i++)
        if (rows_[i].key == selectedKey_) selected_ = int(i);
    selected_ = std::max(0, std::min(selected_, int(rows_.size()) - 1));
}

// ---- Chat layout ------------------------------------------------------------

void Ui::layoutChat(Gfx& g) {
    labels_.clear();
    boxes_.clear();
    height_ = 6;
    title_ = readable(session_.nameOf(open_));

    const bool group = isGroupKey(open_);
    int64_t day = -1;
    const Bubble* previous = nullptr;  // on the same day
    const auto bubbles = session_.bubbles(open_);
    for (auto& b : bubbles) {
        if (dayOf(b.ts) != day) {
            day = dayOf(b.ts);
            addDay(g, day);
            previous = nullptr;
        }
        const bool sameSender = previous && !previous->self && previous->sender == b.sender;
        if (group && !b.self && !b.sender.empty() && !sameSender) {
            labels_.push_back({fit(g, readable(b.sender), 280), 10, height_, colors().sender});
            height_ += kLine;
        }
        previous = &b;
        addBubble(g, b);
    }

    const std::string draft = readable(draftText());
    draftLines_.clear();
    if (!draft.empty()) draftLines_ = wrap(g, draft, 288, 200);
}

void Ui::addDay(Gfx& g, int64_t day) {
    const std::string date = formatTime(day * 86400, "%d/%m/%Y");
    labels_.push_back({date, (kTopWidth - widthOf(g, date)) / 2, height_, colors().gray});
    height_ += kLine + 4;
}

void Ui::addBubble(Gfx& g, const Bubble& b) {
    constexpr size_t kMaxLines = 60;
    const Theme& c = colors();
    const auto lines =
        wrap(g, b.recalled ? "Message recalled" : readable(b.text), kBubbleTextWidth, kMaxLines);
    std::string quote;
    if (!b.quote.empty()) quote = fit(g, readable("| " + b.quote), kBubbleTextWidth);

    float textWidth = widthOf(g, quote);
    for (auto& line : lines)
        textWidth = std::max(textWidth, widthOf(g, line));
    const size_t lineCount = lines.size() + (quote.empty() ? 0 : 1);
    const float w = textWidth + 2 * kBubblePadding + 1, h = float(lineCount * kLine + 8);
    const float x = b.self ? kTopWidth - 8 - w : 8;
    boxes_.push_back({{x, height_, w, h}, b.self ? c.mine : c.surface});

    float y = height_ + 4;
    const auto addLine = [&](const std::string& line, uint32_t color) {
        labels_.push_back({line, x + kBubblePadding, y, color});
        y += kLine;
    };
    if (!quote.empty()) addLine(quote, c.gray);
    for (auto& line : lines)
        addLine(line, b.recalled ? c.gray : c.ink);

    std::string state = clockText(b.ts);
    if (b.failed)
        state = "Not sent";
    else if (b.pending)
        state = "Sending...";
    const float stateX = b.self ? x - widthOf(g, state) - 6 : x + w + 6;
    labels_.push_back({state, stateX, height_ + h - kLine - 2, b.failed ? c.error : c.gray});
    height_ += h + 5;
}

// ---- Input ------------------------------------------------------------------

Action Ui::update(const Input& in, Gfx& g) {
    refresh(g);
    if (in.down & KeyStart) return Action::Quit;
    trackTouch(in);

    if (view() != View::SignOut && (in.down & KeySelect)) {
        const bool allowed = phase_ != Phase::ShowQr && phase_ != Phase::Starting;
        showSettings(allowed && !settingsOpen_);
        return Action::None;
    }
    switch (view()) {
        case View::SignOut: updateSignOut(in); break;
        case View::Settings: updateSettings(in); break;
        case View::SigningIn: break;
        case View::Stopped: updateStopped(in); break;
        case View::Chat: return updateChat(in);
        case View::List: updateList(in, g); break;
    }
    return Action::None;
}

void Ui::trackTouch(const Input& in) {
    constexpr int kDragStart = 6;
    tap_ = false;
    drag_ = 0;
    if (in.touching && !touching_) {
        startX_ = in.x;
        startY_ = lastY_ = in.y;
        dragged_ = false;
    } else if (in.touching) {
        if (std::abs(in.y - startY_) > kDragStart) dragged_ = true;
        if (dragged_) drag_ = float(in.y - lastY_);
        lastY_ = in.y;
    } else if (touching_) {
        tap_ = !dragged_;
    }
    touching_ = in.touching;
}

bool Ui::tapped(const Area& area) const {
    return tap_ && startX_ >= area.x && startX_ < area.x + area.w && startY_ >= area.y &&
           startY_ < area.y + area.h;
}

void Ui::updateSignOut(const Input& in) {
    if ((in.down & KeyA) || tapped(kSignOut)) {
        confirmSignOut_ = false;
        showSettings(false);
        open_.clear();
        drafts_.clear();
        session_.logout();
        invalidate();
    } else if ((in.down & KeyB) || tapped(kCancel)) {
        confirmSignOut_ = false;
    }
}

void Ui::updateSettings(const Input& in) {
    if (in.repeat & KeyDown) settingsRow_ = std::min(settingsRow_ + 1, SettingsRowCount - 1);
    if (in.repeat & KeyUp) settingsRow_ = std::max(settingsRow_ - 1, 0);
    if ((in.down & KeyB) || tapped(kBack)) {
        showSettings(false);
        return;
    }
    if (in.down & KeyA) changeSetting(settingsRow_);
    for (int row = 0; row < SettingsRowCount; row++)
        if (tapped(rowArea(row))) changeSetting(row);
}

void Ui::changeSetting(int row) {
    settingsRow_ = row;
    if (row == SignOutRow) {
        confirmSignOut_ = true;
        return;
    }
    if (row == TelexRow) settings_.telex = !settings_.telex;
    if (row == ThemeRow) settings_.nextTheme();
    settings_.save(settingsFile_);
    invalidate();
}

void Ui::updateStopped(const Input& in) {
    if ((in.down & KeyA) || tapped(kRetry)) session_.retry();
}

Action Ui::updateChat(const Input& in) {
    constexpr float kScrollStep = 2 * kLine;
    const float oldest = std::max(0.f, height_ - kPageHeight);
    if (in.repeat & KeyUp) chatScroll_ += kScrollStep;
    if (in.repeat & KeyDown) chatScroll_ -= kScrollStep;
    chatScroll_ = std::clamp(chatScroll_ + drag_, 0.f, oldest);

    if ((in.down & KeyB) || tapped(kBack)) {
        openChat("");
    } else if ((in.down & KeyY) || tapped(kTelex)) {
        changeSetting(TelexRow);
    } else if ((in.down & KeyX) || tapped(kWriteArea)) {
        return Action::Keyboard;
    } else if ((in.down & KeyA) || tapped(kSend)) {
        const std::string text = draftText();
        if (text.find_first_not_of(" \n\t") == std::string::npos) return Action::None;
        session_.send(open_, text);
        setTyped("");
        chatScroll_ = 0;
    }
    return Action::None;
}

void Ui::updateList(const Input& in, Gfx& g) {
    if (tapped(tabArea(kSettingsTab))) {
        showSettings(true);
        return;
    }
    if ((in.down & KeyL) || tapped(tabArea(0)))
        showTab(false, g);
    else if ((in.down & KeyR) || tapped(tabArea(1)))
        showTab(true, g);

    const int count = int(rows_.size());
    const int move = ((in.repeat & KeyDown) ? 1 : 0) - ((in.repeat & KeyUp) ? 1 : 0);
    if (count && move) {
        selected_ = std::clamp(selected_ + move, 0, count - 1);
        selectedKey_ = rows_[selected_].key;
        // Scroll until the row is in view.
        const float rowTop = float(selected_ * kRowHeight), rowBottom = rowTop + kRowHeight;
        scroll_ = std::max(std::min(scroll_, rowTop), rowBottom - kListHeight);
    }
    const float last = std::max(0.f, float(count * kRowHeight - kListHeight));
    scroll_ = std::clamp(scroll_ - drag_, 0.f, last);

    int chosen = count;
    if (tap_ && startY_ >= kTabHeight)
        chosen = int((startY_ - kTabHeight + scroll_) / kRowHeight);
    else if (in.down & KeyA)
        chosen = selected_;
    if (chosen >= count) return;
    selectedKey_ = rows_[chosen].key;
    openChat(selectedKey_);
    refresh(g);
}

void Ui::showTab(bool contacts, Gfx& g) {
    if (contacts == contacts_) return;
    contacts_ = contacts;
    selected_ = 0;
    selectedKey_.clear();
    scroll_ = 0;
    invalidate();
    refresh(g);
}

// ---- Top screen -------------------------------------------------------------

void Ui::top(Gfx& g) {
    if (phase_ == Phase::ShowQr && haveQr_) {
        g.rect(0, 0, kTopWidth, kScreenHeight, colors().paper);
        g.rect((kTopWidth - kQrFrame) / 2, 0, kQrFrame, kScreenHeight, kQrPaper);
        g.qr(kTopWidth / 2, kScreenHeight / 2);
        return;
    }
    const bool signingIn = phase_ == Phase::Scanned || phase_ == Phase::Starting;
    if (open_.empty() || signingIn)
        drawTitle(g);
    else
        drawMessages(g);
}

void Ui::drawTitle(Gfx& g) {
    const Theme& c = colors();
    g.rect(0, 0, kTopWidth, kScreenHeight, c.accent);
    drawCentered(g, 0, kTopWidth, 88, "Zalo client for New 3DS (unofficial...duh)", c.onAccent);
    float y = 116;
    for (auto& line : wrap(g, status_, 340, 4)) {
        drawCentered(g, 0, kTopWidth, y, line, c.softOnAccent);
        y += kLine;
    }
    if (phase_ == Phase::Online || phase_ == Phase::Reconnecting || phase_ == Phase::LoggingIn)
        drawCentered(g, 0, kTopWidth, 214, "SELECT: settings   START: exit", c.softOnAccent);
}

void Ui::drawMessages(Gfx& g) {
    const Theme& c = colors();
    g.rect(0, 0, kTopWidth, kScreenHeight, c.paper);
    // A short chat starts below the title. A long one ends at the bottom.
    const float shift =
        height_ < kPageHeight ? kTitleHeight : kScreenHeight - height_ + chatScroll_;
    for (auto& box : boxes_) {
        Area area = box.area;
        area.y += shift;
        if (area.y < kScreenHeight && area.y + area.h > kTitleHeight - 4)
            drawArea(g, area, box.color);
    }
    for (auto& label : labels_) {
        const float y = label.y + shift;
        if (y < kScreenHeight && y > 4) g.text(label.x, y, label.text, label.color);
    }
    if (labels_.empty()) g.text(12, 34, "No messages here yet.", c.gray);

    g.rect(0, 0, kTopWidth, kTitleHeight, c.accent);
    g.text(10, 3, fit(g, title_, 300), c.onAccent);
    const std::string state = phase_ == Phase::Online ? "" : "Offline";
    g.text(kTopWidth - 10 - widthOf(g, state), 3, state, c.onAccent);
}

// ---- Bottom screen ----------------------------------------------------------

void Ui::bottom(Gfx& g) {
    g.rect(0, 0, kBottomWidth, kScreenHeight, colors().paper);
    switch (view()) {
        case View::SignOut: drawSignOut(g); break;
        case View::Settings: drawSettings(g); break;
        case View::SigningIn: drawSigningIn(g); break;
        case View::Stopped: drawStopped(g); break;
        case View::Chat: drawDraft(g); break;
        case View::List: drawList(g); break;
    }
}

void Ui::drawText(Gfx& g, const std::string& s, float y, size_t maxLines, uint32_t color) {
    for (auto& line : wrap(g, s, 290, maxLines)) {
        g.text(15, y, line, color);
        y += kLine;
    }
}

void Ui::drawArea(Gfx& g, const Area& area, uint32_t color) {
    g.rect(area.x, area.y, area.w, area.h, color);
}

void Ui::drawButton(Gfx& g, const Area& area, const char* label, bool strong) {
    const Theme& c = colors();
    drawArea(g, area, strong ? c.accent : c.surface);
    drawCentered(g, area.x, area.w, area.y + 10, label, strong ? c.onAccent : c.ink);
}

void Ui::drawSignOut(Gfx& g) {
    drawText(g,
             "Sign out of this console?\n\n"
             "This deletes the saved session from the SD card. To end the session on Zalo's side "
             "too, remove the device in Zalo on your phone.",
             24, 8, colors().ink);
    drawButton(g, kSignOut, "A  Sign out", true);
    drawButton(g, kCancel, "B  Cancel", false);
}

void Ui::drawSettings(Gfx& g) {
    const Theme& c = colors();
    g.rect(0, 0, kBottomWidth, kTabHeight, c.accent);
    drawCentered(g, 0, kBottomWidth, 5, "Settings", c.onAccent);

    const auto drawSetting = [&](int row, const std::string& name, const std::string& value) {
        Area area = rowArea(row);
        area.h -= 1;  // a line between the rows
        drawArea(g, area, row == settingsRow_ ? c.picked : c.surface);
        g.text(12, area.y + 12, name, c.ink);
        g.text(kBottomWidth - 12 - widthOf(g, value), area.y + 12, value, c.gray);
    };
    drawSetting(TelexRow, "Telex typing", settings_.telex ? "On" : "Off");
    drawSetting(ThemeRow, "Colours", c.name);
    drawSetting(SignOutRow, "Sign out", "");

    drawButton(g, kBack, "B  Back", false);
    g.text(kBack.x + kBack.w + 12, kBack.y + 10, "A  Change", c.gray);
}

void Ui::drawSigningIn(Gfx& g) {
    const Theme& c = colors();
    drawText(g, status_, 24, 4, c.ink);
    if (phase_ == Phase::ShowQr)
        drawText(g,
                 "1. Open Zalo on your phone.\n"
                 "2. Tap the QR icon at the top.\n"
                 "3. Scan the top screen.\n"
                 "4. Confirm the sign-in.\n\n"
                 "*Unofficial client: Zalo can lock accounts that use one. Use at your own risk."
                 "If you lose access, remove this device from Zalo on your phone to regain access to your account.",
                 58, 9, c.gray);
    drawText(g, "START: exit", 214, 1, c.gray);
}

void Ui::drawStopped(Gfx& g) {
    const Theme& c = colors();
    const bool failed = phase_ == Phase::Failed;
    drawText(g, status_, 24, 5, c.ink);
    if (!failed)
        drawText(g, "Zalo allows one web session at a time. Continue here to close the other one.",
                 76, 4, c.gray);
    drawButton(g, kRetry, failed ? "A  Try again" : "A  Use here", true);
    drawText(g, "SELECT: settings   START: exit", 214, 1, c.gray);
}

void Ui::drawDraft(Gfx& g) {
    constexpr size_t kVisibleLines = 8;
    const Theme& c = colors();
    g.rect(0, 0, kBottomWidth, kTabHeight, c.surface);
    g.text(10, 5, "Message", c.ink);
    const std::string hint = "Up/Down: scroll";
    g.text(kBottomWidth - 10 - widthOf(g, hint), 5, hint, c.gray);

    g.rect(8, 36, kBottomWidth - 16, 150, c.surface);
    if (draftLines_.empty()) g.text(16, 42, "Touch here or press X to write", c.gray);
    // Show the end of a long text.
    const size_t count = draftLines_.size(), first = count - std::min(count, kVisibleLines);
    for (size_t i = first; i < count; i++)
        g.text(16, 42 + float(i - first) * kLine, draftLines_[i], c.ink);

    drawButton(g, kBack, "B  Back", false);
    drawButton(g, kTelex, settings_.telex ? "Y  Telex on" : "Y  Telex off", false);
    drawButton(g, kSend, "A  Send", true);
}

void Ui::drawList(Gfx& g) {
    for (int i = 0; i < int(rows_.size()); i++) {
        const float y = rowArea(i).y - scroll_;
        if (y > kTabHeight - kRowHeight && y < kScreenHeight)
            drawRow(g, rows_[i], y, i == selected_);
    }
    if (rows_.empty())
        drawText(g, contacts_ ? "Loading contacts..." : "No chats yet. Press R for your contacts.",
                 kTabHeight + 16, 3, colors().gray);
    drawTabs(g);  // last: it covers a row that is partly out of view
}

void Ui::drawRow(Gfx& g, const ThreadRow& row, float y, bool selected) {
    constexpr float kRight = kBottomWidth - 12;
    const Theme& c = colors();
    g.rect(0, y, kBottomWidth, kRowHeight - 1, selected ? c.picked : c.surface);

    const std::string when = clockOrDate(row.ts);
    const float whenWidth = widthOf(g, when);
    g.text(12, y + 3, fit(g, row.name, 285 - whenWidth), c.ink);
    g.text(kRight - whenWidth, y + 3, when, c.gray);

    float badge = 0;
    if (row.unread) {
        const std::string count = row.unread > 99 ? "99+" : std::to_string(row.unread);
        badge = widthOf(g, count) + 10;
        g.rect(kRight - badge, y + 22, badge, 16, c.alert);
        g.text(kRight - badge + 5, y + 21, count, c.onAlert);
    }
    g.text(12, y + 21, fit(g, row.preview, 288 - badge), row.unread ? c.ink : c.gray);
}

void Ui::drawTabs(Gfx& g) {
    static const char* const kLabels[kTabs] = {"L  Chats", "Contacts  R", "Settings"};
    const Theme& c = colors();
    for (int tab = 0; tab < kTabs; tab++) {
        const Area area = tabArea(tab);
        const bool active = tab == (contacts_ ? 1 : 0);
        drawArea(g, area, active ? c.accent : c.line);
        drawCentered(g, area.x, area.w, 5, kLabels[tab], active ? c.onAccent : c.ink);
    }
}
}  // namespace zl
