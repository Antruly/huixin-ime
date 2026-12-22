#include "emoji_table.h"

#include "platform.h"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <string_view>
#include <utility>

namespace huixin {

namespace {

/// 行首、行尾要 trim 的字符。别名与内容中间的空格保留。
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

/// 按单个分隔符拆开，去掉两端空白。
std::vector<std::string_view> split(std::string_view text, char delimiter) {
    std::vector<std::string_view> fields;
    std::size_t start = 0;
    for (;;) {
        const auto at = text.find(delimiter, start);
        if (at == std::string_view::npos) {
            fields.push_back(text.substr(start));
            return fields;
        }
        fields.push_back(text.substr(start, at - start));
        start = at + 1;
    }
}

/// 别名归一化：去掉可选的 v 前缀。空串表示这个别名无效。
std::string_view aliasOf(std::string_view text) {
    text = trim(text);
    if (!text.empty() && text.front() == 'v') {
        text.remove_prefix(1);
    }
    return text;
}

/// 装进表里；同一别名多行按文件顺序追加，同别名同文本只留先出现的。
template <typename Table>
void appendTo(Table &table, std::string_view alias, std::string_view value,
              std::size_t &count) {
    if (alias.empty() || value.empty()) {
        return;
    }
    auto &values = table[std::string(alias)];
    const bool seen = std::any_of(values.begin(), values.end(),
                                  [value](const std::string &item) {
                                      return item == value;
                                  });
    if (seen) {
        return;
    }
    values.emplace_back(value);
    ++count;
}

/// 菜单展示序列：按出现顺序收一条，重复的跳过。
void rememberUnique(std::vector<std::string> &list, std::string_view value) {
    if (value.empty()) {
        return;
    }
    if (std::find(list.begin(), list.end(), value) != list.end()) {
        return;
    }
    list.emplace_back(value);
}

/// 安装目录优先，开发树兜底；都没有返回空串。
std::string findDataFile(std::string_view name) {
    const std::string fileName(name);
#ifdef HUIXIN_DATA_DIR
    {
        const std::filesystem::path installed =
            std::filesystem::path(HUIXIN_DATA_DIR) / fileName;
        std::error_code ec;
        if (std::filesystem::is_regular_file(installed, ec) && !ec) {
            return installed.string();
        }
    }
#endif
    {
        const std::filesystem::path local =
            std::filesystem::path("data") / fileName;
        std::error_code ec;
        if (std::filesystem::is_regular_file(local, ec) && !ec) {
            return local.string();
        }
    }
#ifdef HUIXIN_SOURCE_DIR
    {
        const std::filesystem::path source =
            std::filesystem::path(HUIXIN_SOURCE_DIR) / "data" / fileName;
        std::error_code ec;
        if (std::filesystem::is_regular_file(source, ec) && !ec) {
            return source.string();
        }
    }
#endif
    return {};
}

} // namespace

std::string defaultDataFile(std::string_view name) {
    return findDataFile(name);
}

std::string defaultEmojiPath() { return findDataFile("emoji.tsv"); }

std::string defaultSymbolsPath() { return findDataFile("symbols.tsv"); }

namespace {

std::string userDataFile(std::string_view name) {
    const std::string root = platform::configDir();
    if (root.empty()) {
        return {};
    }
    return (std::filesystem::path(root) / std::string(name)).string();
}

} // namespace

std::string userEmojiPath() { return userDataFile("emoji-user.tsv"); }

std::string userSymbolsPath() { return userDataFile("symbols-user.tsv"); }

bool EmojiTable::load(const std::string &path) { return loadFile(path); }

bool EmojiTable::loadUser(const std::string &path) { return loadFile(path); }

bool EmojiTable::loadFile(const std::string &path) {
    if (path.empty()) {
        return false;
    }
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        return false;
    }
    std::string content;
    content.assign(std::istreambuf_iterator<char>(in),
                   std::istreambuf_iterator<char>());
    const std::string name =
        std::filesystem::path(path).filename().string();
    const bool symbolsOnly = name.find("symbols") != std::string::npos;
    if (!loadContent(content, symbolsOnly)) {
        return false;
    }
    enabled_ = !emoji_.empty() || !symbols_.empty();
    return true;
}

bool EmojiTable::loadContent(std::string_view content, bool symbolsOnly) {
    std::size_t start = 0;
    while (start <= content.size()) {
        const auto newline = content.find('\n', start);
        const std::string_view raw =
            newline == std::string_view::npos
                ? content.substr(start)
                : content.substr(start, newline - start);
        start = newline == std::string_view::npos ? content.size() + 1
                                                  : newline + 1;

        const std::string_view line = trim(raw);
        if (line.empty() || line.front() == '#') {
            continue;
        }
        auto fields = split(line, '\t');
        if (symbolsOnly) {
            if (fields.size() != 3 || trim(fields[2]).empty()) {
                ++badLines_;
                continue;
            }
            const std::string_view alias = aliasOf(fields[0]);
            bool any = false;
            for (const auto &token : split(fields[1], ' ')) {
                const std::string_view value = trim(token);
                if (value.empty()) {
                    continue;
                }
                if (!alias.empty()) {
                    appendTo(symbols_, alias, value, symbolCount_);
                    rememberUnique(symbolValues_, value);
                }
                any = true;
            }
            if (!any || alias.empty()) {
                ++badLines_;
            }
        } else {
            if (fields.size() != 3 || trim(fields[1]).empty() ||
                trim(fields[2]).empty()) {
                ++badLines_;
                continue;
            }
            const std::string_view face = trim(fields[1]);
            bool any = false;
            for (const auto &token : split(fields[0], ',')) {
                const std::string_view alias = aliasOf(token);
                if (alias.empty()) {
                    continue;
                }
                appendTo(emoji_, alias, face, count_);
                any = true;
            }
            if (any) {
                rememberUnique(emojiValues_, face);
            } else {
                ++badLines_;
            }
        }
    }
    return true;
}

std::vector<Candidate> EmojiTable::lookup(std::string_view keys,
                                          bool symbolsOnly) const {
    std::vector<Candidate> out;
    // 单字母 v 不触发，正常走拼音。
    if (!enabled_ || keys.size() <= 1 || keys.front() != 'v') {
        return out;
    }
    const std::string_view alias = keys.substr(1);
    const auto &table = symbolsOnly ? symbols_ : emoji_;
    const auto iter = table.find(alias);
    if (iter == table.end()) {
        return out;
    }
    out.reserve(iter->second.size());
    for (const auto &value : iter->second) {
        Candidate candidate;
        candidate.text = value;
        candidate.source = std::string(keys);
        candidate.badge = symbolsOnly ? "符号" : "表情";
        candidate.emoji = true;
        out.push_back(std::move(candidate));
    }
    return out;
}

} // namespace huixin
