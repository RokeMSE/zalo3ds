// Draws the real interface into PNG files, with data from the mock server.
// Usage: shot <font.ttf> <port> <ca.pem> <session.json> <out folder>
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <thread>

#include "../ui/ui.h"
#include "host.h"
#define STB_TRUETYPE_IMPLEMENTATION
#include "../third_party/stb_truetype.h"
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "../third_party/stb_image_write.h"

using namespace zl;

constexpr int kChannels = 3;

struct Image {
    int width, height;
    std::vector<uint8_t> pixels;

    Image(int w, int h, uint8_t gray)
        : width(w), height(h), pixels(size_t(w) * h * kChannels, gray) {}

    uint8_t* at(int x, int y) { return &pixels[(size_t(y) * width + x) * kChannels]; }

    void blend(int x, int y, uint32_t rgba, int alpha) {
        if (x < 0 || y < 0 || x >= width || y >= height) return;
        uint8_t* pixel = at(x, y);
        for (int i = 0; i < kChannels; i++) {
            const int color = rgba >> (24 - 8 * i) & 255;
            pixel[i] = uint8_t((pixel[i] * (255 - alpha) + color * alpha) / 255);
        }
    }

    void paste(Image& other, int left, int top) {
        for (int y = 0; y < other.height; y++)
            std::copy_n(other.at(0, y), other.width * kChannels, at(left, top + y));
    }
};

class SoftGfx : public Gfx {
public:
    explicit SoftGfx(const char* fontFile) : font_(readFile(fontFile)) {
        stbtt_InitFont(&info_, (const uint8_t*)font_.data(), 0);
        scale_ = stbtt_ScaleForMappingEmToPixels(&info_, 10 * 96 / 72.f);
    }

    Image screen{0, 0, 0};

    void rect(float x, float y, float w, float h, uint32_t rgba) override {
        for (int j = int(y); j < int(y + h); j++)
            for (int i = int(x); i < int(x + w); i++)
                screen.blend(i, j, rgba, rgba & 255);
    }

    float advance(unsigned codepoint) override {
        int width, bearing;
        stbtt_GetCodepointHMetrics(&info_, int(codepoint), &width, &bearing);
        return float(int(width * scale_ + .5f));
    }

    void text(float x, float y, const std::string& s, uint32_t rgba) override {
        for (size_t i = 0; i < s.size();) {
            unsigned codepoint;
            i = nextCodepoint(s, i, codepoint);
            drawGlyph(int(x), int(y) + kBaseline, codepoint, rgba);
            x += advance(codepoint);
        }
    }

    void setQr(const uint8_t* gray, int size) override {
        qr_.assign(gray, gray + size * size);
        qrSize_ = size;
    }

    void qr(float centerX, float centerY) override {
        const int left = int(centerX) - qrSize_ / 2, top = int(centerY) - qrSize_ / 2;
        for (int y = 0; y < qrSize_; y++) {
            for (int x = 0; x < qrSize_; x++) {
                const uint32_t v = qr_[size_t(y) * qrSize_ + x];
                screen.blend(left + x, top + y, v << 24 | v << 16 | v << 8, 255);
            }
        }
    }

    void setPicture(int slot, const Picture& picture) override { pictures_[slot] = picture; }

    void picture(int slot, float x, float y) override {
        const Picture& p = pictures_[slot];
        for (int j = 0; j < p.height; j++) {
            for (int i = 0; i < p.width; i++) {
                const uint8_t* rgb = &p.pixels[(size_t(j) * p.width + i) * kChannels];
                const uint32_t color = uint32_t(rgb[0]) << 24 | rgb[1] << 16 | rgb[2] << 8;
                screen.blend(int(x) + i, int(y) + j, color, 255);
            }
        }
    }

private:
    void drawGlyph(int x, int baseline, unsigned codepoint, uint32_t rgba) {
        int w, h, left, top;
        uint8_t* alpha =
            stbtt_GetCodepointBitmap(&info_, scale_, scale_, int(codepoint), &w, &h, &left, &top);
        for (int j = 0; j < h; j++)
            for (int i = 0; i < w; i++)
                screen.blend(x + left + i, baseline + top + j, rgba, alpha[j * w + i]);
        stbtt_FreeBitmap(alpha, nullptr);
    }

    std::string font_;
    stbtt_fontinfo info_;
    float scale_;
    std::vector<uint8_t> qr_;
    int qrSize_ = 0;
    Picture pictures_[kSlots];
};

// Draws both screens, one above the other.
static void saveShot(Ui& ui, SoftGfx& g, const std::string& file) {
    constexpr int kGap = 4;
    Image shot(kTopWidth, 2 * kScreenHeight + kGap, 40);
    g.screen = Image(kTopWidth, kScreenHeight, 0);
    ui.top(g);
    shot.paste(g.screen, 0, 0);
    g.screen = Image(kBottomWidth, kScreenHeight, 0);
    ui.bottom(g);
    shot.paste(g.screen, (kTopWidth - kBottomWidth) / 2, kScreenHeight + kGap);
    stbi_write_png(file.c_str(), shot.width, shot.height, kChannels, shot.pixels.data(),
                   shot.width * kChannels);
}

