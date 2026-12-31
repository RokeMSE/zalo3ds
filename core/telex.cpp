#include "telex.h"

#include <vector>

#include "telex_table.inc"
#include "util.h"

namespace zl {
using Text = std::vector<unsigned>;

// ---- Letters ----------------------------------------------------------------

// The rows of kTones. The capitals follow in the same order.
enum Base { A, ABreve, ACirc, E, ECirc, I, O, OCirc, OHorn, U, UHorn, Y, BaseCount };

enum Tone { NoTone, Grave, Acute, Hook, Tilde, Dot, ToneCount };

struct Vowel {
    int base, tone;
    bool capital;
};

static bool findVowel(unsigned c, Vowel& vowel) {
    for (int row = 0; row < 2 * BaseCount; row++)
        for (int tone = 0; tone < ToneCount; tone++)
            if (kTones[row][tone] == c) {
                vowel = {row % BaseCount, tone, row >= BaseCount};
                return true;
            }
    return false;
}

static unsigned letter(int base, bool capital, int tone = NoTone) {
    return kTones[base + (capital ? BaseCount : 0)][tone];
}

static bool isLetter(unsigned c) {
    return (c | 32) >= 'a' && (c | 32) <= 'z';
}

static unsigned lower(unsigned c) {
    return c < 128 ? c | 32 : c;
}

static Text decode(const std::string& s) {
    Text text;
    for (size_t i = 0; i < s.size();) {
        unsigned c;
        i = nextCodepoint(s, i, c);
        text.push_back(c);
    }
    return text;
}

static std::string encode(const Text& text) {
    std::string s;
    const auto continuation = [&](unsigned bits) { s += char(0x80 | (bits & 0x3f)); };
    for (unsigned c : text) {
        if (c < 0x80) {
            s += char(c);
        } else if (c < 0x800) {
            s += char(0xc0 | c >> 6);
            continuation(c);
        } else if (c < 0x10000) {
            s += char(0xe0 | c >> 12);
            continuation(c >> 6);
            continuation(c);
        } else {
            s += char(0xf0 | c >> 18);
            continuation(c >> 12);
            continuation(c >> 6);
            continuation(c);
        }
    }
    return s;
}

// ---- Telex ------------------------------------------------------------------

// Converts one word, key by key.
class TelexWord {
public:
    void type(unsigned key);
    Text finish() const;

private:
    bool toneKey(unsigned key);
    bool strokeKey(unsigned key);
    bool circumflexKey(unsigned key);
    bool hornKey(unsigned key);
    void cancel(unsigned key);
    bool hasVowel() const;
    bool isU(size_t i, Vowel& vowel) const;
    size_t tonePosition() const;

