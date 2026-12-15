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

struct CorrectionVariant {
    std::string keys;
    CorrectionRule rule = CorrectionRule::None;
};

/// 容错切分 DP 的一行状态。会话按前缀复用，新键只补新增的行。
struct SegmentDpState {
    int cost = 0;
    std::size_t parts = 0;
    std::string path;
};

/// 容错切分 DP 的跨键前缀缓存。
/// `rows[i]` 是位置 i 已归并、截断后的状态行；`input` 是上一次算过的串。
/// 新串以上一次串为前缀时，旧末行因首字母取第二位需重算，其后只补新行。
struct SegmentDpCache {
    std::string input;
    std::vector<std::vector<SegmentDpState>> rows;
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
    /// 带跨键 DP 行缓存的同一入口。结果与无缓存版本逐条相同。
    std::vector<CorrectionVariant> segments(std::string_view keys,
                                            std::size_t limit,
                                            SegmentDpCache &cache) const;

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

private:
    /// 不做缓存的切分判定。
    static bool splitValid(std::string_view keys);

    std::unordered_map<std::string, std::string> typos_;
    std::unordered_map<char, std::string> neighbors_;
    /// 学习权重表里出现过的键：这些键已由学习通道给目标，缩写路径让位。
    std::unordered_set<std::string> learnedKeys_;
    /// 学习权重表：pattern → [(权重, 目标)]，按权重降序。只读。
    std::unordered_map<std::string,
                       std::vector<std::pair<double, std::string>>>
        learnedTargets_;
    /// 学习权重表反向：目标 → 学过的 pattern。少键形状判据按文本回查用。
    std::unordered_map<std::string, std::vector<std::string>>
        learnedPatternsByTarget_;
};

/// 安装路径优先，开发树兜底；都没有返回空串。
std::string defaultSystemTyposPath();
/// ~/.local/share/huixin/learning/typos.tsv。
std::string defaultUserTyposPath();

} // namespace huixin
