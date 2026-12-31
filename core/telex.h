// Telex to Vietnamese, and composition of combining marks for display.
#pragma once
#include <string>

namespace zl {
std::string telex(const std::string& typed);             // "tieengs Vieetj" -> "tiếng Việt"
std::string composeVietnamese(const std::string& utf8);  // NFD -> NFC, Vietnamese letters only
}  // namespace zl
