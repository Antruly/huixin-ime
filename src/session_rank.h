#pragma once

#include <chrono>
#include <cstddef>
#include <functional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

namespace huixin {

/// 注入时钟；为空时用 steady_clock。probe 用它推进虚拟时间。
using SessionClock =
    std::function<std::chrono::steady_clock::time_point()>;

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
};

/// 重排结果，baseIndex 指向基础列表。
struct RankedIndex {
    std::size_t baseIndex = 0;
    double score = 0.0;
    double base = 0.0;
    double source = 0.0;
    double session = 0.0;
    double penalty = 0.0;
    /// 全局权重查询给出的加成，已归一化到 [0,1]。
    double global = 0.0;
};

/// 全局权重查询：(pattern, target) → [0,1]。调用方保证值域，ranker 再夹一次。
using GlobalLookup =
    std::function<double(std::string_view pattern, std::string_view target)>;

/// 一条待重排的候选。
struct RankItem {
    std::string_view text;
    SourceKind source = SourceKind::Full;
};

/// 会话证据表与候选重排。只影响顺序，不改解码结果。
class SessionRanker {
public:
    explicit SessionRanker(SessionClock clock = {});

    /// 收一条信号。Selection 只更新来源占比，不产证据。
    void observe(const SessionSignal &signal);

    /// 重排基础列表。同分保持原顺序；
    /// 没有会话证据也没有全局权重时原样返回。
    std::vector<RankedIndex> rank(const std::vector<RankItem> &items,
                                  std::string_view pattern) const;

    /// 全局权重查询。空函数时全局项为 0。
    void setGlobalLookup(GlobalLookup lookup);
    /// 全局项权重，默认 kGlobalWeight。
    void setGlobalWeight(double weight);
    double globalWeight() const { return globalWeight_; }

    /// 有正向证据的候选条数。
    std::size_t evidenceCount() const;

    void reset();

    /// 全局项默认权重：介于来源 0.20 与会话 0.60 之间。
    static constexpr double kGlobalWeight = 0.35;

private:
    using Points =
        std::vector<std::pair<std::chrono::steady_clock::time_point, double>>;

    struct Evidence {
        Points positive;
        Points negative;
    };

    std::chrono::steady_clock::time_point now() const;
    double decayed(const Points &points) const;
    void prune(Evidence &evidence) const;

    SessionClock clock_;
    GlobalLookup globalLookup_;
    double globalWeight_ = kGlobalWeight;
    std::unordered_map<std::string, Evidence> evidence_;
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
    void noteCommit(const std::string &text, const std::string &keys,
                    SourceKind kind);
    /// 删掉 n 个已上屏字符。连续累计 > 8 就结束会话并清零证据。
    void noteDelete(std::size_t count);
    /// 有按键动作，刷新空闲计时。
    void noteActivity();
    /// 重打信号：打错了再改的串上屏。pattern 是最终解码用的串，
    /// target 是上屏文本。replay 从日志的 retype 事件重建。
    void noteRetype(std::string_view pattern, std::string_view target,
                    double confidence = 0.0);
    /// 切换应用：会话按 app 分，换了就重开。
    void setApp(std::string_view app);
    /// 结束当前 run（Esc、换行），拆字证据不再跨过它。
    void endRun();
    /// 会话空闲超时则重置。
    void expireIfIdle();
    void reset();

    std::size_t evidenceCount() const { return ranker_.evidenceCount(); }
    std::size_t prefixTruncations() const { return prefixTruncations_; }

    /// 各类会话信号实际产出的条数，replay 打印可核对计数用。
    std::size_t retypeSignals() const { return retypeSignals_; }
    std::size_t retractSignals() const { return retractSignals_; }
    std::size_t splitSignals() const { return splitSignals_; }

    /// 取走门控通过的强信号，取完清空。全局学习用。
    std::vector<StrongSignal> takeStrongSignals();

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
    };

    std::chrono::steady_clock::time_point now() const;
    bool emitSplit();
    /// 攒一条待结算信号；没有 pattern 或 target 就不收。
    void queueStrong(SignalKind kind, std::string_view pattern,
                     std::string_view target);

    SessionRanker &ranker_;
    SessionClock clock_;
    Run run_;
    Abandoned abandoned_;
    std::string backspaceStart_;
    /// 打多了再删：删到最后剩下的串；下次上屏若正是它，算一次退格重打。
    std::string truncatedKeys_;
    std::chrono::steady_clock::time_point truncatedAt_;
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
    std::chrono::steady_clock::time_point lastCommitAt_;

    // 连续删除
    std::size_t deleteRun_ = 0;
    std::chrono::steady_clock::time_point lastDeleteAt_;

    std::string app_;
    std::vector<StrongSignal> strongSignals_;
};

} // namespace huixin
