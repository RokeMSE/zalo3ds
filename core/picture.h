// Decodes photos to a small size.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace zl {
struct Picture {
    int width = 0, height = 0;
    std::vector<uint8_t> pixels;  // red, green and blue of each pixel
};

// Reads a JPEG or PNG file. The picture becomes smaller if it does not fit, never larger.
bool decodePicture(const std::string& file, int maxWidth, int maxHeight, Picture& out);
}  // namespace zl
