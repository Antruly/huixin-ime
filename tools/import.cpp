// huixin-import：把关输入法的本机选择史导成会心的权重表。
//   --from <dir>     源 learning 目录（只读）
//   --to <root>      数据根目录，产物写 <root>/learning/weights.tsv
//   --replace        覆盖已有 weights.tsv；默认跳过
// 只打印计数，不打印学到的内容。不联网。

#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

struct Options {
    std::string from;
    std::string to;
    bool replace = false;
    bool help = false;
};

/// 与 GlobalLearner::configFromEnv 同一套目录规则。
std::string defaultDataHome() {
    if (const char *xdg = std::getenv("XDG_DATA_HOME"); xdg && *xdg) {
        return std::string(xdg) + "/huixin";
    }
    if (const char *home = std::getenv("HOME"); home && *home) {
        return std::string(home) + "/.local/share/huixin";
    }
    return {};
}

void printUsage() {
    std::cerr << "用法: huixin-import --from <dir> [--to <root>] [--replace]\n";
}

std::vector<std::string> splitTabs(std::string_view line) {
    std::vector<std::string> fields;
    std::string::size_type start = 0;
    for (;;) {
        const auto tab = line.find('\t', start);
        if (tab == std::string_view::npos) {
            fields.emplace_back(line.substr(start));
            return fields;
        }
        fields.emplace_back(line.substr(start, tab - start));
        start = tab + 1;
    }
}

bool parseCount(const std::string &text, long &value) {
    if (text.empty()) {
        return false;
    }
    char *end = nullptr;
    const long parsed = std::strtol(text.c_str(), &end, 10);
    if (end == nullptr || *end != '\0' || parsed <= 0) {
        return false;
    }
    value = parsed;
    return true;
}

std::string isoNow() {
    const std::time_t seconds = std::time(nullptr);
    std::tm tm{};
    localtime_r(&seconds, &tm);
    char stamp[32];
    std::strftime(stamp, sizeof(stamp), "%Y-%m-%dT%H:%M:%S", &tm);
    return stamp;
}

/// 权重行：同一输入串下按次数相对最强的选择归一到 1。
struct Row {
    std::string pattern;
    std::string target;
    long count = 0;
};

} // namespace

