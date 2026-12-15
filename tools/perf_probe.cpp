// huixin-perf-probe：离线延迟探针。
//   --log <path>    读 JSONL，逐条 commit 的新建会话，按字符逐键 type + candidates
//   --repeat N      整轮重复 N 次，输出各次分位数的中位数
//   --limit N       只取前 N 条 commit
//   --gate-ms MS    p99 门槛（毫秒），默认 8.00；超门槛轮数决定退出码
//   --slow-top N    打印按键位数分桶与最慢 N 条（默认 0 = 不打印）
// 只读日志，不写盘。测的是 libime 解码与会心重排，不含 UI 绘制。
// 退出码：0 正常，1 p99 未达标（有轮次超门槛），2 参数错或文件不可读，
//         3 词库/语言模型不可用。

#include "core/pinyin_core.h"

#include <fcitx-utils/log.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

constexpr int kExitOk = 0;
constexpr int kExitGate = 1;
constexpr int kExitArg = 2;
constexpr int kExitUnavailable = 3;

struct Options {
    std::string logPath;
    std::uint64_t repeat = 1;
    std::uint64_t limit = 0; // 0 表示全部。
    double gateMs = 8.00;
    std::uint64_t slowTop = 0; // 0 表示不打印。
    bool help = false;
};

void printUsage() {
    std::cerr << "用法: huixin-perf-probe --log <path> [--repeat N] [--limit N] "
                 "[--gate-ms MS] [--slow-top N]\n";
}

bool parseUnsigned(const std::string &text, std::uint64_t &value) {
    if (text.empty()) {
        return false;
    }
    char *end = nullptr;
    const unsigned long long parsed = std::strtoull(text.c_str(), &end, 10);
    if (end == nullptr || *end != '\0') {
        return false;
    }
    value = parsed;
    return true;
}

bool parseDouble(const std::string &text, double &value) {
    if (text.empty()) {
        return false;
    }
    char *end = nullptr;
    const double parsed = std::strtod(text.c_str(), &end);
    if (end == nullptr || *end != '\0' || !std::isfinite(parsed)) {
        return false;
    }
    value = parsed;
    return true;
}

/// --gate-ms 取值须在 [0.01,1000]，越界或不是数都算参数错。
bool parseGateMs(const std::string &text, double &value) {
    double parsed = 0.0;
    if (!parseDouble(text, parsed) || parsed < 0.01 || parsed > 1000.0) {
        std::cerr << "--gate-ms 取值须在 [0.01,1000]\n";
        return false;
    }
    value = parsed;
    return true;
}

/// 从一行 JSON 里取一个顶层字符串字段。够用即可：键名带引号、后面跟冒号。
/// 找不到、值不是字符串或转义不认识时返回 false。
bool extractString(const std::string &line, std::string_view key,
                   std::string &out) {
    const std::string needle = "\"" + std::string(key) + "\"";
    std::string::size_type pos = 0;
    while ((pos = line.find(needle, pos)) != std::string::npos) {
        std::string::size_type cursor = pos + needle.size();
        while (cursor < line.size() &&
               (line[cursor] == ' ' || line[cursor] == '\t')) {
            ++cursor;
        }
        if (cursor >= line.size() || line[cursor] != ':') {
            pos += needle.size();
            continue;
        }
        ++cursor;
        while (cursor < line.size() &&
               (line[cursor] == ' ' || line[cursor] == '\t')) {
            ++cursor;
        }
        if (cursor >= line.size() || line[cursor] != '"') {
            pos += needle.size();
            continue;
        }
        ++cursor;
        out.clear();
        while (cursor < line.size()) {
            const char c = line[cursor++];
            if (c == '"') {
                return true;
            }
            if (c != '\\') {
                out += c;
                continue;
            }
            if (cursor >= line.size()) {
                return false;
            }
            const char esc = line[cursor++];
            switch (esc) {
            case '"':
                out += '"';
                break;
            case '\\':
                out += '\\';
                break;
            case '/':
                out += '/';
                break;
            case 'b':
                out += '\b';
                break;
            case 'f':
                out += '\f';
                break;
            case 'n':
                out += '\n';
                break;
            case 'r':
                out += '\r';
                break;
            case 't':
                out += '\t';
                break;
            default:
                return false;
            }
        }
        return false;
    }
    return false;
}

