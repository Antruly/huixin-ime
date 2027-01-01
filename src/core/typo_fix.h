#pragma once

#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <functional>
#include <mutex>
#include <string>
#include <string_view>
#include <thread>
#include <unordered_map>
#include <vector>

namespace huixin {

/// 一条学到的「错串 → 正确串」纠正对。
/// 常错表按 (wrongKeys, rightKeys, rightText) 全局累计，不分应用。
struct TypoFixEntry {
    std::string wrongKeys;
    std::string rightKeys;
    std::string rightText;
    std::size_t count = 0;
};

/// 常错表阈值：同一纠正对累计达到 2 次才触发提示。
inline constexpr std::size_t kTypoFixThreshold = 2;
/// 常错提示的停顿时间：无按键达到 2 秒后追加候选。
inline constexpr std::chrono::milliseconds kTypoFixDelay{2000};
/// 常错候选默认落位（0 起）：前 2 条之后，即第 3 位。
inline constexpr std::size_t kTypoFixLead = 2;
/// 次数更高时允许前挪到第 2 位，绝不顶掉原首条。
inline constexpr std::size_t kTypoFixStrongLead = 1;
inline constexpr std::size_t kTypoFixStrongCount = 4;
/// 同一错串一次最多追加 1 条常错候选。
inline constexpr std::size_t kMaxTypoFixCandidates = 1;

/// 常错表存储文件：<数据目录>/learning/typo-fix.tsv。
/// 格式：wrongKeys<TAB>rightKeys<TAB>rightText<TAB>count。
std::string defaultTypoFixPath(std::string_view dataRoot = {});

/// 常错表：内存计数 + 后台异步落盘；keyEvent 路径只改内存，不做文件 IO。
/// 启动时构造读盘（文件缺失当空表）；record 立即累加计数并唤醒写线程。
class TypoFixStore {
public:
    explicit TypoFixStore(std::string path = {});
    ~TypoFixStore();

    TypoFixStore(const TypoFixStore &) = delete;
    TypoFixStore &operator=(const TypoFixStore &) = delete;

    /// 纠正对校验回调：参数是错串与正确词，返回是否允许写入。
    /// 内置与学到的纠正对共用「简拼必须一致」这一道硬约束。
    using Validator = std::function<bool(std::string_view, std::string_view)>;
    void setValidator(Validator validator) {
        validator_ = std::move(validator);
    }

    /// 从盘上读回并替换内存表；文件不存在返回 false 且表不变。
    /// 挂了校验回调时，不过校验的行跳过并计入坏行。
    bool load();
    /// 累加一次纠正对计数。字段为空、含制表符/换行或错对相同则忽略。
    void record(std::string_view wrongKeys, std::string_view rightKeys,
                std::string_view rightText);
    /// 某错串达到阈值的条目，按次数降序；threshold 为 0 表示关闭。
    std::vector<TypoFixEntry>
    entriesFor(std::string_view wrongKeys,
               std::size_t threshold = kTypoFixThreshold) const;
    /// 某错串是否存在达标条目，只查不复制。
    bool hasEntriesFor(std::string_view wrongKeys,
                       std::size_t threshold = kTypoFixThreshold) const;
    /// 某条纠正对的当前次数；不存在返回 0。
    std::size_t countOf(std::string_view wrongKeys,
                        std::string_view rightKeys,
                        std::string_view rightText) const;
    /// 全部条目，按次数降序；同次数按三字段字典序。
    std::vector<TypoFixEntry> list() const;
    /// 等后台线程把当前脏数据写完。探针与退出流程用。
    void flush();
    /// 数据根之外没有文件路径时仍可在内存里用。
    const std::string &path() const { return path_; }
    std::size_t size() const;
    /// 上次读盘跳过的坏行数。
    std::size_t badLines() const;

private:
    static std::string entryKey(std::string_view wrongKeys,
                                std::string_view rightKeys,
                                std::string_view rightText);
    std::string serializeLocked() const;
    void writeLoop();

    std::string path_;
    mutable std::mutex mutex_;
    std::condition_variable cv_;
    Validator validator_;
    std::unordered_map<std::string, TypoFixEntry> entries_;
    std::thread writer_;
    bool dirty_ = false;
    bool writing_ = false;
    bool stopping_ = false;
    std::size_t badLines_ = 0;
};

} // namespace huixin
