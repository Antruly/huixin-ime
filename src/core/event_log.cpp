#include "event_log.h"

#include "platform.h"

#include <chrono>
#include <cstdio>
#include <filesystem>
#include <cstring>
#include <string_view>
#include <utility>

namespace huixin {

namespace {

/// 队列上限。满了就丢新事件：宁可少记，也不能让日志拖慢打字。
constexpr std::size_t kMaxQueue = 4096;

std::string nowIso8601() {
    return platform::formatLocalIso(platform::systemNow());
}

/// 时间戳里的日期就是文件名要的 YYYYMMDD。
std::string dayOf(std::string_view timestamp) {
    if (timestamp.size() < 10) {
        return "00000000";
    }
    std::string day;
    for (std::size_t i = 0; i < 10; ++i) {
        if (timestamp[i] != '-') {
            day += timestamp[i];
        }
    }
    return day;
}

void escape(std::string &out, std::string_view text) {
    for (const char ch : text) {
        const auto c = static_cast<unsigned char>(ch);
        switch (c) {
        case '"':
            out += "\\\"";
            break;
        case '\\':
            out += "\\\\";
            break;
        case '\n':
            out += "\\n";
            break;
        case '\r':
            out += "\\r";
            break;
        case '\t':
            out += "\\t";
            break;
        default:
            if (c < 0x20) {
                char buf[8];
                std::snprintf(buf, sizeof(buf), "\\u%04x", c);
                out += buf;
            } else {
                out += ch;
            }
            break;
        }
    }
}

void field(std::string &out, std::string_view name, std::string_view value) {
    out += ",\"";
    out += name;
    out += "\":\"";
    escape(out, value);
    out += '"';
}

void eventName(std::string &out, LogEvent::Kind kind) {
    switch (kind) {
    case LogEvent::Kind::Commit:
        out += "commit";
        break;
    case LogEvent::Kind::Retype:
        out += "retype";
        break;
    case LogEvent::Kind::Retract:
        out += "retract";
        break;
    case LogEvent::Kind::Passthrough:
        out += "passthrough";
        break;
    }
}

} // namespace

bool EventLog::enabledFromEnv() {
    return platform::envFlag("HUIXIN_LOG");
}

EventLog::EventLog(bool enabled) {
    if (enabled) {
        setEnabled(true);
    }
}

bool EventLog::setEnabled(bool enabled) {
    if (enabled == enabled_.load()) {
        return true;
    }
    if (!enabled) {
        // 先把队列刷完再停线程，已发生的事件一条不丢。
        flush();
        stopThread();
        enabled_ = false;
        return true;
    }
    if (dir_.empty()) {
        dir_ = platform::logDir();
    }
    if (dir_.empty()) {
        return false;
    }
    if (!platform::createDirectories(dir_)) {
        platform::appendLog("huixin: 日志目录建不出来 " + dir_,
                            platform::LogLevel::Warn);
        return false;
    }
    {
        std::lock_guard<std::mutex> lock(mutex_);
        broken_ = false;
        idle_ = true;
    }
    enabled_ = true;
    startThread();
    return true;
}

void EventLog::startThread() {
    if (running_) {
        return;
    }
    {
        std::lock_guard<std::mutex> lock(mutex_);
        stopping_ = false;
    }
    running_ = true;
    thread_ = std::thread(&EventLog::run, this);
}

void EventLog::stopThread() {
    if (!running_) {
        return;
    }
    {
        std::lock_guard<std::mutex> lock(mutex_);
        stopping_ = true;
    }
    cv_.notify_all();
    if (thread_.joinable()) {
        thread_.join();
    }
    {
        std::lock_guard<std::mutex> lock(mutex_);
        stopping_ = false;
    }
    running_ = false;
}

EventLog::~EventLog() {
    if (!running_ && queue_.empty()) {
        return;
    }
    flush();
    stopThread();
}

void EventLog::push(LogEvent event) {
    if (!enabled_) {
        return;
    }
    event.timestamp = nowIso8601();
    std::lock_guard<std::mutex> lock(mutex_);
    if (queue_.size() >= kMaxQueue) {
        return;
    }
    queue_.push_back(std::move(event));
    cv_.notify_one();
}

void EventLog::flush() {
    if (!enabled_) {
        return;
    }
    std::unique_lock<std::mutex> lock(mutex_);
    cv_.wait(lock, [this] { return queue_.empty() && idle_; });
}

void EventLog::run() {
    std::unique_lock<std::mutex> lock(mutex_);
    for (;;) {
        cv_.wait_for(lock, std::chrono::seconds(1),
                     [this] { return stopping_ || !queue_.empty(); });
        if (queue_.empty()) {
            if (stopping_) {
                break;
            }
            continue;
        }

        idle_ = false;
        std::deque<LogEvent> batch;
        batch.swap(queue_);
        lock.unlock();

        for (const auto &event : batch) {
            if (!writeEvent(event)) {
                break;
            }
        }

        lock.lock();
        idle_ = true;
        cv_.notify_all();
        if (stopping_ && queue_.empty()) {
            break;
        }
    }
}

bool EventLog::writeEvent(const LogEvent &event) {
    if (broken_) {
        return false;
    }
    const std::string day = dayOf(event.timestamp);
    const std::string path =
        (std::filesystem::path(dir_) /
         ("events-" + day + ".jsonl")).string();
    if (!platform::appendTextFile(path, line(event) + "\n")) {
        broken_ = true;
        return false;
    }
    return true;
}

std::string EventLog::line(const LogEvent &event) const {
    std::string out;
    out.reserve(256);
    out += "{\"t\":\"";
    escape(out, event.timestamp);
    out += "\",\"event\":\"";
    eventName(out, event.kind);
    out += '"';

    switch (event.kind) {
    case LogEvent::Kind::Commit:
        out += ",\"id\":";
        out += std::to_string(event.id);
        field(out, "app", event.app);
        field(out, "keys", event.keys);
        field(out, "pinyin", event.pinyin);
        field(out, "text", event.text);
        out += ",\"index\":";
        out += std::to_string(event.index);
        out += ",\"top\":[";
        for (std::size_t i = 0; i < event.top.size(); ++i) {
            if (i != 0) {
                out += ',';
            }
            out += '"';
            escape(out, event.top[i]);
            out += '"';
        }
        out += ']';
        field(out, "source", event.source);
        out += ",\"corrected\":";
        out += event.corrected ? "true" : "false";
        out += ",\"ms\":";
        out += std::to_string(event.ms);
        field(out, "cap", event.cap);
        break;
    case LogEvent::Kind::Retype:
        field(out, "app", event.app);
        field(out, "before", event.before);
        field(out, "after", event.after);
        out += ",\"of\":";
        out += std::to_string(event.of);
        break;
    case LogEvent::Kind::Retract:
        field(out, "app", event.app);
        field(out, "text", event.text);
        field(out, "chosen", event.chosen);
        break;
    case LogEvent::Kind::Passthrough:
        field(out, "app", event.app);
        field(out, "key", event.key);
        break;
    }

    out += '}';
    return out;
}

} // namespace huixin
