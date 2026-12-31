// Measures, cuts and wraps text.
#pragma once
#include <string>
#include <vector>

#include "gfx.h"

namespace zl {
std::string readable(const std::string& s);  // emoji to emoticons, no control characters
float widthOf(Gfx& g, const std::string& s);
// The first line, with "..." if something is missing.
std::string fit(Gfx& g, const std::string& s, float maxWidth);
std::vector<std::string> wrap(Gfx& g, const std::string& s, float maxWidth, size_t maxLines);
void drawCentered(Gfx& g, float x, float width, float y, const std::string& s, uint32_t color);
}  // namespace zl
