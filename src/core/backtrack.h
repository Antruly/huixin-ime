#pragma once

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

namespace huixin {

/// 光标回溯纠正的连续操作窗口：退格删已上屏文本后，1 秒内重新上屏才算重打。
inline constexpr auto kBacktrackWindow = std::chrono::seconds(1);

/// 一条回溯纠正记录。oldText 是刚被删掉的已上屏文本，newText 是同一位置
/// 重新上屏的文本；keys 是这次上屏解码用的串，jianpin 是 newText 每字声母。
struct BacktrackCorrection {
    std::string oldText;
    std::string newText;
    std::string keys;
    std::string jianpin;
    std::string app;
    std::chrono::steady_clock::time_point at{};
};

/// 每个输入框独立的回溯状态机。记录最近一次候选上屏、退格后待重打、
/// 以及刚写完仍在 1 秒一票否决窗口内的纠正。
struct BacktrackState {
    // ---- 最近一次候选上屏 ----
    bool hasRecentCommit = false;
    std::string recentText;
    std::string recentKeys;
    std::string recentJianpin;
    std::string recentApp;
    std::uint64_t recentId = 0;
    std::chrono::steady_clock::time_point recentAt{};
    std::uint64_t nextRecentId = 0;

    // ---- 退格 / 光标回移后等待重打 ----
    bool pending = false;
    bool cursorMoved = false;
    std::string oldText;
    std::string oldKeys;
    std::string oldJianpin;
    std::string oldApp;
    std::chrono::steady_clock::time_point pendingAt{};
    std::chrono::steady_clock::time_point pendingLastAt{};
    std::size_t deletedChars = 0;

    // ---- 刚落盘的纠正，1 秒内再退格新词就作废 ----
    bool correctionActive = false;
    BacktrackCorrection correction;
    std::chrono::steady_clock::time_point correctionAt{};

    // ---- 最近生成的一条纠正记录，探针断言用 ----
    bool hasLastCorrection = false;
    BacktrackCorrection lastCorrection;

    void clear() { *this = BacktrackState{}; }

    void clearRecentCommit() {
        hasRecentCommit = false;
        recentText.clear();
        recentKeys.clear();
        recentJianpin.clear();
        recentApp.clear();
        recentId = 0;
        recentAt = {};
    }

    void noteRecentCommit(const std::string &text, const std::string &keys,
                          const std::string &jianpin, const std::string &app,
                          std::chrono::steady_clock::time_point now) {
        hasRecentCommit = true;
        recentText = text;
        recentKeys = keys;
        recentJianpin = jianpin;
        recentApp = app;
        recentId = ++nextRecentId;
        recentAt = now;
    }

    bool pendingAlive(std::chrono::steady_clock::time_point now) const {
        return pending && now - pendingLastAt <= kBacktrackWindow;
    }

    void expire(std::chrono::steady_clock::time_point now) {
        if (pending && now - pendingLastAt > kBacktrackWindow) {
            pending = false;
            cursorMoved = false;
            deletedChars = 0;
        }
        if (correctionActive && now - correctionAt > kBacktrackWindow) {
            correctionActive = false;
        }
    }

    /// 连续操作期内的每个按键都续 1 秒窗口。
    void touchPending(std::chrono::steady_clock::time_point now) {
        if (!pending) {
            return;
        }
        if (now - pendingLastAt > kBacktrackWindow) {
            pending = false;
            cursorMoved = false;
            deletedChars = 0;
            return;
        }
        pendingLastAt = now;
    }

    void startPending(const std::string &text, const std::string &keys,
                      const std::string &jianpin, const std::string &app,
                      bool viaCursor,
                      std::chrono::steady_clock::time_point now) {
        if (text.empty()) {
            return;
        }
        if (!pending || oldText != text) {
            pending = true;
            oldText = text;
            oldKeys = keys;
            oldJianpin = jianpin;
            oldApp = app;
            pendingAt = now;
            deletedChars = 0;
            cursorMoved = false;
        }
        if (viaCursor) {
            cursorMoved = true;
        }
        pendingLastAt = now;
    }
};

inline std::size_t backtrackUtf8Chars(std::string_view text) {
    std::size_t count = 0;
    for (const char ch : text) {
        if ((static_cast<unsigned char>(ch) & 0xC0) != 0x80) {
            ++count;
        }
    }
    return count;
}

/// 光标是否落在已上屏文本内部（严格在首字之后、末字之前，不含末尾）。
inline bool backtrackCursorInside(std::string_view surrounding,
                                  std::size_t cursorChars,
                                  std::string_view committed) {
    if (surrounding.empty() || committed.empty()) {
        return false;
    }
    std::size_t pos = 0;
    while ((pos = surrounding.find(committed, pos)) != std::string_view::npos) {
        const std::size_t start =
            backtrackUtf8Chars(surrounding.substr(0, pos));
        const std::size_t end = start + backtrackUtf8Chars(committed);
        if (cursorChars > start && cursorChars < end) {
            return true;
        }
        pos += 1;
    }
    return false;
}

/// 这次退格 / 删除是否作用在 recentText 上：光标在文本内或紧跟文本末尾。
/// 客户端没给 surroundingText 或文本对不上时按最近一次上屏处理。
inline bool backtrackDeleteTouches(std::string_view surrounding,
                                   std::size_t cursorChars,
                                   std::string_view committed) {
    if (committed.empty()) {
        return false;
    }
    if (surrounding.empty()) {
        return true;
    }
    bool found = false;
    std::size_t pos = 0;
    while ((pos = surrounding.find(committed, pos)) != std::string_view::npos) {
        found = true;
        const std::size_t start =
            backtrackUtf8Chars(surrounding.substr(0, pos));
        const std::size_t end = start + backtrackUtf8Chars(committed);
        if (cursorChars >= start && cursorChars <= end) {
            return true;
        }
        pos += 1;
    }
    return !found;
}

} // namespace huixin
