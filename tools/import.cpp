// huixin-import：把现用输入法的本机学习数据迁进会心的数据根目录。
//   --from <dir>     青简的 learning 目录（只读）
//   --to <root>      数据根目录，产物写 <root>/learning/；默认 ~/.local/share/huixin
//   --replace        覆盖已存在的产物；默认跳过
// 只打印计数，不打印学到的内容。不联网。

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <string>
#include <string_view>
#include <system_error>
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

bool readLines(const std::filesystem::path &path,
               std::vector<std::string> &lines) {
    std::ifstream input(path);
    if (!input) {
        return false;
    }
    std::string line;
    while (std::getline(input, line)) {
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        if (line.empty() || line.front() == '#') {
            continue;
        }
        lines.push_back(std::move(line));
    }
    return true;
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

/// 空的或只剩注释的产物不落盘，免得留下误导性的文件。
bool writeIfAny(const std::filesystem::path &path, const std::string &text,
                bool replace, std::size_t rows) {
    if (rows == 0) {
        return true;
    }
    if (!replace && std::filesystem::exists(path)) {
        return false;
    }
    std::ofstream out(path, std::ios::out | std::ios::trunc);
    if (!out) {
        return false;
    }
    out << text;
    return static_cast<bool>(out);
}

/// 一条权重：同一输入串下按次数的相对强度，最强的一条为 1。
struct WeightRow {
    std::string pattern;
    std::string target;
    long count = 0;
    long maxCount = 0;
};

void addWeightRows(const std::vector<std::string> &lines,
                   std::map<std::pair<std::string, std::string>, WeightRow> &rows,
                   std::map<std::string, long> &maxCount) {
    for (const auto &line : lines) {
        const auto fields = splitTabs(line);
        if (fields.size() < 3) {
            continue;
        }
        std::string pattern = fields[0];
        // 青简用 ^ 标简拼，会心直接按裸串解码。
        if (!pattern.empty() && pattern.front() == '^') {
            pattern.erase(pattern.begin());
        }
        if (pattern.empty() || fields[1].empty()) {
            continue;
        }
        long count = 0;
        if (!parseCount(fields[2], count)) {
            continue;
        }
        const auto key = std::make_pair(pattern, fields[1]);
        auto &row = rows[key];
        row.pattern = pattern;
        row.target = fields[1];
        row.count += count;
        long &best = maxCount[pattern];
        if (count > best) {
            best = count;
        }
    }
    for (auto &[key, row] : rows) {
        row.maxCount = maxCount[row.pattern];
    }
}

std::string isoNow() {
    const std::time_t seconds = std::time(nullptr);
    std::tm tm{};
    localtime_r(&seconds, &tm);
    char stamp[32];
    std::strftime(stamp, sizeof(stamp), "%Y-%m-%dT%H:%M:%S", &tm);
    return stamp;
}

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

    const std::filesystem::path source(options.from);

    // 1. user-choices.tsv → weights.tsv
    std::vector<std::string> choiceLines;
    if (!readLines(source / "user-choices.tsv", choiceLines)) {
        std::cerr << "读不到 user-choices.tsv\n";
        return 2;
    }
    std::map<std::pair<std::string, std::string>, WeightRow> weights;
    std::map<std::string, long> weightMax;
    addWeightRows(choiceLines, weights, weightMax);

    // user-english.tsv 也是本机学习数据：英文词没有拼音串，按「原样上屏」
    // 记成 pattern == target。会心解码时会把键串本身放进候选。
    std::vector<std::string> englishLines;
    readLines(source / "user-english.tsv", englishLines);
    std::size_t englishRows = 0;
    for (const auto &line : englishLines) {
        const auto fields = splitTabs(line);
        long count = 0;
        if (fields.size() < 2 || fields[0].empty() ||
            !parseCount(fields[1], count)) {
            continue;
        }
        WeightRow row;
        row.pattern = fields[0];
        row.target = fields[0];
        row.count = count;
        row.maxCount = count;
        weights[{row.pattern, row.target}] = row;
        ++englishRows;
    }
    const std::string now = isoNow();
    std::string weightText;
    for (const auto &[key, row] : weights) {
        const double w = static_cast<double>(row.count) /
                         static_cast<double>(std::max<long>(1, row.maxCount));
        char number[32];
        std::snprintf(number, sizeof(number), "%.4f", w);
        weightText += row.pattern;
        weightText += '\t';
        weightText += row.target;
        weightText += '\t';
        weightText += number;
        weightText += '\t';
        weightText += std::to_string(row.count);
        weightText += '\t';
        // 迁移表没有会话维度；次数就是观测数，先按次数记。
        weightText += std::to_string(row.count);
        weightText += '\t';
        weightText += now;
        weightText += '\t';
        weightText += now;
        weightText += "\timport\n";
    }
    const auto weightPath = learning / "weights.tsv";
    const bool weightsWritten =
        writeIfAny(weightPath, weightText, options.replace, weights.size());

    // 2. user.tsv → frequency.tsv（词频先验）
    std::vector<std::string> frequencyLines;
    readLines(source / "user.tsv", frequencyLines);
    std::string frequencyText;
    std::size_t frequencyRows = 0;
    for (const auto &line : frequencyLines) {
        const auto fields = splitTabs(line);
        long count = 0;
        if (fields.size() < 2 || fields[0].empty() ||
            !parseCount(fields[1], count)) {
            continue;
        }
        frequencyText += fields[0];
        frequencyText += '\t';
        frequencyText += std::to_string(count);
        frequencyText += '\n';
        ++frequencyRows;
    }
    const bool frequencyWritten =
        writeIfAny(learning / "frequency.tsv", frequencyText, options.replace,
                   frequencyRows);

    // 3. user-words.tsv → words.tsv（自造词）
    std::vector<std::string> wordLines;
    readLines(source / "user-words.tsv", wordLines);
    std::string wordText;
    std::size_t wordRows = 0;
    for (const auto &line : wordLines) {
        const auto fields = splitTabs(line);
        long count = 0;
        if (fields.size() < 2 || fields[0].empty() || fields[1].empty()) {
            continue;
        }
        if (fields.size() >= 3) {
            parseCount(fields[2], count);
        }
        wordText += fields[0];
        wordText += '\t';
        wordText += fields[1];
        wordText += '\t';
        wordText += std::to_string(count);
        wordText += '\n';
        ++wordRows;
    }
    const bool wordsWritten =
        writeIfAny(learning / "words.tsv", wordText, options.replace,
                   wordRows);

    // 4. user-ngram.tsv → ngram.tsv（上下文先验，第 2 步消费）
    std::vector<std::string> ngramLines;
    readLines(source / "user-ngram.tsv", ngramLines);
    std::string ngramText;
    std::size_t ngramRows = 0;
    for (const auto &line : ngramLines) {
        const auto fields = splitTabs(line);
        long count = 0;
        if (fields.size() < 3 || fields[0].empty() || fields[1].empty() ||
            !parseCount(fields[2], count)) {
            continue;
        }
        ngramText += fields[0];
        ngramText += '\t';
        ngramText += fields[1];
        ngramText += '\t';
        ngramText += std::to_string(count);
        ngramText += '\n';
        ++ngramRows;
    }
    const bool ngramWritten =
        writeIfAny(learning / "ngram.tsv", ngramText, options.replace,
                   ngramRows);

    std::cout << "weights=" << (weightsWritten ? weights.size() : 0)
              << " weights_skipped=" << (weightsWritten ? 0 : weights.size())
              << " english=" << englishRows
              << " frequency=" << (frequencyWritten ? frequencyRows : 0)
              << " frequency_skipped=" << (frequencyWritten ? 0 : frequencyRows)
              << " words=" << (wordsWritten ? wordRows : 0)
              << " words_skipped=" << (wordsWritten ? 0 : wordRows)
              << " ngram=" << (ngramWritten ? ngramRows : 0)
              << " ngram_skipped=" << (ngramWritten ? 0 : ngramRows) << '\n';
    if (!weightsWritten || !frequencyWritten || !wordsWritten || !ngramWritten) {
        std::cerr << "已有产物未覆盖；加 --replace 重写\n";
    }
    return 0;
}
