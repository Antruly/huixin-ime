#pragma once

#include <chrono>
#include <cstdint>
#include <optional>
#include <source_location>
#include <string>
#include <string_view>
#include <vector>

namespace huixin::platform {

/// 数据根目录：学习数据、日志都落在它下面。
/// Linux 上等于 $XDG_DATA_HOME/huixin，缺省 ~/.local/share/huixin；
/// 拿不到用户目录返回空串。
std::string dataDir();

/// 配置根目录：短语表、设置文件落在它下面。
/// Linux 上等于 $XDG_CONFIG_HOME/huixin，缺省 ~/.config/huixin；
/// 拿不到用户目录返回空串。
std::string configDir();

/// 事件日志目录：数据根下的 logs。拿不到数据根返回空串。
std::string logDir();

/// 单调时钟源与毫秒数，只用来算间隔，不追求跨进程可比。
std::chrono::steady_clock::time_point monotonicNow();
std::int64_t nowMilliseconds();

/// 墙上时钟时间源。core 不直接碰系统时钟。
std::chrono::system_clock::time_point systemNow();

/// 本地时间格式化成 `YYYY-MM-DDTHH:MM:SS`。
std::string formatLocalIso(std::chrono::system_clock::time_point time);

/// 解析 `YYYY-MM-DDTHH:MM:SS`（本地时间）；格式不对返回 nullopt。
std::optional<std::chrono::system_clock::time_point>
parseLocalIso(std::string_view text);

/// 一次文件状态快照。短语表靠它判「变了没有」，不直接碰 stat。
struct FileStamp {
    bool valid = false;
    std::int64_t mtimeSec = 0;
    std::int64_t mtimeNsec = 0;
    std::int64_t size = 0;
};

/// 取文件状态；不存在或不是普通文件时 valid 为 false。
FileStamp fileStamp(std::string_view path);

/// 路径是否存在、是否普通文件。
bool pathExists(std::string_view path);
bool isRegularFile(std::string_view path);

/// 读整份文本文件。不是普通文件或读不动返回 false。
bool readTextFile(std::string_view path, std::string &content);

/// 写整份文本文件，父目录不存在会先建。replace 为 true 时先写临时文件
/// 再改名，避免写到一半留下残文件。失败返回 false，不碰原文件。
bool writeTextFile(std::string_view path, std::string_view content,
                   bool replace = false);

/// 追加文本；父目录不存在会先建。失败返回 false。
bool appendTextFile(std::string_view path, std::string_view content);

/// 建目录（含父目录）。已存在算成功。
bool createDirectories(std::string_view path);

/// 日志级别。core 只区分诊断信息、警告与错误，具体落到哪由宿主决定。
enum class LogLevel { Info, Warn, Error };

/// 进程内日志门槛，默认 Info。探针可调到 Error 让输出保持干净。
void setLogLevel(LogLevel minimum);
LogLevel logLevel();

/// 读一个布尔开关型环境变量，只认值为 1。名字由宿主挑，core 不认具体变量名。
bool envFlag(const char *name);

/// 写一条诊断日志，由宿主决定去哪。core 不碰 fcitx5 的日志设施。
/// 默认参数在调用点求值：宿主拿到的是 core 侧的源文件与行号。
void appendLog(std::string_view line, LogLevel level = LogLevel::Info,
               std::source_location where = std::source_location::current());

/// 启动外部程序，不等子进程。argv[0] 是程序名；失败返回 false。
bool spawnDetached(const std::vector<std::string> &argv);

} // namespace huixin::platform