int main(int argc, char **argv) {
    Options options;
    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        auto value = [&](std::string &out) -> bool {
            if (i + 1 >= argc) {
                return false;
            }
            out = argv[++i];
            return true;
        };
        if (arg == "--from") {
            if (!value(options.from)) {
                printUsage();
                return 2;
            }
        } else if (arg.rfind("--from=", 0) == 0) {
            options.from = arg.substr(7);
        } else if (arg == "--to") {
            if (!value(options.to)) {
                printUsage();
                return 2;
            }
        } else if (arg.rfind("--to=", 0) == 0) {
            options.to = arg.substr(5);
        } else if (arg == "--replace") {
            options.replace = true;
        } else if (arg == "--help" || arg == "-h") {
            printUsage();
            options.help = true;
            return 0;
        } else {
            std::cerr << "未知参数: " << arg << '\n';
            printUsage();
            return 2;
        }
    }
    if (options.help) {
        return 0;
    }
    if (options.from.empty()) {
        printUsage();
        return 2;
    }
    if (options.to.empty()) {
        options.to = defaultDataHome();
    }
    if (options.to.empty()) {
        std::cerr << "找不到数据目录：给 --to\n";
        return 2;
    }

    std::error_code ec;
    if (!std::filesystem::is_directory(options.from, ec) || ec) {
        std::cerr << "源目录不存在: " << options.from << '\n';
        return 2;
    }
    const std::filesystem::path learning =
        std::filesystem::path(options.to) / "learning";
    std::filesystem::create_directories(learning, ec);
    if (ec) {
        std::cerr << "建不出目标目录: " << learning.string() << '\n';
        return 2;
    }

    std::ifstream input(std::filesystem::path(options.from) /
                        "user-choices.tsv");
    if (!input) {
        std::cerr << "读不到 user-choices.tsv\n";
        return 2;
    }

    std::map<std::pair<std::string, std::string>, Row> rows;
    std::map<std::string, long> maxCount;
    std::size_t badLines = 0;
    std::string line;
    while (std::getline(input, line)) {
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        if (line.empty() || line.front() == '#') {
            continue;
        }
        const auto fields = splitTabs(line);
        if (fields.size() < 3) {
            ++badLines;
            continue;
        }
        std::string pattern = fields[0];
        // 源数据用 ^ 标简拼，会心直接按裸串解码。
        if (!pattern.empty() && pattern.front() == '^') {
            pattern.erase(pattern.begin());
        }
        long count = 0;
        if (pattern.empty() || fields[1].empty() ||
            !parseCount(fields[2], count)) {
            ++badLines;
            continue;
        }
        Row &row = rows[std::make_pair(pattern, fields[1])];
        row.pattern = std::move(pattern);
        row.target = fields[1];
        row.count += count;
        long &best = maxCount[row.pattern];
        if (row.count > best) {
            best = row.count;
        }
    }

    const std::string now = isoNow();

    // 个人 n-gram：接成重排特征，产物与源同格式。
    // 3 列是 unigram 前文，4 列是 bigram 前文；坏行跳过。
    std::ifstream ngramInput(std::filesystem::path(options.from) /
                             "user-ngram.tsv");
    std::string ngramText;
    std::size_t ngramRows = 0;
    std::size_t ngramBad = 0;
    if (ngramInput) {
        while (std::getline(ngramInput, line)) {
            if (!line.empty() && line.back() == '\r') {
                line.pop_back();
            }
            if (line.empty() || line.front() == '#') {
                continue;
            }
            const auto fields = splitTabs(line);
            const bool shape = fields.size() == 3 || fields.size() == 4;
            long count = 0;
            if (!shape || fields.front().empty() ||
                fields[fields.size() - 2].empty() ||
                !parseCount(fields.back(), count)) {
                ++ngramBad;
                continue;
            }
            if (fields.size() == 4 && fields[1].empty()) {
                ++ngramBad;
                continue;
            }
            // 原样保留三/四列，加载方按列数解释。
            ngramText += line;
            ngramText += '\n';
            ++ngramRows;
        }
    }

    std::string text;
    for (const auto &[key, row] : rows) {
        const auto best = maxCount.find(row.pattern);
        const long max = best == maxCount.end() ? 1 : best->second;
        const double weight =
            static_cast<double>(row.count) / static_cast<double>(max);
        char number[32];
        std::snprintf(number, sizeof(number), "%.4f", weight);
        text += row.pattern;
        text += '\t';
        text += row.target;
        text += '\t';
        text += number;
        text += '\t';
        text += std::to_string(row.count);
        text += '\t';
        // 迁移表没有会话维度；次数就是观测数，先按次数记。
        text += std::to_string(row.count);
        text += '\t';
        text += now;
        text += '\t';
        text += now;
        text += "\timport\n";
    }

    const std::filesystem::path path = learning / "weights.tsv";
    const std::filesystem::path ngramPath = learning / "ngram.tsv";
    bool written = false;
    bool ngramWritten = false;
    if (!rows.empty()) {
        if (options.replace || !std::filesystem::exists(path)) {
            std::ofstream out(path, std::ios::out | std::ios::trunc);
            if (!out) {
                std::cerr << "写不了权重文件: " << path.string() << '\n';
                return 2;
            }
            out << text;
            written = static_cast<bool>(out);
            if (!written) {
                std::cerr << "写权重文件失败: " << path.string() << '\n';
                return 2;
            }
            if (ngramRows > 0) {
                std::ofstream ngramOut(ngramPath,
                                       std::ios::out | std::ios::trunc);
                if (!ngramOut) {
                    std::cerr << "写不了 ngram 文件: " << ngramPath.string()
                              << '\n';
                    return 2;
                }
                ngramOut << ngramText;
                ngramWritten = static_cast<bool>(ngramOut);
                if (!ngramWritten) {
                    std::cerr << "写 ngram 文件失败: " << ngramPath.string()
                              << '\n';
                    return 2;
                }
            }
        }
    }

    std::cout << "weights=" << (written ? rows.size() : 0)
              << " weights_skipped=" << (written ? 0 : rows.size())
              << " bad_lines=" << badLines
              << " ngram=" << (ngramWritten ? ngramRows : 0)
              << " ngram_bad_lines=" << ngramBad << '\n';
    if (!written && !rows.empty()) {
        std::cerr << "已有产物未覆盖；加 --replace 重写\n";
    }
    return 0;
}
