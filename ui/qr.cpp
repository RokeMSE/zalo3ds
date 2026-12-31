#include "qr.h"

#include <algorithm>

#define STBI_ONLY_PNG
#define STBI_NO_STDIO
#define STB_IMAGE_IMPLEMENTATION
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#include "../third_party/stb_image.h"
#pragma GCC diagnostic pop

namespace zl {
namespace {
struct GrayImage {
    int width = 0, height = 0;
    std::vector<uint8_t> pixels;

    // White outside of the image.
    uint8_t at(int x, int y) const {
        return x < width && y < height ? pixels[size_t(y) * width + x] : 255;
    }
};

struct Square {
    int x, y, side;
};
}  // namespace

static bool loadPng(const std::string& png, GrayImage& image) {
    constexpr int kMin = 21, kMax = 2048;  // the smallest QR code has 21 modules
    const auto* data = (const uint8_t*)png.data();
    const int size = int(png.size());
    int w = 0, h = 0, channels = 0;
    if (!stbi_info_from_memory(data, size, &w, &h, &channels)) return false;
    if (std::min(w, h) < kMin || std::max(w, h) > kMax) return false;
    uint8_t* grayAlpha = stbi_load_from_memory(data, size, &w, &h, &channels, 2);
    if (!grayAlpha) return false;
    image.width = w;
    image.height = h;
    image.pixels.resize(size_t(w) * h);
    for (size_t i = 0; i < image.pixels.size(); i++) {  // draw it on white
        const int gray = grayAlpha[2 * i], alpha = grayAlpha[2 * i + 1];
        image.pixels[i] = uint8_t(255 - (255 - gray) * alpha / 255);
    }
    stbi_image_free(grayAlpha);
    return true;
}

// Finds the dark part. False if the image is white.
static bool findCode(const GrayImage& image, Square& code) {
    int left = image.width, top = image.height, right = -1, bottom = -1;
    for (int y = 0; y < image.height; y++) {
        for (int x = 0; x < image.width; x++) {
            if (image.at(x, y) >= 128) continue;
            left = std::min(left, x);
            right = std::max(right, x);
            top = std::min(top, y);
            bottom = std::max(bottom, y);
        }
    }
    code = {left, top, std::max(right - left, bottom - top) + 1};
    return right >= left;
}

// The mean value of an area. Pixels on its edge count in part.
static uint8_t meanOf(const GrayImage& image, float left, float top, float side) {
    constexpr float kEpsilon = 1e-4f;
    const float right = left + side, bottom = top + side;
    float sum = 0, area = 0;
    for (int y = int(top); y < bottom - kEpsilon; y++) {
        const float height = std::min(bottom, y + 1.f) - std::max(top, float(y));
        for (int x = int(left); x < right - kEpsilon; x++) {
            const float part = (std::min(right, x + 1.f) - std::max(left, float(x))) * height;
            sum += part * image.at(x, y);
            area += part;
        }
    }
    return area > 0 ? uint8_t(sum / area + .5f) : 255;
}

bool qrToGray(const std::string& png, int maxSize, std::vector<uint8_t>& out, int& size) {
    GrayImage image;
    Square code;
    if (!loadPng(png, image) || !findCode(image, code)) return false;
    // Small codes grow by a whole factor and stay sharp.
    size = code.side <= maxSize ? code.side * (maxSize / code.side) : maxSize;
    const float step = float(code.side) / size;
    out.resize(size_t(size) * size);
    for (int y = 0; y < size; y++)
        for (int x = 0; x < size; x++)
            out[size_t(y) * size + x] = meanOf(image, code.x + x * step, code.y + y * step, step);
    return true;
}
}  // namespace zl
