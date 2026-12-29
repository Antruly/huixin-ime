#pragma once

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace huixin {

/// 反馈记录里的一条事件。字段名固定，序列化时全部写出（空值也保留）。
struct FeedbackEvent {
    std::string ts;
    std::string kind = "commit";
    std::string app;
    std::string keys;
    std::string pinyin;
    std::string text;
    std::int64_t index = -1;
    bool corrected = false;
    std::string source;
    std::int64_t ms = 0;
    std::vector<std::string> top;
    std::string before;
    std::string after;
    std::string key;
    std::string chosen;
};

/// 标记后追加的一条输出。
struct FeedbackFollowup {
    std::string ts;
    std::string app;
    std::string text;
    std::string keys;
    std::string source;
};

inline constexpr std::size_t kFeedbackRecentMax = 20;
inline constexpr std::size_t kFeedbackFollowupTarget = 10;
inline constexpr std::size_t kFeedbackFollowupBlocksMax = 20;
inline constexpr std::int64_t kFeedbackTimeoutSeconds = 60;

/// 默认反馈目录：`<dataDir>/feedback`；拿不到数据根返回空串。
std::string defaultFeedbackDir();

/// UTF-8 按字符截取：head 取前 maxChars 个字符，tail 取后 maxChars 个字符。
/// 截断只落在字符边界，不会切坏多字节。
std::string utf8Head(std::string_view text, std::size_t maxChars);
std::string utf8Tail(std::string_view text, std::size_t maxChars);

/// 数字符串里的汉字数：CJK 统一表意文字与扩展 A。
std::size_t countCjkChars(std::string_view text);

/// JSON 字符串转义（不含外层引号）。
std::string feedbackJsonEscape(std::string_view text);

/// 从已落盘的反馈 JSON 里取顶层字段，供命令行工具读取。
std::string feedbackJsonStringField(std::string_view json,
                                    std::string_view key);
std::int64_t feedbackJsonIntField(std::string_view json,
                                  std::string_view key, std::int64_t fallback = 0);

/// 记录最近输入输出与一次反馈标记的后续输出。
/// 纯逻辑、不依赖 fcitx5；任何磁盘失败都静默。
class FeedbackRecorder {
public:
    /// dir 为空时用 defaultFeedbackDir()。
    explicit FeedbackRecorder(std::string dir = std::string());

    void setDir(std::string dir);
    const std::string &dir() const { return dir_; }

    /// 只进最近缓存（撤回、重打等非上屏事件）。
    void recordRecent(const FeedbackEvent &event);

    /// 上屏输出：进最近缓存；正在收集时追加 followup 并原子重写标记文件。
    void recordOutput(
        FeedbackEvent event,
        std::optional<std::chrono::system_clock::time_point> now = std::nullopt);

    /// 开始一次标记。上一条还在 collecting 时先把它标成 replaced 并落盘。
    bool startMark(const std::string &app, const std::string &version,
                   const std::string &contextBefore,
                   const std::string &contextAfter,
                   std::chrono::system_clock::time_point now);

    /// 超时 / 块数保护。返回是否把状态改成了 timeout。
    bool tick(std::chrono::system_clock::time_point now);

    bool collecting() const { return active_ && status_ == "collecting"; }
    const std::string &currentPath() const { return path_; }
    std::size_t followupChars() const { return followupChars_; }
    const std::vector<FeedbackEvent> &recent() const { return recent_; }

    /// 当前标记的 JSON 文本（自检与调试用）。
    std::string currentJson() const;

private:
    std::string serialize(const std::string &version, const std::string &status,
                          const std::string &app, const std::string &markedAt,
                          const std::string &completedAt,
                          const std::string &contextBefore,
                          const std::string &contextAfter,
                          const std::vector<FeedbackEvent> &recent,
                          const std::vector<FeedbackFollowup> &followup,
                          std::size_t followupChars) const;
    bool writeCurrent();

    std::string dir_;
    std::vector<FeedbackEvent> recent_;

    // 当前（或最近一次）标记。
    bool active_ = false;
    std::string path_;
    std::string version_;
    std::string status_;
    std::string app_;
    std::string markedAt_;
    std::string completedAt_;
    std::string contextBefore_;
    std::string contextAfter_;
    std::vector<FeedbackEvent> markRecent_;
    std::vector<FeedbackFollowup> followup_;
    std::size_t followupChars_ = 0;
    std::chrono::system_clock::time_point markedTime_{};
};

} // namespace huixin
