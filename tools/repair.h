// 一键修复：设置中心的「修复」页与 huixin-doctor --fix 共用。
// 只碰会心自己的进程、锁、socket 与目录；不执行 sudo / apt / dpkg / pkexec。
#pragma once

#include <functional>
#include <ostream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace huixin::repair {

enum class Result { Ok, Fixed, Failed, Skipped };

inline const char *resultName(Result result) {
    switch (result) {
        case Result::Ok:
            return "ok";
        case Result::Fixed:
            return "fixed";
        case Result::Failed:
            return "failed";
        case Result::Skipped:
            return "skipped";
    }
    return "failed";
}

struct Item {
    std::string id;
    std::string name;
    std::string before;
    std::string action;
    Result result = Result::Ok;
    std::string note;
    /// 需要用户手动处理（例如缺系统依赖，要 apt/sudo）。
    bool manual = false;
};

struct ManualHint {
    std::string subject;
    std::string advice;
};

struct CommandResult {
    bool started = false;
    int exitCode = -1;
    std::string out;
    std::string err;
};

struct Environment {
    std::string home;
    std::string configBase;
    std::string cacheBase;
    std::string dataBase;
    /// 数据根；空表示 dataBase/huixin。
    std::string dataRoot;
    std::string procRoot = "/proc";
    std::string libPath;
    std::string panelBin = "huixin-panel";
    std::string fcitx5Bin = "fcitx5";
    std::string fcitx5RemoteBin = "fcitx5-remote";
    std::string systemdRunBin = "systemd-run";
    int pollAttempts = 10;
    int pollIntervalMs = 200;
    int exitPollAttempts = 15;
    int exitPollIntervalMs = 200;
    int commandTimeoutMs = 4000;

    std::function<CommandResult(const std::vector<std::string> &)> run;
    std::function<bool(const std::vector<std::string> &)> launchDetached;
    std::function<void(int)> sleepMs;
    std::function<bool(const std::string &)> socketHasPeer;
};

struct Report {
    std::vector<Item> items;

    int fixedCount() const;
    int failedCount() const;
    /// 修复失败或明确标了 manual 的 skipped 项。
    int manualCount() const;
    const char *overallStatus() const;
};

enum class PluginState { NoProcess, NotLoaded, Fresh, Stale };

struct PluginStatus {
    PluginState state = PluginState::NoProcess;
    long long pid = 0;
    std::string detail;
};

/// 按运行时的 HOME / XDG 环境变量构造默认环境。
Environment defaultEnvironment();

/// 只读检查当前 procRoot 下 fcitx5 进程有没有映射最新 libhuixin.so。
PluginStatus inspectPlugin(const Environment &env);

/// QLockFile 第一行是 PID；解析失败返回 false。
bool panelLockPid(std::string_view content, long long &pid);

/// panel.conf 的 visible 是不是 false（只看 global / [General]）。
bool panelConfHidden(const std::string &path);

/// visible=false 改成 true，保留其它键。文件不存在或已可见时 changed=false。
bool ensurePanelConfVisible(const std::string &path, bool &changed);

/// 执行整套修复；可重复调用，第二次基本全是 ok。
Report runFix(const Environment &env,
              const std::vector<ManualHint> &hints = {});

/// 人类可读文本（CLI 与 GUI 共用同一套展示口径）。
void writeText(const Report &report, std::ostream &out);

/// 单行 JSON，字段固定有序。
void writeJson(const Report &report, std::ostream &out);

/// 从诊断建议里挑出需要 apt/sudo 的条目，建议原文保留。
std::vector<ManualHint> dependencyHints(
    const std::vector<std::pair<std::string, std::string>> &advice);

} // namespace huixin::repair