/// 收集前 limit 条带非空 keys 的 commit。
std::vector<std::string> loadCommits(const std::string &path,
                                     std::uint64_t limit, bool &ok) {
    ok = false;
    std::ifstream input(path);
    if (!input) {
        std::cerr << "打不开日志文件: " << path << '\n';
        return {};
    }
    std::vector<std::string> commits;
    std::string line;
    while (std::getline(input, line)) {
        if (limit != 0 && commits.size() >= limit) {
            break;
        }
        std::string event;
        std::string keys;
        if (!extractString(line, "event", event) || event != "commit") {
            continue;
        }
        if (!extractString(line, "keys", keys) || keys.empty()) {
            continue;
        }
        commits.push_back(std::move(keys));
    }
    ok = true;
    return commits;
}

/// 最近秩分位数：返回排序后第 ceil(p/100·n) 个样本，不插值。
double percentile(std::vector<double> &sorted, int percent) {
    if (sorted.empty()) {
        return 0.0;
    }
    std::sort(sorted.begin(), sorted.end());
    const double raw = std::ceil(static_cast<double>(percent) /
                               100.0 * static_cast<double>(sorted.size()));
    std::size_t index = raw <= 0 ? 0 : static_cast<std::size_t>(raw) - 1;
    if (index >= sorted.size()) {
        index = sorted.size() - 1;
    }
    return sorted[index];
}

/// 一组数的中位数；偶数个取中间两个的平均。
double median(std::vector<double> values) {
    if (values.empty()) {
        return 0.0;
    }
    std::sort(values.begin(), values.end());
    const std::size_t n = values.size();
    if (n % 2 == 1) {
        return values[n / 2];
    }
    return (values[n / 2 - 1] + values[n / 2]) / 2.0;
}

/// 一次按键的耗时与当时的键入前缀，供分桶与慢样本归因。
struct KeySample {
    std::string prefix;
    double ms = 0.0;
    std::size_t position = 0; // 这条 commit 里的第几个键，从 1 起。
};

struct RoundResult {
    std::uint64_t keys = 0;
    std::uint64_t commits = 0;
    std::uint64_t none = 0;
    double p50 = 0;
    double p95 = 0;
    double p99 = 0;
    double firstP50 = 0;
    double firstP95 = 0;
    std::vector<KeySample> keySamples;
};

/// 跑一轮：每条 commit 新建会话，逐键计时。
RoundResult runRound(const std::vector<std::string> &commits,
                     huixin::PinyinCore &core) {
    RoundResult result;
    result.commits = commits.size();
    std::vector<double> samples;
    std::vector<double> firsts;

    for (const auto &keys : commits) {
        auto session = std::make_unique<huixin::PinyinSession>(
            core.ime(), &core.corrector());
        if (!session->available()) {
            // main 里已检查过 core；走到这里说明会话本身建不起来。
            result.commits = 0;
            return result;
        }
        std::size_t firstIndex = 0;
        std::size_t typed = 0;
        for (std::size_t i = 0; i < keys.size(); ++i) {
            const char c = keys[i];
            if (c < 'a' || c > 'z') {
                break;
            }
            const std::string_view one(&keys[i], 1);
            bool typedOk = false;
            const auto start = std::chrono::steady_clock::now();
            try {
                typedOk = session->type(one);
                const bool hasCandidate = !session->candidates().empty();
                if (typedOk && firstIndex == 0 && hasCandidate) {
                    firstIndex = i + 1;
                }
            } catch (...) {
                typedOk = false;
            }
            const auto end = std::chrono::steady_clock::now();
            if (!typedOk) {
                break;
            }
            const auto nanos =
                std::chrono::duration_cast<std::chrono::nanoseconds>(end -
                                                                     start)
                    .count();
            const double ms = static_cast<double>(nanos) / 1e6;
            samples.push_back(ms);
            result.keySamples.push_back(
                KeySample{keys.substr(0, i + 1), ms, i + 1});
            ++typed;
        }
        result.keys += typed;
        if (firstIndex != 0) {
            firsts.push_back(static_cast<double>(firstIndex));
        } else {
            ++result.none;
        }
        session->clear();
    }

    result.p50 = percentile(samples, 50);
    result.p95 = percentile(samples, 95);
    result.p99 = percentile(samples, 99);
    result.firstP50 = percentile(firsts, 50);
    result.firstP95 = percentile(firsts, 95);
    return result;
}

