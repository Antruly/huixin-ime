#pragma once

#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <filesystem>
#include <functional>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

namespace huixin {

/// 全局学习参数，默认值与 docs/PLAN.md §4.3 一致。
struct LearnConfig {
    bool enabled = false;
    /// 数据根目录；权重落在 <dir>/learning/weights.tsv。
    std::string dir;
    std::size_t maxEntries = 2000;
    double wMax = 1.0;
    double etaStrong = 0.30;
    double etaWeak = 0.08;
    std::size_t strongN = 3;
    std::size_t strongSessions = 2;
    std::size_t weakN = 8;
    std::size_t weakSessions = 3;
    double minConfidence = 0.6;
    double halfLifeDays = 30.0;
};

/// 一条会话信号。pattern 是当次解码用的键串。
struct LearnedEdge {
    std::string pattern;
    std::string target;
    std::string source; // retract / split / retype
};

/// 一条已学到的权重，probe 断言用。
struct LearnedRecord {
    std::string pattern;
    std::string target;
    double w = 0.0;
    std::size_t nEff = 0;
    std::size_t sessions = 0;
    std::string first;
    std::string last;
    std::string source;
};

/// 可注入时钟；probe 用虚拟时间。
using SystemClock = std::function<std::chrono::system_clock::time_point()>;

/// 跨会话权重表：熵门控、半衰期、上限、撤销、原子落盘。
/// 关闭时构造不建目录、不起线程，所有方法都是空操作。
class GlobalLearner {
public:
    explicit GlobalLearner(LearnConfig config, SystemClock now = {});
    ~GlobalLearner();

    GlobalLearner(const GlobalLearner &) = delete;
    GlobalLearner &operator=(const GlobalLearner &) = delete;

    /// 开关只认 HUIXIN_LEARN=1。
    static bool enabledFromEnv();
    /// 从环境拼一份配置；数据目录沿用 correction.cpp 的算法。
    static LearnConfig configFromEnv();

    bool enabled() const { return enabled_; }

    /// 结算本会话：每 (pattern,target) 每会话只计 1，过阈值才写。
    void endSession(const std::vector<LearnedEdge> &edges);
    /// 上屏计数，50 次置脏由后台线程刷盘。
    void noteCommit();
    /// 等后台线程把脏数据写完。
    void flush();
    /// 丢掉内存、重新读盘，模拟重启。文件缺失当空表。
    bool reload();
    /// 删掉单条并立即刷盘；不存在返回 false。
    bool undo(const std::string &pattern, const std::string &target);
    /// 半衰期衰减：w *= 0.5 ^ (Δdays / halfLife)。
    void decay(std::chrono::system_clock::time_point now);
    /// 条目数（w > 0 的条数）。
    std::size_t size() const;
    /// weights.tsv 的绝对路径。
    std::string path() const;
    /// 查一条，probe 断言用。
    std::optional<LearnedRecord> find(const std::string &pattern,
                                      const std::string &target) const;

private:
    struct Entry {
        std::string pattern;
        std::string target;
        std::string source;
        double w = 0.0;
        std::size_t nEff = 0;
        std::size_t sessions = 0;
        std::chrono::system_clock::time_point first{};
        std::chrono::system_clock::time_point last{};
        /// 上次衰减到的时刻；不落盘，读盘时等于 last。
        std::chrono::system_clock::time_point decayedAt{};
    };

    std::chrono::system_clock::time_point currentTime() const;
    void run();
    std::string snapshotLocked() const;
    bool writeFile(const std::string &text);
    void writeNow();
    void applyCapLocked();
    void requestWriteLocked();
    bool hasRowsLocked() const;

    LearnConfig config_;
    SystemClock now_;
    std::filesystem::path path_;
    mutable std::mutex mutex_;
    std::condition_variable cv_;
    std::unordered_map<std::string, Entry> entries_;
    std::size_t commits_ = 0;
    bool dirty_ = false;
    bool writing_ = false;
    bool stopping_ = false;
    bool enabled_ = false;
    bool running_ = false;
    std::size_t badLines_ = 0;
    std::thread thread_;
};

} // namespace huixin
