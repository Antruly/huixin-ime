#include "core/platform.h"

#include <sys/stat.h>
#include <unistd.h>

#include <atomic>
#include <cerrno>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <mutex>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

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

std::atomic<LogLevel> &minimumLevel() {
    static std::atomic<LogLevel> level{LogLevel::Info};
    return level;
}

std::mutex &logMutex() {
    static std::mutex mutex;
    return mutex;
}

int levelRank(LogLevel level) {
    switch (level) {
    case LogLevel::Info:
        return 1;
    case LogLevel::Warn:
        return 2;
    case LogLevel::Error:
        return 3;
    }
    return 1;
}

const char *levelName(LogLevel level) {
    switch (level) {
    case LogLevel::Info:
        return "Info";
    case LogLevel::Warn:
        return "Warn";
    case LogLevel::Error:
        return "Error";
    }
    return "Info";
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

std::string logDir() {
    const std::string root = dataDir();
    if (root.empty()) {
        return {};
    }
    return (std::filesystem::path(root) / "logs").string();
}

std::chrono::steady_clock::time_point monotonicNow() {
    return std::chrono::steady_clock::now();
}

std::int64_t nowMilliseconds() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(
               monotonicNow().time_since_epoch())
        .count();
}

std::chrono::system_clock::time_point systemNow() {
    return std::chrono::system_clock::now();
}

std::string formatLocalIso(std::chrono::system_clock::time_point time) {
    const std::time_t secs = std::chrono::system_clock::to_time_t(time);
    std::tm tm{};
    if (localtime_r(&secs, &tm) == nullptr) {
        return {};
    }
    char stamp[32] = {};
    if (std::strftime(stamp, sizeof(stamp), "%Y-%m-%dT%H:%M:%S", &tm) == 0) {
        return {};
    }
    return stamp;
}

std::optional<std::chrono::system_clock::time_point>
parseLocalIso(std::string_view text) {
    int year = 0;
    int month = 0;
    int day = 0;
    int hour = 0;
    int minute = 0;
    int second = 0;
    const std::string copy(text);
    if (std::sscanf(copy.c_str(), "%4d-%2d-%2dT%2d:%2d:%2d", &year, &month,
                    &day, &hour, &minute, &second) != 6) {
        return std::nullopt;
    }
    std::tm tm{};
    tm.tm_year = year - 1900;
    tm.tm_mon = month - 1;
    tm.tm_mday = day;
    tm.tm_hour = hour;
    tm.tm_min = minute;
    tm.tm_sec = second;
    tm.tm_isdst = -1;
    const std::time_t secs = std::mktime(&tm);
    if (secs == static_cast<std::time_t>(-1)) {
        return std::nullopt;
    }
    return std::chrono::system_clock::from_time_t(secs);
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

bool pathExists(std::string_view path) {
    if (path.empty()) {
        return false;
    }
    std::error_code ec;
    return std::filesystem::exists(std::filesystem::path(std::string(path)),
                                   ec) &&
           !ec;
}

bool isRegularFile(std::string_view path) {
    if (path.empty()) {
        return false;
    }
    std::error_code ec;
    return std::filesystem::is_regular_file(
               std::filesystem::path(std::string(path)), ec) &&
           !ec;
}

bool readTextFile(std::string_view path, std::string &content) {
    content.clear();
    if (!isRegularFile(path)) {
        return false;
    }
    std::ifstream input{std::string(path), std::ios::in | std::ios::binary};
    if (!input) {
        return false;
    }
    content.assign(std::istreambuf_iterator<char>(input),
                   std::istreambuf_iterator<char>());
    return !input.bad();
}

bool writeTextFile(std::string_view path, std::string_view content,
                   bool replace) {
    if (path.empty()) {
        return false;
    }
    const std::filesystem::path target{std::string(path)};
    if (!target.parent_path().empty() && !createDirectories(
            target.parent_path().string())) {
        return false;
    }
    const std::string tmp = replace ? target.string() + ".tmp"
                                    : target.string();
    {
        std::ofstream out(tmp, std::ios::out | std::ios::trunc |
                                   std::ios::binary);
        if (!out) {
            return false;
        }
        out.write(content.data(),
                  static_cast<std::streamsize>(content.size()));
        out.flush();
        if (!out) {
            out.close();
            if (replace) {
                std::error_code ec;
                std::filesystem::remove(tmp, ec);
            }
            return false;
        }
    }
    if (!replace) {
        return true;
    }
    std::error_code ec;
    std::filesystem::rename(tmp, target, ec);
    if (ec) {
        std::error_code ignored;
        std::filesystem::remove(tmp, ignored);
        return false;
    }
    return true;
}

bool appendTextFile(std::string_view path, std::string_view content) {
    if (path.empty()) {
        return false;
    }
    const std::filesystem::path target{std::string(path)};
    if (!target.parent_path().empty() &&
        !createDirectories(target.parent_path().string())) {
        return false;
    }
    std::ofstream out(target, std::ios::out | std::ios::app | std::ios::binary);
    if (!out) {
        return false;
    }
    out.write(content.data(),
              static_cast<std::streamsize>(content.size()));
    out.flush();
    return static_cast<bool>(out);
}

bool createDirectories(std::string_view path) {
    if (path.empty()) {
        return false;
    }
    std::error_code ec;
    std::filesystem::create_directories(std::filesystem::path(std::string(path)),
                                        ec);
    return !ec;
}

void setLogLevel(LogLevel minimum) { minimumLevel().store(minimum); }

LogLevel logLevel() { return minimumLevel().load(); }

bool envFlag(const char *name) {
    const char *value = std::getenv(name);
    return value && std::strcmp(value, "1") == 0;
}

void appendLog(std::string_view line, LogLevel level,
               std::source_location where) {
    if (levelRank(level) < levelRank(minimumLevel().load())) {
        return;
    }
    const std::string_view file = where.file_name();
    const auto slash = file.find_last_of('/');
    const std::string_view name =
        file.substr(slash == std::string_view::npos ? 0 : slash + 1);
    const std::string text(line);
    std::lock_guard<std::mutex> lock(logMutex());
    std::fprintf(stderr, "%s: %.*s:%d %s\n", levelName(level),
                 static_cast<int>(name.size()), name.data(),
                 static_cast<int>(where.line()), text.c_str());
    std::fflush(stderr);
}

bool spawnDetached(const std::vector<std::string> &argv) {
    if (argv.empty() || argv.front().empty()) {
        return false;
    }
    std::vector<char *> raw;
    raw.reserve(argv.size() + 1);
    for (const auto &arg : argv) {
        raw.push_back(const_cast<char *>(arg.c_str()));
    }
    raw.push_back(nullptr);

    const pid_t pid = ::fork();
    if (pid < 0) {
        return false;
    }
    if (pid != 0) {
        return true;
    }
    ::setsid();
    ::execvp(raw[0], raw.data());
    ::_exit(127);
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
