// 共用导入核心：解析现用输入法的 learning 目录，写会心权重表。
// huixin-import 与 huixin-settings migrate 都走这里，只打印计数。

#include "import_core.h"

#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <map>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

namespace huixin::importer {

namespace {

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

std::string defaultDataHome() {
    if (const char *xdg = std::getenv("XDG_DATA_HOME"); xdg && *xdg) {
        return std::string(xdg) + "/huixin";
    }
    if (const char *home = std::getenv("HOME"); home && *home) {
        return std::string(home) + "/.local/share/huixin";
    }
    return {};
}

bool runImport(const ImportOptions &options, ImportResult &result,
               std::string &error) {
    result = ImportResult();
    std::error_code ec;
    if (!std::filesystem::is_directory(options.from, ec) || ec) {
        error = "源目录不存在: " + options.from;
        return false;
    }

    std::ifstream input(std::filesystem::path(options.from) /
                        "user-choices.tsv");
    if (!input) {
        error = "读不到 user-choices.tsv";
        return false;
    }

    std::map<std::pair<std::string, std::string>, Row> rows;
    std::map<std::string, long> maxCount;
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
            ++result.badLines;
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
            ++result.badLines;
            continue;
        }
        ++result.choices;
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
                ++result.ngramBadLines;
                continue;
            }
            if (fields.size() == 4 && fields[1].empty()) {
                ++result.ngramBadLines;
                continue;
            }
            // 原样保留三/四列，加载方按列数解释。
            ngramText += line;
            ngramText += '\n';
            ++result.ngram;
        }
    }

    result.words = rows.size();
    if (options.dryRun) {
        return true;
    }

    const std::filesystem::path learning =
        std::filesystem::path(options.to) / "learning";
    std::filesystem::create_directories(learning, ec);
    if (ec) {
        error = "建不出目标目录: " + learning.string();
        return false;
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
    if (!rows.empty()) {
        if (options.replace || !std::filesystem::exists(path)) {
            std::ofstream out(path, std::ios::out | std::ios::trunc);
            if (!out) {
                error = "写不了权重文件: " + path.string();
                return false;
            }
            out << text;
            if (!out) {
                error = "写权重文件失败: " + path.string();
                return false;
            }
            result.wroteWeights = true;
            if (result.ngram > 0) {
                std::ofstream ngramOut(ngramPath,
                                       std::ios::out | std::ios::trunc);
                if (!ngramOut) {
                    error = "写不了 ngram 文件: " + ngramPath.string();
                    return false;
                }
                ngramOut << ngramText;
                if (!ngramOut) {
                    error = "写 ngram 文件失败: " + ngramPath.string();
                    return false;
                }
                result.wroteNgram = true;
            }
        }
    }
    return true;
}

} // namespace huixin::importer
