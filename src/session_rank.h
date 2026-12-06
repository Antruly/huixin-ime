#pragma once

#include "pinyin_core.h"

#include <chrono>
#include <cstddef>
#include <functional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace huixin {

using SessionTime = std::chrono::steady_clock::time_point;
using SessionClock = std::function<SessionTime()>;

/// 会话信号。前缀截断只计数，不产证据。
enum class SignalKind {
    PrefixTruncate,
    Retype,
    Retract,
    Split,
    Commit,
};

/// 一条信号。weight 为正记正面证据，为负记惩罚。
struct SessionSignal {
    SignalKind kind = SignalKind::Retype;
    std::string pattern;
    std::string text;
    std::string category;
    double weight = 0.0;
};

/// 会话证据与候选重排。证据只在内存，进程退出即消失。
class SessionRanker {
public:
    SessionRanker();
    explicit SessionRanker(SessionClock clock);

    /// 记录一条信号。前缀截断只累加计数。
    void observe(const SessionSignal &signal);

    /// 按会话证据重排。无证据时原样返回，逐条不变。
    std::vector<Candidate> rank(const std::vector<Candidate> &base,
                                std::string_view keys) const;

    /// 正面与负面证据的条数之和。
    std::size_t evidenceCount() const;

    void reset();

private:
    struct Stamp {
        std::string pattern;
        double weight = 0.0;
        SessionTime at;
    };

    struct Entry {
        std::vector<Stamp> positive;
        std::vector<Stamp> negative;
    };

    /// 与该输入串匹配的正面证据衰减和。
    double positiveWeight(const Entry &entry, std::string_view keys,
                          SessionTime now) const;
    /// 与该输入串匹配的负面证据衰减和。
    double negativeWeight(const Entry &entry, std::string_view keys,
                          SessionTime now) const;

    SessionClock clock_;
    std::unordered_map<std::string, Entry> entries_;
    std::unordered_map<std::string, std::size_t> categoryCount_;
    std::size_t commitTotal_ = 0;
    std::size_t prefixTruncations_ = 0;
};

/// 会话生命周期与信号采集。插件和 probe 共用这一份判定。
class SessionTracker {
public:
    explicit SessionTracker(SessionClock clock = {});

    SessionRanker &ranker() { return ranker_; }
    const SessionRanker &ranker() const { return ranker_; }

    /// 切换应用即结束旧会话。
    void setApp(const std::string &app);

    /// 任意按键都会刷新空闲计时。
    void touch();
    /// 空闲满 5 分钟丢弃会话证据。
    void checkIdle();
    /// 失焦、切输入法、退出时清空。
    void reset();

    /// 缓冲内退格。已删空时记一条 abandoned。
    void onBackspace(std::string_view oldKeys, std::string_view newKeys,
                     bool emptied);

    /// 缓冲为空时退格，删的是上次上屏。超过 8 字直接丢。
    void onDeletedCommit(std::string_view text);

    /// 一次上屏。
    void onCommit(std::string_view keys, std::string_view text,
                  std::string_view category);

    /// Esc 清空：结束 run，不产证据。
    void onEscape(std::string_view keys);

    std::size_t evidenceCount() const { return ranker_.evidenceCount(); }

private:
    void clearRunState();
    double similarity(std::string_view abandonedKeys,
                      std::string_view otherKeys) const;

    SessionClock clock_;
    SessionRanker ranker_;

    std::string app_;
    bool hasActivity_ = false;
    SessionTime lastActivity_;

    // run：相邻上屏间隔 < 3s 算同一段。
    bool runActive_ = false;
    std::size_t runId_ = 0;
    std::size_t runCommits_ = 0;
    std::string runKeys_;
    std::string runText_;
    SessionTime lastRunAt_;
    bool splitEmitted_ = false;

    // abandoned：退格到空且未上屏的输入。
    bool hasAbandoned_ = false;
    std::string abandonedKeys_;
    SessionTime abandonedAt_;
    std::size_t abandonedRunId_ = 0;
    bool pendingNewRun_ = false;

    // 上屏后删除，等下一次上屏定性撤回。
    bool pendingDelete_ = false;
    std::string pendingText_;
    SessionTime pendingAt_;
};

} // namespace huixin
