// 共用导入核心：解析现用输入法的 learning 目录，写会心权重表。
// huixin-import 与 huixin-settings migrate 都走这里，只打印计数。

#include "import_core.h"

#include <cstdio>
#include <cstdlib>
#include <unistd.h>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <set>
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

bool isLetters(std::string_view text) {
    if (text.empty()) {
        return false;
    }
    for (const char c : text) {
        if (c < 'a' || c > 'z') {
            return false;
        }
    }
    return true;
}

/// 与 Corrector::parseTypoLine() 同口径拆目标表已有行。
bool parseTypoLine(std::string_view line, std::string &from,
                   std::string &to) {
    while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) {
        line.remove_suffix(1);
    }
    if (line.empty() || line.front() == '#') {
        return false;
    }
    const auto tab = line.find('\t');
    if (tab == std::string_view::npos) {
        return false;
    }
    from = std::string(line.substr(0, tab));
    to = std::string(line.substr(tab + 1));
    return isLetters(from) && isLetters(to);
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

    // 敲错表：可选，缺文件不算错。同 from 取次数最大，同次数留先出现的。
    std::map<std::string, std::pair<std::string, long>> typos;
    {
        std::ifstream typoInput(std::filesystem::path(options.from) /
                                "user-typos.tsv");
        if (typoInput) {
            while (std::getline(typoInput, line)) {
                if (!line.empty() && line.back() == '\r') {
                    line.pop_back();
                }
                if (line.empty() || line.front() == '#') {
                    continue;
                }
                const auto fields = splitTabs(line);
                long count = 0;
                if (fields.size() < 3 || !isLetters(fields[0]) ||
                    !isLetters(fields[1]) ||
                    !parseCount(fields[2], count)) {
                    ++result.typosBadLines;
                    continue;
                }
                ++result.typos;
                auto it = typos.find(fields[0]);
                if (it == typos.end() || count > it->second.second) {
                    typos[fields[0]] = std::make_pair(fields[1], count);
                }
            }
        }
    }

    result.words = rows.size();
    if (options.dryRun) {
        result.typosSkipped = result.typos;
        return true;
    }

    const std::filesystem::path learning =
        std::filesystem::path(options.to) / "learning";
    const std::filesystem::path path = learning / "weights.tsv";
    const std::filesystem::path ngramPath = learning / "ngram.tsv";
    const std::filesystem::path typosPath = learning / "typos.tsv";

    const bool writeWeights =
        !rows.empty() && (options.replace || !std::filesystem::exists(path));
    // 敲错表永远只合并：目标已有 from 跳过，原字节保留。
    std::string typosOriginal;
    std::set<std::string> existingTypos;
    const bool typosExists = std::filesystem::exists(typosPath);
    if (typosExists) {
        std::ifstream in(typosPath, std::ios::binary);
        if (!in) {
            error = "写不了敲错表: " + typosPath.string();
            return false;
        }
        typosOriginal.assign((std::istreambuf_iterator<char>(in)),
                             std::istreambuf_iterator<char>());
        const std::string &raw = typosOriginal;
        std::string::size_type start = 0;
        while (start <= raw.size()) {
            const auto newline = raw.find('\n', start);
            const auto end =
                newline == std::string::npos ? raw.size() : newline;
            std::string from;
            std::string to;
            if (parseTypoLine(std::string_view(raw).substr(start, end - start),
                              from, to)) {
                existingTypos.insert(from);
            }
            if (newline == std::string::npos) {
                break;
            }
            start = newline + 1;
        }
    }
    std::vector<std::pair<std::string, std::string>> typosToAdd;
    for (const auto &[from, value] : typos) {
        if (existingTypos.count(from) != 0) {
            ++result.typosSkipped;
        } else {
            typosToAdd.emplace_back(from, value.first);
        }
    }
    const bool writeTypos = !typosToAdd.empty();

    if (!writeWeights && !writeTypos) {
        return true;
    }
    std::filesystem::create_directories(learning, ec);
    if (ec) {
        error = "建不出目标目录: " + learning.string();
        return false;
    }

    if (writeWeights) {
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
            std::ofstream ngramOut(ngramPath, std::ios::out | std::ios::trunc);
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

    if (writeTypos) {
        std::string merged = typosOriginal;
        if (!merged.empty() && merged.back() != '\n') {
            merged += '\n';
        }
        for (const auto &[from, to] : typosToAdd) {
            merged += from;
            merged += '\t';
            merged += to;
            merged += '\n';
        }
        const std::filesystem::path tempPath =
            std::filesystem::path(typosPath.string() + ".tmp." +
                                  std::to_string(::getpid()));
        {
            std::ofstream out(tempPath, std::ios::out | std::ios::binary |
                                            std::ios::trunc);
            if (!out) {
                error = "写不了敲错表: " + typosPath.string();
                return false;
            }
            out << merged;
            out.flush();
            if (!out) {
                out.close();
                std::filesystem::remove(tempPath, ec);
                error = "写不了敲错表: " + typosPath.string();
                return false;
            }
        }
        std::filesystem::rename(tempPath, typosPath, ec);
        if (ec) {
            std::error_code rmEc;
            std::filesystem::remove(tempPath, rmEc);
            error = "写不了敲错表: " + typosPath.string();
            return false;
        }
        result.wroteTypos = true;
        result.typosAdded = typosToAdd.size();
    }
    return true;
}

} // namespace huixin::importer
