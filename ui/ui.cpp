#include "ui.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <ctime>

#include "../core/telex.h"
#include "../core/version.h"
#include "qr.h"
#include "text.h"

namespace zl {
// Top screen
constexpr int kTitleHeight = 24;
constexpr int kBubblePadding = 8;
constexpr int kPhotoGap = 5;     // between a photo and its text
constexpr int kMentionMark = 3;  // the bar on a message that mentions the user
constexpr int kQrSize = 200, kQrFrame = 240;
constexpr uint32_t kQrPaper = 0xffffffff;  // in each theme, or phones cannot read the code
// Bottom screen
constexpr int kRowHeight = 42, kSettingHeight = 40;
constexpr int kTabs = 3, kSettingsTab = 2;

constexpr Area kBarBack{0, 0, 90, kTabHeight};  // "B  Back" in the bar

static float rowTop(int row) {
    return float(kTabHeight + row * kRowHeight);
}

float Ui::chatHeight() const {
    return float(page().topHeight - kTitleHeight);
}

float Ui::listHeight() const {
    return float(page().bottomHeight - kTabHeight);
}

Area Ui::settingArea(int row) const {
    return {0, float(kTabHeight + row * kSettingHeight), float(page().bottomWidth), kSettingHeight};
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

Ui::Ui(Session& session, Photos& photos, std::string settingsFile)
    : session_(session), photos_(photos), settingsFile_(std::move(settingsFile)) {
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
        default: break;
    }
    if (open_.empty()) return View::List;
    if (openPhoto() >= 0) return View::Photo;
    return mentionOpen_ ? View::Mention : View::Chat;
}

void Ui::openChat(const std::string& key) {
    open_ = key;
    openPhoto_.clear();
    mentionOpen_ = false;
    shown_.clear();
    photos_.forgetFailures();  // try them again
    chatScroll_ = 0;
    newBelow_ = false;
    places_.clear();
    session_.setOpen(key);
}

void Ui::showSettings(bool show) {
    settingsOpen_ = show;
    settingsRow_ = 0;
}

void Ui::setTyped(const std::string& text) {
    drafts_[open_].typed = text;
    invalidate();
}

MessageText Ui::message() {
    return drafts_[open_].finish(settings_.telex);
}

void Ui::refresh(Gfx& g) {
    const unsigned revision = session_.revision();
    if (draftChanged_ && !open_.empty()) layoutDraft(g);
    if (revision == seen_) return;
    seen_ = revision;
    phase_ = session_.phase();
    status_ = readable(session_.status());
    if (phase_ == Phase::ShowQr) loadQr(g);
    if (open_.empty())
        loadRows();
    else
        layoutChat(g);
    if (mentionOpen_) loadPeople();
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
        if (rows_[i].key == selectedKey_) cursor_.row = int(i);
    cursor_.row = std::max(0, std::min(cursor_.row, int(rows_.size()) - 1));
}

void Ui::loadPeople() {
    MemberList list = session_.members(open_);
    people_ = std::move(list.people);
    people_.insert(people_.begin(), {kEveryone, "All"});
    if (list.loading)
        peopleStatus_ = "Loading the members...";
    else
        peopleStatus_ = list.failed ? "Zalo did not send all members. Go back and try again." : "";
}

// ---- Chat layout ------------------------------------------------------------

void Ui::layoutChat(Gfx& g) {
    const std::vector<Place> before = std::move(places_);
    const float viewTop = height_ - chatHeight() - chatScroll_;
    places_.clear();
    shown_.clear();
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
            const float nameWidth = std::min(280.f, float(page().topWidth - 20));
            labels_.push_back(
                {fit(g, readable(b.sender), nameWidth), 10, height_, colors().sender});
            height_ += kLine;
        }
        previous = &b;
        places_.push_back({b.id, height_});
        addBubble(g, b);
    }
    if (chatScroll_ > 0 && !before.empty() && !places_.empty()) {
        keepPlace(before, viewTop);
        if (before.back().id != places_.back().id && !bubbles.back().self) newBelow_ = true;
    }
    layoutDraft(g);
}

void Ui::layoutDraft(Gfx& g) {
    draftChanged_ = false;
    const MessageText written = message();
    const std::string draft = readable(written.text);
    draftMentions_ = written.mentions.size();
    draftLines_.clear();
    if (!draft.empty()) draftLines_ = wrap(g, draft, page().draft.w - 16, 200);
}