    Text letters_;  // without the tone
    int tone_ = NoTone;
    bool literal_ = false;  // a doubled key cancels: the rest stays as typed
};

void TelexWord::type(unsigned key) {
    if (!literal_ && (toneKey(key) || strokeKey(key) || circumflexKey(key) || hornKey(key))) return;
    letters_.push_back(key);
}

// The key repeats and so undoes its mark: it is a letter now.
void TelexWord::cancel(unsigned key) {
    letters_.push_back(key);
    literal_ = true;
}

bool TelexWord::hasVowel() const {
    Vowel vowel;
    for (unsigned c : letters_)
        if (findVowel(c, vowel)) return true;
    return false;
}

// f s r x j set a tone, z removes it.
bool TelexWord::toneKey(unsigned key) {
    int tone;
    switch (lower(key)) {
        case 'f': tone = Grave; break;
        case 's': tone = Acute; break;
        case 'r': tone = Hook; break;
        case 'x': tone = Tilde; break;
        case 'j': tone = Dot; break;
        case 'z':
            if (tone_ == NoTone) return false;
            tone_ = NoTone;
            return true;
        default: return false;
    }
    if (!hasVowel()) return false;
    if (tone_ == tone) {
        tone_ = NoTone;
        cancel(key);
    } else {
        tone_ = tone;
    }
    return true;
}

// dd -> đ
bool TelexWord::strokeKey(unsigned key) {
    constexpr unsigned kStroke = 0x111, kCapitalStroke = 0x110;
    if (lower(key) != 'd' || letters_.empty()) return false;
    unsigned& first = letters_[0];
    switch (first) {
        case 'd': first = kStroke; return true;
        case 'D': first = kCapitalStroke; return true;
        case kStroke: first = 'd'; break;
        case kCapitalStroke: first = 'D'; break;
        default: return false;
    }
    cancel(key);
    return true;
}

// aa -> â, ee -> ê, oo -> ô. The key can come after the final consonants.
bool TelexWord::circumflexKey(unsigned key) {
    int plain, marked, other;  // other: the same letter with a breve or horn
    switch (lower(key)) {
        case 'a': plain = A, marked = ACirc, other = ABreve; break;
        case 'e': plain = E, marked = ECirc, other = E; break;
        case 'o': plain = O, marked = OCirc, other = OHorn; break;
        default: return false;
    }
    for (size_t i = letters_.size(); i-- > 0;) {
        Vowel v;
        if (!findVowel(letters_[i], v)) continue;
        if (v.base == plain || v.base == other) {
            letters_[i] = letter(marked, v.capital);
            return true;
        }
        if (v.base == marked) {
            letters_[i] = letter(plain, v.capital);
            cancel(key);
            return true;
        }
        const bool last = i + 1 == letters_.size();
        if (last && v.base != I && v.base != U && v.base != Y) return false;
    }
    return false;
}

bool TelexWord::isU(size_t i, Vowel& vowel) const {
    return findVowel(letters_[i], vowel) && vowel.base == U;
}

// w adds the horn or the breve: ư ơ ă.
bool TelexWord::hornKey(unsigned key) {
    if (lower(key) != 'w') return false;
    for (size_t i = letters_.size(); i-- > 0;) {
        Vowel v, before;
        if (!findVowel(letters_[i], v)) continue;
        const bool afterU = i > 0 && isU(i - 1, before);
        const bool afterQu = afterU && i > 1 && lower(letters_[i - 2]) == 'q';
        const auto addHornBefore = [&] { letters_[i - 1] = letter(UHorn, before.capital); };

        switch (v.base) {
            case O:
            case OCirc:
                if (afterU && !afterQu) addHornBefore();  // uo -> ươ
                letters_[i] = letter(OHorn, v.capital);
                return true;
            case A:
                if (afterU && !afterQu)
                    addHornBefore();  // ua -> ưa
                else
                    letters_[i] = letter(ABreve, v.capital);
                return true;
            case ACirc: letters_[i] = letter(ABreve, v.capital); return true;
            case U:
                if (afterU) {  // uu -> ưu
                    addHornBefore();
                    return true;
                }
                // It is already ưu if ư is before this u.
                if (i > 0 && findVowel(letters_[i - 1], before) && before.base == UHorn)
                    return true;
                letters_[i] = letter(UHorn, v.capital);
                return true;
            case ABreve: letters_[i] = letter(A, v.capital); break;
            case OHorn: letters_[i] = letter(O, v.capital); break;
            case UHorn: letters_[i] = letter(U, v.capital); break;
            default: continue;
        }
        cancel(key);
        return true;
    }
    return false;
}

// The place of the tone, in the "old" style: hòa, thủy. There must be a vowel.
size_t TelexWord::tonePosition() const {
    std::vector<size_t> vowels;
    size_t marked = letters_.size();
    for (size_t i = 0; i < letters_.size(); i++) {
        Vowel v;
        if (!findVowel(letters_[i], v)) continue;
        // qu and gi are consonants if another vowel follows.
        const unsigned first = lower(letters_[0]);
        const bool consonant =
            i == 1 && ((first == 'q' && v.base == U) || (first == 'g' && v.base == I));
        if (!consonant) vowels.push_back(i);
        const bool plain =
            v.base == A || v.base == E || v.base == I || v.base == O || v.base == U || v.base == Y;
        if (!plain) marked = i;
    }
    if (vowels.empty()) return 1;  // only the u of "qu" or the i of "gi"
    if (marked < letters_.size()) return marked;
    if (vowels.size() == 1) return vowels[0];
    const bool closed = vowels.back() + 1 < letters_.size();  // a consonant follows
    return vowels.size() == 3 || closed ? vowels[1] : vowels[0];
}

Text TelexWord::finish() const {
    Text word = letters_;
    if (tone_ == NoTone) return word;
    unsigned& c = word[tonePosition()];
    Vowel v;
    if (findVowel(c, v)) c = letter(v.base, v.capital, tone_);
    return word;
}

// Links and mail addresses stay as typed.
static bool isAddress(const std::string& token) {
    return token.find("://") != std::string::npos || !token.compare(0, 4, "www.") ||
           token.find('@') != std::string::npos;
}

static void convertToken(const std::string& token, Text& out) {
    TelexWord word;
    const auto endWord = [&] {
        const Text letters = word.finish();
        out.insert(out.end(), letters.begin(), letters.end());
        word = TelexWord();
    };
    for (unsigned c : decode(token)) {
        if (isLetter(c)) {
            word.type(c);
        } else {
            endWord();
            out.push_back(c);
        }
    }
    endWord();
}

std::string telex(const std::string& typed) {
    std::string out;
    for (size_t start = 0; start < typed.size();) {
        size_t end = typed.find_first_of(" \n\t", start);
        if (end == std::string::npos) end = typed.size();
        const std::string token = typed.substr(start, end - start);
        Text text;
        if (isAddress(token))
            text = decode(token);
        else
            convertToken(token, text);
        out += encode(text);
        if (end < typed.size()) out += typed[end];
        start = end + 1;
    }
    return out;
}

// ---- Combining marks --------------------------------------------------------

static int toneOfMark(unsigned mark) {
    switch (mark) {
        case 0x300: return Grave;
        case 0x301: return Acute;
        case 0x309: return Hook;
        case 0x303: return Tilde;
        case 0x323: return Dot;
        default: return NoTone;
    }
}

// Adds a combining mark to a letter. False if there is no such letter.
static bool combine(unsigned& c, unsigned mark) {
    constexpr unsigned kCircumflex = 0x302, kBreve = 0x306, kHorn = 0x31b;

    static const struct {
        unsigned mark;
        int from, to;
    } kShapes[] = {
        {kCircumflex, A, ACirc}, {kCircumflex, E, ECirc}, {kCircumflex, O, OCirc},
        {kBreve, A, ABreve},     {kHorn, O, OHorn},       {kHorn, U, UHorn},
    };

    if (mark < 0x300 || mark > 0x36f) return false;
    Vowel v;
    if (!findVowel(c, v)) return false;
    const int tone = toneOfMark(mark);
    if (tone != NoTone && v.tone == NoTone) {
        c = letter(v.base, v.capital, tone);
        return true;
    }
    for (auto& shape : kShapes) {
        if (shape.mark != mark || shape.from != v.base) continue;
        c = letter(shape.to, v.capital, v.tone);
        return true;
    }
    return false;
}

std::string composeVietnamese(const std::string& utf8) {
    if (utf8.find('\xcc') == std::string::npos) return utf8;  // no combining marks
    Text out;
    for (unsigned c : decode(utf8))
        if (out.empty() || !combine(out.back(), c)) out.push_back(c);
    return encode(out);
}

std::string plainLetters(const std::string& utf8) {
    static const char kPlain[] = "aaaeeiooouuy";  // in the order of Base
    constexpr unsigned kCapitalD = 0x110, kSmallD = 0x111;

    std::string out;
    for (unsigned c : decode(composeVietnamese(utf8))) {
        Vowel v;
        if (findVowel(c, v))
            c = v.capital ? kPlain[v.base] - 32 : kPlain[v.base];
        else if (c == kCapitalD || c == kSmallD)
            c = c == kCapitalD ? 'D' : 'd';
        const bool doubleSpace = c == ' ' && (out.empty() || out.back() == ' ');
        if (c >= ' ' && c < 127 && !doubleSpace) out += char(c);
    }
    if (!out.empty() && out.back() == ' ') out.pop_back();
    return out;
}
}  // namespace zl
