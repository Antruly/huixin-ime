#pragma once

#include "config.h"

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace huixin {

/// 注入时钟；为空时用 steady_clock。probe 用它推进虚拟时间。
using SessionClock =
    std::function<std::chrono::steady_clock::time_point()>;

/// 长效衰减的置顶门槛：factor ≥ 0.5 时仍强制置顶；
/// 低于 0.5 只保留按 factor 缩放的贪心加分，到 0 后条目移除。
inline constexpr double kGreedyDecayPinFloor = 0.5;

/// 一条衰减中的贪心条目快照，给探针与展示层读取。
struct GreedyDecayInfo {
    std::string word;
    std::string pattern;
    /// 原权重（迁入衰减时的贪心权重）。
    double weight = 0.0;
    /// 当前衰减因子 [0,1]。
    double factor = 0.0;
    /// 有效权重 = weight × factor。
    double effective = 0.0;
    bool pinned = false;
    /// 按字数模式累计的新上屏字数。
    std::size_t chars = 0;
    /// 时间模式累计经过秒数。
    double elapsedSeconds = 0.0;
};

/// 候选来源分类，B_src 用。
enum class SourceKind {
    Full,
    Abbreviation,
    Correction,
    Sentence,
};

/// 按解码用的串与候选属性估来源。
SourceKind classifySource(std::string_view keys, std::size_t textChars,
                          bool correction, bool sentence);

/// UTF-8 码点数，用来判「目标文本长度 ≥ 2」。
std::size_t utf8CharCount(std::string_view text);

/// 把拼音串切成音节。切不出来时返回空。
std::vector<std::string> parseSyllables(std::string_view keys);

/// 首字母键的长度上限，与简拼补档收的 2–6 键一致。
inline constexpr std::size_t kMaxAbbrevKeyLength = 6;

/// 全拼串的「键族」：按音节切分取首字母串（`yigu` → `yg`，
/// `zhong'guo` → `zg`）。不是全拼（切不出音节、只有一个音节）、
/// 首字母串与键本身相同、或超过 kMaxAbbrevKeyLength 时返回空串。
/// 只给全拼 → 简拼的单向增强用，简拼串本身没有兄弟键。
std::string abbreviationKey(std::string_view keys);

/// 键串是否是简拼写法：2–6 个字母、切不出完整音节（`yg`、`zg`）。
/// 简拼降权只认这种键，全拼与单音节键一律不动。
bool isAbbreviatedKeys(std::string_view keys);

/// 已学目标补进候选时的落位（0 起）。空列表返回 0，否则接在首条之后。
std::size_t learnedInsertPosition(std::size_t candidateCount);

enum class SignalKind {
    Selection,
    Retype,
    Retract,
    Split,
};

/// 一条会话信号。target 是学到的候选，rejected 是撤回时被否定的旧文本。
/// pattern 是当次解码用的键串，全局学习要它。
struct SessionSignal {
    SignalKind kind = SignalKind::Selection;
    std::string pattern;
    std::string target;
    std::string rejected;
    /// 拆字拼装的置信度；其余信号为 1。
    double confidence = 1.0;
    SourceKind source = SourceKind::Full;
};

/// 交给全局学习的一条强信号。
struct StrongSignal {
    std::string pattern;
    std::string target;
    /// retract / split / retype；未定性的信号不放进来。
    std::string source;
    /// 产生时刻：1 秒内退格作废时按它筛。
    std::chrono::steady_clock::time_point at{};
};

/// 一条已经转正的选择。弱信号，进全局权重。
struct CleanSelection {
    std::string pattern;
    std::string target;
    /// 会话序号；全局学习按它区分会话。
    std::uint64_t session = 0;
    /// 选择前候选第 1 名的文本；空表示选的就是第 1 条。
    /// 简拼下选了后面的条目，用它给原来的第 1 名降权。
    std::string leading;
    /// 全拼键的首字母串（`yigu` → `yg`）；非空时全局学习同一次记到这个键。
    std::string sibling;
    /// 信号来源：空表示普通选择（select），模糊候选选择记 fuzzy。
    std::string source;
    /// false 表示只转记 sibling，pattern 本身不记。选第 1 条的全拼串
    /// 走这一档：全拼键「默认选择不学」的老口径不动，只把权重传给简拼键。
    bool primary = true;
};

/// 同一次输入分多次选词、或连续分段单选拼出的完整文本。
/// 全局权重按整串记，走 1 秒干净窗口，退格即作废。
struct AssemblySignal {
    std::string pattern;
    std::string target;
    /// 由整串文本生成的简拼键串；空表示跳过。
    std::string jianpin;
};

/// 学习干净窗口：上屏后这么久内退格，该次学习作废；
/// 连续操作间隔超过它，分段组装草稿收尾并清空。
inline constexpr int kLearningCleanSeconds = 1;

/// 分段组装整串的字数上限。超过时只保留最近 10 字的窗口。
inline constexpr std::size_t kAssemblyMaxChars = 10;

/// 重打置顶默认有效时长与可配置范围（秒）。0 关闭置顶，只走加权。
inline constexpr int kRetopSecondsDefault = 90;
inline constexpr int kRetopSecondsMin = 0;
inline constexpr int kRetopSecondsMax = 600;

/// 删除 / 退格短时记忆：TTL 秒数、表上限与全局层小加成。
/// 全局加成取默认 stepGlobal=0.012 的 4 倍，作用在全局项 [0,1] 上。
inline constexpr int kDeletedMemoryTtlSeconds = 8;
inline constexpr std::size_t kDeletedMemoryMax = 8;
inline constexpr double kDeletedGlobalBoost = 0.048;

/// 重排结果，baseIndex 指向基础列表。
struct RankedIndex {
    std::size_t baseIndex = 0;
    double score = 0.0;
    double base = 0.0;
    double source = 0.0;
    double session = 0.0;
    double penalty = 0.0;
    /// 应用层权重查询给出的加成，已归一化到 [0,1]。
    double app = 0.0;
    /// 全局权重查询给出的加成，已归一化到 [0,1]。
    double global = 0.0;
    /// 上下文 bigram 给出的加成，已归一化到 [0,1]。
    double context = 0.0;
    /// 长生衰减条目的有效权重（原权重 × factor），已归一化到 [0,1]。
    double decay = 0.0;
    /// 全局抑制强度 [0,1]，来自候选上按 Delete 的撤销。
    double suppress = 0.0;
    /// 本次重打置顶命中，展示层据此给第一条带 ●。
    bool retop = false;
    /// 删除 / 退格短时记忆命中：上下文顶格、置顶同级，同样显示 ●。
    bool deleted = false;
};

/// 全局权重查询：(pattern, target) → [0,1]。调用方保证值域，ranker 再夹一次。
using GlobalLookup =
    std::function<double(std::string_view pattern, std::string_view target)>;

/// 全局抑制查询：(pattern, target) → [0,1]，候选上按 Delete 撤销后写下的
/// 负向权重。按现有半衰期衰减，不作为拉黑。
using GlobalSuppress =
    std::function<double(std::string_view pattern, std::string_view target)>;

/// 按 pattern 列已学目标，按权重从大到小；只读内存。
using GlobalTargets =
    std::function<std::vector<std::string>(std::string_view pattern)>;

/// 一个后词与它在表里的累计次数。
struct NextWord {
    std::string word;
    std::uint64_t count = 0;
};

/// 上下文查询：(前一段上屏文本, 候选文本) → [0,1]。
using ContextLookup =
    std::function<double(std::string_view previous, std::string_view candidate)>;

/// 按上文列后词，(上文, 后词) 的全部原始次数，候选组装用。只读内存。
using ContextPredict =
    std::function<std::vector<NextWord>(std::string_view previous)>;

/// 全局提位等级：0 不动，1 进前 2，2 置顶。
/// 只给跨会话累计到一定次数的干净选择用；权重本身太小，
/// 单靠打分压不过基础序。
using GlobalPromotion =
    std::function<int(std::string_view pattern, std::string_view target)>;

/// 应用层权重查询：(pattern, target) → [0,1]，由当前应用桶提供。
using AppLookup =
    std::function<double(std::string_view pattern, std::string_view target)>;

/// 应用层提位等级：0 不动，1 进前 2，2 置顶。
using AppPromotion =
    std::function<int(std::string_view pattern, std::string_view target)>;

/// 词级 bigram：前词 → 后词 → 次数。只读，加载后不再改。
/// 前文按「另一个提交文本的后缀」匹配，后词按「候选文本的前缀」匹配。
class BigramModel {
public:
    /// 读 user-ngram.tsv 格式：3 列是 unigram 前文，4 列是 bigram 前文。
    /// 注释行与坏行跳过。已加载过则先清空。
    bool load(const std::string &path);
    std::size_t size() const { return rows_.size(); }

    /// 前文 previous 之后接上 candidate 的搭配强度，归一到 [0,1]。
    /// 前文取末尾 1–2 个词（词表最大匹配；切不出词时退到末 1–2 字）；
    /// 候选按整词匹配，没有这条搭配返回 0。
    double score(std::string_view previous,
                 std::string_view candidate) const;

    /// 前文之后全部后词与累计次数，按次数从大到小。
    /// 前文取法与 score 一致；不过滤次数，调用方按按键与字数自己挑。
    /// 同一后词在 3 列与 4 列前文里出现时次数相加。
    std::vector<NextWord> successors(std::string_view previous) const;

    /// 前文 ctx 之后次数 ≥2 的后词，按次数从大到小。
    /// 词级只匹配 ctx 的结尾；次数相同的按表中靠后的行优先。
    std::vector<std::pair<std::string, std::uint64_t>>
    next(std::string_view ctx, std::size_t limit) const;

private:
    struct Row {
        std::string context0;
        std::string context1;
        std::string next;
        std::uint64_t count = 0;
    };
    /// 一个前文之后各后词的累计次数。
    struct ContextStats {
        std::unordered_map<std::string, std::uint64_t> nextCounts;
        std::uint64_t maxCount = 0;
    };
    /// 前文末尾 1–2 个词；词表最大匹配，切不出词时退到末 1–2 字。
    std::vector<std::string> tailWords(std::string_view previous) const;
    /// 上文的候选前文键：末 1–2 个词；切不出词时是末 1–2 个字。
    std::vector<std::string> contextKeys(std::string_view previous) const;
    /// 某个前文键之后各后词的累计次数，按次数从大到小。
    std::vector<NextWord> successorsOf(std::string_view key) const;

    std::vector<Row> rows_;
    /// 按后词首字分桶，候选先按首字缩小范围。
    std::unordered_map<std::string, std::vector<std::size_t>> byFirst_;
    std::size_t maxWordBytes_ = 0;
    /// 词表：所有出现过的前文词与后词。
    std::unordered_set<std::string> words_;
    /// 前文末词 → 后词次数；四列前文按 context1 记。
    std::unordered_map<std::string, ContextStats> byLastWord_;
    /// 「前两词」键（词之间以 \t 相连）→ 后词次数。
    std::unordered_map<std::string, ContextStats> byLastTwoWords_;
    /// 按前文末字分桶，联想反查先看同一个末字。
    std::unordered_map<std::string, std::vector<std::size_t>> byContextLast_;
    /// 同一前文的次数总和，条件概率的分母。
    std::unordered_map<std::string, std::uint64_t> contextTotals_;
    /// 字级兜底：前文末字 + 后词首字 → 次数。
    std::unordered_map<std::string, std::uint64_t> charCounts_;
};

/// 一次上屏留下的前后词对。只在本次会话里攒，不落盘。
struct SessionBigram {
    std::string previous;
    std::string next;
    /// 会话内的先后序号，越大越近。
    std::uint64_t sequence = 0;
};

/// 联想候选上限。与设置页页大小无关，候选一条一行。
/// 宁可少也不要重复，所以由 5 收到 3。
constexpr std::size_t kAssocLimit = 3;

/// 联想标记。只拼在候选序号后，不并入候选文本。
inline constexpr std::string_view kAssocBadge = "↳";

/// 候选上按 Delete 撤销后的标记。只是「已撤销」的提示，不是屏蔽：
/// 该词仍在候选里，重打同一个串就能再选。
inline constexpr std::string_view kUndoBadge = "´";

/// 数字选词键到 9；再靠后的位置不编序号，与 selectionKeys() 一致。
inline constexpr std::size_t kCandidateKeyCount = 9;

/// 已学目标补进候选时的落位，从 0 起。第 1 条留给解码原序：
/// 学过不等于默认，只保证落在前 2。累计够次数的目标由全局提位再往前挪。
inline constexpr std::size_t kLearnedInsertPosition = 1;

/// 基础名次跨度上限：与经典 20 条候选的间距一致（19 段）。
/// 单音节 160 候选时，前 20 名仍保留原来的分差，后面的基础分为 0；
/// 避免一条 0.1 的抑制把首条直接推到十几名之后。
inline constexpr std::size_t kMaxRankSpan = 19;

/// 候选标签：序号始终保留，标记拼在序号后面，如 `1↳`、`1●`、`1错`。
/// 模糊候选只显示序号，内部 badge 仍是「模糊」。
/// index 是页内位置（从 0 起），超出数字选词范围时只留标记。
std::string candidateLabel(std::size_t index, std::string_view badge);

/// 标记收成一个字，序号列才放得下；模糊标记不显示（空串），未知标记原样保留。
std::string_view compactBadge(std::string_view badge);

/// 上屏后按上文给下一词。先查最后一个字，命中不足再退到两个字；
/// 全局表与会话历史合并，同词取最大次数，次数不足 2 的不出。
/// exclude 里的词一律跳过（刚上屏、上一次上屏、当前上下文）。
/// context 为空或表为空时返回空。
std::vector<std::string>
suggestAssoc(const BigramModel *model,
             const std::vector<SessionBigram> &history,
             std::string_view context, std::size_t limit = kAssocLimit,
             const std::vector<std::string> &exclude = {});

/// 一条待重排的候选。
struct RankItem {
    std::string_view text;
    SourceKind source = SourceKind::Full;
};

/// 上屏时随 text 带上来的候选取值信息。
/// count 是当次候选条数，index 是页内位置（从 0 起）。
struct SelectionInfo {
    std::size_t count = 0;
    std::size_t index = 0;
    /// 选择前候选第 1 名的文本；选第 1 条时为空。
    std::string leading;
    /// 这条候选对应的全拼键首字母串（`yigu` → `yg`）；空表示不是全拼键。
    std::string sibling;
    /// 信号来源：空表示普通选择，模糊候选传 fuzzy。
    std::string source;
    /// 选中的是拼写纠错 / 缩写补全候选。默认首选也记一条弱正向，
    /// 普通全拼与句子的 index 0 仍然不学。
    bool corrected = false;
};

/// 会话证据表与候选重排。只影响顺序，不改解码结果。
class SessionRanker {
public:
    explicit SessionRanker(SessionClock clock = {});

    /// 收一条信号。Selection 只更新来源占比，不产证据。
    void observe(const SessionSignal &signal);

    /// 重排基础列表。同分保持原顺序；
    /// 没有会话证据、全局权重与上下文时原样返回。
    /// previous 是上一段上屏文本，空串表示没有上下文。
    /// eligible 与 items 等长时，只有 true 的候选拿上下文分；
    /// 空数组表示全部有资格。不合格的上下文项为 0，不加不减。
    std::vector<RankedIndex> rank(const std::vector<RankItem> &items,
                                  std::string_view pattern,
                                  std::string_view previous = {},
                                  const std::vector<bool> &eligible = {}) const;

    /// 全局权重查询。空函数时全局项为 0。
    void setGlobalLookup(GlobalLookup lookup);
    /// 全局抑制查询。空函数时抑制项为 0。
    void setGlobalSuppress(GlobalSuppress lookup);
    /// 上下文查询。空函数时上下文项为 0。
    void setContextLookup(ContextLookup lookup);
    /// 全局提位。空函数时不提位。
    void setGlobalPromotion(GlobalPromotion promotion);
    /// 应用层权重查询。空函数时应用项为 0。
    void setAppLookup(AppLookup lookup);
    /// 应用层提位。空函数时不提位；只调排序，不写 retop、不带 ●。
    void setAppPromotion(AppPromotion promotion);
    /// 全局项权重，默认 kGlobalWeight。
    void setGlobalWeight(double weight);
    double globalWeight() const { return globalWeight_; }
    /// 应用项权重，默认 kAppWeight。
    void setAppWeight(double weight);
    double appWeight() const { return appWeight_; }
    /// 上下文（贪心）项权重，默认 kContextWeight。
    /// 由配置 ContextWeight 覆盖，范围 0–5。
    void setContextWeight(double weight);
    double contextWeight() const { return contextWeight_; }

    /// 长效渐进衰减：默认 chars（按新上屏字数线性衰减）。
    /// time 按经过秒数、chars 按切换后新上屏字数线性降到 0。
    void setGreedyDecayMode(GreedyDecayType mode);
    GreedyDecayType greedyDecayMode() const { return greedyDecayMode_; }
    void setGreedyDecayTime(int seconds);
    int greedyDecayTime() const { return greedyDecayTime_; }
    void setGreedyDecayChars(int chars);
    int greedyDecayChars() const { return greedyDecayChars_; }
    /// 新上屏字数推进（只影响 chars 模式下的衰减条目）。
    void noteGreedyChars(std::size_t count);
    /// 衰减中的条目快照；过期条目先移除。按原权重从大到小排。
    std::vector<GreedyDecayInfo> greedyDecayEntries() const;
    /// 某词当前衰减因子；没有条目或已过期为 0，未过期在 (0,1]。
    double greedyDecayFactor(std::string_view word) const;
    /// 衰减中的条目数，probe 断言用。
    std::size_t greedyDecayCount() const;
    /// 删掉某词的衰减条目；命中返回 true。
    bool removeGreedyDecay(const std::string &word);
    /// 把某词的衰减进度归零：time 置 started=now，chars 置 chars=0。
    /// 返回是否命中。
    bool resetGreedyDecayFactor(const std::string &word);

    /// 重打置顶有效时长（秒）。0 表示关闭，只走加权。默认 90。
    void setRetopSeconds(int seconds);
    int retopSeconds() const { return retopSeconds_; }

    /// 有正向证据的候选条数。
    std::size_t evidenceCount() const;

    /// 记下被重打过的目标文本。正向证据只对它生效，惩罚不受影响。
    /// pattern 非空时按「串 + 目标」记，同一目标换了输入串不算重打。
    void markRetyped(const std::string &text);
    void markRetyped(const std::string &pattern, const std::string &text);
    bool wasRetyped(const std::string &text) const;
    bool wasRetyped(const std::string &pattern,
                    const std::string &text) const;

    /// 重打意图：给 (pattern, text) 打会话级置顶标记，有效期内下次同串
    /// 输入第一条强制是它。只认完全相同的串，不跨串、不跨词。
    void noteRetype(const std::string &pattern, const std::string &text);
    /// 同串同目标第 2 次干净选择：同样写置顶表，但不动 retyped_ 与证据。
    /// 只认完全相同的串与目标，换目标覆盖，有效期与重打置顶共用。
    void noteRepeatSelection(const std::string &pattern,
                             const std::string &text);

    /// 候选上按 Delete：撤销这个 (pattern, text) 的会话加成与置顶。
    /// 证据清零，再记一次本次会话的抑制（重复按不叠加）。
    /// 撤销动作不经过 observe，不当作负面样本累计。
    /// 返回会话里是否确实有被清掉的东西（证据或置顶）。
    bool unlearn(const std::string &pattern, const std::string &text);

    /// 光标回溯纠正：先撤旧词学习，再把新词按强信号写进上下文与置顶，
    /// 简拼键同样置顶。返回前保存新词侧的旧状态，1 秒内退格可回滚。
    void noteBacktrack(const std::string &oldPattern,
                       const std::string &oldJianpin,
                       const std::string &oldText,
                       const std::string &newPattern,
                       const std::string &newJianpin,
                       const std::string &newText);
    /// 退格删掉刚纠正的新词：把新词侧的上下文证据与置顶恢复原样。
    bool cancelBacktrack();

    /// 删除 / 退格短时记忆：记下被删词的 keys、简拼、文本与时刻。
    /// armed=false 时等当前组合结束（armDeletedMemory）后才参与命中，
    /// 免得 Delete 当下立刻把刚降权的词又顶回去。表上限
    /// kDeletedMemoryMax，过期项按 TTL 清理；同 keys+text 刷新为新。
    void noteDeleted(const std::string &keys, const std::string &text,
                     const std::string &abbrev = {}, bool armed = true);
    /// 当前组合结束，短时记忆从下一次输入起可命中。
    void armDeletedMemory();
    /// 清空短时记忆（会话重开、密码框、删空整段时用）。
    void clearDeletedMemory();
    /// 退格作废：清掉干净窗口内刚记下的删除短时记忆、置顶与会话证据。
    void cancelRecentLearning(std::chrono::steady_clock::time_point now);
    /// TTL 秒数，默认 kDeletedMemoryTtlSeconds；0 表示关闭。
    void setDeletedMemoryTtlSeconds(int seconds);
    int deletedMemoryTtlSeconds() const { return deletedMemoryTtlSeconds_; }
    /// 未过期的短时记忆条数，probe 断言用。
    std::size_t deletedMemoryCount() const;
    /// 该 (pattern, text) 是否被撤销过；展示层据此打撤销标记。
    bool suppressed(const std::string &pattern,
                    const std::string &text) const;
    /// 重新上屏同一个 (串, 目标)：撤销标记到此为止。会话里没有就什么都不做。
    void clearUnlearned(const std::string &pattern, const std::string &text);
    /// 该串当前有效的置顶目标；没有或过期返回空串。
    std::string retopTarget(const std::string &pattern) const;
    /// 未过期的置顶标记条数，probe 断言用。
    std::size_t retopCount() const;

    /// 同串同词重复输入：给半强度正向证据，并记进同一张门。
    /// pattern 为空或 text 为空时不记。
    void noteRepeat(const std::string &pattern, const std::string &text);
    /// 待定选择被退格 / 删除作废时清掉它的重复参照，
    /// 作废的那次不参与后续同串同词的重复确认。
    void forgetRepeat(std::string_view pattern, std::string_view target);

    /// 全局权重钩子是否接上。没接时全局项恒为 0，
    /// 「没有中文选择记录」就无从判断，调用方据此决定要不要用裸串提位。
    bool hasGlobalLookup() const { return static_cast<bool>(globalLookup_); }

    void reset();

    /// 全局项默认权重：介于来源 0.20 与会话 0.60 之间。
    /// 取 0.50：全局表把首条记得更重时，0.35 压不住目标；
    /// 抬到 0.50 后 holdout 首选 +10 条，full 侧逐行无变差。
    static constexpr double kGlobalWeight = 0.50;
    /// 应用项权重：插在上下文（1.70）与全局（0.50）之间。
    static constexpr double kAppWeight = 0.75;
    /// 撤销后的抑制权重。量级与全局项相同：词典首条与次条的基础分
    /// 通常只差 0.05 左右，0.35 足以把它挤出第一位，又不会压下整页。
    /// 抑制值本身随时间按半衰期衰减，不是永久拉黑。
    static constexpr double kSuppressWeight = 0.35;
    /// 上下文项权重。加成值按「候选里最强的搭配」归一，见 rank()。
    ///
    /// 推导（改前算例 `然后+dal`）：榜首的 base+source 最多到
    /// 1.00+0.20=1.20；「打了」base=0.6522，上下文值 0.8802，扣掉中性值
    /// 后是 0.3802。要翻盘需 k > (1.20-0.6522)/0.3802 = 1.4408。
    /// 补词修正后「打了」的 base 升到 0.75，实际门槛降到 1.184；
    /// 取 1.70 对两种情形都有余量（改前留 18%，改后留 44%）。
    /// 中性值 0.5 保留：表里没有搭配的候选不加分，避免弱搭配乱翻。
    /// 只有能整串吃完按键的候选才拿这一项，见 rank() 的 eligible。
    static constexpr double kContextWeight = 1.70;
    /// 二阶搭配的折算系数：前文 → 中间词 → 候选，两跳次数取几何平均。
    /// 只有一阶搭配时 `然后 → 打` 会与「大量」的直接搭配拉不开，
    /// 二阶把 `然后 → 打 → 了` 接上同一个打分路径，不作特判。
    static constexpr double kContextChainWeight = 0.6;

private:
    using Points =
        std::vector<std::pair<std::chrono::steady_clock::time_point, double>>;

    struct Evidence {
        Points positive;
        Points negative;
    };

    /// 回溯纠正前新词侧的会话状态快照。
    struct BacktrackUndo {
        bool valid = false;
        std::string target;
        std::string pattern;
        std::string jianpin;
        bool hadEvidence = false;
        Evidence evidence;
        bool hadRetyped = false;
        bool hadRetypedPatterns = false;
        std::unordered_set<std::string> retypedPatterns;
        bool hadRetopPattern = false;
        std::pair<std::string, std::chrono::steady_clock::time_point>
            retopPattern;
        bool hadRetopJianpin = false;
        std::pair<std::string, std::chrono::steady_clock::time_point>
            retopJianpin;
        bool hadUnlearnedPattern = false;
        std::unordered_set<std::string> unlearnedPattern;
        bool hadUnlearnedJianpin = false;
        std::unordered_set<std::string> unlearnedJianpin;
    };

    std::chrono::steady_clock::time_point now() const;
    double decayed(const Points &points) const;
    void prune(Evidence &evidence) const;
    /// 写置顶表并清过期项；noteRetype 与 noteRepeatSelection 共用。
    void setRetop(const std::string &pattern, const std::string &text);
    /// 清掉短时记忆里的过期项；rank 是 const，表本身 mutable。
    void pruneDeleted(std::chrono::steady_clock::time_point current) const;

    /// 衰减条目：按词保存。时间模式看 started，字数模式看 chars。
    struct GreedyDecayEntry {
        std::string word;
        /// 原权重 [0,1]：迁入时的贪心权重（置顶按 1 计）。
        double weight = 0.0;
        /// 置顶过的输入串；命中任一串且因子够高时仍置顶。
        std::unordered_set<std::string> patterns;
        bool pinned = false;
        /// 衰减起点与上次被使用/合并的时刻。
        std::chrono::steady_clock::time_point started{};
        std::chrono::steady_clock::time_point lastUsed{};
        /// chars 模式下切换后新上屏的字数。
        std::size_t chars = 0;
    };
    double decayFactorOf(const GreedyDecayEntry &entry,
                         std::chrono::steady_clock::time_point current) const;
    void pruneGreedyDecay(std::chrono::steady_clock::time_point current) const;
    /// 把会话里的活跃贪心态（置顶、证据、上一次上下文加权）迁入衰减表。
    void migrateGreedyDecay(std::chrono::steady_clock::time_point current);
    void mergeGreedyDecay(const std::string &word, double weight, bool pinned,
                          const std::string &pattern,
                          std::chrono::steady_clock::time_point current);

    struct DeletedMemory {
        std::string keys;
        std::string abbrev;
        std::string text;
        std::chrono::steady_clock::time_point at{};
        bool armed = true;
    };

    SessionClock clock_;
    GlobalLookup globalLookup_;
    AppLookup appLookup_;
    GlobalSuppress globalSuppress_;
    ContextLookup contextLookup_;
    GlobalPromotion globalPromotion_;
    AppPromotion appPromotion_;
    double globalWeight_ = kGlobalWeight;
    double appWeight_ = kAppWeight;
    double contextWeight_ = kContextWeight;
    int retopSeconds_ = kRetopSecondsDefault;
    int deletedMemoryTtlSeconds_ = kDeletedMemoryTtlSeconds;
    GreedyDecayType greedyDecayMode_ = GreedyDecayType::chars;
    int greedyDecayTime_ = kGreedyDecayTimeDefault;
    int greedyDecayChars_ = kGreedyDecayCharsDefault;
    /// 最后一次 rank() 里 bigram 上下文给出的逐词加成；换上下文时迁入衰减。
    mutable std::unordered_map<std::string, double> lastContextValues_;
    /// 衰减条目表。跨 reset / 切应用保留；只活进程内存，不落盘。
    mutable std::vector<GreedyDecayEntry> decay_;
    /// 删除 / 退格短时记忆。rank() 命中时消费一条，只活会话内存。
    mutable std::vector<DeletedMemory> deleted_;
    std::unordered_map<std::string, Evidence> evidence_;
    /// 被重打过的目标。正向证据只对它们生效，避免相邻输入的偏好互相污染。
    std::unordered_set<std::string> retyped_;
    /// 目标 → 重打它用的输入串。同文本换了串就不算重打。
    std::unordered_map<std::string, std::unordered_set<std::string>>
        retypedPatterns_;
    /// 输入串 → (置顶目标, 设置时刻)。只对完全相同的串生效。
    std::unordered_map<std::string,
                       std::pair<std::string,
                                 std::chrono::steady_clock::time_point>>
        retop_;
    /// 输入串 → 本会话最近一次上屏的文本。同串同词再输入一次算确认。
    std::unordered_map<std::string, std::string> lastChoice_;
    /// 被 Delete 撤销过的 (串, 目标)。候选 0 已经让出来后，展示层据此
    /// 去掉 ●，直到用户重新上屏同一个词。
    std::unordered_map<std::string, std::unordered_set<std::string>>
        unlearned_;
    BacktrackUndo backtrackUndo_;
    std::unordered_map<SourceKind, std::size_t> sourceCounts_;
    std::size_t sourceTotal_ = 0;
};

/// 会话信号采集：run、abandoned、退格与删除计数。时间只用 steady_clock。
class SessionTracker {
public:
    SessionTracker(SessionRanker &ranker, SessionClock clock = {});

    /// 缓冲内退格。记录前缀截断；删到空时把整段退格前的串记为 abandoned。
    void noteBackspace(std::string_view oldKeys, std::string_view newKeys);
    /// 缓冲被放弃（Esc、切走），把退格前的串记为 abandoned。
    void noteAbandon();
    /// 上屏时调用。keys 是本次解码用的串，用来拼 run 的拼音。
    /// info 非空且候选数 ≥2、选中的不是第 1 条时挂一条待定选择；
    /// 1 秒内没被退格才转正，中途退格 / 删除就作废。
    /// continuingAssembly 为真表示这是同一串分次选词的收尾，翻页再久
    /// 也不按 kRunGap 切开 run。
    void noteCommit(const std::string &text, const std::string &keys,
                    SourceKind kind, const SelectionInfo *info = nullptr,
                    bool continuingAssembly = false);
    /// 只上屏了前缀、缓冲里还有拼音。和 commit 共用同一个 run：
    /// 同一段 run 里分几次拼出的完整文本最后按整串记一次。
    void notePartial(const std::string &text, const std::string &keys);
    /// 拼音之外的已上屏文本（标点、联想、回车原样）。并进上下文尾巴，
    /// 不产学习信号；标点在查表时断链。同时清空分段组装草稿。
    void noteContext(std::string_view text);
    /// 删掉 n 个已上屏字符。连续累计 > 8 就结束会话并清零证据。
    /// 返回是否触发了整段重置。
    bool noteDelete(std::size_t count);
    /// 有按键动作，刷新空闲计时；到点把待定选择 / 整串转正。
    void noteActivity();
    /// 一次操作（选词、翻页、切候选）刷新连续操作期，不清分次选词 run。
    void noteOperation();
    /// 输入边界（空格、回车、光标移动等）：草稿立即清空，不学。
    void noteBoundary();
    /// 失焦 / 切应用 / 换输入框：丢弃进行中的分段草稿，不学。
    void discardDraft() { clearDraft(); }
    /// 重打信号：打错了再改的串上屏。pattern 是最终解码用的串，
    /// target 是上屏文本。replay 从日志的 retype 事件重建。
    void noteRetype(std::string_view pattern, std::string_view target,
                    double confidence = 0.0);
    /// 切换应用：会话按 app 分，换了就重开。
    void setApp(std::string_view app);
    /// 结束当前 run（Esc、换行），拆字证据不再跨过它。
    void endRun();
    /// 会话空闲超时则重置；到点时先把待定选择转正。
    void expireIfIdle();
    /// 结算待定选择；force 为 false 时不足 1 秒不转。
    void settlePendingSelections(bool force = true);
    /// 结算待定整串（含同一次输入分次选词与分段组装）。
    /// force 为 false 时不足 1 秒不发布。
    void settlePendingAssemblies(bool force = true);
    /// 退格 / 删除的统一作废入口：待定选择、待定整串、草稿、
    /// 最近的会话置顶/证据与删除短时记忆一起清掉。
    void invalidatePendingLearning();
    /// 常错纠正对（B326）的干净窗口结算钩子；参数为
    /// wrongKeys、rightKeys、rightText。空钩子时不回传。
    void setTypoFixHook(
        std::function<void(std::string_view, std::string_view,
                           std::string_view)> hook) {
        typoFixHook_ = std::move(hook);
    }
    /// 常错表总开关（复用 FuzzyDelay）；关掉时不再记录新的纠正对。
    void setTypoFixEnabled(bool enabled);
    /// 选中常错候选后记一次纠正对，走同样的 1 秒干净窗口。
    void noteTypoFix(std::string_view wrongKeys, std::string_view rightKeys,
                     std::string_view rightText);
    /// 结算已过 1 秒干净窗口的纠正对；force 为 true 时立即结算。
    void settlePendingTypoFixes(bool force = true);
    /// 待结算的纠正对条数，probe 断言用。
    std::size_t pendingTypoFixCount() const {
        return pendingTypoFixes_.size();
    }
    /// 分段组装的简拼生成回调（键串 → 文本 → 简拼键串）。
    void setJianpinBuilder(
        std::function<std::string(std::string_view, std::string_view)>
            builder) {
        jianpinBuilder_ = std::move(builder);
    }
    void reset();

    /// 分段组装草稿的段数 / 已转正段数 / 待定整串条数，probe 断言用。
    std::size_t draftSegmentCount() const { return draft_.size(); }
    std::size_t draftConfirmedCount() const;
    std::size_t pendingAssemblyCount() const {
        return pendingAssemblies_.size();
    }

    std::size_t evidenceCount() const { return ranker_.evidenceCount(); }
    std::size_t prefixTruncations() const { return prefixTruncations_; }
    /// 上一次上屏文本，上下文 bigram 的前文。没有上屏时为空。
    const std::string &lastCommittedText() const { return lastCommitText_; }
    /// 上一次上屏用的按键串，退格短时记忆要它。
    const std::string &lastCommittedKeys() const { return lastCommitKeys_; }
    /// 上一次上屏是否还在撤回窗口内，且文本非空。
    bool lastCommitWithinRetractWindow() const;
    /// 本会话已上屏文本的尾巴。上下文按词取后缀，标点断链在读的时候做。
    const std::string &contextText() const { return contextText_; }

    /// 各类会话信号实际产出的条数，replay 打印可核对计数用。
    std::size_t retypeSignals() const { return retypeSignals_; }
    std::size_t retractSignals() const { return retractSignals_; }
    std::size_t splitSignals() const { return splitSignals_; }

    /// 取走门控通过的强信号，取完清空。全局学习用。
    std::vector<StrongSignal> takeStrongSignals();
    /// 取走拼装完成的整串信号，取完清空。全局学习用。
    std::vector<AssemblySignal> takeAssemblies();
    /// 取走已转正的选择，取完清空。全局学习用。
    std::vector<CleanSelection> takeCleanSelections();
    /// 待定选择条数，probe 断言「退格作废」用。
    std::size_t pendingSelectionCount() const {
        return pendingSelections_.size();
    }
    /// 已转正选择条数与最后一条的目标，probe 断言用。
    std::size_t cleanSelectionCount() const {
        return cleanSelections_.size();
    }
    std::string lastCleanTarget() const {
        return cleanSelections_.empty() ? std::string()
                                        : cleanSelections_.back().target;
    }

    /// 当场纠正（重打 / 撤回改选）交给全局学习。参数是最终解码用的串、
    /// 上屏文本，以及被否掉的旧上屏文本（退格重打时为空）。空钩子时不记。
    void setCorrectionHook(std::function<void(
                               std::string_view, std::string_view,
                               std::string_view)> hook) {
        correctionHook_ = std::move(hook);
    }
    /// 退格作废时通知宿主（用于撤掉刚写出的当场纠正）。
    void setInvalidateHook(std::function<void()> hook) {
        invalidateHook_ = std::move(hook);
    }

    /// 宿主已接管这次上屏的回溯纠正，跳过旧的撤回改选全局写入。
    void suppressNextRetract() { suppressNextRetract_ = true; }
    void clearSuppressNextRetract() { suppressNextRetract_ = false; }

private:
    struct Abandoned {
        bool valid = false;
        std::string keys;
        std::vector<std::string> syllables;
        std::chrono::steady_clock::time_point at;
        std::size_t runId = 0;
    };

    struct Run {
        bool active = false;
        std::size_t id = 0;
        std::string text;
        /// 每个 commit 的音节依次追加，不把按键串硬拼起来。
        std::vector<std::string> syllables;
        bool syllablesOk = true;
        std::chrono::steady_clock::time_point lastCommit;
        bool splitUsed = false;
        /// 本次 run 里分次上屏的完整文本与首次的输入串。
        std::string keys;
        std::size_t parts = 0;
    };

    /// 分段单打草稿里的一段（一次完整上屏）。
    struct DraftSegment {
        std::string keys;
        std::string text;
        std::chrono::steady_clock::time_point at{};
        bool confirmed = false;
        /// 选的是非首选（index > 0），才算用户明确选过这一段。
        bool explicitChoice = false;
    };

    /// 已提交、仍在 1 秒干净窗口里的整串信号。
    /// draft 为真表示这条来自分段草稿快照，不是分次选词。
    struct PendingAssembly {
        AssemblySignal signal;
        std::chrono::steady_clock::time_point at{};
        bool draft = false;
    };

    /// 已提交、仍在 1 秒干净窗口里的常错纠正对。
    struct PendingTypoFix {
        std::string wrongKeys;
        std::string rightKeys;
        std::string rightText;
        std::chrono::steady_clock::time_point at{};
    };

    std::chrono::steady_clock::time_point now() const;
    bool emitSplit();
    /// 推进 1 秒窗口：段转正、到期的待定选择 / 整串转正、
    /// 连续操作期结束的草稿收尾。
    void expireLearning(std::chrono::steady_clock::time_point current);
    /// 把草稿收尾成整串信号并清空；不足两段时保留草稿，未全部转正时不发。
    void finalizeDraft(std::chrono::steady_clock::time_point current);
    /// 分段草稿追加一段；超过字数上限按最近窗口裁剪。
    /// 慢间隔只接单汉字；满足条件时把草稿快照挂进待定整串，
    /// 供慢速分打跨 1 秒空闲保留。
    void appendDraftSegment(const std::string &keys, const std::string &text,
                            std::chrono::steady_clock::time_point current,
                            bool explicitChoice);
    /// 发布一条整串信号：会话层置顶 + 证据，并放进 assemblies_。
    void publishAssembly(const AssemblySignal &signal);
    void settlePendingAssembliesAt(std::chrono::steady_clock::time_point current,
                                   bool force);
    /// 攒一条常错纠正对；同一对已在待定队列里就不重复压栈。
    void queueTypoFix(std::string_view wrongKeys, std::string_view rightKeys,
                      std::string_view rightText,
                      std::chrono::steady_clock::time_point current);
    void settlePendingTypoFixesAt(std::chrono::steady_clock::time_point current,
                                  bool force);
    /// 清空草稿，同时丢掉尚未发布的草稿快照。
    void clearDraft();
    /// 攒一条待结算信号；没有 pattern 或 target 就不收。
    void queueStrong(SignalKind kind, std::string_view pattern,
                     std::string_view target);
    /// 挂一条待定选择；候选 <2 或选了第 1 条时不挂。
    /// leading 是选择前候选第 1 名的文本。
    void queueSelection(std::string_view pattern, std::string_view target,
                        std::size_t count, std::size_t index,
                        std::string_view leading,
                        std::string_view source = {},
                        bool corrected = false);
    /// 退格、删除、放弃缓冲都会让待定选择作废。
    void dirtySelections();
public:
    /// 密码框用：丢掉待定与已转正的选择，本次不学。
    void discardSelections();
private:

    SessionRanker &ranker_;
    SessionClock clock_;
    /// 当场纠正的全局学习钩子；空时不记。
    std::function<void(std::string_view, std::string_view, std::string_view)>
        correctionHook_;
    /// 分段组装简拼生成回调；空时不并简拼。
    std::function<std::string(std::string_view, std::string_view)>
        jianpinBuilder_;
    /// 作废时通知宿主清理已经写出的当场纠正；空时不调。
    std::function<void()> invalidateHook_;
    /// 常错纠正对结算回调；空时不回传。
    std::function<void(std::string_view, std::string_view, std::string_view)>
        typoFixHook_;
    bool typoFixEnabled_ = false;
    /// 首次退格前被放弃的原串：退格重打/改选后配成常错纠正对。
    std::string typoWrongKeys_;
    std::chrono::steady_clock::time_point typoWrongAt_{};
    bool typoWrongValid_ = false;
    /// 本会话的序号，全局学习按它区分重复选择。
    std::uint64_t sessionId_ = 0;
    Run run_;
    Abandoned abandoned_;
    std::string backspaceStart_;
    /// 打多了再删：删到最后剩下的串；下次上屏若正是它，算一次退格重打。
    std::string truncatedKeys_;
    std::chrono::steady_clock::time_point truncatedAt_;
    /// 本会话已上屏文本的尾巴。上下文按词取后缀，标点截断在读取处做。
    std::string contextText_;
    std::size_t nextRunId_ = 1;
    std::size_t prefixTruncations_ = 0;
    std::size_t retypeSignals_ = 0;
    std::size_t retractSignals_ = 0;
    std::size_t splitSignals_ = 0;
    std::chrono::steady_clock::time_point lastActivity_;

    // 撤回判定
    bool lastCommitValid_ = false;
    bool retractPending_ = false;
    std::string lastCommitText_;
    std::string lastCommitKeys_;
    std::chrono::steady_clock::time_point lastCommitAt_;

    // 连续删除
    std::size_t deleteRun_ = 0;
    std::chrono::steady_clock::time_point lastDeleteAt_;

    std::string app_;
    bool suppressNextRetract_ = false;
    std::vector<StrongSignal> strongSignals_;
    std::vector<AssemblySignal> assemblies_;
    /// 分段单打的草稿：连续操作期里累积的已上屏段。
    std::vector<DraftSegment> draft_;
    /// 草稿是否跨过 1 秒慢间隔接起来的。
    bool draftSlowGap_ = false;
    std::string draftKeys_;
    std::string draftText_;
    /// 已提交但还在 1 秒干净窗口里的整串信号。
    std::vector<PendingAssembly> pendingAssemblies_;
    /// 已提交但还在 1 秒干净窗口里的常错纠正对。
    std::vector<PendingTypoFix> pendingTypoFixes_;
    /// 待定选择：上屏后先挂着，没被退格打断才转正。
    std::vector<CleanSelection> pendingSelections_;
    std::chrono::steady_clock::time_point pendingSince_{};
    /// 已转正的选择，等 takeCleanSelections 取走。
    std::vector<CleanSelection> cleanSelections_;
    /// 本会话 (串, 目标) 的干净选择次数。同串同目标第 2 次置顶。
    std::unordered_map<std::string, std::unordered_map<std::string, unsigned>>
        cleanRepeats_;
};

} // namespace huixin
