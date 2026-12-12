#include "core/platform.h"

#include <fcitx-utils/log.h>

#include <chrono>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

#include <sys/stat.h>

#include "core/system_data.h"

namespace huixin::platform {

namespace {

/// XDG 变量取环境里的原值：拆分前的目录规则就是这么取的，
/// 相对路径也照收，保证数据根与升级前一致。
const char *envValue(const char *name) {
    const char *value = std::getenv(name);
    return value && *value ? value : nullptr;
}

std::string userDataHome() {
    if (const char *xdg = envValue("XDG_DATA_HOME")) {
        return xdg;
    }
    if (const char *home = std::getenv("HOME"); home && *home) {
        return (std::filesystem::path(home) / ".local" / "share").string();
    }
    return {};
}

std::string userConfigHome() {
    if (const char *xdg = envValue("XDG_CONFIG_HOME")) {
        return xdg;
    }
    if (const char *home = std::getenv("HOME"); home && *home) {
        return (std::filesystem::path(home) / ".config").string();
    }
    return {};
}

} // namespace

std::string dataDir() {
    const std::string home = userDataHome();
    if (home.empty()) {
        return {};
    }
    return (std::filesystem::path(home) / "huixin").string();
}

std::string configDir() {
    const std::string home = userConfigHome();
    if (home.empty()) {
        return {};
    }
    return (std::filesystem::path(home) / "huixin").string();
}

std::int64_t nowMilliseconds() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(
               std::chrono::steady_clock::now().time_since_epoch())
        .count();
}

FileStamp fileStamp(std::string_view path) {
    FileStamp stamp;
    if (path.empty()) {
        return stamp;
    }
    struct stat info {};
    const std::string copy(path);
    if (::stat(copy.c_str(), &info) != 0) {
        return stamp;
    }
    if (!S_ISREG(info.st_mode)) {
        return stamp;
    }
    stamp.valid = true;
    stamp.mtimeSec = static_cast<std::int64_t>(info.st_mtim.tv_sec);
    stamp.mtimeNsec = static_cast<std::int64_t>(info.st_mtim.tv_nsec);
    stamp.size = static_cast<std::int64_t>(info.st_size);
    return stamp;
}

bool envFlag(const char *name) {
    const char *value = std::getenv(name);
    return value && std::strcmp(value, "1") == 0;
}

void appendLog(std::string_view line, LogLevel level,
               std::source_location where) {
    // 走 fcitx5 的日志设施，落到 stderr / 日志文件的行为与拆分前一致。
    // 源文件只留文件名，行号用 core 的调用点，格式与原来的 FCITX_INFO 一致。
    const std::string_view file = where.file_name();
    const auto slash = file.find_last_of('/');
    const std::string name(
        file.substr(slash == std::string_view::npos ? 0 : slash + 1));
    const fcitx::LogLevel fcitxLevel =
        level == LogLevel::Warn ? fcitx::LogLevel::Warn : fcitx::LogLevel::Info;
    // 与 FCITX_INFO / FCITX_WARN 一样先问级别：probe 用 setLogRule 关掉
    // Info 时，core 的日志也必须一起闭嘴。
    if (!fcitx::Log::defaultCategory().fatalWrapper(fcitxLevel)) {
        return;
    }
    fcitx::LogMessageBuilder builder(fcitx::Log::logStream(), fcitxLevel,
                                     name.c_str(), where.line());
    builder << std::string(line);
}

std::vector<std::string> systemDictionaryPaths() {
    return {
        "/usr/share/fcitx5/pinyin/dictionaries/pinyin.dict",
        "/usr/share/libime/pinyin.dict",
        "/usr/share/fcitx5/pinyin/dictionaries/sc.dict",
        "/usr/share/libime/sc.dict",
    };
}

std::vector<std::string> systemModelPaths() {
    return {
        "/usr/share/fcitx5/pinyin/dictionaries/zh_CN.lm",
        "/usr/share/libime/zh_CN.lm",
        "/usr/lib/x86_64-linux-gnu/libime/zh_CN.lm",
    };
}

} // namespace huixin::platform
