// The screens. Draws with Gfx, and reads and changes the Session.
#pragma once
#include <map>
#include <string>
#include <vector>

#include "../core/photos.h"
#include "../core/session.h"
#include "gfx.h"
#include "hold.h"
#include "keyboard.h"
#include "layout.h"
#include "settings.h"

namespace zl {
enum Key {
    KeyA = 1 << 0,
    KeyB = 1 << 1,
    KeyX = 1 << 2,
    KeyY = 1 << 3,
    KeyUp = 1 << 4,
    KeyDown = 1 << 5,
    KeyL = 1 << 6,
    KeyR = 1 << 7,
    KeySelect = 1 << 8,
    KeyStart = 1 << 9,
    // The Circle Pad as buttons. Up and Down are the D-pad only.
    KeyCircleUp = 1 << 10,
    KeyCircleDown = 1 << 11,
    // Only a book needs these: see turned().
    KeyLeft = 1 << 12,
    KeyRight = 1 << 13,
    KeyCircleLeft = 1 << 14,
    KeyCircleRight = 1 << 15,
};

struct Input {
    unsigned down = 0, repeat = 0;  // Key bits
    float circle = 0;               // the Circle Pad, from -1 (down) to 1 (up)
    float circleX = 0;              // from -1 (left) to 1 (right)
    bool touching = false;
    int x = 0, y = 0;
};

enum class Action { None, Keyboard, Quit };

class Ui {
public:
    Ui(Session& session, Photos& photos, std::string settingsFile);

    // `in` is what the console reports. The drawing is for pages: the platform turns them
    // with toScreen() and hold().
    Action update(const Input& in, Gfx& g);
    void top(Gfx& g);
    void bottom(Gfx& g);

    Hold hold() const { return settings_.hold; }

    // The text that the user writes, before the Telex conversion.
    const std::string& typed() { return drafts_[open_].typed; }

    void setTyped(const std::string& text);

private:
    // What the bottom screen shows.
    enum class View { SignOut, Settings, SigningIn, Stopped, Chat, Mention, Photo, List };

    enum SettingsRow { TelexRow, ThemeRow, HoldRow, SignOutRow, SettingsRowCount };

    struct Label {
        std::string text;
        float x, y;
        uint32_t color;
    };

    struct Box {
        Area area;
        uint32_t color;
    };

    // Where a message starts in the chat.
    struct Place {
        std::string id;
        float y;
    };

    // A photo in the chat.
    struct Shown {
        std::string id;  // of the message
        PhotoKey small, large;
        std::string sender, caption;
        int64_t ts;
        Area area;
    };

    // A picture that Gfx has.
    struct Slot {
        PhotoKey key;
        int width = 0, height = 0;
        unsigned usedAt = 0;
    };

    // The place in a list.
    struct Cursor {
        int row = 0;
        float scroll = 0;
    };

    const Layout& page() const { return Layout::of(settings_.hold); }

    float chatHeight() const;  // what the top screen shows of the chat
    float listHeight() const;
    Area settingArea(int row) const;

    View view() const;

    const Theme& colors() const { return settings_.colors(); }

    void openChat(const std::string& key);
    void showSettings(bool show);
    MessageText message();  // the draft, ready to send

    // Copies of the session's data. They change only when something is new.
    void invalidate() { seen_ = 0; }

    void refresh(Gfx& g);
    void loadQr(Gfx& g);
    void loadRows();
    void loadPeople();
    void layoutChat(Gfx& g);
    void layoutDraft(Gfx& g);
    void addDay(Gfx& g, int64_t day);
    void addBubble(Gfx& g, const Bubble& b);
    Area photoArea(const Photo& photo) const;
    float chatTop() const;  // where the chat starts on the top screen
    void keepPlace(const std::vector<Place>& before, float viewTop);

    // Photos
    void updatePhotos(Gfx& g);
    void storePhotos(Gfx& g);
    int slotOf(const PhotoKey& key) const;  // -1 if Gfx does not have it
    int openPhoto() const;                  // index in shown_, or -1
    int photoInView() const;
    bool drawPicture(Gfx& g, const PhotoKey& key, const Area& area);

    // Input
    void trackTouch(const Input& in);
    bool tapped(const Area& area) const;
    void updateSignOut(const Input& in);
    void updateSettings(const Input& in);
    void changeSetting(int row);
    void changeHold();
    void updateStopped(const Input& in);
    Action updateChat(const Input& in);
    void type(char key);
    void updateMention(const Input& in);
    void updatePhoto(const Input& in);
    void updateList(const Input& in, Gfx& g);
    int updateRows(const Input& in, Cursor& cursor, int count, int move);
    void showRow(Cursor& cursor) const;
    void showTab(bool contacts, Gfx& g);

    // Top screen
    void drawTitle(Gfx& g);
    void drawMessages(Gfx& g);
    void drawPhoto(Gfx& g);
    // Bottom screen
    void drawSignOut(Gfx& g);
    void drawSettings(Gfx& g);
    void drawSigningIn(Gfx& g);
    void drawStopped(Gfx& g);
    void drawDraft(Gfx& g);
    void drawMention(Gfx& g);
    void drawPhotoInfo(Gfx& g);
    void drawList(Gfx& g);
    void drawRow(Gfx& g, const ThreadRow& row, float y, bool selected);
    void drawTabs(Gfx& g);
    // Returns where the text ends.
    float drawText(Gfx& g, const std::string& s, float y, size_t maxLines, uint32_t color);
    void drawButton(Gfx& g, const Area& area, const char* label, bool strong);
    void drawArea(Gfx& g, const Area& area, uint32_t color);

    Session& session_;
    Photos& photos_;
    std::string settingsFile_;
    Settings settings_;

    unsigned seen_ = 0;    // the revision that the data below shows
    unsigned qrSeen_ = 0;  // the QR code that the screen has
    bool haveQr_ = false;
    Phase phase_ = Phase::Starting;
    std::string status_;

    bool settingsOpen_ = false, confirmSignOut_ = false;
    int settingsRow_ = 0;

    // Lists
    bool contacts_ = false;
    std::vector<ThreadRow> rows_;
    Cursor cursor_;
    std::string selectedKey_;

    // Chat
    std::string open_, title_;  // open_: key of the chat, "" for the lists
    std::vector<Label> labels_;
    std::vector<Box> boxes_;
    std::vector<Place> places_;
    float height_ = 0;
    float chatScroll_ = 0;   // distance from the newest message
    bool newBelow_ = false;  // a message came while the user reads older ones
    std::map<std::string, Draft> drafts_;
    std::vector<std::string> draftLines_;
    size_t draftMentions_ = 0;
    bool draftChanged_ = false;
    Keyboard keyboard_{Layout::of(Hold::RightHand).keys};  // the same for both hands

    std::vector<Shown> shown_;
    std::string openPhoto_;  // id of the message with the photo on the whole screen, or ""
    Slot slots_[Gfx::kSlots];
    std::map<std::string, std::pair<int, int>> photoSizes_;  // by URL, in the chat
    unsigned frame_ = 0;

    // The list of people to mention
    bool mentionOpen_ = false;
    std::vector<Contact> people_;  // the first one is @All
    std::string peopleStatus_;     // below the list
    Cursor peopleCursor_;

    // Touch
    bool touching_ = false, began_ = false, dragged_ = false, tap_ = false;
    int startX_ = 0, startY_ = 0, lastY_ = 0;
    float drag_ = 0;  // since the last frame
};
}  // namespace zl
