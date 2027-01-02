// The console program: citro2d drawing, buttons, touch, the system keyboard
// and the thread for the network.
#include <3ds.h>
#include <citro2d.h>
#include <curl/curl.h>
#include <malloc.h>
#include <sys/stat.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <memory>

#include "../../ui/ui.h"

using namespace zl;

namespace {
constexpr u32 kSocketMemory = 0x100000;
constexpr size_t kNetStack = 256 * 1024;  // TLS and JSON both need a deep stack

// ---- Drawing ----------------------------------------------------------------

u32 toC2D(uint32_t rgba) {
    return C2D_Color32(rgba >> 24, rgba >> 16 & 255, rgba >> 8 & 255, rgba & 255);
}

class Screen : public Gfx {
public:
    bool init() {
        font_ = C2D_FontLoad("romfs:/font.bcfnt");
        if (!font_) return false;
        // Draw one texel for each pixel: then the letters are sharp.
        C2D_FontSetFilter(font_, GPU_NEAREST, GPU_NEAREST);
        scale_ = C2D_FontGetInfo(font_)->tglp->cellHeight / 30.f;
        text_ = C2D_TextBufNew(8192);
        return text_ && C3D_TexInit(&qr_, kQrTexture, kQrTexture, GPU_RGBA8);
    }

    void beginFrame() { C2D_TextBufClear(text_); }

    // Clears a screen and turns what comes next, so that it is upright for the user.
    void beginPage(C3D_RenderTarget* target, int screenWidth, Hold hold) {
        C2D_TargetClear(target, C2D_Color32(0, 0, 0, 255));
        C2D_SceneBegin(target);
        const auto place = [&](float x, float y) {
            return toScreen(hold, float(screenWidth), {x, y});
        };
        const Point origin = place(0, 0), right = place(1, 0), down = place(0, 1);
        C3D_Mtx view;
        Mtx_Identity(&view);
        view.r[0].x = right.x - origin.x;
        view.r[0].y = down.x - origin.x;
        view.r[0].w = origin.x;
        view.r[1].x = right.y - origin.y;
        view.r[1].y = down.y - origin.y;
        view.r[1].w = origin.y;
        C2D_ViewRestore(&view);
    }

    void rect(float x, float y, float w, float h, uint32_t rgba) override {
        C2D_DrawRectSolid(x, y, 0, w, h, toC2D(rgba));
    }

    void text(float x, float y, const std::string& s, uint32_t rgba) override {
        if (s.empty()) return;
        C2D_Text parsed;
        C2D_TextFontParse(&parsed, font_, text_, s.c_str());
        C2D_DrawText(&parsed, C2D_WithColor | C2D_AtBaseline, int(x), int(y) + kBaseline, 0, scale_,
                     scale_, toC2D(rgba));
    }

    float advance(unsigned codepoint) override {
        const int glyph = C2D_FontGlyphIndexFromCodePoint(font_, codepoint);
        return C2D_FontGetCharWidthInfo(font_, glyph)->charWidth;
    }

    void setQr(const uint8_t* gray, int size) override {
        qrSize_ = size;
        auto* texels = static_cast<u32*>(qr_.data);
        for (int y = 0; y < kQrTexture; y++) {
            for (int x = 0; x < kQrTexture; x++) {
                const u32 v = x < size && y < size ? gray[y * size + x] : 255;
                texels[texelIndex(x, y, kQrTexture)] = v << 24 | v << 16 | v << 8 | 255;
            }
        }
        C3D_TexFlush(&qr_);
        C3D_TexSetFilter(&qr_, GPU_NEAREST, GPU_NEAREST);
    }

    void qr(float centerX, float centerY) override {
        const float end = qrSize_ / float(kQrTexture);
        const Tex3DS_SubTexture part{u16(qrSize_), u16(qrSize_), 0.f, 1.f, end, 1.f - end};
        C2D_DrawImageAt(C2D_Image{&qr_, &part}, int(centerX) - qrSize_ / 2,
                        int(centerY) - qrSize_ / 2, 0);
    }

    void setPicture(int slot, const Picture& picture) override {
        // The first slot is for the whole screen, wide or tall. A texture needs sides of 2^n.
        const int width = slot == 0 ? 512 : 256, height = slot == 0 ? 512 : 128;
        PictureTexture& target = pictures_[slot];
        target.width = 0;
        if (picture.width > width || picture.height > height) return;
        C3D_Tex& texture = target.texture;
        if (!texture.data && !C3D_TexInit(&texture, width, height, GPU_RGB8)) return;
        C3D_TexSetFilter(&texture, GPU_NEAREST, GPU_NEAREST);
        auto* texels = static_cast<u8*>(texture.data);
        const u8* pixel = picture.pixels.data();
        for (int y = 0; y < picture.height; y++) {
            for (int x = 0; x < picture.width; x++, pixel += 3) {
                u8* texel = texels + texelIndex(x, y, width) * 3;
                texel[0] = pixel[2];
                texel[1] = pixel[1];
                texel[2] = pixel[0];
            }
        }
        C3D_TexFlush(&texture);
        target.width = picture.width;
        target.height = picture.height;
    }

