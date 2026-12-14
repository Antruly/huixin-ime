#pragma once

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace huixin {

/// 用户词库默认位置：<数据根>/userdict.txt。数据根取不到时返回空串。
std::string defaultUserDictPath();

/// 一行的判定结果。注释与空行是 Skip，不算坏行。
enum class UserDictLine { Skip, Entry, Bad };

/// 解析一行 `词<TAB>拼音`。词为空、缺制表符、拼音为空或含
/// a-z 与空格外字符都判 Bad。命中 Entry 时给出 trim 过的词与
/// 去掉空格的拼音。
UserDictLine parseUserDictLine(std::string_view line, std::string &word,
                               std::string &pinyin);

/// 用户手写字表，与学习数据完全分开。
/// 每行 `词<TAB>拼音`；只在构造时读盘一次，按键路径不碰文件。
class UserDict {
public:
    /// path 为空或文件不存在 => 空表，enabled() 为 false，不报错。
    explicit UserDict(std::string path);

    bool enabled() const { return enabled_; }

    /// 按键串去掉 `'` 后与条目拼音（去空格）整串相等则命中。
    /// 按文件顺序返回，最多 kMaxMatches 条，同一文本只留第一条。
    std::vector<std::string> match(std::string_view keys) const;

    /// 有效条目数；重复词只算第一条。
    std::size_t size() const { return entries_.size(); }

    /// 坏行条数，探针与命令行打印用。
    std::size_t badLines() const { return badLines_; }

    const std::string &path() const { return path_; }

    /// 一次按键最多展示几条用户词。
    static constexpr std::size_t kMaxMatches = 20;

private:
    struct Entry {
        std::string word;
        std::string pinyin;
    };

    std::string path_;
    bool enabled_ = false;
    std::vector<Entry> entries_;
    std::size_t badLines_ = 0;
};

} // namespace huixin
