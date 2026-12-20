// huixin-learn-report 的共用部分：参数、数据文件状态、筛选与两种输出格式。
// 头文件即实现：工具入口与探针都编进来，格式只有一个来源，探针断言的就是
// 线上输出。条目一律来自 GlobalLearner 的列表接口，这里不碰权重文件内容。
#pragma once

#include "core/global_learner.h"
#include "core/platform.h"

#include <cmath>
#include <cstdio>
#include <cstddef>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <ostream>
#include <string>
#include <string_view>
#include <system_error>
#include <unistd.h>
#include <utility>
#include <vector>

namespace huixin::learn_report {

struct Options {
    /// 数据根；空表示用运行时的数据目录。
    std::string dir;
    /// 最多列几条；0 表示不限。
    std::size_t limit = 20;
    /// 只留该键串；空表示不过滤。
    std::string pattern;
    /// 只留该来源；空表示不过滤。
    std::string source;
    /// 只留 last 不早于该日期的条目（YYYY-MM-DD）；空表示不过滤。
    std::string since;
    /// 列抑制表而不是正向表。
    bool suppressed = false;
    /// 改列用户敲错表，只读 <root>/learning/typos.tsv。
    bool typos = false;
    /// 作用域：global（默认，行为与旧版一致）、app、all。
    std::string scope = "global";
    /// 只留该应用的条目；空表示不过滤。
    std::string app;
    /// 文本只输出汇总行 total=<n>；JSON / TSV / HTML 不变。
    bool quiet = false;
    /// 无表头的制表符输出。
    bool tsv = false;
    /// 单文件 HTML 报告的输出路径；空表示不出 HTML。
    std::string html;
    /// JSON 输出；两节都按 pattern / limit 过滤。
    bool json = false;
};

enum class ParseStatus { Ok, Help, Error };

/// 列宽：pattern 22、target 16，够放常见拼音串与 4 字词。
inline constexpr std::size_t kKeysWidth = 22;
inline constexpr std::size_t kTargetWidth = 16;

namespace detail {

/// pattern 可能带音节分隔符，过滤时按 core 的归一化口径比。
inline std::string normalizePattern(std::string_view pattern) {
    std::string out;
    out.reserve(pattern.size());
    for (const char ch : pattern) {
        if (ch != '\'') {
            out.push_back(ch);
        }
    }
    return out;
}

inline bool parseLimit(const std::string &text, std::size_t &value) {
    if (text.empty()) {
        return false;
    }
    for (const char ch : text) {
        if (ch < '0' || ch > '9') {
            return false;
        }
    }
    try {
        std::size_t used = 0;
        const auto parsed = std::stoull(text, &used);
        if (used != text.size()) {
            return false;
        }
        value = static_cast<std::size_t>(parsed);
        return true;
    } catch (...) {
        return false;
    }
}

/// 是否合法的 YYYY-MM-DD：第 5、8 位是 '-'，其余是数字，月 01–12、日 01–31。
inline bool isValidDate(std::string_view text) {
    if (text.size() != 10 || text[4] != '-' || text[7] != '-') {
        return false;
    }
    for (std::size_t i = 0; i < text.size(); ++i) {
        if (i == 4 || i == 7) {
            continue;
        }
        if (text[i] < '0' || text[i] > '9') {
            return false;
        }
    }
    const int month = (text[5] - '0') * 10 + (text[6] - '0');
    const int day = (text[8] - '0') * 10 + (text[9] - '0');
    return month >= 1 && month <= 12 && day >= 1 && day <= 31;
}

/// 终端显示宽度：ASCII 记 1，常见 CJK / 全角记 2，组合记号忽略。
/// 只求列对齐，不追求完整的 East Asian Width 表。
inline std::size_t displayWidth(std::string_view text) {
    std::size_t width = 0;
    for (std::size_t i = 0; i < text.size();) {
        const auto lead = static_cast<unsigned char>(text[i]);
        std::size_t length = 1;
        if ((lead & 0x80) == 0) {
            length = 1;
        } else if ((lead & 0xE0) == 0xC0) {
            length = 2;
        } else if ((lead & 0xF0) == 0xE0) {
            length = 3;
        } else if ((lead & 0xF8) == 0xF0) {
            length = 4;
        }
        if (length == 1 || i + length > text.size()) {
            width += 1;
        } else if (length == 2) {
            width += 1;
        } else if (length == 3) {
            // U+1100 起、U+2E80–U+A4CF 的常见区块按双宽算。
            const unsigned int code =
                ((lead & 0x0F) << 12) |
                ((static_cast<unsigned char>(text[i + 1]) & 0x3F) << 6) |
                (static_cast<unsigned char>(text[i + 2]) & 0x3F);
            const bool wide = code >= 0x1100 &&
                              (code <= 0x115F || code == 0x2329 ||
                               code == 0x232A ||
                               (code >= 0x2E80 && code <= 0xA4CF) ||
                               (code >= 0xAC00 && code <= 0xD7A3) ||
                               (code >= 0xF900 && code <= 0xFAFF) ||
                               (code >= 0xFE30 && code <= 0xFE4F) ||
                               (code >= 0xFF00 && code <= 0xFF60) ||
                               (code >= 0xFFE0 && code <= 0xFFE6));
            width += wide ? 2 : 1;
        } else {
            width += 2;
        }
        i += length;
    }
    return width;
}

/// 右对齐定宽列；内容超宽时不截断，原样接上。
inline void putRight(std::ostream &out, const std::string &text,
                     std::size_t width) {
    const std::size_t shown = displayWidth(text);
    if (shown < width) {
        out << std::string(width - shown, ' ');
    }
    out << text;
}

inline void putLeft(std::ostream &out, const std::string &text,
                    std::size_t width) {
    out << text;
    const std::size_t shown = displayWidth(text);
    if (shown < width) {
        out << std::string(width - shown, ' ');
    }
}

/// 权重的文本写法。人类可读表取 3 位；TSV 与盘上一致取 4 位。
inline std::string formatW(double w, int precision = 3) {
    char buffer[32];
    std::snprintf(buffer, sizeof(buffer), "%.*f", precision, w);
    return buffer;
}

/// HTML 文本转义：& < > " ' 全转实体。
inline std::string escapeHtml(std::string_view text) {
    std::string out;
    out.reserve(text.size());
    for (const char ch : text) {
        switch (ch) {
        case '&':
            out += "&amp;";
            break;
        case '<':
            out += "&lt;";
            break;
        case '>':
            out += "&gt;";
            break;
        case '"':
            out += "&quot;";
            break;
        case '\'':
            out += "&#39;";
            break;
        default:
            out.push_back(ch);
            break;
        }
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

} // namespace detail

inline std::string helpText() {
    return "用法: huixin-learn-report [选项] [键串]\n"
           "  只读列出学习权重或敲错表，不改盘、不建目录。\n"
           "  --dir <路径>      数据根；缺省用运行时的数据目录\n"
           "  --data-dir <路径>  与 --dir 同义，--dir 优先\n"
           "  --limit <N>       最多列几条，默认 20，0 表示不限\n"
           "  --pattern <键串>  只看该键串；也可直接给一个位置参数\n"
           "  --source <名字>   只看该来源\n"
           "  --since <YYYY-MM-DD>  只看 last 不早于该日的条目\n"
           "  --suppressed      改列抑制条目\n"
           "  --typos           改列用户敲错表（与筛选/HTML 选项不能同用）\n"
           "  --quiet           文本只输出汇总行 total=<n>\n"
           "  --tsv             制表符输出，列序\n"
           "                    pattern target w nEff sessions source first last\n"
           "  --json            JSON 输出（与 --tsv / --html 不能同用）\n"
           "  --html <文件>     写单文件 HTML 报告（与 --tsv 不能同用）\n"
           "  --html=<文件>     同上，等号写法\n"
           "  -h, --help        打这份帮助\n"
           "  --version         打版本号（配合 --json 输出单行 JSON {\"version\":\"…\"}）\n"
           "  --selftest        在临时目录里跑内置自检\n"
           "  输出开关分两组：--json 一组，--tsv / --html 一组，两组不能同用。\n"
           "退出码: 0 正常，2 用法错误，3 数据根读不了或写不了报告文件\n";
}

/// 逐项解析。多余位置参数、缺值、未知选项都算错误，原因写 error。
inline ParseStatus parseArgs(const std::vector<std::string> &args,
                             Options &options, std::string &error) {
    error.clear();
    bool sawPattern = false;
    bool sawDir = false;
    bool sawScope = false;
    std::string positional;
    for (std::size_t i = 0; i < args.size(); ++i) {
        const std::string &arg = args[i];
        const auto valueOf = [&](std::string_view name) -> std::string {
            if (i + 1 >= args.size()) {
                error = std::string(name) + " 缺值";
                return {};
            }
            return args[++i];
        };
        if (arg == "-h" || arg == "--help") {
            return ParseStatus::Help;
        }
        if (arg == "--dir") {
            sawDir = true;
            options.dir = valueOf("--dir");
            if (error.empty() && options.dir.empty()) {
                error = "--dir 不能为空";
            }
            if (!error.empty()) {
                return ParseStatus::Error;
            }
        } else if (arg.rfind("--dir=", 0) == 0) {
            sawDir = true;
            options.dir = arg.substr(6);
            if (options.dir.empty()) {
                error = "--dir 不能为空";
                return ParseStatus::Error;
            }
        } else if (arg == "--data-dir") {
            const std::string value = valueOf("--data-dir");
            if (error.empty() && value.empty()) {
                error = "--data-dir 不能为空";
            }
            if (!error.empty()) {
                return ParseStatus::Error;
            }
            if (!sawDir) {
                options.dir = value;
            }
        } else if (arg.rfind("--data-dir=", 0) == 0) {
            const std::string value = arg.substr(11);
            if (value.empty()) {
                error = "--data-dir 不能为空";
                return ParseStatus::Error;
            }
            if (!sawDir) {
                options.dir = value;
            }
        } else if (arg == "--limit") {
            const std::string text = valueOf("--limit");
            if (!error.empty()) {
                return ParseStatus::Error;
            }
            if (!detail::parseLimit(text, options.limit)) {
                error = "--limit 要一个非负整数: " + text;
                return ParseStatus::Error;
            }
        } else if (arg.rfind("--limit=", 0) == 0) {
            const std::string text = arg.substr(8);
            if (!detail::parseLimit(text, options.limit)) {
                error = "--limit 要一个非负整数: " + text;
                return ParseStatus::Error;
            }
        } else if (arg == "--pattern") {
            positional = valueOf("--pattern");
            if (!error.empty()) {
                return ParseStatus::Error;
            }
            sawPattern = true;
        } else if (arg.rfind("--pattern=", 0) == 0) {
            positional = arg.substr(10);
            sawPattern = true;
        } else if (arg == "--source") {
            options.source = valueOf("--source");
            if (error.empty() && options.source.empty()) {
                error = "--source 不能为空";
            }
            if (!error.empty()) {
                return ParseStatus::Error;
            }
        } else if (arg.rfind("--source=", 0) == 0) {
            options.source = arg.substr(9);
            if (options.source.empty()) {
                error = "--source 不能为空";
                return ParseStatus::Error;
            }
        } else if (arg == "--since") {
            options.since = valueOf("--since");
            if (error.empty() && options.since.empty()) {
                error = "--since 不能为空";
            } else if (error.empty() && !detail::isValidDate(options.since)) {
                error = "--since 要 YYYY-MM-DD 日期: " + options.since;
            }
            if (!error.empty()) {
                return ParseStatus::Error;
            }
        } else if (arg.rfind("--since=", 0) == 0) {
            options.since = arg.substr(8);
            if (options.since.empty()) {
                error = "--since 不能为空";
                return ParseStatus::Error;
            }
            if (!detail::isValidDate(options.since)) {
                error = "--since 要 YYYY-MM-DD 日期: " + options.since;
                return ParseStatus::Error;
            }
        } else if (arg == "--suppressed") {
            options.suppressed = true;
        } else if (arg == "--typos") {
            options.typos = true;
        } else if (arg == "--scope") {
            sawScope = true;
            const std::string value = valueOf("--scope");
            if (!error.empty()) {
                return ParseStatus::Error;
            }
            if (value != "global" && value != "app" && value != "all") {
                error = "--scope 只能是 global|app|all: " + value;
                return ParseStatus::Error;
            }
            options.scope = value;
        } else if (arg.rfind("--scope=", 0) == 0) {
            sawScope = true;
            const std::string value = arg.substr(8);
            if (value != "global" && value != "app" && value != "all") {
                error = "--scope 只能是 global|app|all: " + value;
                return ParseStatus::Error;
            }
            options.scope = value;
        } else if (arg == "--app") {
            options.app = valueOf("--app");
            if (error.empty() && options.app.empty()) {
                error = "--app 不能为空";
            }
            if (!error.empty()) {
                return ParseStatus::Error;
            }
        } else if (arg.rfind("--app=", 0) == 0) {
            options.app = arg.substr(6);
            if (options.app.empty()) {
                error = "--app 不能为空";
                return ParseStatus::Error;
            }
        } else if (arg == "--quiet") {
            options.quiet = true;
        } else if (arg == "--tsv") {
            options.tsv = true;
        } else if (arg == "--json") {
            options.json = true;
        } else if (arg == "--html") {
            options.html = valueOf("--html");
            if (error.empty() && options.html.empty()) {
                error = "--html 不能为空";
            }
            if (!error.empty()) {
                return ParseStatus::Error;
            }
        } else if (arg.rfind("--html=", 0) == 0) {
            options.html = arg.substr(7);
            if (options.html.empty()) {
                error = "--html 不能为空";
                return ParseStatus::Error;
            }
        } else if (!arg.empty() && arg.front() == '-') {
            error = "不认识的选项: " + arg;
            return ParseStatus::Error;
        } else if (sawPattern) {
            error = "多余的参数: " + arg;
            return ParseStatus::Error;
        } else {
            positional = arg;
            sawPattern = true;
        }
    }
    options.pattern = positional;
    if (options.typos) {
        std::string conflict;
        if (options.suppressed) {
            conflict = "--suppressed";
        } else if (sawPattern) {
            conflict = "--pattern";
        } else if (!options.source.empty()) {
            conflict = "--source";
        } else if (!options.since.empty()) {
            conflict = "--since";
        } else if (sawScope) {
            conflict = "--scope";
        } else if (!options.app.empty()) {
            conflict = "--app";
        } else if (!options.html.empty()) {
            conflict = "--html";
        }
        if (!conflict.empty()) {
            error = "--typos 不能与 " + conflict + " 同用";
            return ParseStatus::Error;
        }
    }
    if (options.tsv && !options.html.empty()) {
        error = "--tsv 与 --html 不能同时使用";
        return ParseStatus::Error;
    }
    if (options.json && options.tsv) {
        error = "--json 与 --tsv 不能同时使用";
        return ParseStatus::Error;
    }
    if (options.json && !options.html.empty()) {
        error = "--json 与 --html 不能同时使用";
        return ParseStatus::Error;
    }
    return ParseStatus::Ok;
}

/// 数据根；给了 --dir 就用它，否则取运行时的数据目录。
inline std::string resolveDataRoot(const Options &options) {
    if (!options.dir.empty()) {
        return options.dir;
    }
    return platform::dataDir();
}

/// 权重文件的情况，只看文件系统，不读内容、不建目录。
struct DataStatus {
    enum class Kind {
        /// 文件存在且是普通文件，可以读。
        Ready,
        /// 文件不存在；调用方打「没有学习数据」并返回 0。
        Missing,
        /// 数据根或权重文件读不了（权限、不是目录等），退出码 3。
        Unreadable,
    };
    Kind kind = Kind::Missing;
    /// 权重文件路径，报错文案用。
    std::string path;
    /// Unreadable 时的原因。
    std::string reason;
};

inline DataStatus inspect(const std::string &dataRoot) {
    DataStatus status;
    if (dataRoot.empty()) {
        status.kind = DataStatus::Kind::Unreadable;
        status.reason = "找不到数据目录，给 --dir";
        return status;
    }
    const std::filesystem::path root(dataRoot);
    status.path = (root / "learning" / "weights.tsv").string();
    std::error_code ec;
    const auto rootStatus = std::filesystem::status(root, ec);
    if (ec) {
        if (ec == std::errc::no_such_file_or_directory) {
            status.kind = DataStatus::Kind::Missing;
            return status;
        }
        status.kind = DataStatus::Kind::Unreadable;
        status.reason = "读不了数据根 " + dataRoot + ": " + ec.message();
        return status;
    }
    if (!std::filesystem::is_directory(rootStatus)) {
        status.kind = DataStatus::Kind::Unreadable;
        status.reason = "数据根不是目录: " + dataRoot;
        return status;
    }
    const std::filesystem::path weights(status.path);
    const std::filesystem::path appWeights =
        root / "learning" / "app-weights.tsv";
    ec.clear();
    auto fileStatus = std::filesystem::status(weights, ec);
    if (ec == std::errc::no_such_file_or_directory) {
        // 只有应用层文件也算有学习数据；默认 global 照旧列出空表。
        ec.clear();
        fileStatus = std::filesystem::status(appWeights, ec);
    }
    if (ec) {
        if (ec == std::errc::no_such_file_or_directory) {
            status.kind = DataStatus::Kind::Missing;
            return status;
        }
        status.kind = DataStatus::Kind::Unreadable;
        status.reason = "读不了权重文件 " + status.path + ": " + ec.message();
        return status;
    }
    if (!std::filesystem::is_regular_file(fileStatus)) {
        status.kind = DataStatus::Kind::Missing;
        return status;
    }
    status.kind = DataStatus::Kind::Ready;
    return status;
}

/// 按 pattern 过滤、按 limit 截断，保持入参顺序（core 已按 w 降序）。
inline std::vector<LearnedRecord> select(const std::vector<LearnedRecord> &records,
                                         const Options &options) {
    const std::string wanted = detail::normalizePattern(options.pattern);
    std::vector<LearnedRecord> out;
    out.reserve(records.size());
    for (const auto &record : records) {
        if (!wanted.empty() && record.pattern != wanted) {
            continue;
        }
        const std::string rowScope =
            record.scope.empty() ? std::string("global") : record.scope;
        if (options.scope == "app" && rowScope != "app") {
            continue;
        }
        if (options.scope == "global" && rowScope != "global") {
            continue;
        }
        if (!options.app.empty() && record.app != options.app) {
            continue;
        }
        if (!options.source.empty() && record.source != options.source) {
            continue;
        }
        if (!options.since.empty() &&
            (record.last.size() < 10 ||
             record.last.compare(0, 10, options.since) < 0)) {
            continue;
        }
        if (options.limit != 0 && out.size() >= options.limit) {
            break;
        }
        out.push_back(record);
    }
    return out;
}

/// 用户敲错表的一条：from 是敲错的键串，to 是应改成的目标。
struct TypoEntry {
    std::string from;
    std::string to;
};

/// 敲错表只读视图。
struct TypoTable {
    enum class State { Ready, Missing, Unreadable };
    State state = State::Missing;
    /// <root>/learning/typos.tsv 路径。
    std::string path;
    /// 全部合格条目，保留盘上顺序与重复 from。
    std::vector<TypoEntry> entries;
    /// 坏行数。
    std::size_t bad = 0;
    /// Unreadable 时的原因。
    std::string reason;
};

namespace detail {

/// 只认 a–z，与引擎 parseTypoLine() 同口径。
inline bool isTypoLetters(std::string_view text) {
    if (text.empty()) {
        return false;
    }
    for (const char ch : text) {
        if (ch < 'a' || ch > 'z') {
            return false;
        }
    }
    return true;
}

enum class TypoLineKind { Skip, Bad, Entry };

/// 与引擎 parseTypoLine() 同口径：去行尾 \r 与空格，跳过空行与 # 注释，
/// 按第一个 \t 拆两列，两列都只收非空 a–z。
inline TypoLineKind parseTypoLine(std::string_view line, std::string &from,
                                  std::string &to) {
    while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) {
        line.remove_suffix(1);
    }
    if (line.empty() || line.front() == '#') {
        return TypoLineKind::Skip;
    }
    const auto tab = line.find('\t');
    if (tab == std::string_view::npos) {
        return TypoLineKind::Bad;
    }
    from = std::string(line.substr(0, tab));
    to = std::string(line.substr(tab + 1));
    return isTypoLetters(from) && isTypoLetters(to) ? TypoLineKind::Entry
                                                    : TypoLineKind::Bad;
}

} // namespace detail

/// 读 <dataRoot>/learning/typos.tsv；不存在当空表，不建目录、不写盘。
inline TypoTable readTypos(const std::string &dataRoot) {
    TypoTable table;
    if (dataRoot.empty()) {
        table.state = TypoTable::State::Unreadable;
        table.reason = "找不到数据目录，给 --dir";
        return table;
    }
    const std::filesystem::path root(dataRoot);
    const std::filesystem::path typosPath = root / "learning" / "typos.tsv";
    table.path = typosPath.string();
    std::error_code ec;
    const auto rootStatus = std::filesystem::status(root, ec);
    if (ec) {
        if (ec == std::errc::no_such_file_or_directory) {
            table.state = TypoTable::State::Missing;
            return table;
        }
        table.state = TypoTable::State::Unreadable;
        table.reason = "读不了数据根 " + dataRoot + ": " + ec.message();
        return table;
    }
    if (!std::filesystem::is_directory(rootStatus)) {
        table.state = TypoTable::State::Unreadable;
        table.reason = "数据根不是目录: " + dataRoot;
        return table;
    }
    ec.clear();
    const auto fileStatus = std::filesystem::status(typosPath, ec);
    if (ec) {
        if (ec == std::errc::no_such_file_or_directory) {
            table.state = TypoTable::State::Missing;
            return table;
        }
        table.state = TypoTable::State::Unreadable;
        table.reason = ec.message();
        return table;
    }
    if (!std::filesystem::exists(fileStatus)) {
        table.state = TypoTable::State::Missing;
        return table;
    }
    if (!std::filesystem::is_regular_file(fileStatus)) {
        table.state = TypoTable::State::Unreadable;
        table.reason = "不是普通文件";
        return table;
    }
    std::ifstream in(typosPath, std::ios::binary);
    if (!in) {
        table.state = TypoTable::State::Unreadable;
        table.reason = "打不开文件";
        return table;
    }
    std::string content((std::istreambuf_iterator<char>(in)),
                        std::istreambuf_iterator<char>());
    if (in.bad()) {
        table.state = TypoTable::State::Unreadable;
        table.reason = "读取失败";
        return table;
    }
    table.state = TypoTable::State::Ready;
    std::size_t start = 0;
    while (start < content.size()) {
        const std::size_t newline = content.find('\n', start);
        std::string_view line;
        if (newline == std::string::npos) {
            line = std::string_view(content).substr(start);
            start = content.size();
        } else {
            line = std::string_view(content).substr(start, newline - start);
            start = newline + 1;
        }
        std::string from;
        std::string to;
        const auto kind = detail::parseTypoLine(line, from, to);
        if (kind == detail::TypoLineKind::Entry) {
            table.entries.push_back({std::move(from), std::move(to)});
        } else if (kind == detail::TypoLineKind::Bad) {
            ++table.bad;
        }
    }
    return table;
}

/// --limit 只截断列出的条目，不影响总数。
inline std::size_t shownTypoCount(const TypoTable &table,
                                  const Options &options) {
    if (options.limit == 0 || options.limit >= table.entries.size()) {
        return table.entries.size();
    }
    return options.limit;
}

/// 敲错表默认文本：首行路径，表头 from / to，末行 total=<n> bad=<m>。
inline void writeTyposTable(std::ostream &out, const TypoTable &table,
                            const Options &options) {
    out << "敲错表: " << table.path << '\n';
    if (table.entries.empty()) {
        out << "无条目\n";
    } else {
        detail::putLeft(out, "from", kKeysWidth);
        out << "to\n";
        const std::size_t shown = shownTypoCount(table, options);
        for (std::size_t i = 0; i < shown; ++i) {
            detail::putLeft(out, table.entries[i].from, kKeysWidth);
            out << table.entries[i].to << '\n';
        }
    }
    out << "total=" << table.entries.size() << " bad=" << table.bad << '\n';
}

/// 敲错表 TSV：每行 from\tto，无表头、无末行。
inline void writeTyposTsv(std::ostream &out, const TypoTable &table,
                          const Options &options) {
    const std::size_t shown = shownTypoCount(table, options);
    for (std::size_t i = 0; i < shown; ++i) {
        out << table.entries[i].from << '\t' << table.entries[i].to << '\n';
    }
}

/// 敲错表 JSON：path / entries / total / bad，entries 按 limit 截断。
inline void writeTyposJson(std::ostream &out, const TypoTable &table,
                           const Options &options) {
    const std::size_t shown = shownTypoCount(table, options);
    out << "{\"path\":\"" << detail::escapeJson(table.path)
        << "\",\"entries\":[";
    for (std::size_t i = 0; i < shown; ++i) {
        if (i > 0) {
            out << ',';
        }
        out << "{\"from\":\"" << detail::escapeJson(table.entries[i].from)
            << "\",\"to\":\"" << detail::escapeJson(table.entries[i].to)
            << "\"}";
    }
    out << "],\"total\":" << table.entries.size() << ",\"bad\":" << table.bad
        << "}\n";
}

/// 定宽表：w / nEff / sessions 右对齐，其余左对齐。
/// records 是已筛选过的集合；本函数不再按 limit 截断。
inline void writeTable(std::ostream &out,
                       const std::vector<LearnedRecord> &records,
                       const Options &options) {
    out << "学习数据: " << resolveDataRoot(options)
        << " 表=" << (options.suppressed ? "suppressed" : "entries")
        << " 总数=" << records.size() << '\n';
    if (records.empty()) {
        out << "无条目\n";
        return;
    }
    if (options.scope == "app") {
        detail::putLeft(out, "app", 16);
    } else if (options.scope == "all") {
        detail::putLeft(out, "scope", 8);
        detail::putLeft(out, "app", 14);
    }
    detail::putLeft(out, "pattern", kKeysWidth);
    detail::putLeft(out, "target", kTargetWidth);
    detail::putRight(out, "w", 8);
    detail::putRight(out, "nEff", 7);
    detail::putRight(out, "sessions", 10);
    out << "  ";
    detail::putLeft(out, "source", 10);
    detail::putLeft(out, "first", 21);
    out << "last\n";
    for (const auto &record : records) {
        if (options.scope == "app") {
            detail::putLeft(out, record.app, 16);
        } else if (options.scope == "all") {
            detail::putLeft(out,
                            record.scope.empty() ? "global" : record.scope,
                            8);
            detail::putLeft(out, record.app.empty() ? "-" : record.app, 14);
        }
        detail::putLeft(out, record.pattern, kKeysWidth);
        detail::putLeft(out, record.target, kTargetWidth);
        detail::putRight(out, detail::formatW(record.w), 8);
        detail::putRight(out, std::to_string(record.nEff), 7);
        detail::putRight(out, std::to_string(record.sessions), 10);
        out << "  ";
        detail::putLeft(out, record.source, 10);
        out << record.first << "  " << record.last << '\n';
    }
    out << "total=" << records.size() << '\n';
}

/// 制表符分隔，8 列：pattern target w nEff sessions source first last。
/// w 与盘上同口径取 4 位，便于与权重文件逐行对照。
inline void writeTsv(std::ostream &out,
                     const std::vector<LearnedRecord> &records,
                     const std::string &scope = "global") {
    for (const auto &record : records) {
        if (scope == "all") {
            out << (record.scope.empty() ? "global" : record.scope) << '\t'
                << (record.app.empty() ? "-" : record.app) << '\t';
        } else if (scope == "app") {
            out << record.app << '\t';
        }
        out << record.pattern << '\t' << record.target << '\t'
            << detail::formatW(record.w, 4) << '\t' << record.nEff << '\t'
            << record.sessions << '\t' << record.source << '\t'
            << record.first << '\t' << record.last << '\n';
    }
}

/// JSON：{"entries":[...],"suppressed":[...]}，末尾换行。
/// 两节各按 select() 过滤；--suppressed 不影响。
inline void writeJson(std::ostream &out,
                      const std::vector<LearnedRecord> &entries,
                      const std::vector<LearnedRecord> &suppressed,
                      const Options &options) {
    const auto writeRecord = [&out](const LearnedRecord &record) {
        const double w = std::isfinite(record.w) ? record.w : 0.0;
        out << "{\"pattern\":\"" << detail::escapeJson(record.pattern)
            << "\",\"target\":\"" << detail::escapeJson(record.target)
            << "\",\"w\":" << detail::formatW(w, 4)
            << ",\"nEff\":" << record.nEff
            << ",\"sessions\":" << record.sessions
            << ",\"source\":\"" << detail::escapeJson(record.source)
            << "\",\"first\":\"" << detail::escapeJson(record.first)
            << "\",\"last\":\"" << detail::escapeJson(record.last)
            << "\"";
        if (!record.scope.empty()) {
            out << ",\"scope\":\"" << detail::escapeJson(record.scope)
                << "\"";
        }
        if (!record.app.empty()) {
            out << ",\"app\":\"" << detail::escapeJson(record.app) << "\"";
        }
        out << "}";
    };
    const auto writeSection = [&](const std::vector<LearnedRecord> &records) {
        out << '[';
        for (std::size_t i = 0; i < records.size(); ++i) {
            if (i > 0) {
                out << ',';
            }
            writeRecord(records[i]);
        }
        out << ']';
    };
    const auto shownEntries = select(entries, options);
    const auto shownSuppressed = select(suppressed, options);
    out << "{\"entries\":";
    writeSection(shownEntries);
    out << ",\"suppressed\":";
    writeSection(shownSuppressed);
    out << "}\n";
}

/// 单文件离线 HTML：内联样式，无外链、无脚本。两节各按 select() 过滤。
inline void writeHtml(std::ostream &out,
                      const std::vector<LearnedRecord> &entries,
                      const std::vector<LearnedRecord> &suppressed,
                      const Options &options) {
    const auto shownEntries = select(entries, options);
    const auto shownSuppressed = select(suppressed, options);
    out << "<!DOCTYPE html>\n"
        << "<html lang=\"zh\">\n"
        << "<head>\n"
        << "<meta charset=\"utf-8\">\n"
        << "<title>会心输入法学习报告</title>\n"
        << "<style>\n"
        << "body { font-family: sans-serif; margin: 1.5rem; }\n"
        << ".meta { color: #555; }\n"
        << "table { border-collapse: collapse; margin-bottom: 2rem; }\n"
        << "th, td { border: 1px solid #ccc; padding: 4px 8px; text-align: left; }\n"
        << "th.num, td.num { text-align: right; }\n"
        << ".empty { color: #777; }\n"
        << "</style>\n"
        << "</head>\n"
        << "<body>\n"
        << "<h1>会心输入法学习报告</h1>\n"
        << "<p class=\"meta\">数据根: "
        << detail::escapeHtml(resolveDataRoot(options))
        << " entries=" << shownEntries.size()
        << " suppressed=" << shownSuppressed.size() << "</p>\n";

    const auto writeSection = [&](const char *title,
                                  const std::vector<LearnedRecord> &records) {
        out << "<h2>" << title << "</h2>\n";
        if (records.empty()) {
            out << "<p class=\"empty\">无条目</p>\n";
            return;
        }
        out << "<table>\n"
            << "<thead>\n"
            << "<tr>"
            << "<th>pattern</th><th>target</th><th class=\"num\">w</th>"
            << "<th class=\"num\">nEff</th><th class=\"num\">sessions</th>"
            << "<th>source</th><th>first</th><th>last</th>"
            << "</tr>\n"
            << "</thead>\n"
            << "<tbody>\n";
        for (const auto &record : records) {
            out << "<tr>"
                << "<td>" << detail::escapeHtml(record.pattern) << "</td>"
                << "<td>" << detail::escapeHtml(record.target) << "</td>"
                << "<td class=\"num\">" << detail::formatW(record.w, 4)
                << "</td>"
                << "<td class=\"num\">" << record.nEff << "</td>"
                << "<td class=\"num\">" << record.sessions << "</td>"
                << "<td>" << detail::escapeHtml(record.source) << "</td>"
                << "<td>" << detail::escapeHtml(record.first) << "</td>"
                << "<td>" << detail::escapeHtml(record.last) << "</td>"
                << "</tr>\n";
        }
        out << "</tbody>\n</table>\n";
    };
    writeSection("正向权重", shownEntries);
    writeSection("抑制权重", shownSuppressed);
    out << "</body>\n</html>\n";
}

/// 写报告文件：先写同目录临时文件，再 rename；失败清掉临时文件。
inline bool writeHtmlFile(const std::string &path,
                          const std::vector<LearnedRecord> &entries,
                          const std::vector<LearnedRecord> &suppressed,
                          const Options &options) {
    if (path.empty()) {
        return false;
    }
    const std::filesystem::path target(path);
    const std::filesystem::path parent =
        target.has_parent_path() ? target.parent_path()
                                 : std::filesystem::path(".");
    const std::string name = target.filename().string();
    if (name.empty()) {
        return false;
    }
    const std::filesystem::path temp =
        parent / ("." + name + ".tmp." +
                  std::to_string(static_cast<long long>(::getpid())));
    std::ofstream file(temp, std::ios::binary | std::ios::trunc);
    if (!file) {
        return false;
    }
    writeHtml(file, entries, suppressed, options);
    file.flush();
    if (!file.good()) {
        file.close();
        std::error_code ignored;
        std::filesystem::remove(temp, ignored);
        return false;
    }
    file.close();
    std::error_code ec;
    std::filesystem::rename(temp, target, ec);
    if (ec) {
        std::error_code ignored;
        std::filesystem::remove(temp, ignored);
        return false;
    }
    return true;
}

} // namespace huixin::learn_report
