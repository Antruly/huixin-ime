#include "prof_dict.h"

#include "pinyin_core.h"
#include "platform.h"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <unordered_set>
#include <utility>

namespace huixin {

namespace {

constexpr std::size_t kMinWordChars = 2;
constexpr std::size_t kMaxWordChars = 4;

/// 与 traditional.cpp 同一套三段顺序：安装目录 → 相对 data/ → 源码树。
std::string findDataFile(const char *name) {
#ifdef HUIXIN_DATA_DIR
    {
        const std::filesystem::path installed =
            std::filesystem::path(HUIXIN_DATA_DIR) / name;
        std::error_code ec;
        if (std::filesystem::is_regular_file(installed, ec) && !ec) {
            return installed.string();
        }
    }
#endif
    {
        const std::filesystem::path local =
            std::filesystem::path("data") / name;
        std::error_code ec;
        if (std::filesystem::is_regular_file(local, ec) && !ec) {
            return local.string();
        }
    }
#ifdef HUIXIN_SOURCE_DIR
    {
        const std::filesystem::path source =
            std::filesystem::path(HUIXIN_SOURCE_DIR) / "data" / name;
        std::error_code ec;
        if (std::filesystem::is_regular_file(source, ec) && !ec) {
            return source.string();
        }
    }
#endif
    return {};
}

const char *packFile(ProfPack pack) {
    switch (pack) {
    case ProfPack::code:
        return "prof-code.tsv";
    case ProfPack::med:
        return "prof-med.tsv";
    case ProfPack::law:
        return "prof-law.tsv";
    }
    return "prof-code.tsv";
}

std::size_t packIndex(ProfPack pack) {
    switch (pack) {
    case ProfPack::code:
        return 0;
    case ProfPack::med:
        return 1;
    case ProfPack::law:
        return 2;
    }
    return 0;
}

/// 词有几个字。非法字节也各算一个，不在这里纠错。
std::size_t utf8Length(std::string_view text) {
    std::size_t count = 0;
    for (const char c : text) {
        if ((static_cast<unsigned char>(c) & 0xC0) != 0x80) {
            ++count;
        }
    }
    return count;
}

/// 拼音的段数：空格数 + 1。parseUserDictLine 交回的拼音已经去掉空格，
/// 所以段数要从原始行右半边数，去掉两端空白后按单空格计。
std::size_t lineSyllables(std::string_view line) {
    const std::size_t split = line.find('\t');
    if (split == std::string_view::npos) {
        return 0;
    }
    std::string_view right = line.substr(split + 1);
    while (!right.empty() && (right.front() == ' ' || right.front() == '\t' ||
                              right.front() == '\r' || right.front() == '\n')) {
        right.remove_prefix(1);
    }
    while (!right.empty() && (right.back() == ' ' || right.back() == '\t' ||
                              right.back() == '\r' || right.back() == '\n')) {
        right.remove_suffix(1);
    }
    if (right.empty()) {
        return 0;
    }
    std::size_t count = 1;
    for (const char c : right) {
        if (c == ' ') {
            ++count;
        }
    }
    return count;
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

bool ProfMask::contains(ProfPack pack) const {
    switch (pack) {
    case ProfPack::code:
        return code;
    case ProfPack::med:
        return med;
    case ProfPack::law:
        return law;
    }
    return false;
}

std::string defaultProfDictPath(ProfPack pack) {
    return findDataFile(packFile(pack));
}

ProfDictPaths defaultProfDictPaths() {
    return ProfDictPaths{defaultProfDictPath(ProfPack::code),
                         defaultProfDictPath(ProfPack::med),
                         defaultProfDictPath(ProfPack::law)};
}

ProfDict::ProfDict(ProfDictPaths paths) {
    load(ProfPack::code, paths.code);
    load(ProfPack::med, paths.med);
    load(ProfPack::law, paths.law);
}

void ProfDict::load(ProfPack pack, const std::string &path) {
    if (path.empty()) {
        return;
    }
    std::error_code ec;
    if (!std::filesystem::is_regular_file(path, ec) || ec) {
        return;
    }
    bool readOk = false;
    const std::string content = readWholeFile(path, readOk);
    if (!readOk) {
        return;
    }
    Pack &target = packs_[packIndex(pack)];
    std::vector<Entry> &entries = target.entries;
    std::unordered_set<std::string> seen;
    bool rejected = false;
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
                const std::size_t chars = utf8Length(word);
                if (chars < kMinWordChars || chars > kMaxWordChars) {
                    ++badLines_;
                    break;
                }
                // 拼音段数必须与字数相等，逐字对应。parseUserDictLine
                // 交回的 pinyin 去了空格，段数从原始行右半边数。
                const std::size_t syllables = lineSyllables(line);
                if (syllables != chars) {
                    ++badLines_;
                    break;
                }
                std::string key = word;
                key.push_back('\t');
                key += pinyin;
                if (!seen.insert(std::move(key)).second) {
                    break;
                }
                if (entries.size() >= kMaxProfessionEntries) {
                    rejected = true;
                    break;
                }
                entries.push_back(Entry{std::move(word), std::move(pinyin),
                                        syllables});
                break;
            }
            case UserDictLine::Skip:
                break;
        }
        if (rejected || newline == std::string::npos) {
            break;
        }
        start = newline + 1;
    }
    if (rejected) {
        entries.clear();
        target.byPinyin.clear();
        platform::appendLog(
            "专业词库 " + path + " 超过上限 " +
                std::to_string(kMaxProfessionEntries) + " 条，整包不加载",
            platform::LogLevel::Warn);
        return;
    }
    for (const auto &entry : entries) {
        target.byPinyin[entry.pinyin].push_back(entry.word);
    }
}

bool ProfDict::enabled(ProfPack pack) const {
    return !packs_[packIndex(pack)].entries.empty();
}

std::size_t ProfDict::size(ProfPack pack) const {
    return packs_[packIndex(pack)].entries.size();
}

const std::vector<ProfDict::Entry> &ProfDict::entries(ProfPack pack) const {
    return packs_[packIndex(pack)].entries;
}

std::vector<std::string> ProfDict::match(std::string_view keys,
                                         const ProfMask &mask) const {
    std::vector<std::string> out;
    if (!mask.any() || keys.empty()) {
        return out;
    }
    const std::string normalized = stripKeySeparators(keys);
    if (normalized.empty()) {
        return out;
    }
    for (const ProfPack pack : {ProfPack::code, ProfPack::med, ProfPack::law}) {
        if (!mask.contains(pack)) {
            continue;
        }
        // 同一包内文件靠前的先出；跨包时按 code → med → law 合并。
        const auto &byPinyin = packs_[packIndex(pack)].byPinyin;
        const auto found = byPinyin.find(normalized);
        if (found == byPinyin.end()) {
            continue;
        }
        for (const std::string &word : found->second) {
            if (std::find(out.begin(), out.end(), word) != out.end()) {
                continue;
            }
            out.push_back(word);
            if (out.size() >= kMaxMatches) {
                return out;
            }
        }
    }
    return out;
}

} // namespace huixin
