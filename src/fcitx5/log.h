#pragma once

#include <atomic>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace huixin {

/// 一条待落盘的事件。keyEvent 只填字段，拼 JSON 放到后台线程。
struct LogEvent {
    enum class Kind { Commit, Retype, Retract, Passthrough };

    Kind kind = Kind::Commit;
    std::string timestamp;
    std::uint64_t id = 0;
    std::string app;
    std::string keys;
    std::string pinyin;
    std::string text;
    std::int64_t index = 0;
    std::vector<std::string> top;
    std::string source;
    bool corrected = false;
    std::int64_t ms = 0;
    std::string cap;

    // retype 用
    std::string before;
    std::string after;
    std::uint64_t of = 0;

    // retract 用
    std::string chosen;

    // passthrough 用
    std::string key;
};

/// 异步事件日志：后台线程 + 队列，按键路径上不碰磁盘。
/// 只有 HUIXIN_LOG=1 时才建目录、开文件、起线程，默认什么都不做。
class EventLog {
public:
    explicit EventLog(bool enabled);
    ~EventLog();

    EventLog(const EventLog &) = delete;
    EventLog &operator=(const EventLog &) = delete;

    /// 开关只认 HUIXIN_LOG=1。
    static bool enabledFromEnv();

    bool enabled() const { return enabled_.load(); }

    /// 运行中开关。打开时建目录、起线程；关闭时先把队列刷完再停线程。
    /// 已写下的日志文件不动。目录不可用时返回 false。
    bool setEnabled(bool enabled);

    /// 非阻塞入队。关闭时直接丢弃。
    void push(LogEvent event);

    /// 等队列写完；退出前用。
    void flush();

private:
    void startThread();
    void stopThread();
    void run();
    bool writeEvent(const LogEvent &event);
    bool openFor(const std::string &day);
    std::string line(const LogEvent &event) const;

    std::atomic<bool> enabled_{false};
    std::filesystem::path dir_;
    std::mutex mutex_;
    std::condition_variable cv_;
    std::deque<LogEvent> queue_;
    bool stopping_ = false;
    bool idle_ = false;
    bool broken_ = false;
    bool running_ = false;
    std::thread thread_;
    std::ofstream file_;
    std::string currentDay_;
};

} // namespace huixin
