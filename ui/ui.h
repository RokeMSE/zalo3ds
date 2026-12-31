// The screens. Draws with Gfx, and reads and changes the Session.
#pragma once
#include <map>
#include <string>
#include <vector>

#include "../core/session.h"
#include "gfx.h"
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
};

struct Input {
    unsigned down = 0, repeat = 0;  // Key bits
    bool touching = false;
    int x = 0, y = 0;
};

enum class Action { None, Keyboard, Quit };

class Ui {
public:
    Ui(Session& session, std::string settingsFile);

    Action update(const Input& in, Gfx& g);
    void top(Gfx& g);
    void bottom(Gfx& g);

    // The text that the user writes, before the Telex conversion.
    const std::string& typed() { return drafts_[open_]; }

    void setTyped(const std::string& text);

private:
    // What the bottom screen shows.
    enum class View { SignOut, Settings, SigningIn, Stopped, Chat, List };

    enum SettingsRow { TelexRow, ThemeRow, SignOutRow, SettingsRowCount };

    struct Area {
        float x, y, w, h;
    };

    struct Label {
        std::string text;
        float x, y;
        uint32_t color;
    };

    struct Box {
        Area area;
        uint32_t color;
    };

    static const Area kSignOut, kCancel, kRetry, kBack, kTelex, kSend, kWriteArea;
    static Area rowArea(int row);
    static Area tabArea(int tab);

    View view() const;

    const Theme& colors() const { return settings_.colors(); }

    void openChat(const std::string& key);
    void showSettings(bool show);
    std::string draftText();

    // Copies of the session's data. They change only when something is new.
    void invalidate() { seen_ = 0; }

    void refresh(Gfx& g);
    void loadQr(Gfx& g);
    void loadRows();
    void layoutChat(Gfx& g);
    void addDay(Gfx& g, int64_t day);
    void addBubble(Gfx& g, const Bubble& b);

    // Input
    void trackTouch(const Input& in);
    bool tapped(const Area& area) const;
    void updateSignOut(const Input& in);
    void updateSettings(const Input& in);
    void changeSetting(int row);
    void updateStopped(const Input& in);
    Action updateChat(const Input& in);
    void updateList(const Input& in, Gfx& g);
    void showTab(bool contacts, Gfx& g);

    // Top screen
    void drawTitle(Gfx& g);
    void drawMessages(Gfx& g);
    // Bottom screen
    void drawSignOut(Gfx& g);
    void drawSettings(Gfx& g);
    void drawSigningIn(Gfx& g);
    void drawStopped(Gfx& g);
    void drawDraft(Gfx& g);
    void drawList(Gfx& g);
    void drawRow(Gfx& g, const ThreadRow& row, float y, bool selected);
    void drawTabs(Gfx& g);
    void drawText(Gfx& g, const std::string& s, float y, size_t maxLines, uint32_t color);
    void drawButton(Gfx& g, const Area& area, const char* label, bool strong);
    void drawArea(Gfx& g, const Area& area, uint32_t color);

    Session& session_;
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
    int selected_ = 0;
    std::string selectedKey_;
    float scroll_ = 0;

    // Chat
    std::string open_, title_;  // open_: key of the chat, "" for the lists
    std::vector<Label> labels_;
    std::vector<Box> boxes_;
    float height_ = 0;
    float chatScroll_ = 0;  // distance from the newest message
    std::map<std::string, std::string> drafts_;
    std::vector<std::string> draftLines_;

    // Touch
    bool touching_ = false, dragged_ = false, tap_ = false;
    int startX_ = 0, startY_ = 0, lastY_ = 0;
    float drag_ = 0;  // since the last frame
};
}  // namespace zl