bool parseArgs(int argc, char **argv, Options &options) {
    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        auto value = [&](std::string &out) -> bool {
            if (i + 1 >= argc) {
                return false;
            }
            out = argv[++i];
            return true;
        };
        if (arg == "--log") {
            if (!value(options.logPath)) {
                return false;
            }
        } else if (arg.rfind("--log=", 0) == 0) {
            options.logPath = arg.substr(6);
        } else if (arg == "--repeat") {
            std::string text;
            if (!value(text) || !parseUnsigned(text, options.repeat) ||
                options.repeat == 0) {
                return false;
            }
        } else if (arg.rfind("--repeat=", 0) == 0) {
            if (!parseUnsigned(arg.substr(9), options.repeat) ||
                options.repeat == 0) {
                return false;
            }
        } else if (arg == "--limit") {
            std::string text;
            if (!value(text) || !parseUnsigned(text, options.limit) ||
                options.limit == 0) {
                return false;
            }
        } else if (arg.rfind("--limit=", 0) == 0) {
            if (!parseUnsigned(arg.substr(8), options.limit) ||
                options.limit == 0) {
                return false;
            }
        } else if (arg == "--slow-top") {
            std::string text;
            if (!value(text) || !parseUnsigned(text, options.slowTop)) {
                return false;
            }
        } else if (arg.rfind("--slow-top=", 0) == 0) {
            if (!parseUnsigned(arg.substr(11), options.slowTop)) {
                return false;
            }
        } else if (arg == "--gate-ms") {
            std::string text;
            if (!value(text) || !parseGateMs(text, options.gateMs)) {
                return false;
            }
        } else if (arg.rfind("--gate-ms=", 0) == 0) {
            if (!parseGateMs(arg.substr(10), options.gateMs)) {
                return false;
            }
        } else if (arg == "--help" || arg == "-h") {
            options.help = true;
            return true;
        } else {
            std::cerr << "未知参数: " << arg << '\n';
            return false;
        }
    }
    return !options.logPath.empty();
}

void printRound(std::uint64_t round, std::uint64_t total,
                const RoundResult &result) {
    std::cerr << "round=" << round << '/' << total << std::fixed
              << std::setprecision(2) << " p50=" << result.p50
              << "ms p95=" << result.p95 << "ms p99=" << result.p99
              << "ms first_p50=" << static_cast<long long>(result.firstP50)
              << " first_p95=" << static_cast<long long>(result.firstP95)
              << " none=" << result.none << '\n';
}

/// 按键在 commit 里的位次分桶：1..8 单列，9 键及以上合并。
void printBuckets(const std::vector<KeySample> &samples) {
    std::vector<std::vector<double>> buckets(10);
    for (const auto &sample : samples) {
        const std::size_t index = sample.position >= 9 ? 9 : sample.position;
        buckets[index].push_back(sample.ms);
    }
    for (std::size_t len = 1; len <= 9; ++len) {
        std::vector<double> values = buckets[len];
        const double p50 = percentile(values, 50);
        const double p95 = percentile(values, 95);
        const double p99 = percentile(values, 99);
        std::size_t over = 0;
        for (const double value : values) {
            if (value > 8.0) {
                ++over;
            }
        }
        std::cout << "bucket len=";
        if (len == 9) {
            std::cout << "9+";
        } else {
            std::cout << len;
        }
        std::cout << " n=" << values.size() << std::fixed
                  << std::setprecision(2) << " p50=" << p50 << " p95=" << p95
                  << " p99=" << p99 << " over8=" << over << '\n';
    }
}

