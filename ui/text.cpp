#include "text.h"

#include "../core/util.h"

namespace zl {
static bool isEmoji(unsigned c) {
    return c >= 0x1f000 || (c >= 0x2600 && c < 0x27c0);
}

static const char* emoticon(unsigned emoji) {
    switch (emoji) {
        case 0x1f600:
        case 0x1f601:
        case 0x1f603:
        case 0x1f604:
        case 0x1f606: return ":D";
        case 0x263a:
        case 0x1f60a:
        case 0x1f642:
        case 0x1f970: return ":)";
        case 0x1f602:
        case 0x1f923: return "=))";
        case 0x1f622:
        case 0x1f62d:
        case 0x1f97a: return ":'(";
        case 0x2639:
        case 0x1f614:
        case 0x1f61e:
        case 0x1f641: return ":(";
        case 0x1f609: return ";)";
        case 0x1f61b:
        case 0x1f61c:
        case 0x1f61d: return ":P";
        case 0x1f60d:
        case 0x1f618: return ":*";
        case 0x2764:
        case 0x1f495:
        case 0x1f496:
        case 0x1f499:
        case 0x1f49a: return "<3";
        case 0x1f44d: return "(y)";
        case 0x1f3fb:  // skin tones
        case 0x1f3fc:
        case 0x1f3fd:
        case 0x1f3fe:
        case 0x1f3ff: return "";
        default: return "(emoji)";
    }
}

static bool isInvisible(unsigned c) {
    const bool control = c < 32 && c != '\n';
    const bool joiner = c == 0x200b || c == 0x200d || c == 0xfe0f || c == 0xfeff;
    return control || joiner;
}

std::string readable(const std::string& s) {
    std::string out;
    for (size_t i = 0; i < s.size();) {
        unsigned c;
        const size_t next = nextCodepoint(s, i, c);
        if (isEmoji(c))
            out += emoticon(c);
        else if (c == '\t')
            out += ' ';
        else if (!isInvisible(c))
            out.append(s, i, next - i);
        i = next;
    }
    return out;
}

float widthOf(Gfx& g, const std::string& s) {
    float width = 0;
    for (size_t i = 0; i < s.size();) {
        unsigned c;
        i = nextCodepoint(s, i, c);
        width += g.advance(c);
    }
    return width;
}

std::string fit(Gfx& g, const std::string& s, float maxWidth) {
    const float dots = widthOf(g, "...");
    float width = 0;
    size_t keep = 0;  // this much fits together with the dots
    for (size_t i = 0; i < s.size();) {
        unsigned c;
        const size_t next = nextCodepoint(s, i, c);
        if (c == '\n') return s.substr(0, keep) + "...";
        width += g.advance(c);
        if (width > maxWidth) return s.substr(0, keep) + "...";
        if (width + dots <= maxWidth) keep = next;
        i = next;
    }
    return s;
}

std::vector<std::string> wrap(Gfx& g, const std::string& s, float maxWidth, size_t maxLines) {
    constexpr size_t kNone = std::string::npos;
    std::vector<std::string> lines;
    size_t start = 0, space = kNone;  // of this line, and its last space
    float width = 0, afterSpace = 0;  // of this line, and of its last word
    const auto breakLine = [&](size_t end, size_t nextStart) {
        lines.push_back(s.substr(start, end - start));
        start = nextStart;
        space = kNone;
        width = 0;
    };
    for (size_t i = 0; i < s.size() && lines.size() < maxLines;) {
        unsigned c;
        const size_t next = nextCodepoint(s, i, c);
        const float advance = c == '\n' ? 0 : g.advance(c);
        const bool full = width + advance > maxWidth && i > start;
        if (c == '\n' || (full && c == ' ')) {
            breakLine(i, next);
            i = next;
            continue;
        }
        if (full && space != kNone) {  // move the last word to the next line
            breakLine(space, space + 1);
            width = afterSpace;
        } else if (full) {
            breakLine(i, i);
        }
        width += advance;
        afterSpace += advance;
        if (c == ' ') {
            space = i;
            afterSpace = 0;
        }
        i = next;
    }
    if (lines.size() < maxLines)
        lines.push_back(s.substr(start));
    else
        lines.back() += "...";
    return lines;
}

void drawCentered(Gfx& g, float x, float width, float y, const std::string& s, uint32_t color) {
    g.text(x + (width - widthOf(g, s)) / 2, y, s, color);
}
}  // namespace zl
