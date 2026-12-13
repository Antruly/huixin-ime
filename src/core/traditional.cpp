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

namespace huixin {

namespace {

using Table = std::unordered_map<std::uint32_t, std::uint32_t>;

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

/// 一行里恰好一个制表符、两侧各一个码点，才收。
bool parseLine(std::string_view line, std::uint32_t &from,
               std::uint32_t &to) {
    if (!line.empty() && line.back() == '\r') {
        line.remove_suffix(1);
    }
    const auto tab = line.find('\t');
    if (tab == std::string_view::npos ||
        line.find('\t', tab + 1) != std::string_view::npos) {
        return false;
    }
    const std::string_view left = line.substr(0, tab);
    const std::string_view right = line.substr(tab + 1);
    std::size_t index = 0;
    std::size_t length = 0;
    if (!decodeUtf8(left, index, from, length) || length != left.size()) {
        return false;
    }
    index = 0;
    if (!decodeUtf8(right, index, to, length) || length != right.size() ||
        from == to) {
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
        std::uint32_t from = 0;        std::uint32_t to = 0;
        if (parseLine(line, from, to)) {
            table.emplace(from, to);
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
    while (index < text.size()) {
        std::uint32_t codePoint = 0;
        std::size_t length = 0;
        if (!decodeUtf8(text, index, codePoint, length)) {
            out.push_back(text[index]);
            ++index;
            continue;
        }
        const auto hit = mapping.find(codePoint);
        if (hit != mapping.end()) {
            appendUtf8(out, hit->second);
        } else {
            out.append(text.substr(index, length));
        }
        index += length;
    }
    return out;
}

} // namespace huixin