int main(int argc, char** argv) {
    if (argc < 6) {
        puts("Usage: shot <font.ttf> <port> <ca.pem> <session.json> <out folder>");
        return 2;
    }
    const char *font = argv[1], *port = argv[2], *caFile = argv[3];
    const std::string sessionFile = argv[4], out = argv[5], settingsFile = out + "/settings.json";
    setRandom(hostRandom);
    setLocalOffsetSeconds(7 * 3600);
    curl_global_init(CURL_GLOBAL_ALL);
    remove(sessionFile.c_str());
    remove(settingsFile.c_str());

    Session session(mockConfig(port, caFile), sessionFile);
    SoftGfx g(font);
    Photos photos(mockConfig(port, caFile));
    Ui ui(session, photos, settingsFile);
    std::thread network([&] { session.run(); });
    std::thread downloads([&] { photos.run(); });

    const auto press = [&](unsigned keys) {
        Input in;
        in.down = in.repeat = keys;
        const Action action = ui.update(in, g);
        ui.update({}, g);  // shows the change
        return action;
    };
    std::string last = "none";
    const auto shot = [&](const std::string& name) {
        saveShot(ui, g, out + "/" + name + ".png");
        last = name;
    };
    const auto waitFor = [&](std::function<bool()> condition) {
        if (!until(condition)) {
            fprintf(stderr, "Stopped after shot %s: phase %d, %s\n", last.c_str(),
                    int(session.phase()), session.status().c_str());
            for (auto& row : session.threads())
                fprintf(stderr, "  %s has %zu messages\n", row.key.c_str(),
                        session.bubbles(row.key).size());
            std::_Exit(1);  // the network thread still runs
        }
        sleepMs(200);
        press(0);
    };

    waitFor([&] { return session.phase() == Phase::ShowQr; });
    shot("1-qr");
    waitFor([&] { return session.contacts().size() == 3 && session.bubbles("gg900").size() == 6; });
    shot("2-chats");
    press(KeyR);
    shot("3-contacts");
    press(KeyL);

    for (auto& row : session.threads()) {
        if (row.key == "gg900") break;
        press(KeyDown);
    }
    press(KeyA);
    if (press(KeyX) != Action::Keyboard) puts("X did not open the keyboard");
    ui.setTyped("Tooi ddi nhes! Hejn 8h owr Hoof Con Ruaf. DDuwfng queen mang theo aos khoacs");
    press(0);
    shot("4-write");
    press(KeyY);
    ui.setTyped("To6i d9i nhe1! He5n 8h o73 Ho62 Con Ru2a");
    press(0);
    shot("4-write-vni");
    press(KeyY);
    press(KeyY);
    ui.setTyped("Tooi ddi nhes! Hejn 8h owr Hoof Con Ruaf. DDuwfng queen mang theo aos khoacs");
    press(0);

    press(KeyR);
    waitFor([&] { return !session.members("gg900").loading; });
    press(KeyDown);
    shot("5-mention");
    press(KeyA);
    press(KeyR);
    press(KeyA);
    shot("6-mentioned");
    press(KeyA);
    waitFor([&] { return !session.bubbles("gg900").back().pending; });
    shot("7-sent");

    // An answer comes while the user reads older messages.
    press(KeyUp);
    press(KeyUp);
    session.send("gg900", "Mấy giờ về?");
    waitFor([&] { return session.bubbles("gg900").back().text == "Khoảng 10 giờ nhé!"; });
    shot("8-new-below");
    for (int i = 0; i < 9; i++)
        press(KeyDown);

    press(KeySelect);
    shot("9-settings");
    press(KeyDown);
    for (const char* theme : {"green", "pink", "dark"}) {
        press(KeyA);
        press(KeySelect);
        shot(std::string("10-theme-") + theme);
        press(KeySelect);
        press(KeyDown);
    }
    shot("11-settings-dark");
    press(KeyA);  // back to the first theme
    press(KeyDown);
    press(KeyA);
    shot("12-signout");
    press(KeyB);       // cancel
    press(KeySelect);  // close the settings
    press(KeyB);       // leave the chat

    // The newest message of the other chat is a photo.
    const auto rows = session.threads();
    press(KeyUp);
    press(KeyUp);
    for (auto& row : rows) {
        if (row.key == "u777") break;
        press(KeyDown);
    }
    press(KeyA);
    shot("13-photo-loading");
    sleepMs(1500);
    press(0);
    shot("14-photo");
    session.send("u777", "Gửi ảnh đi");
    waitFor([&] { return session.bubbles("u777").back().photo.caption == "Phở nè 😀"; });
    for (int i = 0; i < 9; i++)
        press(KeyDown);
    sleepMs(1500);
    press(0);
    shot("15-photo-tall");
    press(KeyL);
    sleepMs(1500);
    press(0);
    shot("16-photo-open");
    press(KeyUp);
    sleepMs(1500);
    press(0);
    shot("17-photo-older");
    press(KeyB);
    press(KeyB);

    session.send("u777", "/kick");
    waitFor([&] { return session.phase() == Phase::TakenOver; });
    shot("18-taken");
    session.stop();
    photos.stop();
    network.join();
    downloads.join();
}
