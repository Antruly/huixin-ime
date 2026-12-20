#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace huixin {

/// 短语表默认位置：$XDG_CONFIG_HOME/huixin/phrases.txt，
/// 没设就用 ~/.config/huixin/phrases.txt。
std::string defaultPhrasesPath();

/// 用户短语表。每行 `缩写<TAB>整段内容`，同一缩写可多行。
/// 只由引擎在按键路径外读盘；按键时最多一次 stat。
class PhraseTable {
public:
    /// path 为空或文件不存在 => 空表，enabled() 为 false。
    explicit PhraseTable(std::string path);

    bool enabled() const { return enabled_; }

    /// 只在 mtime/size 变化时真正读盘；其余情况走内存。
    void refreshIfChanged();

    /// 只 stat 一次，不读盘。文件变了返回 true。
    /// 按键路径上用它决定要不要把读盘挪到事件循环里。
    bool changed() const;

    /// 与 keys 完全相等则返回该缩写下所有内容（按文件顺序）。
    std::vector<std::string> match(std::string_view keys) const;

    /// 短语总条数，同一缩写多行算多条。
    std::size_t size() const { return count_; }

    /// 全部短语内容，按文件顺序；同一缩写多行各占一条。
    /// v/ 快捷菜单的「短语」分类取它，只读内存。
    const std::vector<std::string> &values() const { return values_; }

    /// 坏行条数，探针打印用。
    std::size_t badLines() const { return badLines_; }

    /// 每次重读文件加一；会话据此丢掉候选缓存。
    std::uint64_t generation() const { return generation_; }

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

    void load(std::string_view content);
    void clear();

    std::string path_;
    bool enabled_ = false;
    Table table_;
    std::vector<std::string> values_;
    std::size_t count_ = 0;
    std::size_t badLines_ = 0;
    std::uint64_t generation_ = 0;
    /// 上次读盘时的 stat 快照。
    bool hasStat_ = false;
    std::int64_t mtimeSec_ = 0;
    std::int64_t mtimeNsec_ = 0;
    std::int64_t sizeBytes_ = 0;
};

} // namespace huixin
