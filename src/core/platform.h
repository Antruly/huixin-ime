#pragma once

#include <cstdint>
#include <source_location>
#include <string>
#include <string_view>

namespace huixin::platform {

/// 数据根目录：学习数据、日志都落在它下面。
/// Linux 上等于 $XDG_DATA_HOME/huixin，缺省 ~/.local/share/huixin；
/// 拿不到用户目录返回空串。
std::string dataDir();

/// 配置根目录：短语表、设置文件落在它下面。
/// Linux 上等于 $XDG_CONFIG_HOME/huixin，缺省 ~/.config/huixin；
/// 拿不到用户目录返回空串。
std::string configDir();

/// 单调时钟的毫秒数，只用来算间隔，不追求跨进程可比。
std::int64_t nowMilliseconds();

/// 一次文件状态快照。短语表靠它判「变了没有」，不直接碰 stat。
struct FileStamp {
    bool valid = false;
    std::int64_t mtimeSec = 0;
    std::int64_t mtimeNsec = 0;
    std::int64_t size = 0;
};

/// 取文件状态；不存在或不是普通文件时 valid 为 false。
FileStamp fileStamp(std::string_view path);

/// 日志级别。core 只区分诊断信息与警告，具体落到哪由宿主决定。
enum class LogLevel { Info, Warn };

/// 读一个布尔开关型环境变量，只认值为 1。名字由宿主挑，core 不认具体变量名。
bool envFlag(const char *name);

/// 写一条诊断日志，由宿主决定去哪。core 不碰 fcitx5 的日志设施。
/// 默认参数在调用点求值：宿主拿到的是 core 侧的源文件与行号。
void appendLog(std::string_view line, LogLevel level = LogLevel::Info,
               std::source_location where = std::source_location::current());

} // namespace huixin::platform
