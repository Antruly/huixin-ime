#include "phrase_table.h"

#include <sys/stat.h>

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <sstream>
#include <utility>

namespace huixin {

namespace {

/// 行首、行尾要 trim 的字符。内容中间的空格保留。
bool isBlank(char c) {
    return c == ' ' || c == '\t' || c == '\r' || c == '\n';
}

std::string_view trim(std::string_view text) {
    std::size_t begin = 0;
    std::size_t end = text.size();
    while (begin < end && isBlank(text[begin])) {
        ++begin;
    }
    while (end > begin && isBlank(text[end - 1])) {
        --end;
    }
    return text.substr(begin, end - begin);
}

/// 一次 stat 的当前值。文件不存在或不是普通文件时 valid 为 false。
struct FileStat {
    bool valid = false;
    std::int64_t mtimeSec = 0;
    std::int64_t mtimeNsec = 0;
    std::int64_t size = 0;
};

FileStat statOf(const std::string &path) {
    FileStat result;
    struct stat info {};
    if (path.empty() || ::stat(path.c_str(), &info) != 0) {
        return result;
    }
    if (!S_ISREG(info.st_mode)) {
        return result;
    }
    result.valid = true;
    result.mtimeSec = static_cast<std::int64_t>(info.st_mtim.tv_sec);
    result.mtimeNsec = static_cast<std::int64_t>(info.st_mtim.tv_nsec);
    result.size = static_cast<std::int64_t>(info.st_size);
    return result;
}

} // namespace

std::string defaultPhrasesPath() {
    const std::string name = "/huixin/phrases.txt";
    if (const char *xdg = std::getenv("XDG_CONFIG_HOME"); xdg && *xdg) {
        return std::string(xdg) + name;
    }
    if (const char *home = std::getenv("HOME"); home && *home) {
        return std::string(home) + "/.config" + name;
    }
    return {};
}

PhraseTable::PhraseTable(std::string path) : path_(std::move(path)) {
    // 文件在就趁构造读一次；之后按键路径上 refreshIfChanged() 只需 stat。
    refreshIfChanged();
}

void PhraseTable::clear() {
    table_.clear();
    count_ = 0;
    badLines_ = 0;
}

bool PhraseTable::changed() const {
    const FileStat current = statOf(path_);
    if (!current.valid) {
        return enabled_;
    }
    if (!hasStat_) {
        return true;
    }
    return current.mtimeSec != mtimeSec_ || current.mtimeNsec != mtimeNsec_ ||
           current.size != sizeBytes_;
}

void PhraseTable::refreshIfChanged() {
    const FileStat current = statOf(path_);
    if (!current.valid) {
        // 文件没了：表整体停用。只在状态真的变了时加 generation。
        const bool wasEnabled = enabled_;
        clear();
        enabled_ = false;
        hasStat_ = false;
        if (wasEnabled) {
            ++generation_;
        }
        return;
    }
    if (hasStat_ && current.mtimeSec == mtimeSec_ &&
        current.mtimeNsec == mtimeNsec_ && current.size == sizeBytes_) {
        return;
    }

    std::ifstream in(path_, std::ios::binary);
    if (!in) {
        enabled_ = false;
        clear();
        hasStat_ = false;
        ++generation_;
        return;
    }
    std::string content;
    content.assign(std::istreambuf_iterator<char>(in),
                   std::istreambuf_iterator<char>());

    mtimeSec_ = current.mtimeSec;
    mtimeNsec_ = current.mtimeNsec;
    sizeBytes_ = current.size;
    hasStat_ = true;
    enabled_ = true;
    load(content);
    ++generation_;
}

void PhraseTable::load(std::string_view content) {
    clear();
    std::istringstream in{std::string(content)};
    std::string line;
    while (std::getline(in, line)) {
        const std::string_view trimmed = trim(line);
        if (trimmed.empty() || trimmed.front() == '#') {
            continue;
        }
        // 缩写与内容之间：优先制表符，其次首个空白。
        std::size_t split = trimmed.find('\t');
        if (split == std::string_view::npos) {
            for (std::size_t i = 0; i < trimmed.size(); ++i) {
                if (isBlank(trimmed[i])) {
                    split = i;
                    break;
                }
            }
        }
        if (split == std::string_view::npos) {
            ++badLines_;
            continue;
        }
        const std::string_view key = trim(trimmed.substr(0, split));
        const std::string_view value = trim(trimmed.substr(split + 1));
        if (key.empty() || value.empty()) {
            ++badLines_;
            continue;
        }
        table_[std::string(key)].emplace_back(value);
        ++count_;
    }
}

std::vector<std::string> PhraseTable::match(std::string_view keys) const {
    std::vector<std::string> out;
    if (!enabled_ || keys.empty()) {
        return out;
    }
    const auto iter = table_.find(keys);
    if (iter == table_.end()) {
        return out;
    }
    // 返回副本：候选缓存要活过表的重载。
    out = iter->second;
    return out;
}

} // namespace huixin
