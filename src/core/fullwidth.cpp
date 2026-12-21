#include "fullwidth.h"

#include <cstdint>

namespace huixin {

namespace {

void appendUtf8(std::string &out, std::uint32_t cp) {
    if (cp <= 0x7f) {
        out.push_back(static_cast<char>(cp));
    } else if (cp <= 0x7ff) {
        out.push_back(static_cast<char>(0xc0 | (cp >> 6)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3f)));
    } else if (cp <= 0xffff) {
        out.push_back(static_cast<char>(0xe0 | (cp >> 12)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3f)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3f)));
    } else {
        out.push_back(static_cast<char>(0xf0 | (cp >> 18)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3f)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3f)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3f)));
    }
}

} // namespace

std::string fullwidthForKeySym(KeySym sym) {
    if (sym == 0x20) {
        // U+3000 全角空格。
        return "\xe3\x80\x80";
    }
    if (sym < 0x21 || sym > 0x7e) {
        return {};
    }
    std::string out;
    appendUtf8(out, sym + 0xfee0);
    return out;
}

std::string toFullwidth(std::string_view text) {
    std::string out;
    out.reserve(text.size());
    for (const char ch : text) {
        const auto byte = static_cast<unsigned char>(ch);
        if (byte >= 0x80) {
            out.push_back(ch);
            continue;
        }
        if (const std::string fw = fullwidthForKeySym(byte); !fw.empty()) {
            out += fw;
        } else {
            out.push_back(ch);
        }
    }
    return out;
}

} // namespace huixin
