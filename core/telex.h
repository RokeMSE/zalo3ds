// Telex and VNI to Vietnamese, and composition of combining marks for display.
#pragma once
#include <string>

namespace zl {
enum class Typing { Telex, Vni, English };  // English: stays as typed

// "tieengs Vieetj" in Telex and "tie61ng Vie65t" in VNI are "tiếng Việt".
std::string vietnamese(const std::string& typed, Typing typing);
std::string composeVietnamese(const std::string& utf8);  // NFD -> NFC, Vietnamese letters only
std::string plainLetters(const std::string& utf8);       // "Đỗ Hương" -> "Do Huong", ASCII only
}  // namespace zl
