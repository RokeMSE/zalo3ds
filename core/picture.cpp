#include "picture.h"

#include <algorithm>
#include <csetjmp>
#include <cstdio>  // before jpeglib.h, which needs FILE

#include <jpeglib.h>

#define STBI_ONLY_PNG
#define STBI_NO_STDIO
#define STB_IMAGE_IMPLEMENTATION
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#include "../third_party/stb_image.h"
#pragma GCC diagnostic pop

namespace zl {
// An Old 3DS has 64 MB for the whole program.
constexpr size_t kMaxPixels = 24u << 20;      // libjpeg keeps only a few lines of these
constexpr size_t kMaxProgressive = 4u << 20;  // it keeps 3 bytes for each pixel of these
constexpr size_t kMaxPng = 2u << 20;          // all pixels are in memory
constexpr int kChannels = 3;

struct Size {
    int width, height;
};

static Size fitInto(Size size, int maxWidth, int maxHeight) {
    if (size.width <= maxWidth && size.height <= maxHeight) return size;
    const float scale =
        std::min(float(maxWidth) / float(size.width), float(maxHeight) / float(size.height));
    return {std::clamp(int(float(size.width) * scale + .5f), 1, maxWidth),
            std::clamp(int(float(size.height) * scale + .5f), 1, maxHeight)};
}

// Each new pixel is the mean of the area that it covers. Pixels on its edge count in part.
static void shrink(const Picture& in, Size size, Picture& out) {
    out.width = size.width;
    out.height = size.height;
    out.pixels.resize(size_t(size.width) * size.height * kChannels);
    const float stepX = float(in.width) / float(size.width),
                stepY = float(in.height) / float(size.height);
    uint8_t* target = out.pixels.data();
    for (int row = 0; row < size.height; row++) {
        const float top = float(row) * stepY, bottom = top + stepY;
        const int lastY = std::min(int(bottom), in.height - 1);
        for (int column = 0; column < size.width; column++) {
            const float left = float(column) * stepX, right = left + stepX;
            const int lastX = std::min(int(right), in.width - 1);
            float sum[kChannels] = {}, area = 0;
            for (int y = int(top); y <= lastY; y++) {
                const float height = std::min(bottom, float(y + 1)) - std::max(top, float(y));
                const uint8_t* source =
                    &in.pixels[(size_t(y) * in.width + size_t(left)) * kChannels];
                for (int x = int(left); x <= lastX; x++) {
                    const float part =
                        height * (std::min(right, float(x + 1)) - std::max(left, float(x)));
                    for (float& channel : sum)
                        channel += part * float(*source++);
                    area += part;
                }
            }
            for (const float channel : sum)
                *target++ = uint8_t(std::min(channel / area + .5f, 255.f));
        }
    }
}

// ---- JPEG -------------------------------------------------------------------

namespace {
struct JpegErrors {
    jpeg_error_mgr base;  // first: libjpeg gives a pointer to it
    jmp_buf failed;
};
}  // namespace

// Between setjmp and longjmp no C++ object may be made: its destructor would not run.
static bool decodeJpeg(const std::string& file, int maxWidth, int maxHeight, Picture& out) {
    jpeg_decompress_struct jpeg;
    JpegErrors errors;
    jpeg.err = jpeg_std_error(&errors.base);
    errors.base.error_exit = [](j_common_ptr info) {
        longjmp(reinterpret_cast<JpegErrors*>(info->err)->failed, 1);
    };
    errors.base.output_message = [](j_common_ptr) {};
    if (setjmp(errors.failed)) {
        jpeg_destroy_decompress(&jpeg);
        return false;
    }
    jpeg_create_decompress(&jpeg);
    jpeg_mem_src(&jpeg, reinterpret_cast<const unsigned char*>(file.data()), file.size());
    jpeg_read_header(&jpeg, TRUE);
    const size_t pixels = size_t(jpeg.image_width) * jpeg.image_height;
    if (pixels > (jpeg_has_multiple_scans(&jpeg) ? kMaxProgressive : kMaxPixels)) {
        jpeg_destroy_decompress(&jpeg);
        return false;
    }

    // Let libjpeg do most of the work: it can decode at 1/2, 1/4 or 1/8 of the size.
    const Size wanted =
        fitInto({int(jpeg.image_width), int(jpeg.image_height)}, maxWidth, maxHeight);
    jpeg.out_color_space = JCS_RGB;
    jpeg.scale_num = 1;
    for (jpeg.scale_denom = 8; jpeg.scale_denom > 1; jpeg.scale_denom /= 2) {
        jpeg_calc_output_dimensions(&jpeg);
        if (int(jpeg.output_width) >= wanted.width && int(jpeg.output_height) >= wanted.height)
            break;
    }
    jpeg_start_decompress(&jpeg);
    out.width = int(jpeg.output_width);
    out.height = int(jpeg.output_height);
    out.pixels.resize(size_t(out.width) * out.height * kChannels);
    while (jpeg.output_scanline < jpeg.output_height) {
        JSAMPROW line = &out.pixels[size_t(jpeg.output_scanline) * out.width * kChannels];
        jpeg_read_scanlines(&jpeg, &line, 1);
    }
    jpeg_finish_decompress(&jpeg);
    jpeg_destroy_decompress(&jpeg);
    return true;
}

// ---- PNG --------------------------------------------------------------------

static bool decodePng(const std::string& file, Picture& out) {
    const auto* data = reinterpret_cast<const uint8_t*>(file.data());
    const int size = int(file.size());
    int width = 0, height = 0, channels = 0;
    if (!stbi_info_from_memory(data, size, &width, &height, &channels)) return false;
    if (width < 1 || height < 1 || size_t(width) * height > kMaxPng) return false;
    uint8_t* pixels = stbi_load_from_memory(data, size, &width, &height, &channels, kChannels);
    if (!pixels) return false;
    out.width = width;
    out.height = height;
    out.pixels.assign(pixels, pixels + size_t(width) * height * kChannels);
    stbi_image_free(pixels);
    return true;
}

bool decodePicture(const std::string& file, int maxWidth, int maxHeight, Picture& out) {
    Picture picture;
    const bool isJpeg = file.compare(0, 2, "\xff\xd8") == 0;
    if (!(isJpeg ? decodeJpeg(file, maxWidth, maxHeight, picture) : decodePng(file, picture)))
        return false;
    const Size size = fitInto({picture.width, picture.height}, maxWidth, maxHeight);
    if (size.width == picture.width && size.height == picture.height)
        out = std::move(picture);
    else
        shrink(picture, size, out);
    return true;
}
}  // namespace zl
