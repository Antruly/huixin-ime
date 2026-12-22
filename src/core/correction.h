#pragma once

#include <cstddef>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace huixin {

/// 修键规则。对应候选上的 rule 字段。
enum class CorrectionRule {
    None,
    Typo,
    Swap,
    Delete,
    Insert,
    Neighbor,
    /// 容错切分：按音节补成合法的带撇号串。
    Segment,
};

const char *ruleName(CorrectionRule rule);

/// 单个键串一次最多尝试几次相邻换位。按 keyEvent 性能上限固定为 8。
constexpr std::size_t kTransposeMaxAttempts = 8;

struct CorrectionVariant {
    std::string keys;
    CorrectionRule rule = CorrectionRule::None;
};

/// 高频打快错表的一条：错串（纯小写字母）→ 正确词。
struct TypoCommonEntry {
    std::string wrongKeys;
    std::string rightText;
};

/// 敲错表 + 编辑距离 1 的修键。启动时读一次表，之后只读内存。
class Corrector {
public:
    Corrector();
    ~Corrector();

    Corrector(const Corrector &) = delete;
    Corrector &operator=(const Corrector &) = delete;

    /// 读系统表与用户表，用户表同键覆盖系统表；文件缺失不算错。
    void load(const std::string &systemPath, const std::string &userPath);

    /// 邻键表来自 libime 的 Qwerty profile；老版本没有 profile 时用内置表。
    void setNeighborMap(const std::unordered_map<char, std::string> &map);

    /// 最多 3 个修正串，按 typo → swap → delete → insert → neighbor 排。
    /// 原串是合法拼音且未命中敲错表时返回空。
    std::vector<CorrectionVariant> variants(std::string_view keys) const;

    /// 相邻换位（transposition）候选：按键串里相邻两位对调后的写法。
    /// 每串最多试 kTransposeMaxAttempts 次，不判合法性（调用方按
    /// isValidPinyin / completesTruncatedSyllable 再筛），去重保序。
    /// 先试双字母韵母 / zh、ch、sh 内这类最像手滑的位置，再试其余相邻位。
    static std::vector<std::string>
    transpositions(std::string_view keys, std::size_t limit);

    /// 学习召回：与 keys 编辑距离不超过 1 的学习 pattern 学到的目标，
    /// 按学习权重降序、按目标去重，最多 limit 条。
    /// 只查内存；pattern 本身不必是合法拼音，用户学过的串就是证据。
    std::vector<std::string> learnedTargetsNear(std::string_view keys,
                                                std::size_t limit) const;

    /// 这个 pattern 自己在权重表里有没有目标。没有时学习召回是唯一的
    /// 学习证据；有时目标已经在表里，召回只是猜测，不该越过它。
    bool hasLearnedTargets(std::string_view keys) const;

    /// 这个 pattern 自己在权重表里学到的目标文本，按权重降序、按文本去重。
    /// 只读内存；pattern 不必是合法拼音。
    std::vector<std::string> learnedTargetsFor(std::string_view keys) const;

    /// 这条文本有没有学过、且按键是它某条学过读音的子序列。
    /// 修正串来源的候选没有 origin，取不到整句读音时用它判少键形状；
    /// 只看文本与按键，不看键串与词形。
    bool learnedKeysShortFor(std::string_view text,
                             std::string_view keys) const;

    /// 容错切分：严格切分不过的串，按音节边界补成带撇号的合法串。
    /// 覆盖漏元音、多打字母、敲错一位三类；按总编辑数从少到多取，
    /// 最多 limit 条。
    /// 整串本身是一个合法音节、又能拆成「声母段 + 零声母韵母」时
    /// （`tuan` → `tu'an`、`xian` → `xi'an`），返回这条拆分读法；
    /// 其余合法串返回空。
    /// 结果里音节之间用撇号断开，交给 libime 时不会串到相邻音节。
    std::vector<CorrectionVariant> segments(std::string_view keys,
                                            std::size_t limit) const;

    /// 合法串不修正；单键或空串也不修正。
    bool shouldRepair(std::string_view keys) const;

    /// 整串命中敲错表：用户显式教过的映射，优先于其他猜测。
    bool isExplicitTypo(std::string_view keys) const {
        return typos_.contains(std::string(keys));
    }

    /// 整个串能切成若干合法音节。
    static bool isValidPinyin(std::string_view keys);

    /// 整串只差末尾半个音节：前面能切成合法音节，末尾 1–5 个字母
    /// 是某个音节的开头（`tongc` → `tong` + `c`→`chang`）。换位补全用。
    static bool completesTruncatedSyllable(std::string_view keys);

    /// 单个小写音节是否在 libime 的音节表里。模糊音切分用。
    static bool isPinyinSyllable(std::string_view syllable);

    std::size_t typoCount() const { return typos_.size(); }

    /// 高频打快错表：只收简拼一致性校验通过的条目，按错串查正确词。
    void setCommonTypos(std::vector<TypoCommonEntry> entries);
    std::vector<std::string> commonTypoRightTexts(std::string_view keys) const;
    std::size_t commonTypoCount() const { return commonTypos_.size(); }

private:
    /// 不做缓存的切分判定。
    static bool splitValid(std::string_view keys);

    std::unordered_map<std::string, std::string> typos_;
    std::unordered_map<char, std::string> neighbors_;
    /// 学习权重表里够格前置的键：这些键已由学习通道给目标，缩写路径让位。
    /// 权重低于来源档门槛的键不在其中，缩写路径照常补。
    std::unordered_set<std::string> learnedKeys_;
    /// 学习权重表：pattern → [(权重, 目标)]，按权重降序。只读。
    std::unordered_map<std::string,
                       std::vector<std::pair<double, std::string>>>
        learnedTargets_;
    /// 学习权重表反向：目标 → 学过的 pattern。少键形状判据按文本回查用。
    std::unordered_map<std::string, std::vector<std::string>>
        learnedPatternsByTarget_;
    /// 高频打快错：错串 → 正确词列表（保序去重，构造后只读）。
    std::unordered_map<std::string, std::vector<std::string>> commonTypos_;
};

/// 错串的简拼：完整切开的音节取首字母；切不开时允许末尾一截半音节
/// （`jius` = `jiu` + `s` → `js`、`jiush` = `jiu` + `sh` → `js`），
/// 或一次相邻换位后整串是合法拼音（`jaing` → `jiang` → `j`）。
/// 取不到返回空串。只认小写 ASCII 字母。
std::string typoJianpin(std::string_view keys);

/// 词典读音（带撇号全拼，如 `jiu'shi`）的简拼：每个音节首字母。
/// 空段、非小写字母或多段都返回空串。
std::string pinyinJianpin(std::string_view pinyin);

/// 读高频打快错表，两列 `错串<TAB>正确词`；坏行与注释跳过。
std::vector<TypoCommonEntry> loadTypoCommonFile(const std::string &path);

/// 开发树（当前目录 / 源码目录）优先，系统安装路径兜底；都没有返回空串。
/// 先看开发树是为了让构建树里的探针读到 `data/typos.tsv` 的最新改动，
/// 不被机器上旧的 `/usr/share/huixin/typos.tsv` 盖住。
std::string defaultSystemTyposPath();
/// ~/.local/share/huixin/learning/typos.tsv。
std::string defaultUserTyposPath();
/// 高频打快错表 `data/typo-common.tsv` 的查找路径，规则同敲错表。
std::string defaultSystemTypoCommonPath();

} // namespace huixin
