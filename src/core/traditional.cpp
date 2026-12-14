#include "traditional.h"

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <string_view>
#include <system_error>
#include <unordered_map>
#include <utility>

namespace huixin {

namespace {

using Table = std::unordered_map<std::u32string, std::u32string>;

/// 一行最多收 4 个码点的词条。
constexpr std::size_t kMaxEntryLength = 4;

/// 解码一个 UTF-8 码点。非法序列返回 false，调用方逐字节原样输出。
bool decodeUtf8(std::string_view text, std::size_t &index,
                std::uint32_t &codePoint, std::size_t &length) {
    if (index >= text.size()) {
        return false;
    }
    const auto lead = static_cast<unsigned char>(text[index]);
    if (lead < 0x80) {
        codePoint = lead;
        length = 1;
        return true;
    }
    std::size_t extra = 0;
    std::uint32_t value = 0;
    if ((lead & 0xE0) == 0xC0) {
        extra = 1;
        value = lead & 0x1F;
    } else if ((lead & 0xF0) == 0xE0) {
        extra = 2;
        value = lead & 0x0F;
    } else if ((lead & 0xF8) == 0xF0) {
        extra = 3;
        value = lead & 0x07;
    } else {
        return false;
    }
    if (index + extra >= text.size()) {
        return false;
    }
    for (std::size_t i = 1; i <= extra; ++i) {
        const auto byte = static_cast<unsigned char>(text[index + i]);
        if ((byte & 0xC0) != 0x80) {
            return false;
        }
        value = (value << 6) | (byte & 0x3F);
    }
    codePoint = value;
    length = extra + 1;
    return true;
}

void appendUtf8(std::string &out, std::uint32_t codePoint) {
    if (codePoint < 0x80) {
        out.push_back(static_cast<char>(codePoint));
    } else if (codePoint < 0x800) {
        out.push_back(static_cast<char>(0xC0 | (codePoint >> 6)));
        out.push_back(static_cast<char>(0x80 | (codePoint & 0x3F)));
    } else if (codePoint < 0x10000) {
        out.push_back(static_cast<char>(0xE0 | (codePoint >> 12)));
        out.push_back(static_cast<char>(0x80 | ((codePoint >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (codePoint & 0x3F)));
    } else {
        out.push_back(static_cast<char>(0xF0 | (codePoint >> 18)));
        out.push_back(static_cast<char>(0x80 | ((codePoint >> 12) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | ((codePoint >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (codePoint & 0x3F)));
    }
}

/// 整段解成码点序列。非法字节、空串或超过 kMaxEntryLength 都算失败。
bool decodeAll(std::string_view text, std::u32string &codePoints) {
    codePoints.clear();
    std::size_t index = 0;
    while (index < text.size()) {
        std::uint32_t codePoint = 0;
        std::size_t length = 0;
        if (!decodeUtf8(text, index, codePoint, length)) {
            return false;
        }
        if (codePoints.size() == kMaxEntryLength) {
            return false;
        }
        codePoints.push_back(static_cast<char32_t>(codePoint));
        index += length;
    }
    return !codePoints.empty();
}

/// 一行里恰好一个制表符、两侧各 1–4 个码点，才收。
bool parseLine(std::string_view line, std::u32string &from,
               std::u32string &to) {
    if (!line.empty() && line.back() == '\r') {
        line.remove_suffix(1);
    }
    const auto tab = line.find('\t');
    if (tab == std::string_view::npos ||
        line.find('\t', tab + 1) != std::string_view::npos) {
        return false;
    }
    if (!decodeAll(line.substr(0, tab), from) ||
        !decodeAll(line.substr(tab + 1), to) || from == to) {
        return false;
    }
    return true;
}

Table loadTable(const std::string &path) {
    Table table;
    if (path.empty()) {
        return table;
    }
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        return table;
    }
    std::string content((std::istreambuf_iterator<char>(in)),
                        std::istreambuf_iterator<char>());
    std::size_t start = 0;
    while (start <= content.size()) {
        const auto newline = content.find('\n', start);
        const std::string_view line =
            newline == std::string::npos
                ? std::string_view(content).substr(start)
                : std::string_view(content).substr(start, newline - start);
        if (newline == std::string::npos) {
            start = content.size() + 1;
        } else {
            start = newline + 1;
        }
        if (line.empty() || line.front() == '#') {
            continue;
        }
        std::u32string from;
        std::u32string to;
        if (parseLine(line, from, to)) {
            table.emplace(std::move(from), std::move(to));
        }
    }
    return table;
}

/// 首次调用时装载；表坏了就是空表，转换退化成原样输出。
const Table &table() {
    static const Table loaded = loadTable(defaultTraditionalPath());
    return loaded;
}

} // namespace

std::string defaultTraditionalPath() {
#ifdef HUIXIN_DATA_DIR
    {
        const std::filesystem::path installed =
            std::filesystem::path(HUIXIN_DATA_DIR) / "t2s.tsv";
        std::error_code ec;
        if (std::filesystem::is_regular_file(installed, ec) && !ec) {
            return installed.string();
        }
    }
#endif
    {
        const std::filesystem::path local =
            std::filesystem::path("data") / "t2s.tsv";
        std::error_code ec;
        if (std::filesystem::is_regular_file(local, ec) && !ec) {
            return local.string();
        }
    }
#ifdef HUIXIN_SOURCE_DIR
    {
        const std::filesystem::path source =
            std::filesystem::path(HUIXIN_SOURCE_DIR) / "data" / "t2s.tsv";
        std::error_code ec;
        if (std::filesystem::is_regular_file(source, ec) && !ec) {
            return source.string();
        }
    }
#endif
    return {};
}

std::string toTraditional(std::string_view text) {
    const Table &mapping = table();
    if (mapping.empty()) {
        return std::string(text);
    }
    std::string out;
    out.reserve(text.size());
    std::size_t index = 0;
    std::u32string key;
    while (index < text.size()) {
        // 从当前位置尽量解码 4 个码点，连同各自的字节数一起记下。
        std::uint32_t codePoints[kMaxEntryLength] = {};
        std::size_t lengths[kMaxEntryLength] = {};
        std::size_t count = 0;
        std::size_t offset = index;
        while (count < kMaxEntryLength && offset < text.size()) {
            std::uint32_t codePoint = 0;
            std::size_t length = 0;
            if (!decodeUtf8(text, offset, codePoint, length)) {
                break;
            }
            codePoints[count] = codePoint;
            lengths[count] = length;
            ++count;
            offset += length;
        }
        if (count == 0) {
            out.push_back(text[index]);
            ++index;
            continue;
        }
        // 最长优先：4、3、2 码点试词条，最后 1 码点就是单字回退。
        bool matched = false;
        for (std::size_t take = count; take >= 1 && !matched; --take) {
            key.assign(take, U'\0');
            for (std::size_t i = 0; i < take; ++i) {
                key[i] = static_cast<char32_t>(codePoints[i]);
            }
            const auto hit = mapping.find(key);
            if (hit == mapping.end()) {
                continue;
            }
            for (const char32_t codePoint : hit->second) {
                appendUtf8(out, static_cast<std::uint32_t>(codePoint));
            }
            for (std::size_t i = 0; i < take; ++i) {
                index += lengths[i];
            }
            matched = true;
        }
        if (!matched) {
            out.append(text.substr(index, lengths[0]));
            index += lengths[0];
        }
    }
    return out;
}

} // namespace huixin
