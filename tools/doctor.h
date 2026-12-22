// huixin-doctor 的共用部分：各节检查、建议、参数解析、两种输出。
// 头文件即实现：工具入口与探针都编进来，探针断言的就是线上那份代码。
// 判「条数 / 抑制」只走 GlobalLearner 的列表接口，这里不打开、不解析
// weights.tsv；全程不建目录、不写文件、不加锁、不改学习数据。
#pragma once

#include "repair.h"
#include "core/global_learner.h"
#include "core/pinyin_core.h"
#include "core/platform.h"
#include "core/system_data.h"

#include <unistd.h>

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <ostream>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

// huixin-doctor：安装与数据自助诊断，一条只读命令查完。
// 小节：根、学习、词典、引擎、配置、（可选）崩溃、建议、结论。
// 判「条数 / 抑制」只走 GlobalLearner 的列表接口，本工具不打开、不解析
// weights.tsv；全程不建目录、不写文件、不加锁、不改学习数据。
// 建议节把每条 warn/fail 翻成一句做法，命令只打印、不执行。
// 退出码：0 全 ok，1 崩溃日志读不了，2 用法错误，3 有 warn，4 有 fail。

namespace huixin::doctor {

enum class Status { Ok, Warn, Fail };

inline const char *statusName(Status status) {
    switch (status) {
        case Status::Ok:
            return "ok";
        case Status::Warn:
            return "warn";
        case Status::Fail:
            return "fail";
    }
    return "fail";
}

struct Row {
    std::string section;
    Status status = Status::Ok;
    std::string item;
    std::string value;
};

struct Options {
    /// 数据根；空表示用运行时的数据目录。
    std::string dir;
    /// 无表头的制表符输出。
    bool tsv = false;
    /// 单行 JSON 输出，不能与 --tsv 同用。
    bool json = false;
    /// 文本与 --tsv 省略 ok 事实行，保留建议与结论；--json 不受影响。
    bool quiet = false;
    /// 用户导出的日志文件；空表示未给 --crash。
    std::string crashLog;
    /// 跑同一套修复逻辑，再输出结果；默认 false，保持只读。
    bool fix = false;
};

enum class ParseStatus { Ok, Help, Error };

inline std::string helpText() {
    return "用法: huixin-doctor [选项]\n"
           "  只读检查数据根、学习表、词典、模型、引擎与配置，并给出下一步建议，\n"
           "  不改任何文件。\n"
           "  --dir <路径>      数据根；缺省用运行时的数据目录\n"
           "  --data-dir <路径>  与 --dir 同义，--dir 优先\n"
           "  --tsv             制表符输出，每行 节/项\\t状态\\t值 三列\n"
           "  --json            单行 JSON 输出，固定字段；不能与 --tsv 同用；配合 --version 输出单行 JSON\n"
           "  --quiet            人类可读与 --tsv 输出省略 ok 事实行，保留建议与结论；--json 不变\n"
           "  --crash <文件>    读一份日志找崩溃证据（segfault / SIGSEGV / terminate / 断言），不改文件\n"
           "  --fix             尝试自动修复悬浮栏、fcitx5 插件、输入法状态、残留 socket 与基础目录；\n"
           "                    系统依赖类建议只列出，不执行 sudo/apt；配合 --json 输出单行 JSON\n"
           "  -h, --help        打这份帮助\n"
           "  --version         打版本号（配合 --json 输出单行 JSON {\"version\":\"…\"}）\n"
           "  --selftest        在临时目录里跑内置自检\n"
           "退出码: 0 全 ok（--fix 时无可修且无手动项），1 崩溃日志读不了，2 用法错误，"
           "3 有 warn 或仍有手动项，4 有 fail 或修复失败\n";
}

/// 逐项解析。未知选项、缺值都算错误，原因写 error。
inline ParseStatus parseArgs(const std::vector<std::string> &args,
                             Options &options, std::string &error) {
    error.clear();
    bool dirExplicit = false;
    for (std::size_t i = 0; i < args.size(); ++i) {
        const std::string &arg = args[i];
        if (arg == "-h" || arg == "--help") {
            return ParseStatus::Help;
        }
        if (arg == "--dir") {
            if (i + 1 >= args.size()) {
                error = "--dir 缺值";
                return ParseStatus::Error;
            }
            options.dir = args[++i];
            if (options.dir.empty()) {
                error = "--dir 不能为空";
                return ParseStatus::Error;
            }
            dirExplicit = true;
        } else if (arg.rfind("--dir=", 0) == 0) {
            options.dir = arg.substr(6);
            if (options.dir.empty()) {
                error = "--dir 不能为空";
                return ParseStatus::Error;
            }
            dirExplicit = true;
        } else if (arg == "--data-dir") {
            if (i + 1 >= args.size()) {
                error = "--data-dir 缺值";
                return ParseStatus::Error;
            }
            const std::string value = args[++i];
            if (value.empty()) {
                error = "--data-dir 不能为空";
                return ParseStatus::Error;
            }
            if (!dirExplicit) {
                options.dir = value;
            }
        } else if (arg.rfind("--data-dir=", 0) == 0) {
            const std::string value = arg.substr(11);
            if (value.empty()) {
                error = "--data-dir 不能为空";
                return ParseStatus::Error;
            }
            if (!dirExplicit) {
                options.dir = value;
            }
        } else if (arg == "--crash") {
            if (i + 1 >= args.size()) {
                error = "--crash 缺值";
                return ParseStatus::Error;
            }
            options.crashLog = args[++i];
            if (options.crashLog.empty()) {
                error = "--crash 不能为空";
                return ParseStatus::Error;
            }
        } else if (arg.rfind("--crash=", 0) == 0) {
            options.crashLog = arg.substr(8);
            if (options.crashLog.empty()) {
                error = "--crash 不能为空";
                return ParseStatus::Error;
            }
        } else if (arg == "--tsv") {
            options.tsv = true;
        } else if (arg == "--json") {
            options.json = true;
        } else if (arg == "--quiet") {
            options.quiet = true;
        } else if (arg == "--fix") {
            options.fix = true;
        } else if (!arg.empty() && arg.front() == '-') {
            error = "不认识的选项: " + arg;
            return ParseStatus::Error;
        } else {
            error = "多余的参数: " + arg;
            return ParseStatus::Error;
        }
    }
    if (options.json && options.tsv) {
        error = "--json 与 --tsv 不能同时使用";
        return ParseStatus::Error;
    }
    return ParseStatus::Ok;
}

namespace detail {

/// 终端显示宽度：ASCII 记 1，三字节 CJK 记 2。只求列对齐。
inline std::size_t displayWidth(std::string_view text) {
    std::size_t width = 0;
    for (std::size_t i = 0; i < text.size();) {
        const auto lead = static_cast<unsigned char>(text[i]);
        std::size_t length = 1;
        if ((lead & 0xE0) == 0xC0) {
            length = 2;
        } else if ((lead & 0xF0) == 0xE0) {
            length = 3;
        } else if ((lead & 0xF8) == 0xF0) {
            length = 4;
        }
        if (i + length > text.size()) {
            length = 1;
        }
        width += length >= 3 ? 2 : 1;
        i += length;
    }
    return width;
}

inline void padRight(std::ostream &out, const std::string &text,
                     std::size_t width) {
    out << text;
    const std::size_t shown = displayWidth(text);
    if (shown < width) {
        out << std::string(width - shown, ' ');
    }
}

inline std::string join(const std::vector<std::string> &values,
                        std::string_view sep) {
    std::string out;
    for (std::size_t i = 0; i < values.size(); ++i) {
        if (i > 0) {
            out += sep;
        }
        out += values[i];
    }
    return out;
}

/// JSON 字符串转义：引号、反斜杠与控制字符；其余字节（含 UTF-8）原样。
inline std::string escapeJson(std::string_view text) {
    std::string out;
    out.reserve(text.size());
    for (const char ch : text) {
        const auto byte = static_cast<unsigned char>(ch);
        switch (ch) {
            case '"':
                out += "\\\"";
                break;
            case '\\':
                out += "\\\\";
                break;
            case '\n':
                out += "\\n";
                break;
            case '\t':
                out += "\\t";
                break;
            default:
                if (byte < 0x20) {
                    static const char kHex[] = "0123456789ABCDEF";
                    out += "\\u00";
                    out.push_back(kHex[byte >> 4]);
                    out.push_back(kHex[byte & 0x0F]);
                } else {
                    out.push_back(ch);
                }
                break;
        }
    }
    return out;
}

/// 单行 JSON：顶层字段固定有序，rows 每项 4 个字段固定有序。
inline void writeJson(const std::vector<Row> &rows, std::size_t okCount,
                      std::size_t warnCount, std::size_t failCount,
                      Status overall, std::ostream &out) {
    out << "{\"status\":\"" << statusName(overall) << "\",\"ok\":" << okCount
        << ",\"warn\":" << warnCount << ",\"fail\":" << failCount
        << ",\"rows\":[";
    for (std::size_t i = 0; i < rows.size(); ++i) {
        if (i > 0) {
            out << ',';
        }
        const auto &row = rows[i];
        out << "{\"section\":\"" << escapeJson(row.section) << "\",\"item\":\""
            << escapeJson(row.item) << "\",\"status\":\""
            << statusName(row.status) << "\",\"value\":\""
            << escapeJson(row.value) << "\"}";
    }
    out << "]}\n";
}

/// 崩溃日志的判定结果；没有的字段统一写「无」。
struct CrashStats {
    std::size_t crashLines = 0;
    std::string signals = "无";
    std::string firstTime = "无";
    std::string lastTime = "无";
    std::string frames = "无";
    bool hasFrames = false;
};

/// 一行是不是崩溃行：命中任一模式即算，同一行多命中只算一行。
inline bool isCrashLine(std::string_view line) {
    static constexpr std::string_view kPatterns[] = {
        "Segmentation fault", "段错误", "Aborted", "core dumped",
        "SIGSEGV", "SIGABRT", "SIGBUS", "SIGFPE", "SIGILL",
        "terminate called after throwing",
    };
    for (const auto pattern : kPatterns) {
        if (line.find(pattern) != std::string_view::npos) {
            return true;
        }
    }
    // Assertion <至少一个字符> failed。
    std::size_t pos = 0;
    while ((pos = line.find("Assertion", pos)) != std::string_view::npos) {
        const std::size_t after = pos + 9;
        if (after + 1 < line.size() &&
            line.find(" failed", after + 1) != std::string_view::npos) {
            return true;
        }
        pos = after;
    }
    return false;
}

/// 从一行里按出现顺序抽 SIG + 大写字母，去重后追加进 signals。
inline void collectSignals(std::string_view line,
                           std::vector<std::string> &signals) {
    for (std::size_t i = 0; i + 3 < line.size();) {
        if (line[i] == 'S' && line[i + 1] == 'I' && line[i + 2] == 'G') {
            std::size_t end = i + 3;
            while (end < line.size() && line[end] >= 'A' && line[end] <= 'Z') {
                ++end;
            }
            if (end > i + 3) {
                std::string signal(line.substr(i, end - i));
                if (std::find(signals.begin(), signals.end(), signal) ==
                    signals.end()) {
                    signals.push_back(std::move(signal));
                }
                i = end;
                continue;
            }
        }
        ++i;
    }
}

/// 崩溃行开头的 YYYY-MM-DDTHH:MM:SS；不匹配返回空。
inline std::string crashTimestamp(std::string_view line) {
    if (line.size() < 19) {
        return {};
    }
    const auto digit = [](char ch) { return ch >= '0' && ch <= '9'; };
    for (const std::size_t idx :
         {0U, 1U, 2U, 3U, 5U, 6U, 8U, 9U, 11U, 12U, 14U, 15U, 17U, 18U}) {
        if (!digit(line[idx])) {
            return {};
        }
    }
    if (line[4] != '-' || line[7] != '-' || line[10] != 'T' ||
        line[13] != ':' || line[16] != ':') {
        return {};
    }
    return std::string(line.substr(0, 19));
}

/// 去掉行首空白后的视图。
inline std::string_view trimLeadingSpace(std::string_view line) {
    std::size_t start = 0;
    while (start < line.size() &&
           std::isspace(static_cast<unsigned char>(line[start])) != 0) {
        ++start;
    }
    return line.substr(start);
}

/// 行首是 #<数字> 空格，且行内含 huixin / fcitx5 / libime 的堆栈帧。
inline bool isHitFrame(std::string_view line) {
    const std::string_view trimmed = trimLeadingSpace(line);
    if (trimmed.size() < 4 || trimmed[0] != '#') {
        return false;
    }
    std::size_t pos = 1;
    while (pos < trimmed.size() && trimmed[pos] >= '0' &&
           trimmed[pos] <= '9') {
        ++pos;
    }
    if (pos == 1 || pos >= trimmed.size() || trimmed[pos] != ' ') {
        return false;
    }
    return line.find("huixin") != std::string_view::npos ||
           line.find("fcitx5") != std::string_view::npos ||
           line.find("libime") != std::string_view::npos;
}

/// 扫一遍整份日志：崩溃行数、信号、首末时间、前 3 条命中帧。
inline CrashStats analyzeCrashLog(std::string_view text) {
    CrashStats stats;
    std::vector<std::string> signals;
    std::vector<std::string> frames;
    bool haveFirst = false;
    std::size_t start = 0;
    while (start < text.size()) {
        const std::size_t newline = text.find('\n', start);
        const std::size_t end =
            newline == std::string_view::npos ? text.size() : newline;
        const std::string_view line = text.substr(start, end - start);
        if (isCrashLine(line)) {
            ++stats.crashLines;
            collectSignals(line, signals);
            const std::string timestamp = crashTimestamp(line);
            if (!timestamp.empty()) {
                if (!haveFirst) {
                    stats.firstTime = timestamp;
                    haveFirst = true;
                }
                stats.lastTime = timestamp;
            }
        }
        if (frames.size() < 3 && isHitFrame(line)) {
            frames.emplace_back(trimLeadingSpace(line));
        }
        if (newline == std::string_view::npos) {
            break;
        }
        start = newline + 1;
    }
    if (!signals.empty()) {
        stats.signals = join(signals, ",");
    }
    if (!frames.empty()) {
        stats.frames = join(frames, "; ");
        stats.hasFrames = true;
    }
    return stats;
}

} // namespace detail

/// 文件的一行描述：路径 + 存在性 + 字节数。只看文件系统状态，不打开文件。
inline void describeFile(const std::filesystem::path &path, std::string &value,
                         Status &status) {
    std::error_code ec;
    const auto fileStatus = std::filesystem::status(path, ec);
    if (ec) {
        if (ec == std::errc::no_such_file_or_directory) {
            value = path.string() + " 缺失";
            status = Status::Warn;
        } else {
            value = path.string() + " 读不了: " + ec.message();
            status = Status::Warn;
        }
        return;
    }
    if (!std::filesystem::exists(fileStatus)) {
        value = path.string() + " 缺失";
        status = Status::Warn;
        return;
    }
    if (!std::filesystem::is_regular_file(fileStatus)) {
        value = path.string() + " 不是普通文件";
        status = Status::Warn;
        return;
    }
    std::error_code sizeEc;
    const auto bytes = std::filesystem::file_size(path, sizeEc);
    if (sizeEc) {
        value = path.string() + " 存在，字节数读不了: " + sizeEc.message();
        status = Status::Warn;
        return;
    }
    value = path.string() + " 存在 " + std::to_string(bytes) + " 字节";
    status = Status::Ok;
}

/// 首个命中的路径；都缺时返回空。
inline std::string firstExisting(const std::vector<std::string> &paths) {
    for (const auto &path : paths) {
        std::error_code ec;
        if (std::filesystem::is_regular_file(path, ec) && !ec) {
            return path;
        }
    }
    return {};
}

inline void checkRoot(const std::string &root, std::vector<Row> &rows) {
    const std::string label = "根";
    rows.push_back({label, Status::Ok, "数据根",
                    root.empty() ? "（空，拿不到用户目录）" : root});
    if (root.empty()) {
        rows.back().status = Status::Fail;
        rows.push_back({label, Status::Warn, "存在", "否"});
        rows.push_back({label, Status::Warn, "是目录", "否"});
        rows.push_back({label, Status::Warn, "可写", "否"});
        return;
    }
    const std::filesystem::path rootPath(root);
    std::error_code ec;
    const auto rootStatus = std::filesystem::status(rootPath, ec);
    if (ec) {
        if (ec == std::errc::no_such_file_or_directory) {
            rows.push_back({label, Status::Warn, "存在", "否"});
            rows.push_back({label, Status::Warn, "是目录", "否"});
            rows.push_back({label, Status::Warn, "可写", "否"});
        } else {
            rows.push_back({label, Status::Fail, "存在", "读不了: " + ec.message()});
            rows.push_back({label, Status::Fail, "是目录", "读不了: " + ec.message()});
            rows.push_back({label, Status::Warn, "可写", "否"});
        }
        return;
    }
    rows.push_back({label, Status::Ok, "存在", "是"});
    const bool isDir = std::filesystem::is_directory(rootStatus);
    rows.push_back({label, isDir ? Status::Ok : Status::Fail, "是目录",
                    isDir ? "是" : "否"});
    if (!isDir) {
        rows.push_back({label, Status::Warn, "可写", "否"});
        return;
    }
    const bool writable = ::access(root.c_str(), W_OK) == 0;
    rows.push_back({label, writable ? Status::Ok : Status::Warn, "可写",
                    writable ? "是" : "否"});
}

inline void checkLearning(const std::string &root, std::vector<Row> &rows) {
    const std::string label = "学习";
    const std::filesystem::path learning =
        std::filesystem::path(root.empty() ? "." : root) / "learning";
    for (const char *name : {"weights.tsv", "undo.tsv", "ngram.tsv",
                             "typos.tsv"}) {
        Row row{label, Status::Ok, name, {}};
        const std::filesystem::path path = learning / name;
        describeFile(path, row.value, row.status);
        // 只看文件系统状态判不出读位：存在、是普通文件，但当前用户打不开。
        // 这两条是学习表的核心数据，读不了要报 warn，否则用户看不到这条故障。
        const bool coreFile =
            std::string_view(name) == "weights.tsv" ||
            std::string_view(name) == "undo.tsv";
        if (coreFile && row.status == Status::Ok &&
            ::access(path.c_str(), R_OK) != 0) {
            row.status = Status::Warn;
            row.value += "，读不了";
        }
        rows.push_back(std::move(row));
    }

    // 只在 learning 已经是目录时才构造 GlobalLearner：它的 setEnabled 会
    // create_directories，没有目录时会替用户建一个，违反只读。
    std::error_code ec;
    const bool learningDir =
        !root.empty() && std::filesystem::is_directory(learning, ec) && !ec;

    // 三行条数按表本身可不可读判：enabled() 只反映配置开关，weights.tsv
    // 打不开时它仍为 true，三个列表都是空表，三行会假报 ok 0。
    // 读不了就不构造 GlobalLearner，它的 setEnabled 会 create_directories。
    const std::filesystem::path weightsPath = learning / "weights.tsv";
    std::error_code weightsEc;
    const bool weightsPresent =
        std::filesystem::exists(weightsPath, weightsEc) && !weightsEc;
    const bool weightsUnreadable =
        learningDir && weightsPresent && ::access(weightsPath.c_str(), R_OK) != 0;
    const auto appendTypoRows = [&]() {
        const std::filesystem::path typosPath = learning / "typos.tsv";
        bool present = false;
        bool unreadable = false;
        if (learningDir) {
            std::error_code typosEc;
            present = std::filesystem::exists(typosPath, typosEc);
            if (typosEc) {
                unreadable = true;
            }
        }
        if (!present && !unreadable) {
            rows.push_back({label, Status::Ok, "敲错条数", "0"});
            rows.push_back({label, Status::Ok, "敲错坏行", "0"});
            return;
        }
        std::size_t entries = 0;
        std::size_t badLines = 0;
        if (!unreadable) {
            if (::access(typosPath.c_str(), R_OK) != 0) {
                unreadable = true;
            } else {
                std::ifstream input(typosPath, std::ios::binary);
                if (!input) {
                    unreadable = true;
                } else {
                    const auto isLetters = [](std::string_view text) {
                        if (text.empty()) {
                            return false;
                        }
                        for (const char c : text) {
                            if (c < 'a' || c > 'z') {
                                return false;
                            }
                        }
                        return true;
                    };
                    std::string line;
                    while (std::getline(input, line)) {
                        while (!line.empty() &&
                               (line.back() == '\r' || line.back() == ' ')) {
                            line.pop_back();
                        }
                        if (line.empty() || line.front() == '#') {
                            continue;
                        }
                        const auto tab = line.find('\t');
                        if (tab == std::string::npos) {
                            ++badLines;
                            continue;
                        }
                        const std::string_view from(line.data(), tab);
                        const std::string_view to(line.data() + tab + 1,
                                                  line.size() - tab - 1);
                        if (isLetters(from) && isLetters(to)) {
                            ++entries;
                        } else {
                            ++badLines;
                        }
                    }
                    if (input.bad()) {
                        unreadable = true;
                    }
                }
            }
        }
        if (unreadable) {
            rows.push_back(
                {label, Status::Warn, "敲错条数", "0（敲错表读不了）"});
            rows.push_back(
                {label, Status::Warn, "敲错坏行", "未统计（敲错表读不了）"});
            return;
        }
        rows.push_back(
            {label, Status::Ok, "敲错条数", std::to_string(entries)});
        rows.push_back({label, badLines == 0 ? Status::Ok : Status::Warn,
                        "敲错坏行", std::to_string(badLines)});
    };

    if (weightsUnreadable) {
        rows.push_back({label, Status::Warn, "正向条数", "0（学习表读不了）"});
        rows.push_back({label, Status::Warn, "抑制条数", "0（学习表读不了）"});
        rows.push_back(
            {label, Status::Warn, "坏行", "未统计（学习表读不了）"});
        appendTypoRows();
        return;
    }

    bool opened = false;
    std::size_t entries = 0;
    std::size_t suppressions = 0;
    std::size_t bad = 0;
    std::string loadedFrom;
    if (learningDir) {
        LearnConfig config;
        config.enabled = true;
        config.dir = root;
        GlobalLearner learner(config);
        if (learner.enabled()) {
            opened = true;
            entries = learner.listEntries().size();
            suppressions = learner.listSuppressions().size();
            bad = learner.badLineCount();
            loadedFrom = learner.loadSource();
        }
    }
    if (opened) {
        rows.push_back({label, Status::Ok, "正向条数", std::to_string(entries)});
        rows.push_back(
            {label, Status::Ok, "抑制条数", std::to_string(suppressions)});
        rows.push_back({label, bad == 0 ? Status::Ok : Status::Warn, "坏行",
                        std::to_string(bad)});
        // 主文件整份不可用、数据来自 weights.tsv.bak：要多说一句，
        // 否则用户看到的条数是旧备份的，主文件坏了却毫不知情。
        if (loadedFrom == "bak") {
            rows.push_back({label, Status::Warn, "weights.tsv 回退",
                            "主文件读不出来，当前用的是 weights.tsv.bak（" +
                                std::to_string(entries) + " 条正向 / " +
                                std::to_string(suppressions) + " 条抑制）"});
        }
    } else {
        rows.push_back({label, Status::Warn, "正向条数",
                        learningDir ? "0（学习表读不了）" : "0（没有 learning 目录）"});
        rows.push_back({label, Status::Warn, "抑制条数",
                        learningDir ? "0（学习表读不了）" : "0（没有 learning 目录）"});
        rows.push_back({label, Status::Ok, "坏行", "0"});
    }
    appendTypoRows();
}

inline void checkDictionaries(std::vector<Row> &rows) {
    const std::string label = "词典";
    const auto dictPaths = platform::systemDictionaryPaths();
    for (const auto &path : dictPaths) {
        std::error_code ec;
        const bool present = std::filesystem::is_regular_file(path, ec) && !ec;
        rows.push_back({label, present ? Status::Ok : Status::Warn, "词库 " + path,
                        present ? "存在" : "缺失"});
    }
    const std::string dict = firstExisting(dictPaths);
    rows.push_back({label, dict.empty() ? Status::Fail : Status::Ok, "首个词库",
                    dict.empty() ? "一个都没有" : dict});

    const auto modelPaths = platform::systemModelPaths();
    for (const auto &path : modelPaths) {
        std::error_code ec;
        const bool present = std::filesystem::is_regular_file(path, ec) && !ec;
        rows.push_back({label, present ? Status::Ok : Status::Warn, "模型 " + path,
                        present ? "存在" : "缺失"});
    }
    const std::string model = firstExisting(modelPaths);
    rows.push_back({label, model.empty() ? Status::Fail : Status::Ok, "首个模型",
                    model.empty() ? "一个都没有" : model});
}

inline void checkEngine(const std::string &root, std::vector<Row> &rows) {
    const std::string label = "引擎";
    PinyinCore core(root);
    const bool loaded = core.ime() != nullptr;
    rows.push_back({label, loaded ? Status::Ok : Status::Fail, "ime",
                    loaded ? "已加载" : "空（词库或模型缺失）"});
    const std::size_t wordKeys = core.wordIndex().size();
    rows.push_back({label, wordKeys > 0 ? Status::Ok : Status::Warn,
                    "wordIndex 键数", std::to_string(wordKeys)});
    const std::size_t charForms = core.charPinyin().size();
    rows.push_back({label, charForms > 0 ? Status::Ok : Status::Warn,
                    "charPinyin 条目数", std::to_string(charForms)});
}

inline void checkConfig(std::vector<Row> &rows,
                        const std::string &configRootOverride = {}) {
    const std::string label = "配置";
    const std::string configRoot =
        configRootOverride.empty() ? platform::configDir()
                                   : configRootOverride;
    if (configRoot.empty()) {
        rows.push_back({label, Status::Warn, "huixin.conf",
                        "（拿不到配置目录）"});
        return;
    }
    // fcitx5 的 addon 配置在 <XDG_CONFIG_HOME>/fcitx5/conf/<addon>.conf，
    // 而 configDir() 给的是 <XDG_CONFIG_HOME>/huixin，得往上一级再拼。
    const std::filesystem::path path = std::filesystem::path(configRoot)
                                           .parent_path() / "fcitx5" / "conf" /
                                       "huixin.conf";
    Row row{label, Status::Ok, "huixin.conf", {}};
    describeFile(path, row.value, row.status);
    rows.push_back(std::move(row));
}

/// 按节顺序输出。人类可读模式对齐列并在节之间空一行，--tsv 不补空格。
inline void writeRows(const std::vector<Row> &rows, bool tsv,
                      std::ostream &out) {
    if (tsv) {
        for (const auto &row : rows) {
            out << statusName(row.status) << '\t' << row.section << '/'
                << row.item << '\t' << row.value << '\n';
        }
        return;
    }
    std::size_t itemWidth = detail::displayWidth("项目");
    for (const auto &row : rows) {
        itemWidth = std::max(itemWidth,
                             detail::displayWidth(row.section + "/" + row.item));
    }
    detail::padRight(out, "状态", 6);
    detail::padRight(out, "项目", itemWidth + 2);
    out << "值\n";
    std::string previous;
    for (const auto &row : rows) {
        if (!previous.empty() && row.section != previous) {
            out << '\n';
        }
        previous = row.section;
        detail::padRight(out, statusName(row.status), 6);
        detail::padRight(out, row.section + "/" + row.item, itemWidth + 2);
        out << row.value << '\n';
    }
}

namespace detail {

/// 学习表的完整路径，与 checkLearning 的拼法一致。
inline std::string learningPath(const std::string &root, const char *name) {
    return (std::filesystem::path(root.empty() ? "." : root) / "learning" /
            name)
        .string();
}

/// 数据根当前是不是一个存在的非目录；建议里据此决定「先挪走」还是直接建。
inline bool rootIsFile(const std::string &root) {
    std::error_code ec;
    return !root.empty() && std::filesystem::exists(root, ec) && !ec &&
           !std::filesystem::is_directory(root, ec);
}

/// 把一条 warn/fail 翻成一句可执行的做法。只读；命令只打印，不执行。
inline std::string adviceFor(const Row &row, const std::string &root) {
    const std::string learning = learningPath(root, "");
    if (row.section == "根") {
        if (row.item == "数据根") {
            return "拿不到用户目录：在 shell 里设 HOME 或 XDG_DATA_HOME 后重跑，"
                   "或用 --dir <路径> 指定数据根";
        }
        if (row.item == "存在" || row.item == "是目录") {
            if (rootIsFile(root)) {
                return "先把这个文件挪走：mv " + root + " " + root +
                       ".bak，再 mkdir -p " + root +
                       "；或改用 --dir 指向一个目录";
            }
            return "建这个目录：mkdir -p " + root +
                   "；不想用它就改用 --dir 指向已有目录";
        }
        if (row.item == "可写") {
            if (rootIsFile(root)) {
                return "根不是目录，可写与否没有意义：按 建议/根/是目录 那条"
                       "先处理，或改用 --dir 指向一个可写目录";
            }
            std::error_code ec;
            if (!std::filesystem::exists(root, ec)) {
                return "根还不存在，可写与否暂时没意义：按 建议/根/存在 那条"
                       "建好目录后再跑本工具，权限不对时再 chown";
            }
            return "两种可能：目录属主不是当前用户，或所在分区是只读挂载。"
                   "先看 ls -ld " + root + "；属主不对就 sudo chown $(id -u):$(id -g) " +
                   root + "，只读挂载则换 --dir 到可写目录";
        }
    }
    if (row.section == "学习" && root.empty()) {
        return "数据根没拿到（见 建议/根/数据根），先设好 HOME 或 XDG_DATA_HOME，"
               "或用 --dir 指定数据根，再重跑本工具看这一项";
    }
    if (row.section == "学习") {
        // 根本身不是目录时，学习表的路径全都不可能正常，别让用户去改
        // <根>/learning 下面不存在的东西；先把根的问题指出来。
        if (rootIsFile(root)) {
            return "数据根不是目录（见 建议/根/是目录），先按那条把根处理好，"
                   "再重跑本工具看这一项";
        }
        const bool missing = row.value.find("缺失") != std::string::npos;
        if (row.item == "weights.tsv" || row.item == "undo.tsv") {
            const std::string path = learning + row.item;
            std::error_code fileEc;
            const auto target = std::filesystem::status(path, fileEc);
            const bool statOk = !fileEc;
            if (statOk && std::filesystem::is_directory(target)) {
                return "这里应该是一个文件，不是目录：给这个目录改名后重跑本工具："
                       "mv " + path + " " + path +
                       ".dir；学习数据会在下次打字时重新出现";
            }
            std::error_code linkEc;
            const auto link = std::filesystem::symlink_status(path, linkEc);
            const bool brokenLink =
                !linkEc && std::filesystem::is_symlink(link) &&
                !std::filesystem::exists(target);
            const bool notRegular =
                (statOk && std::filesystem::exists(target) &&
                 !std::filesystem::is_regular_file(target)) ||
                brokenLink;
            if (notRegular) {
                return "这个路径不是普通文件：先 ls -l " + path +
                       " 看类型（断开的符号链接、fifo 之类），再把它换成真正的"
                       "文件路径，然后重跑本工具";
            }
            if (missing) {
                return "还没学过词，不是故障：正常打字选几次词后再跑本工具，"
                       "这两个文件会自己出现";
            }
            if (row.value.find("读不了") != std::string::npos ||
                ::access(path.c_str(), R_OK) != 0) {
                return "这是权限问题，文件本身没坏：先 ls -l " + path +
                       " 看属主和读位，读位缺就 chmod u+r " + path +
                       "；属主不是你自己的话用 sudo chown $(id -u):$(id -g) " +
                       path +
                       "。不要移动这个文件也别重建它：移动等于清零已学会的权重，"
                       "修好权限后原样就能读";
            }
            return "这是格式问题，不是权限：先备份 cp " + path + " " + path +
                   ".bak，再重建：删掉备份里列数不对的行后存回原位，或换成新文件"
                   "让学习数据重新生成；坏行详情见 建议/学习/坏行";
        }
        if (row.item == "weights.tsv 回退") {
            return "主文件 weights.tsv 现在读不出合法行，本次用的是上一代备份"
                   "weights.tsv.bak。先别删这两份文件：把 " + learning +
                   "weights.tsv 复制出来看一眼，确认坏在哪，再把 " + learning +
                   "weights.tsv.bak 覆盖回去；留着不管的话下次写盘会重新落一份主文件";
        }
        if (row.item == "敲错条数" || row.item == "敲错坏行") {
            const std::string path = learning + "typos.tsv";
            if (row.value.find("读不了") != std::string::npos ||
                ::access(path.c_str(), R_OK) != 0) {
                return "这是权限问题，敲错表本身没坏：先 ls -l " + path +
                       " 看属主和读位，读位缺就 chmod u+r " + path +
                       "；属主不是你自己的话用 sudo chown $(id -u):$(id -g) " +
                       path + "。修好权限后重跑本工具";
            }
            return "敲错表有坏行被跳过：先备份 cp " + path + " " + path +
                   ".bak，再用 huixin-typos list 看坏行数、用 huixin-typos add "
                   "<from> <to> 重加正确条目；不改也能继续用";
        }
        if (row.item == "ngram.tsv" || row.item == "typos.tsv") {
            return "可选文件，不用管：随包的那份在 /usr/share/huixin；"
                   "要用自己的版本才复制到 " + learning +
                   "，不建也能正常输入";
        }
        if (row.item == "坏行") {
            return "坏行已被跳过，不影响使用。备份后手工删掉列数不对的行：cp " +
                   learning + "weights.tsv " + learning +
                   "weights.tsv.bak，再编辑去掉坏行；不改也能继续用";
        }
        return "学习表没读出来：先正常打字选几次词，学习目录会自己建出来；"
               "之后仍为 0 再看 " + learning + " 的权限";
    }
    if (row.section == "词典") {
        if (row.item == "首个词库") {
            return "一个词库都没有：装 libime 拼音数据包后重跑本工具，"
                   "例如 sudo apt install libime-data";
        }
        if (row.item == "首个模型") {
            return "一个语言模型都没有：装 libime 的语言模型包后重跑本工具，"
                   "例如 sudo apt install libime-data-language-model";
        }
        if (row.item.rfind("词库 ", 0) == 0) {
            return "这一路径没有词库，不用单独处理：libime 会试下一个路径；"
                   "全部缺失时才需要 sudo apt install libime-data";
        }
        if (row.item.rfind("模型 ", 0) == 0) {
            return "这一路径没有模型，不用单独处理：libime 会试下一个路径；"
                   "全部缺失时才需要 sudo apt install libime-data-language-model";
        }
        return "词典数据不完整：装 libime 的数据包后重跑本工具";
    }
    if (row.section == "引擎") {
        if (row.item == "ime") {
            return "引擎没加载，通常是词库或模型缺失：先解决上面词典节的 fail，"
                   "装 libime 拼音数据包后重跑本工具";
        }
        return "这条数据为空，通常也是 libime 数据包缺失：装好后重跑本工具；"
               "仍有问题看上面词典节的 fail";
    }
    if (row.section == "配置") {
        if (row.value.find("拿不到配置目录") != std::string::npos) {
            return "拿不到配置目录：在 shell 里设 HOME 或 XDG_CONFIG_HOME 后重跑";
        }
        if (row.value.find("缺失") != std::string::npos) {
            return "还没启用过会心输入法：在 fcitx5 的输入法列表里加上会心并启用，"
                   "这份配置会自己生成；之后重跑本工具确认";
        }
        return "配置文件读不了：看它的权限后重跑；需要重来就备份后删掉，"
               "在 fcitx5 里重新启用会心输入法会自动生成";
    }
    if (row.section == "崩溃") {
        const std::string rootLabel = root.empty() ? std::string("<根>") : root;
        const std::filesystem::path learningDir =
            std::filesystem::path(root.empty() ? "." : root) / "learning";
        const std::string common =
            "把日志连同 huixin-doctor --version 与 fcitx5 --version 的输出贴到 "
            "issue；怀疑数据损坏就先跑 huixin-doctor --dir " +
            rootLabel + "；仍崩就把 " + learningDir.string() +
            " 改名后重试，看是否与学习数据有关";
        if (row.item == "命中帧") {
            return "先看命中帧里涉及的库/符号（huixin / fcitx5 / libime），判断"
                   "是哪个组件崩的；" +
                   common;
        }
        if (row.item == "崩溃行数" || row.item == "信号") {
            return "日志里出现了崩溃证据，先看命中帧里涉及的库/符号；" + common;
        }
        if (row.item == "首次时间" || row.item == "末次时间") {
            return "按崩溃时间回看那一刻前后的日志；" + common;
        }
        return "先看命中帧里涉及的库/符号；" + common;
    }
    return "按上面这一项的提示处理后再跑一次本工具";
}

/// 把事实行里的 warn/fail 逐条翻成建议；没有可建议的项时给一行「无」。
/// 建议的状态沿用原行，item 是原项的「节/项」。
inline std::vector<Row> buildAdvice(const std::vector<Row> &rows,
                                    const std::string &root) {
    std::vector<Row> advice;
    for (const auto &row : rows) {
        if (row.status == Status::Ok) {
            continue;
        }
        advice.push_back({"建议", row.status, row.section + "/" + row.item,
                          adviceFor(row, root)});
    }
    if (advice.empty()) {
        advice.push_back({"建议", Status::Ok, "无", "没有发现需要处理的项"});
    }
    return advice;
}

} // namespace detail

/// 一份诊断快照：事实行、建议行与统计。供设置中心修复页复用。
struct Diagnosis {
    std::vector<Row> rows;
    std::vector<Row> advice;
    std::size_t ok = 0;
    std::size_t warn = 0;
    std::size_t fail = 0;
    Status overall = Status::Ok;
};

inline Diagnosis diagnose(const std::string &root,
                          const std::string &configRoot = {}) {
    Diagnosis result;
    checkRoot(root, result.rows);
    checkLearning(root, result.rows);
    checkDictionaries(result.rows);
    checkEngine(root, result.rows);
    checkConfig(result.rows, configRoot);
    for (const auto &row : result.rows) {
        switch (row.status) {
            case Status::Ok:
                ++result.ok;
                break;
            case Status::Warn:
                ++result.warn;
                break;
            case Status::Fail:
                ++result.fail;
                break;
        }
    }
    result.advice = detail::buildAdvice(result.rows, root);
    result.overall = result.fail > 0   ? Status::Fail
                     : result.warn > 0 ? Status::Warn
                                       : Status::Ok;
    return result;
}

/// 诊断建议里需要 apt/sudo 的项，原样转成修复页的手动提示。
inline std::vector<repair::ManualHint> dependencyHints(
    const std::vector<Row> &advice) {
    std::vector<std::pair<std::string, std::string>> pairs;
    for (const auto &row : advice) {
        if (row.status != Status::Ok) {
            pairs.emplace_back(row.item, row.value);
        }
    }
    return repair::dependencyHints(pairs);
}

inline int run(const std::vector<std::string> &args, std::ostream &out,
               std::ostream &err) {
    Options options;
    std::string error;
    switch (parseArgs(args, options, error)) {
        case ParseStatus::Help:
            out << helpText();
            return 0;
        case ParseStatus::Error:
            err << "huixin-doctor: " << error << '\n' << helpText();
            return 2;
        case ParseStatus::Ok:
            break;
    }

    const std::string root = options.dir.empty() ? platform::dataDir()
                                                 : options.dir;
    // 诊断结果要能直接贴给人看，core 的启动日志只留告警。
    huixin::platform::setLogLevel(huixin::platform::LogLevel::Error);
    if (options.fix) {
        repair::Environment env = repair::defaultEnvironment();
        if (!options.dir.empty()) {
            env.dataRoot = options.dir;
        }
        const std::string configRoot =
            env.configBase.empty() ? std::string()
                                   : env.configBase + "/huixin";
        const Diagnosis pre = diagnose(root, configRoot);
        const std::vector<repair::ManualHint> hints =
            dependencyHints(pre.advice);
        const repair::Report report = repair::runFix(env, hints);
        if (options.json) {
            repair::writeJson(report, out);
        } else {
            repair::writeText(report, out);
        }
        if (report.failedCount() > 0) {
            return 4;
        }
        return report.manualCount() > 0 ? 3 : 0;
    }
    std::vector<Row> rows;
    checkRoot(root, rows);
    checkLearning(root, rows);
    checkDictionaries(rows);
    checkEngine(root, rows);
    checkConfig(rows);

    if (!options.crashLog.empty()) {
        const std::string &logPath = options.crashLog;
        const auto readFail = [&](const std::string &reason) {
            err << "huixin-doctor: 崩溃日志读不了: " << logPath;
            if (!reason.empty()) {
                err << ": " << reason;
            }
            err << '\n';
            return 1;
        };
        std::error_code statusEc;
        const auto logStatus = std::filesystem::status(logPath, statusEc);
        if (statusEc) {
            return readFail(statusEc == std::errc::no_such_file_or_directory
                                ? "不存在"
                                : statusEc.message());
        }
        if (!std::filesystem::exists(logStatus)) {
            return readFail("不存在");
        }
        if (!std::filesystem::is_regular_file(logStatus)) {
            return readFail("不是普通文件");
        }
        std::ifstream input(logPath, std::ios::binary);
        if (!input) {
            return readFail("打不开");
        }
        const std::string content(
            (std::istreambuf_iterator<char>(input)),
            std::istreambuf_iterator<char>());
        if (input.bad()) {
            return readFail("读到一半出错");
        }
        const auto stats = detail::analyzeCrashLog(content);
        const std::string label = "崩溃";
        rows.push_back({label, Status::Ok, "日志",
                        logPath + " 存在 " + std::to_string(content.size()) +
                            " 字节"});
        const Status crashStatus =
            stats.crashLines == 0 ? Status::Ok : Status::Fail;
        rows.push_back({label, crashStatus, "崩溃行数",
                        std::to_string(stats.crashLines)});
        rows.push_back({label, crashStatus, "信号", stats.signals});
        rows.push_back({label, crashStatus, "首次时间", stats.firstTime});
        rows.push_back({label, crashStatus, "末次时间", stats.lastTime});
        const Status frameStatus = stats.hasFrames
                                       ? Status::Fail
                                       : (stats.crashLines == 0 ? Status::Ok
                                                                : Status::Warn);
        rows.push_back({label, frameStatus, "命中帧", stats.frames});
    }

    // 建议行与结论行一样不计入统计：先数完事实行，再追加建议节。
    std::size_t okCount = 0;
    std::size_t warnCount = 0;
    std::size_t failCount = 0;
    for (const auto &row : rows) {
        switch (row.status) {
            case Status::Ok:
                ++okCount;
                break;
            case Status::Warn:
                ++warnCount;
                break;
            case Status::Fail:
                ++failCount;
                break;
        }
    }
    std::vector<Row> advice = detail::buildAdvice(rows, root);
    rows.insert(rows.end(), advice.begin(), advice.end());
    // 结论行不计入自己的统计，否则数字自相矛盾。
    const Status overall = failCount > 0   ? Status::Fail
                           : warnCount > 0 ? Status::Warn
                                           : Status::Ok;
    rows.push_back({"结论", overall, "总览",
                    "ok=" + std::to_string(okCount) +
                        " warn=" + std::to_string(warnCount) +
                        " fail=" + std::to_string(failCount)});
    if (options.json) {
        detail::writeJson(rows, okCount, warnCount, failCount, overall, out);
    } else if (options.quiet) {
        // --quiet 只丢事实行里的 ok；建议与结论节整节保留。
        std::vector<Row> shown;
        shown.reserve(rows.size());
        for (const auto &row : rows) {
            if (row.status == Status::Ok && row.section != "建议" &&
                row.section != "结论") {
                continue;
            }
            shown.push_back(row);
        }
        writeRows(shown, options.tsv, out);
    } else {
        writeRows(rows, options.tsv, out);
    }
    if (failCount > 0) {
        return 4;
    }
    return warnCount > 0 ? 3 : 0;
}

/// 在临时目录里跑内置自检；全过退 0，有失败退 1。
int selftest();

} // namespace huixin::doctor
