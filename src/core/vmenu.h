#pragma once

#include "emoji_table.h"
#include "phrase_table.h"

#include <chrono>
#include <cstddef>
#include <string>
#include <vector>

namespace huixin {

/// v/ 快捷菜单的分类，顺序就是候选序号 1–5。
enum class VMenuCategory : int {
    Kaomoji = 0,
    Emoji = 1,
    Symbols = 2,
    Phrases = 3,
    Dates = 4,
};

/// 分类总数：颜文字 / 表情 / 特殊符号 / 短语 / 常用日期。
inline constexpr int kVMenuCategoryCount = 5;

/// 分类层候选文本，按序号排列。
const std::vector<std::string> &vmenuCategoryLabels();

/// 分类下标是否有效。
bool isValidVMenuCategory(int category);

/// 颜文字表：data/kaomoji.tsv，每行 `分类<TAB>文本`。
/// 启动时读一次，按键路径只查内存。
class KaomojiTable {
public:
    bool load(const std::string &path);
    /// 用户表：`分类<TAB>文本`。用户文本排在系统文本之前，同文本去重保首条。
    /// 文件不存在返回 false，表内容不变。
    bool loadUser(const std::string &path);
    bool enabled() const { return enabled_; }
    /// 颜文字文本，用户表在前，按文件顺序去重保首条。
    const std::vector<std::string> &texts() const { return texts_; }
    std::size_t size() const { return texts_.size(); }
    std::size_t badLines() const { return badLines_; }

private:
    void rebuild();

    bool enabled_ = false;
    std::vector<std::string> texts_;
    std::vector<std::string> userTexts_;
    std::vector<std::string> systemTexts_;
    std::size_t badLines_ = 0;
    std::size_t userBadLines_ = 0;
    std::size_t systemBadLines_ = 0;
};

/// 颜文字文件路径：安装目录优先，开发树兜底。
std::string defaultKaomojiPath();

/// 用户颜文字路径：`<configDir()>/kaomoji-user.tsv`，拿不到配置目录返回空串。
std::string userKaomojiPath();

/// 快捷菜单状态：当前在哪一层、哪一类，以及条目层的候选文本。
/// 独立于拼音缓冲，不参与候选打分与学习。
struct VMenuState {
    /// 菜单是否开着（分类层或条目层都算）。
    bool active = false;
    /// false = 分类层；true = 条目层。
    bool entries = false;
    /// 条目层当前分类（VMenuCategory），分类层为 -1。
    int category = -1;
    /// 条目层当前分类的候选文本，进入该层时生成一次。
    std::vector<std::string> items;

    void reset() {
        active = false;
        entries = false;
        category = -1;
        items.clear();
    }
};

/// 取某分类的条目文本，顺序即展示顺序，去重保首条。
/// 只读内存表；日期按传入时刻生成，不碰系统时钟。
std::vector<std::string> vmenuItems(int category,
                                    const KaomojiTable &kaomoji,
                                    const EmojiTable *emoji,
                                    const PhraseTable *phrases,
                                    std::chrono::system_clock::time_point now);

/// 常用日期：今天 +1 / +2 天，各生成 YYYY-MM-DD 与 M月D日 一条。
std::vector<std::string> vmenuDateItems(
    std::chrono::system_clock::time_point now);

} // namespace huixin
