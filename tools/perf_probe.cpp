// huixin-perf-probe：离线延迟探针。
//   --log <path>    读 JSONL，逐条 commit 的新建会话，按字符逐键 type + candidates
//   --repeat N      整轮重复 N 次，输出各次分位数的中位数
//   --limit N       只取前 N 条 commit
//   --gate-ms MS    p99 门槛（毫秒），默认 8.00；超门槛轮数决定退出码
//   --buckets       额外按 commit 串长与按键前缀长度分档，并逐键打 p50/p95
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
    /// 诊断报表：按串长分档打分位数。默认关，判定线与退出码都不受影响。
    bool buckets = false;
    bool help = false;
};

/// commit 串长分档的上界（含）。最后一档没有上界，串多长都落在这里。
/// 键串的每个逐键样本按整条 commit 的长度归档：语料本来就按串长分文件，
/// 一档里的 p95/p99 就是「敲这么长的串」的延迟。
constexpr std::size_t kBucketBounds[] = {8, 16, 24};
constexpr std::size_t kBucketCount =
    sizeof(kBucketBounds) / sizeof(kBucketBounds[0]) + 1;

const char *bucketName(std::size_t index) {
    switch (index) {
    case 0:
        return "1-8";
    case 1:
        return "9-16";
    case 2:
        return "17-24";
    default:
        return "25+";
    }
}

/// commit 键串长的档号：1-8 归 0，9-16 归 1，17-24 归 2，25 以上归 3。
std::size_t bucketOf(std::size_t keyCount) {
    for (std::size_t i = 0; i < kBucketCount - 1; ++i) {
        if (keyCount <= kBucketBounds[i]) {
            return i;
        }
    }
    return kBucketCount - 1;
}

void printUsage() {
    std::cerr << "用法: huixin-perf-probe --log <path> [--repeat N] [--limit N] "
                 "[--gate-ms MS] [--buckets]\n";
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

struct RoundResult {
    std::uint64_t keys = 0;
    std::uint64_t commits = 0;
    std::uint64_t none = 0;
    double p50 = 0;
    double p95 = 0;
    double p99 = 0;
    double firstP50 = 0;
    double firstP95 = 0;
    /// 逐键样本按串长分档；只在开着 --buckets 时填。
    std::vector<std::vector<double>> bucketSamples;
    /// 逐键样本按敲完本键后的前缀长度分档；只在开着 --buckets 时填。
    std::vector<std::vector<double>> prefixBucketSamples;
    /// 逐键样本按本键序号分列（下标 0 是第 1 键）；只在开着 --buckets 时填。
    std::vector<std::vector<double>> keySamples;
};

/// 跑一轮：每条 commit 新建会话，逐键计时。
RoundResult runRound(const std::vector<std::string> &commits,
                     huixin::PinyinCore &core, bool buckets) {
    RoundResult result;
    result.commits = commits.size();
    std::vector<double> samples;
    std::vector<double> firsts;
    if (buckets) {
        result.bucketSamples.resize(kBucketCount);
        result.prefixBucketSamples.resize(kBucketCount);
    }

    for (const auto &keys : commits) {
        const std::size_t commitBucket = bucketOf(keys.size());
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
            const double millis = static_cast<double>(nanos) / 1e6;
            samples.push_back(millis);
            if (buckets) {
                result.bucketSamples[commitBucket].push_back(millis);
                result.prefixBucketSamples[bucketOf(i + 1)].push_back(millis);
                if (result.keySamples.size() <= i) {
                    result.keySamples.resize(i + 1);
                }
                result.keySamples[i].push_back(millis);
            }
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
        } else if (arg == "--gate-ms") {
            std::string text;
            if (!value(text) || !parseGateMs(text, options.gateMs)) {
                return false;
            }
        } else if (arg.rfind("--gate-ms=", 0) == 0) {
            if (!parseGateMs(arg.substr(10), options.gateMs)) {
                return false;
            }
        } else if (arg == "--buckets") {
            options.buckets = true;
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

/// --buckets 的诊断报表。只写 stdout，不参与门槛判定。
void printBucketGroup(const char *label,
                      const std::vector<std::vector<double>> &groups) {
    std::cout << label << "\n";
    for (std::size_t i = 0; i < groups.size(); ++i) {
        std::vector<double> samples = groups[i];
        const std::size_t count = samples.size();
        std::cout << "bucket=" << bucketName(i) << " n=" << count;
        if (count == 0) {
            std::cout << " p50=- p95=- p99=-\n";
            continue;
        }
        std::cout << std::fixed << std::setprecision(2)
                  << " p50=" << percentile(samples, 50) << "ms"
                  << " p95=" << percentile(samples, 95) << "ms"
                  << " p99=" << percentile(samples, 99) << "ms\n";
    }
}

void printBuckets(const RoundResult &result) {
    printBucketGroup("buckets commit_length=n", result.bucketSamples);
    printBucketGroup("buckets prefix_length=n", result.prefixBucketSamples);
    std::cout << "buckets key_index=n\n";
    for (std::size_t i = 0; i < result.keySamples.size(); ++i) {
        std::vector<double> samples = result.keySamples[i];
        const std::size_t count = samples.size();
        std::cout << "key=" << (i + 1) << " n=" << count;
        if (count == 0) {
            std::cout << " p50=- p95=- p99=-\n";
            continue;
        }
        std::cout << std::fixed << std::setprecision(2)
                  << " p50=" << percentile(samples, 50) << "ms"
                  << " p95=" << percentile(samples, 95) << "ms"
                  << " p99=" << percentile(samples, 99) << "ms\n";
    }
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
        RoundResult result = runRound(commits, core, options.buckets);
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
    // 分档报表只做诊断：放在两行汇总之后，不改任何一行的内容与退出码。
    if (options.buckets) {
        printBuckets(rounds[worstIndex]);
    }
    return passed ? kExitOk : kExitGate;
}