// Messages can come and go above and below. Leaves the ones that the user reads where they are.
void Ui::keepPlace(const std::vector<Place>& before, float viewTop) {
    auto old = std::find_if(before.begin(), before.end(), [&](auto& p) { return p.y >= viewTop; });
    if (old == before.end()) --old;  // one long message fills the screen
    for (; old != before.end(); ++old) {
        const auto now =
            std::find_if(places_.begin(), places_.end(), [&](auto& p) { return p.id == old->id; });
        if (now == places_.end()) continue;
        chatScroll_ = height_ - chatHeight() - (viewTop + now->y - old->y);
        return;
    }
}

void Ui::addDay(Gfx& g, int64_t day) {
    const std::string date = formatTime(day * 86400, "%d/%m/%Y");
    labels_.push_back({date, (page().topWidth - widthOf(g, date)) / 2, height_, colors().gray});
    height_ += kLine + 4;
}

void Ui::addBubble(Gfx& g, const Bubble& b) {
    constexpr size_t kMaxLines = 60;
    const Theme& c = colors();
    const float pageWidth = float(page().topWidth), textWidth = float(page().bubbleTextWidth);
    const bool hasPhoto = !b.photo.thumb.empty() && !b.recalled;
    const Area photo = hasPhoto ? photoArea(b.photo) : Area{};
    std::vector<std::string> lines;
    if (b.recalled)
        lines = {"Message recalled"};
    else if (!hasPhoto || !b.photo.caption.empty())
        lines = wrap(g, readable(hasPhoto ? b.photo.caption : b.text), textWidth, kMaxLines);
    std::string quote;
    if (!b.quote.empty()) quote = fit(g, readable("| " + b.quote), textWidth);

    float contentWidth = std::max(photo.w, widthOf(g, quote));
    for (auto& line : lines)
        contentWidth = std::max(contentWidth, widthOf(g, line));
    const size_t lineCount = lines.size() + (quote.empty() ? 0 : 1);
    const float photoHeight = hasPhoto ? photo.h + (lines.empty() ? 8 : 4 + kPhotoGap) : 0;
    const float w = contentWidth + 2 * kBubblePadding + 1,
                h = float(lineCount * kLine + 8) + photoHeight;
    const float x = b.self ? pageWidth - 8 - w : 8;
    boxes_.push_back({{x, height_, w, h}, b.self ? c.mine : c.surface});
    if (b.mentionsMe) boxes_.push_back({{x, height_, kMentionMark, h}, c.accent});

    float y = height_ + 4;
    const auto addLine = [&](const std::string& line, uint32_t color) {
        labels_.push_back({line, x + kBubblePadding, y, color});
        y += kLine;
    };
    if (!quote.empty()) addLine(quote, c.gray);
    if (hasPhoto) {
        shown_.push_back({b.id,
                          {b.photo.thumb, PhotoSize::Chat},
                          {b.photo.full, page().tall ? PhotoSize::Tall : PhotoSize::Wide},
                          b.self ? "You" : b.sender,
                          b.photo.caption,
                          b.ts,
                          {x + kBubblePadding, y + 4, photo.w, photo.h}});
        y += 4 + photo.h + kPhotoGap;
    }
    for (auto& line : lines)
        addLine(line, b.recalled ? c.gray : c.ink);

    std::string state = clockText(b.ts);
    if (b.failed)
        state = "Not sent";
    else if (b.pending)
        state = "Sending...";
    const float stateWidth = widthOf(g, state);
    float stateX = b.self ? x - stateWidth - 6 : x + w + 6, stateY = height_ + h - kLine - 2;
    height_ += h + 5;
    if (w + stateWidth + 20 > pageWidth) {  // not enough space at the side: go below
        stateX = b.self ? pageWidth - 8 - stateWidth : 8;
        stateY += kLine + 2;
        height_ += kLine - 1;
    }
    labels_.push_back({state, stateX, stateY, b.failed ? c.error : c.gray});
}

// ---- Photos -----------------------------------------------------------------

