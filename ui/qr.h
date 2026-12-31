#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace zl {
// Decodes a PNG with a QR code, cuts its white border, and scales it to maxSize or a
// little less. `out` gets size x size gray pixels.
bool qrToGray(const std::string& png, int maxSize, std::vector<uint8_t>& out, int& size);
}  // namespace zl