    void picture(int slot, float x, float y) override {
        PictureTexture& source = pictures_[slot];
        if (!source.width) return;
        const Tex3DS_SubTexture part{u16(source.width),
                                     u16(source.height),
                                     0.f,
                                     1.f,
                                     source.width / float(source.texture.width),
                                     1.f - source.height / float(source.texture.height)};
        C2D_DrawImageAt(C2D_Image{&source.texture, &part}, int(x), int(y), 0);
    }

private:
    struct PictureTexture {
        C3D_Tex texture{};
        int width = 0, height = 0;
    };

    static constexpr int kQrTexture = 256;

    // The GPU stores tiles of 8 x 8 pixels. In a tile, the bits of x and y alternate.
    static int texelIndex(int x, int y, int textureWidth) {
        int inTile = 0;
        for (int bit = 0; bit < 3; bit++)
            inTile |= (x >> bit & 1) << (2 * bit) | (y >> bit & 1) << (2 * bit + 1);
        const int tile = (y / 8) * (textureWidth / 8) + x / 8;
        return tile * 64 + inTile;
    }

    C2D_Font font_ = nullptr;
    C2D_TextBuf text_ = nullptr;
    C3D_Tex qr_{};
    float scale_ = 1;
    int qrSize_ = 0;
    PictureTexture pictures_[kSlots];
};

void drawFrame(Ui& ui, Screen& screen, C3D_RenderTarget* top, C3D_RenderTarget* bottom) {
    C3D_FrameBegin(C3D_FRAME_SYNCDRAW);
    screen.beginFrame();
    screen.beginPage(top, kTopWidth, ui.hold());
    ui.top(screen);
    screen.beginPage(bottom, kBottomWidth, ui.hold());
    ui.bottom(screen);
    C3D_FrameEnd(0);
}

// ---- Input ------------------------------------------------------------------

unsigned toKeys(u32 pressed) {
    static const struct {
        u32 hid;
        Key key;
    } kKeys[] = {
        {KEY_A, KeyA},
        {KEY_B, KeyB},
        {KEY_X, KeyX},
        {KEY_Y, KeyY},
        {KEY_L, KeyL},
        {KEY_R, KeyR},
        {KEY_DUP, KeyUp},
        {KEY_DDOWN, KeyDown},
        {KEY_DLEFT, KeyLeft},
        {KEY_DRIGHT, KeyRight},
        {KEY_SELECT, KeySelect},
        {KEY_START, KeyStart},
        {KEY_CPAD_UP, KeyCircleUp},
        {KEY_CPAD_DOWN, KeyCircleDown},
        {KEY_CPAD_LEFT, KeyCircleLeft},
        {KEY_CPAD_RIGHT, KeyCircleRight},
    };

    unsigned keys = 0;
    for (auto& entry : kKeys)
        if (pressed & entry.hid) keys |= entry.key;
    return keys;
}

// One direction of the Circle Pad, from -1 to 1. 0 near the middle, because a worn pad
// does not rest there.
float circlePush(int position) {
    constexpr float kMiddle = 30, kEdge = 145;
    const float distance = std::abs(float(position));
    const float push = std::clamp((distance - kMiddle) / (kEdge - kMiddle), 0.f, 1.f);
    return position < 0 ? -push : push;
}

Input readInput() {
    hidScanInput();
    touchPosition touch;
    hidTouchRead(&touch);
    circlePosition circle;
    hidCircleRead(&circle);
    Input in;
    in.down = toKeys(hidKeysDown());
    in.repeat = toKeys(hidKeysDownRepeat());
    in.circle = circlePush(circle.dy);
    in.circleX = circlePush(circle.dx);
    in.touching = hidKeysHeld() & KEY_TOUCH;
    in.x = touch.px;
    in.y = touch.py;
    return in;
}

void showKeyboard(Ui& ui) {
    static char text[4096];
    static SwkbdState keyboard;
    swkbdInit(&keyboard, SWKBD_TYPE_WESTERN, 2, 1000);
    swkbdSetHintText(&keyboard, "Telex: tieengs Vieetj");
    swkbdSetFeatures(&keyboard, SWKBD_MULTILINE | SWKBD_DARKEN_TOP_SCREEN);
    swkbdSetInitialText(&keyboard, ui.typed().c_str());
    if (swkbdInputText(&keyboard, text, sizeof text) == SWKBD_BUTTON_CONFIRM) ui.setTyped(text);
}

// ---- Network ----------------------------------------------------------------

bool consoleRandom(void* out, size_t len) {
    return R_SUCCEEDED(PS_GenerateRandomBytes(out, len)) ||
           R_SUCCEEDED(sslcGenerateRandomData(static_cast<u8*>(out), len));
}

// T is Session or Photos.
template <class T>
Thread startWorker(T& worker, int extraPriority) {
    const ThreadFunc run = [](void* user) { static_cast<T*>(user)->run(); };
    // A New 3DS has a core that only this program uses. TLS and JSON run there, so
    // they never delay the picture.
    constexpr int kExtraCore = 2, kDefaultCore = -2;
    s32 priority = 0x30;
    svcGetThreadPriority(&priority, CUR_THREAD_HANDLE);
    priority += extraPriority;
    Thread thread = threadCreate(run, &worker, kNetStack, priority, kExtraCore, false);
    if (thread) return thread;
    // An Old 3DS, or the system refused the core. Share the default one: a higher number
    // is a lower priority, so the picture goes first.
    return threadCreate(run, &worker, kNetStack, priority + 1, kDefaultCore, false);
}

// ---- Program ----------------------------------------------------------------

// These return the text of a fault, or null.
const char* startServices(u32* socketMemory, bool sslcReady) {
    u8 probe[16];
    if (!socketMemory || R_FAILED(socInit(socketMemory, kSocketMemory)))
        return "The network service did not start.\nTurn on Wi-Fi and start the app again.";
    // devkitPro's mbedTLS takes its entropy from sslc and ignores errors. Without
    // this service the TLS keys would not be random, so do not go online.
    if (!sslcReady || R_FAILED(sslcGenerateRandomData(probe, sizeof probe)))
        return "The sslc service did not start.\nTLS would not be safe without it.";
    if (!consoleRandom(probe, sizeof probe)) return "No random number source.";
    if (curl_global_init(CURL_GLOBAL_ALL)) return "curl did not start.";
    return nullptr;
}

const char* runApp() {
    C3D_RenderTarget* top = C2D_CreateScreenTarget(GFX_TOP, GFX_LEFT);
    C3D_RenderTarget* bottom = C2D_CreateScreenTarget(GFX_BOTTOM, GFX_LEFT);
    auto screen = std::make_unique<Screen>();
    if (!screen->init()) return "romfs:/font.bcfnt did not load.";

    NetConfig net;
    net.caFile = "romfs:/cacert.pem";
    auto session = std::make_unique<Session>(net, "sdmc:/3ds/zalo3ds/session.json");
    auto photos = std::make_unique<Photos>(net);
    auto ui = std::make_unique<Ui>(*session, *photos, "sdmc:/3ds/zalo3ds/settings.json");
    Thread network = startWorker(*session, 0);
    if (!network) return "The network thread did not start.";
    Thread downloads = startWorker(*photos, 1);  // messages go first. Works without it, too.

    hidSetRepeatParameters(18, 4);
    while (aptMainLoop()) {
        const Action action = ui->update(readInput(), *screen);
        if (action == Action::Quit) break;
        if (action == Action::Keyboard)
            showKeyboard(*ui);
        else
            drawFrame(*ui, *screen, top, bottom);
    }
    session->stop();
    photos->stop();
    for (Thread thread : {network, downloads}) {
        if (!thread) continue;
        threadJoin(thread, U64_MAX);
        threadFree(thread);
    }
    return nullptr;
}

void showFault(const char* message) {
    consoleInit(GFX_BOTTOM, nullptr);
    printf("%s\n\nPress START to exit.\n", message);
    while (aptMainLoop()) {
        hidScanInput();
        if (hidKeysDown() & KEY_START) break;
        gfxFlushBuffers();
        gfxSwapBuffers();
        gspWaitForVBlank();
    }
}
}  // namespace

int main() {
    gfxInitDefault();
    osSetSpeedupEnable(true);  // New 3DS: 804 MHz and the L2 cache
    romfsInit();
    psInit();
    const bool sslcReady = R_SUCCEEDED(sslcInit(0));
    setRandom(consoleRandom);
    mkdir("sdmc:/3ds", 0777);
    mkdir("sdmc:/3ds/zalo3ds", 0777);

    auto* socketMemory = static_cast<u32*>(memalign(0x1000, kSocketMemory));
    const char* fault = startServices(socketMemory, sslcReady);
    if (!fault) {
        C3D_Init(C3D_DEFAULT_CMDBUF_SIZE * 2);
        C2D_Init(8192);
        C2D_Prepare();
        fault = runApp();
        C2D_Fini();
        C3D_Fini();
        curl_global_cleanup();
    }
    if (fault) showFault(fault);

    socExit();
    if (sslcReady) sslcExit();
    psExit();
    romfsExit();
    gfxExit();
    return 0;
}