// The size of a photo in the chat. Before it is there, this is what the message says.
Area Ui::photoArea(const Photo& photo) const {
    constexpr float kUnknownWidth = 160, kUnknownHeight = 120, kSmallest = 24;
    const auto known = photoSizes_.find(photo.thumb);
    if (known != photoSizes_.end())
        return {0, 0, float(known->second.first), float(known->second.second)};
    if (photo.width < 1 || photo.height < 1) return {0, 0, kUnknownWidth, kUnknownHeight};
    const float width = float(photo.width), height = float(photo.height);
    const float scale = std::min({Photos::kChatWidth / width, Photos::kChatHeight / height, 1.f});
    return {0, 0, std::round(std::max(width * scale, kSmallest)),
            std::round(std::max(height * scale, kSmallest))};
}

int Ui::slotOf(const PhotoKey& key) const {
    for (int i = 0; i < Gfx::kSlots; i++)
        if (slots_[i].usedAt && slots_[i].key == key) return i;
    return -1;
}

int Ui::openPhoto() const {
    if (openPhoto_.empty()) return -1;
    for (size_t i = 0; i < shown_.size(); i++)
        if (shown_[i].id == openPhoto_) return int(i);
    return -1;  // recalled
}

// The lowest photo that the user sees, or the one that is next to the view.
int Ui::photoInView() const {
    int found = shown_.empty() ? -1 : 0;
    for (size_t i = 0; i < shown_.size(); i++)
        if (shown_[i].area.y + chatTop() < float(page().topHeight)) found = int(i);
    return found;
}

// Gives new pictures to Gfx. A small one replaces the one that was not in use for longest.
void Ui::storePhotos(Gfx& g) {
    PhotoKey key;
    Picture picture;
    while (photos_.take(key, picture)) {
        int slot = 0;  // for the large one
        if (key.size == PhotoSize::Chat) {
            slot = 1;
            for (int i = 2; i < Gfx::kSlots; i++)
                if (slots_[i].usedAt < slots_[slot].usedAt) slot = i;
            const std::pair<int, int> size{picture.width, picture.height};
            if (photoSizes_[key.url] != size) {
                photoSizes_[key.url] = size;
                invalidate();  // the message can need another size
            }
        }
        g.setPicture(slot, picture);
        slots_[slot] = {key, picture.width, picture.height, frame_};
    }
}

// Asks for the photos that are in view or near it.
void Ui::updatePhotos(Gfx& g) {
    constexpr float kNear = 200;
    frame_++;
    storePhotos(g);
    std::vector<PhotoKey> missing;
    const auto need = [&](const PhotoKey& key) {
        const int slot = slotOf(key);
        if (slot < 0)
            missing.push_back(key);
        else
            slots_[slot].usedAt = frame_;
    };
    const int open = openPhoto();
    if (open >= 0) {
        need(shown_[open].large);
        need(shown_[open].small);  // to show until the large one is there
    }
    int free = Gfx::kSlots - 2;                 // without the large one and its small one
    for (size_t i = shown_.size(); i-- > 0;) {  // the newest first
        const float y = shown_[i].area.y + chatTop();
        const bool near =
            y < float(page().topHeight) + kNear && y + shown_[i].area.h > kTitleHeight - kNear;
        if (near && free-- > 0) need(shown_[i].small);
    }
    photos_.want(std::move(missing));
}

// Draws a photo in the middle of an area. False if it is not there yet.
bool Ui::drawPicture(Gfx& g, const PhotoKey& key, const Area& area) {
    const int slot = slotOf(key);
    if (slot < 0) return false;
    g.picture(slot, area.x + std::floor((area.w - float(slots_[slot].width)) / 2),
              area.y + std::floor((area.h - float(slots_[slot].height)) / 2));
    return true;
}

// ---- Input ------------------------------------------------------------------

Action Ui::update(const Input& reported, Gfx& g) {
    const Input in = turned(reported, settings_.hold);
    refresh(g);
    updatePhotos(g);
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
        case View::Mention: updateMention(in); break;
        case View::Photo: updatePhoto(in); break;
        case View::List: updateList(in, g); break;
    }
    return Action::None;
}