/// 最慢的 N 次按键；同一耗时保首次出现的先序，便于对照日志顺序。
void printSlow(const std::vector<KeySample> &samples, std::uint64_t top) {
    std::vector<const KeySample *> ordered;
    ordered.reserve(samples.size());
    for (const auto &sample : samples) {
        ordered.push_back(&sample);
    }
    std::stable_sort(ordered.begin(), ordered.end(),
                     [](const KeySample *a, const KeySample *b) {
                         return a->ms > b->ms;
                     });
    const std::size_t take = static_cast<std::size_t>(
        std::min<std::uint64_t>(top, ordered.size()));
    for (std::size_t i = 0; i < take; ++i) {
        std::cout << "slow " << ordered[i]->prefix << ' ' << std::fixed
                  << std::setprecision(2) << ordered[i]->ms << "ms\n";
    }
}

} // namespace

int main(int argc, char **argv) {
    // 命令行输出要能直接比对，日志只留告警。
    fcitx::Log::setLogRule("default=3");

    Options options;
    if (!parseArgs(argc, argv, options)) {
        if (!options.help) {
            printUsage();
            return kExitArg;
        }
    }
    if (options.help) {
        printUsage();
        return kExitOk;
    }

    bool loaded = false;
    const auto commits = loadCommits(options.logPath, options.limit, loaded);
    if (!loaded) {
        return kExitArg;
    }

    huixin::PinyinCore core;
    if (!core.available()) {
        std::cerr << "词库或语言模型不可用\n";
        return kExitUnavailable;
    }
    core.setupCorrection();

    std::vector<RoundResult> rounds;
    rounds.reserve(static_cast<std::size_t>(options.repeat));
    for (std::uint64_t r = 1; r <= options.repeat; ++r) {
        RoundResult result = runRound(commits, core);
        if (result.commits == 0 && !commits.empty()) {
            std::cerr << "会话不可用\n";
            return kExitUnavailable;
        }
        printRound(r, options.repeat, result);
        rounds.push_back(result);
    }

    std::vector<double> p50s;
    std::vector<double> p95s;
    std::vector<double> p99s;
    std::vector<double> firstP50s;
    std::vector<double> firstP95s;
    std::vector<double> nones;
    for (const auto &round : rounds) {
        p50s.push_back(round.p50);
        p95s.push_back(round.p95);
        p99s.push_back(round.p99);
        firstP50s.push_back(round.firstP50);
        firstP95s.push_back(round.firstP95);
        nones.push_back(static_cast<double>(round.none));
    }

    const auto &last = rounds.back();
    std::cout << "keys=" << last.keys << " samples=" << last.keys << std::fixed
              << std::setprecision(2) << " p50=" << median(p50s)
              << "ms p95=" << median(p95s) << "ms p99=" << median(p99s)
              << "ms first_p50="
              << static_cast<long long>(std::llround(median(firstP50s)))
              << " first_p95="
              << static_cast<long long>(std::llround(median(firstP95s)))
              << " none="
              << static_cast<long long>(std::llround(median(nones)))
              << " commits=" << last.commits << '\n';

    // 最差一轮与门槛判定：口径固定，验收只看这一行。
    std::size_t worstIndex = 0;
    std::uint64_t roundsOver = 0;
    for (std::size_t i = 0; i < rounds.size(); ++i) {
        if (rounds[i].p99 > rounds[worstIndex].p99) {
            worstIndex = i;
        }
        if (rounds[i].p99 > options.gateMs) {
            ++roundsOver;
        }
    }
    const bool passed = roundsOver == 0;
    std::cout << "worst_p99=" << std::fixed << std::setprecision(2)
              << rounds[worstIndex].p99 << "ms worst_round="
              << (worstIndex + 1) << '/' << rounds.size()
              << " worst_first_p95="
              << static_cast<long long>(
                     std::llround(rounds[worstIndex].firstP95))
              << " gate_ms=" << options.gateMs
              << " rounds_over=" << roundsOver << " gate=" << (passed ? 1 : 0)
              << '\n';
    if (options.slowTop != 0) {
        printBuckets(last.keySamples);
        printSlow(last.keySamples, options.slowTop);
    }
    return passed ? kExitOk : kExitGate;
}
