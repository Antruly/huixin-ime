#pragma once

#include "candidate.h"

#include <cstddef>
#include <functional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace huixin {

/// 表情/符号表。两文件在启动时各读一次，按键时只查内存。
/// 输入串以 `v` 开头且长度大于 1，与别名完全相等才命中；`v` 单独不算。
class EmojiTable {
public:
    /// 缺文件或坏行都只是少几条，不影响其余条目。
    /// path 的文件名含 `symbols` 时按符号表解析，否则按表情表解析。
    bool load(const std::string &path);

    bool enabled() const { return enabled_; }

    /// keys 以 'v' 开头时按别名精确匹配；其余情况返回空。
    /// symbolsOnly 为 true 只查符号表，否则只查表情表。
    std::vector<Candidate> lookup(std::string_view keys,
                                  bool symbolsOnly) const;

    /// 表情条数（同一别名多行算多条）。符号表不计入。
    std::size_t size() const { return count_; }

    /// 符号条数，探针打印用。
    std::size_t symbolCount() const { return symbolCount_; }

    /// 坏行条数，探针打印用。
    std::size_t badLines() const { return badLines_; }

private:
    /// 只接受 string_view 查询，按键路径上不用为 keys 复制一份。
    struct TransparentHash {
        using is_transparent = void;
        std::size_t operator()(std::string_view text) const noexcept {
            return std::hash<std::string_view>{}(text);
        }
    };
    struct TransparentEqual {
        using is_transparent = void;
        bool operator()(std::string_view a, std::string_view b) const noexcept {
            return a == b;
        }
    };
    using Table = std::unordered_map<std::string, std::vector<std::string>,
                                     TransparentHash, TransparentEqual>;

    bool loadContent(std::string_view content, bool symbolsOnly);

    bool enabled_ = false;
    std::size_t count_ = 0;
    std::size_t symbolCount_ = 0;
    std::size_t badLines_ = 0;
    Table emoji_;
    Table symbols_;
};

/// 安装目录优先，开发树兜底；都没有返回空串。
std::string defaultEmojiPath();
std::string defaultSymbolsPath();

} // namespace huixin
