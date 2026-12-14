#include "user_dict.h"

#include "platform.h"
#include "pinyin_core.h"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <unordered_set>
#include <utility>

namespace huixin {

namespace {

bool isLineBlank(char c) {
    return c == ' ' || c == '\t' || c == '\r' || c == '\n';
}

std::string_view trimLine(std::string_view text) {
    std::size_t begin = 0;
    std::size_t end = text.size();
    while (begin < end && isLineBlank(text[begin])) {
        ++begin;
    }
    while (end > begin && isLineBlank(text[end - 1])) {
        --end;
    }
    return text.substr(begin, end - begin);
}

/// 读音只认小写字母与空格；其余字符（数字、大写、标点）一律算坏行。
bool pinyinCharsValid(std::string_view text) {
    for (const char c : text) {
        if (c == ' ') {
            continue;
        }
        if (c < 'a' || c > 'z') {
            return false;
        }
    }
    return true;
}

/// 去掉拼音里的空格，得到比较用的紧凑串。
std::string squeezePinyin(std::string_view text) {
    std::string out;
    out.reserve(text.size());
    for (const char c : text) {
        if (c != ' ') {
            out.push_back(c);
        }
    }
    return out;
}

std::string readWholeFile(const std::string &path, bool &ok) {
    ok = false;
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        return {};
    }
    std::string content((std::istreambuf_iterator<char>(in)),
                        std::istreambuf_iterator<char>());
    ok = true;
    return content;
}

} // namespace

std::string defaultUserDictPath() {
    const std::string root = platform::dataDir();
    if (root.empty()) {
        return {};
    }
    return root + "/userdict.txt";
}

UserDictLine parseUserDictLine(std::string_view line, std::string &word,
                               std::string &pinyin) {
    const std::string_view trimmed = trimLine(line);
    if (trimmed.empty() || trimmed.front() == '#') {
        return UserDictLine::Skip;
    }
    const std::size_t split = trimmed.find('\t');
    if (split == std::string_view::npos) {
        return UserDictLine::Bad;
    }
    const std::string_view left = trimLine(trimmed.substr(0, split));
    const std::string_view right = trimmed.substr(split + 1);
    if (left.empty() || !pinyinCharsValid(right)) {
        return UserDictLine::Bad;
    }
    std::string squeezed = squeezePinyin(right);
    if (squeezed.empty()) {
        return UserDictLine::Bad;
    }
    word.assign(left);
    pinyin = std::move(squeezed);
    return UserDictLine::Entry;
}

UserDict::UserDict(std::string path) : path_(std::move(path)) {
    if (path_.empty()) {
        return;
    }
    std::error_code ec;
    if (!std::filesystem::is_regular_file(path_, ec) || ec) {
        return;
    }
    bool readOk = false;
    const std::string content = readWholeFile(path_, readOk);
    if (!readOk) {
        return;
    }
    enabled_ = true;
    // 重复词（同词同拼音）只保留第一条；判定用一条拼好的键。
    std::unordered_set<std::string> seen;
    std::size_t start = 0;
    while (start <= content.size()) {
        const std::size_t newline = content.find('\n', start);
        const std::string_view line =
            newline == std::string::npos
                ? std::string_view(content).substr(start)
                : std::string_view(content).substr(start, newline - start);
        std::string word;
        std::string pinyin;
        switch (parseUserDictLine(line, word, pinyin)) {
            case UserDictLine::Bad:
                ++badLines_;
                break;
            case UserDictLine::Entry: {
                std::string key = word;
                key.push_back('\t');
                key += pinyin;
                if (seen.insert(std::move(key)).second) {
                    entries_.push_back({std::move(word), std::move(pinyin)});
                }
                break;
            }
            case UserDictLine::Skip:
                break;
        }
        if (newline == std::string::npos) {
            break;
        }
        start = newline + 1;
    }
}

std::vector<std::string> UserDict::match(std::string_view keys) const {
    std::vector<std::string> out;
    if (!enabled_ || keys.empty()) {
        return out;
    }
    const std::string normalized = stripKeySeparators(keys);
    if (normalized.empty()) {
        return out;
    }
    for (const auto &entry : entries_) {
        if (out.size() >= kMaxMatches) {
            break;
        }
        if (entry.pinyin != normalized) {
            continue;
        }
        if (std::find(out.begin(), out.end(), entry.word) != out.end()) {
            continue;
        }
        out.push_back(entry.word);
    }
    return out;
}

} // namespace huixin