void Ui::trackTouch(const Input& in) {
    constexpr int kDragStart = 6;
    tap_ = false;
    drag_ = 0;
    began_ = in.touching && !touching_;
    if (began_) {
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

static int step(const Input& in) {
    return (in.repeat & (KeyDown | KeyCircleDown) ? 1 : 0) -
           (in.repeat & (KeyUp | KeyCircleUp) ? 1 : 0);
}

void Ui::updateSignOut(const Input& in) {
    if ((in.down & KeyA) || tapped(page().signOut)) {
        confirmSignOut_ = false;
        showSettings(false);
        open_.clear();
        drafts_.clear();
        shown_.clear();
        photoSizes_.clear();
        std::fill(std::begin(slots_), std::end(slots_), Slot{});
        session_.logout();
        invalidate();
    } else if ((in.down & KeyB) || tapped(page().cancel)) {
        confirmSignOut_ = false;
    }
}

void Ui::updateSettings(const Input& in) {
    settingsRow_ = std::clamp(settingsRow_ + step(in), 0, SettingsRowCount - 1);
    if ((in.down & KeyB) || tapped(page().left)) {
        showSettings(false);
        return;
    }
    if (in.down & KeyA) changeSetting(settingsRow_);
    for (int row = 0; row < SettingsRowCount; row++)
        if (tapped(settingArea(row))) changeSetting(row);
}

void Ui::changeSetting(int row) {
    settingsRow_ = row;
    if (row == SignOutRow) {
        confirmSignOut_ = true;
        return;
    }
    if (row == TelexRow) settings_.telex = !settings_.telex;
    if (row == ThemeRow) settings_.nextTheme();
    if (row == HoldRow) changeHold();
    settings_.save(settingsFile_);
    invalidate();
}

// The pages have another size now, so the old places in them mean nothing.
void Ui::changeHold() {
    settings_.nextHold();
    chatScroll_ = 0;
    newBelow_ = false;
    showRow(cursor_);
    showRow(peopleCursor_);
}

void Ui::updateStopped(const Input& in) {
    if ((in.down & KeyA) || tapped(page().retry)) session_.retry();
}

Action Ui::updateChat(const Input& in) {
    constexpr float kScrollStep = 2 * kLine;
    constexpr float kCircleSpeed = 16;  // pixels in a frame, with the pad at its edge
    const float oldest = std::max(0.f, height_ - chatHeight());
    const Layout& p = page();
    if (p.tall) {
        if (startY_ >= p.keys.y) drag_ = 0;  // the stylus types there
        if (const char key = keyboard_.update(began_, in.touching, in.x, in.y)) type(key);
    }
    if (in.repeat & KeyUp) chatScroll_ += kScrollStep;
    if (in.repeat & KeyDown) chatScroll_ -= kScrollStep;
    // The square makes small movements slow and exact.
    chatScroll_ += kCircleSpeed * in.circle * std::abs(in.circle);
    chatScroll_ = std::clamp(chatScroll_ + drag_, 0.f, oldest);
    if (chatScroll_ == 0) newBelow_ = false;

    if ((in.down & KeyB) || tapped(p.left)) {
        openChat("");
    } else if ((in.down & KeyY) || tapped(p.middle)) {
        changeSetting(TelexRow);
    } else if ((in.down & KeyX) || tapped(p.write)) {
        return Action::Keyboard;
    } else if (isGroupKey(open_) && ((in.down & KeyR) || tapped(p.mention))) {
        mentionOpen_ = true;
        peopleCursor_ = {};
        session_.loadMembers(open_);
        loadPeople();
    } else if (!shown_.empty() && ((in.down & KeyL) || tapped(p.photo))) {
        openPhoto_ = shown_[photoInView()].id;
    } else if ((in.down & KeyA) || tapped(p.right)) {
        const MessageText written = message();
        if (written.text.find_first_not_of(" \n\t") == std::string::npos) return Action::None;
        session_.send(open_, written.text, written.mentions);
        setTyped("");
        chatScroll_ = 0;
    }
    return Action::None;
}

void Ui::type(char key) {
    constexpr size_t kLongest = 1000;  // as on the system keyboard
    Draft& draft = drafts_[open_];
    if (key == Keyboard::kDelete)
        draft.deleteLast();
    else if (draft.typed.size() < kLongest)
        draft.typed += key;
    draftChanged_ = true;
}

void Ui::updateMention(const Input& in) {
    const int kPage = int(listHeight()) / kRowHeight - 1;
    if ((in.down & KeyB) || tapped(kBarBack)) {
        mentionOpen_ = false;
        return;
    }
    const int page = ((in.repeat & KeyR) ? kPage : 0) - ((in.repeat & KeyL) ? kPage : 0);
    const int chosen = updateRows(in, peopleCursor_, int(people_.size()), page ? page : step(in));
    if (chosen < 0) return;
    drafts_[open_].mention(people_[chosen].id, people_[chosen].name);
    mentionOpen_ = false;
    invalidate();
}

void Ui::updatePhoto(const Input& in) {
    if ((in.down & KeyB) || tapped(page().left)) {
        openPhoto_.clear();
        return;
    }
    int move = step(in);
    if (tapped(page().middle)) move = -1;
    if (tapped(page().right)) move = 1;
    const int next = std::clamp(openPhoto() + move, 0, int(shown_.size()) - 1);
    openPhoto_ = shown_[next].id;
}

// Scrolls until the selected row is in view.
void Ui::showRow(Cursor& cursor) const {
    const float rowTop = float(cursor.row * kRowHeight), rowBottom = rowTop + kRowHeight;
    cursor.scroll = std::max(std::min(cursor.scroll, rowTop), rowBottom - listHeight());
    cursor.scroll = std::max(cursor.scroll, 0.f);
}

// Moves and scrolls a list of rows. Returns the row that the user chooses, or -1.
int Ui::updateRows(const Input& in, Cursor& cursor, int count, int move) {
    if (count && move) {
        cursor.row = std::clamp(cursor.row + move, 0, count - 1);
        showRow(cursor);
    }
    const float last = std::max(0.f, float(count * kRowHeight) - listHeight());
    cursor.scroll = std::clamp(cursor.scroll - drag_, 0.f, last);

    int chosen = -1;
    if (tap_ && startY_ >= kTabHeight)
        chosen = int((startY_ - kTabHeight + cursor.scroll) / kRowHeight);
    else if (in.down & KeyA)
        chosen = cursor.row;
    return chosen < count ? chosen : -1;
}

void Ui::updateList(const Input& in, Gfx& g) {
    if (tapped(page().tabs[kSettingsTab])) {
        showSettings(true);
        return;
    }
    if ((in.down & KeyL) || tapped(page().tabs[0]))
        showTab(false, g);
    else if ((in.down & KeyR) || tapped(page().tabs[1]))
        showTab(true, g);

    const int count = int(rows_.size());
    const int move = step(in);
    const int chosen = updateRows(in, cursor_, count, move);
    if (count && move) selectedKey_ = rows_[cursor_.row].key;
    if (chosen < 0) return;
    selectedKey_ = rows_[chosen].key;
    openChat(selectedKey_);
    refresh(g);
}

void Ui::showTab(bool contacts, Gfx& g) {
    if (contacts == contacts_) return;
    contacts_ = contacts;
    cursor_ = {};
    selectedKey_.clear();
    invalidate();
    refresh(g);
}

// ---- Top screen -------------------------------------------------------------

void Ui::top(Gfx& g) {
    const float width = float(page().topWidth), height = float(page().topHeight);
    if (phase_ == Phase::ShowQr && haveQr_) {
        g.rect(0, 0, width, height, colors().paper);
        g.rect((width - kQrFrame) / 2, (height - kQrFrame) / 2, kQrFrame, kQrFrame, kQrPaper);
        g.qr(width / 2, height / 2);
        return;
    }
    const bool signingIn = phase_ == Phase::Scanned || phase_ == Phase::Starting;
    if (open_.empty() || signingIn)
        drawTitle(g);
    else if (view() == View::Photo)
        drawPhoto(g);
    else
        drawMessages(g);
}

void Ui::drawTitle(Gfx& g) {
    const Theme& c = colors();
    const float width = float(page().topWidth), height = float(page().topHeight);
    g.rect(0, 0, width, height, c.accent);
    float y = height / 2 - 32;
    for (auto& line : wrap(g, "Zalo client for 3DS (unofficial...duh)", width - 20, 2)) {
        drawCentered(g, 0, width, y, line, c.onAccent);
        y += kLine;
    }
    y += 11;
    for (auto& line : wrap(g, status_, width - 60, page().tall ? 8 : 4)) {
        drawCentered(g, 0, width, y, line, c.softOnAccent);
        y += kLine;
    }
    if (phase_ == Phase::Online || phase_ == Phase::Reconnecting || phase_ == Phase::LoggingIn)
        drawCentered(g, 0, width, height - 26, "SELECT: settings   START: exit", c.softOnAccent);
}

// A short chat starts below the title. A long one ends at the bottom.
float Ui::chatTop() const {
    if (height_ < chatHeight()) return kTitleHeight;
    return float(page().topHeight) - height_ + std::round(chatScroll_);
}

void Ui::drawPhoto(Gfx& g) {
    constexpr uint32_t kBlack = 0x000000ff, kLight = 0xd0d0d0ff;
    const Area screen{0, 0, float(page().topWidth), float(page().topHeight)};
    const Shown& photo = shown_[openPhoto()];
    drawArea(g, screen, kBlack);
    if (drawPicture(g, photo.large, screen)) return;
    const bool preview = drawPicture(g, photo.small, screen);
    const char* status = photos_.failed(photo.large) ? "The photo did not load" : "Loading...";
    const float y = preview ? screen.h - 24 : std::floor((screen.h - kLine) / 2);
    drawCentered(g, 0, screen.w, y, status, kLight);
}

void Ui::drawMessages(Gfx& g) {
    const Theme& c = colors();
    const float width = float(page().topWidth), height = float(page().topHeight);
    g.rect(0, 0, width, height, c.paper);
    const float shift = chatTop();
    for (auto& box : boxes_) {
        Area area = box.area;
        area.y += shift;
        if (area.y < height && area.y + area.h > kTitleHeight - 4) drawArea(g, area, box.color);
    }
    for (auto& photo : shown_) {
        Area area = photo.area;
        area.y += shift;
        if (area.y >= height || area.y + area.h <= kTitleHeight) continue;
        if (drawPicture(g, photo.small, area)) continue;
        drawArea(g, area, c.line);
        const char* status = photos_.failed(photo.small) ? "No photo" : "Loading...";
        const float y = area.y + std::floor((area.h - kLine) / 2);
        if (area.w > widthOf(g, status) && y > 4)
            drawCentered(g, area.x, area.w, y, status, c.gray);
    }
    for (auto& label : labels_) {
        const float y = label.y + shift;
        if (y < height && y > 4) g.text(label.x, y, label.text, label.color);
    }
    if (labels_.empty()) g.text(12, 34, "No messages here yet.", c.gray);
    if (newBelow_) {
        const Area notice{(width - 150) / 2, height - 24, 150, 20};
        drawArea(g, notice, c.accent);
        drawCentered(g, notice.x, notice.w, notice.y + 1, "New message below", c.onAccent);
    }

    g.rect(0, 0, width, kTitleHeight, c.accent);
    g.text(10, 3, fit(g, title_, width - 100), c.onAccent);
    const std::string state = phase_ == Phase::Online ? "" : "Offline";
    g.text(width - 10 - widthOf(g, state), 3, state, c.onAccent);
}

// ---- Bottom screen ----------------------------------------------------------

void Ui::bottom(Gfx& g) {
    g.rect(0, 0, float(page().bottomWidth), float(page().bottomHeight), colors().paper);
    switch (view()) {
        case View::SignOut: drawSignOut(g); break;
        case View::Settings: drawSettings(g); break;
        case View::SigningIn: drawSigningIn(g); break;
        case View::Stopped: drawStopped(g); break;
        case View::Chat: drawDraft(g); break;
        case View::Mention: drawMention(g); break;
        case View::Photo: drawPhotoInfo(g); break;
        case View::List: drawList(g); break;
    }
}

float Ui::drawText(Gfx& g, const std::string& s, float y, size_t maxLines, uint32_t color) {
    for (auto& line : wrap(g, s, float(page().bottomWidth - 30), maxLines)) {
        g.text(15, y, line, color);
        y += kLine;
    }
    return y;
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
             24, page().tall ? 14 : 8, colors().ink);
    drawButton(g, page().signOut, "A  Sign out", true);
    drawButton(g, page().cancel, "B  Cancel", false);
}

void Ui::drawSettings(Gfx& g) {
    const Theme& c = colors();
    const Layout& p = page();
    const float width = float(p.bottomWidth);
    g.rect(0, 0, width, kTabHeight, c.accent);
    drawCentered(g, 0, width, 5, "Settings", c.onAccent);

    const auto drawSetting = [&](int row, const std::string& name, const std::string& value) {
        Area area = settingArea(row);
        area.h -= 1;  // a line between the rows
        drawArea(g, area, row == settingsRow_ ? c.picked : c.surface);
        g.text(12, area.y + 11, name, c.ink);
        g.text(width - 12 - widthOf(g, value), area.y + 11, value, c.gray);
    };
    drawSetting(TelexRow, "Telex typing", settings_.telex ? "On" : "Off");
    drawSetting(ThemeRow, "Colours", c.name);
    drawSetting(HoldRow, "Hold", settings_.holdName());
    drawSetting(SignOutRow, "Sign out", "");

    drawButton(g, p.left, "B  Back", false);
    const float y = p.left.y + 10;
    g.text(p.left.x + p.left.w + 12, y, "A  Change", c.gray);
    const std::string version = std::string("Version ") + kVersion;
    g.text(width - 12 - widthOf(g, version), p.tall ? y - 2 * kLine : y, version, c.gray);
}

void Ui::drawSigningIn(Gfx& g) {
    const Theme& c = colors();
    const bool tall = page().tall;
    drawText(g, status_, 24, 4, c.ink);
    if (phase_ == Phase::ShowQr)
        drawText(
            g,
            "1. Open Zalo on your phone.\n"
            "2. Tap the QR icon at the top.\n"
            "3. Scan the code.\n"
            "4. Confirm the sign-in.\n\n"
            "*Unofficial client: Zalo can lock accounts that use one. Use at your own risk. "
            "If you lose access, remove this device from Zalo on your phone to regain access to "
            "your account.",
            58, tall ? 13 : 9, c.gray);
    drawText(g, "START: exit", float(page().bottomHeight - 26), 1, c.gray);
}

void Ui::drawStopped(Gfx& g) {
    const Theme& c = colors();
    const bool failed = phase_ == Phase::Failed;
    const float end = drawText(g, status_, 24, page().tall ? 11 : 5, c.ink);
    if (!failed)
        drawText(g, "Zalo allows one web session at a time. Continue here to close the other one.",
                 std::max(76.f, end + 8), 4, c.gray);
    drawButton(g, page().retry, failed ? "A  Try again" : "A  Use here", true);
    drawText(g, "SELECT: settings   START: exit", float(page().bottomHeight - 26), 1, c.gray);
}

void Ui::drawDraft(Gfx& g) {
    const Theme& c = colors();
    const Layout& p = page();
    const float width = float(p.bottomWidth);
    g.rect(0, 0, width, kTabHeight, c.surface);
    std::string title = "Message";
    if (draftMentions_ == 1) title = "1 mention";
    if (draftMentions_ > 1) title = std::to_string(draftMentions_) + " mentions";
    g.text(10, 5, title, c.ink);
    if (!shown_.empty()) {
        drawArea(g, p.photo, c.line);
        drawCentered(g, p.photo.x, p.photo.w, 5, "L  Photo", c.ink);
    }
    if (isGroupKey(open_)) {
        drawArea(g, p.mention, c.line);
        drawCentered(g, p.mention.x, p.mention.w, 5, "R  Mention", c.ink);
    } else if (shown_.empty()) {
        const std::string hint = "Up/Down: scroll";
        g.text(width - 10 - widthOf(g, hint), 5, hint, c.gray);
    }

    drawArea(g, p.draft, c.surface);
    const float left = p.draft.x + 8, top = p.draft.y + 6;
    const char* hint = p.tall ? "Tap the keys to write" : "Touch here or press X to write";
    if (draftLines_.empty()) g.text(left, top, hint, c.gray);
    // Show the end of a long text.
    const size_t visible = size_t(p.draft.h - 6) / kLine;
    const size_t count = draftLines_.size(), first = count - std::min(count, visible);
    for (size_t i = first; i < count; i++)
        g.text(left, top + float(i - first) * kLine, draftLines_[i], c.ink);
    if (p.tall) {
        const float end = count ? widthOf(g, draftLines_.back()) : 0;
        const float line = count ? float(count - first - 1) : 0;
        g.rect(left + end, top + line * kLine + 2, 1, kLine - 2, c.accent);
        keyboard_.draw(g, c);
    }

    drawButton(g, p.left, "B  Back", false);
    drawButton(g, p.middle, settings_.telex ? "Y  Telex on" : "Y  Telex off", false);
    drawButton(g, p.right, "A  Send", true);
}

void Ui::drawMention(Gfx& g) {
    const Theme& c = colors();
    const float width = float(page().bottomWidth), height = float(page().bottomHeight);
    const auto top = [&](int row) { return rowTop(row) - peopleCursor_.scroll; };
    const int count = int(people_.size());
    for (int i = 0; i < count; i++) {
        const float y = top(i);
        if (y <= kTabHeight - kRowHeight || y >= height) continue;
        g.rect(0, y, width, kRowHeight - 1, i == peopleCursor_.row ? c.picked : c.surface);
        g.text(12, y + 12, fit(g, readable("@" + people_[i].name), width - 24), c.ink);
        if (i == 0) g.text(width - 100, y + 12, "Everyone", c.gray);
    }
    if (!peopleStatus_.empty()) drawText(g, peopleStatus_, top(count) + 12, 2, c.gray);

    // Last: it covers a row that is partly out of view.
    g.rect(0, 0, width, kTabHeight, c.accent);
    g.text(10, 5, "B  Back", c.onAccent);
    drawCentered(g, 0, width, 5, "Mention", c.onAccent);
    if (float(count * kRowHeight) > listHeight())
        g.text(width - 10 - widthOf(g, "L/R: page"), 5, "L/R: page", c.softOnAccent);
}

void Ui::drawPhotoInfo(Gfx& g) {
    const Theme& c = colors();
    const int open = openPhoto(), last = int(shown_.size()) - 1;
    const Shown& photo = shown_[open];
    const bool tall = page().tall;
    const float width = float(page().bottomWidth);
    g.rect(0, 0, width, kTabHeight, c.accent);
    const std::string count = std::to_string(open + 1) + " / " + std::to_string(last + 1);
    drawCentered(g, 0, width, 5, "Photo " + count, c.onAccent);
    drawText(g, readable(photo.sender), 40, 1, c.sender);
    drawText(g, formatTime(localSeconds(photo.ts), "%H:%M  %d/%m/%Y"), 40 + kLine, 1, c.gray);
    drawText(g, readable(photo.caption), 48 + 2 * kLine, tall ? 11 : 6, c.ink);
    drawButton(g, page().left, "B  Back", false);
    if (open > 0) drawButton(g, page().middle, tall ? "Older" : "Up  Older", false);
    if (open < last) drawButton(g, page().right, tall ? "Newer" : "Down  Newer", false);
}

void Ui::drawList(Gfx& g) {
    for (int i = 0; i < int(rows_.size()); i++) {
        const float y = rowTop(i) - cursor_.scroll;
        if (y > kTabHeight - kRowHeight && y < float(page().bottomHeight))
            drawRow(g, rows_[i], y, i == cursor_.row);
    }
    if (rows_.empty())
        drawText(g, contacts_ ? "Loading contacts..." : "No chats yet. Press R for your contacts.",
                 kTabHeight + 16, 3, colors().gray);
    drawTabs(g);  // last: it covers a row that is partly out of view
}

void Ui::drawRow(Gfx& g, const ThreadRow& row, float y, bool selected) {
    const float width = float(page().bottomWidth), right = width - 12;
    const Theme& c = colors();
    g.rect(0, y, width, kRowHeight - 1, selected ? c.picked : c.surface);

    const std::string when = clockOrDate(row.ts);
    const float whenWidth = widthOf(g, when);
    g.text(12, y + 3, fit(g, row.name, width - 35 - whenWidth), c.ink);
    g.text(right - whenWidth, y + 3, when, c.gray);

    float badge = 0;
    if (row.unread) {
        std::string count = row.unread > 99 ? "99+" : std::to_string(row.unread);
        if (row.mentioned) count = "@ " + count;
        badge = widthOf(g, count) + 10;
        g.rect(right - badge, y + 22, badge, 16, c.alert);
        g.text(right - badge + 5, y + 21, count, c.onAlert);
    }
    g.text(12, y + 21, fit(g, row.preview, width - 32 - badge), row.unread ? c.ink : c.gray);
}

void Ui::drawTabs(Gfx& g) {
    static const char* const kLabels[kTabs] = {"L  Chats", "Contacts  R", "Settings"};
    const Theme& c = colors();
    for (int tab = 0; tab < kTabs; tab++) {
        const Area& area = page().tabs[tab];
        const bool active = tab == (contacts_ ? 1 : 0);
        drawArea(g, area, active ? c.accent : c.line);
        drawCentered(g, area.x, area.w, 5, kLabels[tab], active ? c.onAccent : c.ink);
    }
}
}  // namespace zl
