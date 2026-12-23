// huixin-perf-probe：离线延迟探针。
//   --log <path>    读 JSONL，逐条 commit 的新建会话，按字符逐键 type + candidates
//   --repeat N      整轮重复 N 次，输出各次分位数的中位数
//   --limit N       只取前 N 条 commit
//   --gate-ms MS    p99 门槛（毫秒），默认 8.00；超门槛轮数决定退出码
//   --long          内置 20/24/30 键长串场景（只统计第 17 键起），输出
//                   long_p95/long_p99 与 gate
// 只读日志，不写盘。测的是 libime 解码与会心重排，不含 UI 绘制。
// 退出码：0 正常，1 p99 未达标（有轮次超门槛），2 参数错或文件不可读，
//         3 词库/语言模型不可用。

#include "core/pinyin_core.h"

#include "core/platform.h"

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
    std::string prof; // c/m/l 任意组合；空表示三包全关。
    /// 内置长串场景：不看 --log，直接跑 20/24/30 键合成串。
    bool longMode = false;
    /// 长串判定基线：与 main 同一口径（第 17 键起逐键样本），门槛是 60%。
    double longMainP95 = 3.71;
    double longMainP99 = 4.34;
    bool help = false;
};

void printUsage() {
    std::cerr << "用法: huixin-perf-probe --log <path> [--repeat N] [--limit N] "
                 "[--gate-ms MS] [--prof <cml>]\n"
                 "      huixin-perf-probe --long [--repeat N] "
                 "[--long-main-p95 MS] [--long-main-p99 MS]\n";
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
};

/// 跑一轮：每条 commit 新建会话，逐键计时。
RoundResult runRound(const std::vector<std::string> &commits,
                     huixin::PinyinCore &core,
                     const huixin::ProfDict *prof,
                     const huixin::ProfMask &profMask) {
    RoundResult result;
    result.commits = commits.size();
    std::vector<double> samples;
    std::vector<double> firsts;

    for (const auto &keys : commits) {
        auto session = std::make_unique<huixin::PinyinSession>(
            core.ime(), &core.corrector());
        if (prof != nullptr) {
            session->setProfDict(prof, profMask);
        }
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
            samples.push_back(static_cast<double>(nanos) / 1e6);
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


/// 长串场景只统计超过阈值后的逐键样本：第 17 键起（1 起算）。
constexpr std::size_t kLongSampleStart = 17;

/// 长串场景的内置词表：全是小写拼音，拼出来仍是合法音节串。
const char *const kLongWords[] = {
    "women",   "jintian", "yiqi",    "qu",       "gongyuan", "wanba",
    "zheshi",  "yige",    "henchang","de",       "juzi",     "zhiyou",
    "jianpan", "shuru",   "ceshi",   "tianqi",   "zhen",     "bucuo",
    "chuqu",   "zou",     "yizou",   "ba",       "nihao",    "shijian",
    "zhongguo","panduan", "huixin",  "shurufa",  "beijing",  "tongxue",
    "kaifa",   "wancheng","xiangmu", "diaoshi",  "ruanjian", "wangluo",
    "xitong",  "anquan",  "sudu",    "tishi",    "wenzhang", "mingtian",
    "kan",     "dianying","ranhou",  "chi",      "fan",      "yizhi",
};

/// 固定种子的线性同余，只用来挑词；同参数每次生成的串一致。
struct LongRng {
    std::uint64_t state = 0;
    explicit LongRng(std::uint64_t seed) : state(seed) {}
    std::uint64_t next() {
        state = state * 6364136223846793005ULL + 1442695040888963407ULL;
        return state >> 33;
    }
};

/// 拼一条刚好 target 键的长串：按词表随机取词，凑够就截断。
std::string composeLong(LongRng &rng, std::size_t target) {
    constexpr std::size_t wordCount =
        sizeof(kLongWords) / sizeof(kLongWords[0]);
    std::string out;
    out.reserve(target + 8);
    while (out.size() < target) {
        out += kLongWords[rng.next() % wordCount];
    }
    out.resize(target);
    return out;
}

/// 20/24/30 键各 12 条，共 36 条；同种子逐次生成一致。
std::vector<std::string> longCorpus() {
    std::vector<std::string> commits;
    constexpr std::size_t lengths[] = {20, 24, 30};
    for (const std::size_t length : lengths) {
        LongRng rng(20261215ULL + length);
        for (int i = 0; i < 12; ++i) {
            commits.push_back(composeLong(rng, length));
        }
    }
    return commits;
}

struct LongBucket {
    std::vector<double> samples;
    double p50 = 0;
    double p95 = 0;
    double p99 = 0;
};

struct LongResult {
    /// 第 17 键起（越过 16 键阈值）的逐键样本；判定线只看这一组。
    LongBucket tail;
    /// 全部键样本，诊断记录用。
    LongBucket all;
    LongBucket byLength[3];
    LongBucket tailByLength[3];
};

/// 逐键计时跑一轮长串：新建会话，type + candidates 一起计时。
LongResult runLongRound(const std::vector<std::string> &commits,
                        huixin::PinyinCore &core) {
    LongResult result;
    for (std::size_t ci = 0; ci < commits.size(); ++ci) {
        const auto &keys = commits[ci];
        auto session = std::make_unique<huixin::PinyinSession>(
            core.ime(), &core.corrector());
        if (!session->available()) {
            return result;
        }
        LongBucket &bucket = result.byLength[ci / 12];
        for (std::size_t i = 0; i < keys.size(); ++i) {
            const std::string_view one(&keys[i], 1);
            const auto start = std::chrono::steady_clock::now();
            bool typedOk = false;
            try {
                typedOk = session->type(one);
                if (typedOk) {
                    (void)session->candidates();
                }
            } catch (...) {
                typedOk = false;
            }
            const auto end = std::chrono::steady_clock::now();
            if (!typedOk) {
                break;
            }
            const double ms =
                static_cast<double>(
                    std::chrono::duration_cast<std::chrono::nanoseconds>(
                        end - start)
                        .count()) /
                1e6;
            result.all.samples.push_back(ms);
            bucket.samples.push_back(ms);
            if (i + 1 >= kLongSampleStart) {
                result.tail.samples.push_back(ms);
                result.tailByLength[ci / 12].samples.push_back(ms);
            }
        }
        session->clear();
    }
    const auto finish = [](LongBucket &bucket) {
        bucket.p50 = percentile(bucket.samples, 50);
        bucket.p95 = percentile(bucket.samples, 95);
        bucket.p99 = percentile(bucket.samples, 99);
        std::sort(bucket.samples.begin(), bucket.samples.end());
    };
    finish(result.all);
    finish(result.tail);
    for (auto &bucket : result.byLength) {
        finish(bucket);
    }
    for (auto &bucket : result.tailByLength) {
        finish(bucket);
    }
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
        } else if (arg == "--prof") {
            if (!value(options.prof)) {
                return false;
            }
        } else if (arg.rfind("--prof=", 0) == 0) {
            options.prof = arg.substr(7);
        } else if (arg == "--long") {
            options.longMode = true;
        } else if (arg == "--long-main-p95") {
            std::string text;
            if (!value(text) || !parseGateMs(text, options.longMainP95)) {
                return false;
            }
        } else if (arg.rfind("--long-main-p95=", 0) == 0) {
            if (!parseGateMs(arg.substr(16), options.longMainP95)) {
                return false;
            }
        } else if (arg == "--long-main-p99") {
            std::string text;
            if (!value(text) || !parseGateMs(text, options.longMainP99)) {
                return false;
            }
        } else if (arg.rfind("--long-main-p99=", 0) == 0) {
            if (!parseGateMs(arg.substr(16), options.longMainP99)) {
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
    return options.longMode || !options.logPath.empty();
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


void printLongRound(std::uint64_t round, std::uint64_t total,
                    const LongResult &result) {
    std::cerr << "long_round=" << round << '/' << total << std::fixed
              << std::setprecision(2) << " p50=" << result.tail.p50
              << "ms p95=" << result.tail.p95 << "ms p99=" << result.tail.p99
              << "ms samples=" << result.tail.samples.size()
              << " all_p95=" << result.all.p95
              << "ms all_p99=" << result.all.p99 << "ms\n";
}

} // namespace

int main(int argc, char **argv) {
    // 命令行输出要能直接比对，日志只留告警。
    huixin::platform::setLogLevel(huixin::platform::LogLevel::Error);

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

    huixin::PinyinCore core;
    if (!core.available()) {
        std::cerr << "词库或语言模型不可用\n";
        return kExitUnavailable;
    }
    core.setupCorrection();

    if (options.longMode) {
        const auto commits = longCorpus();
        std::vector<LongResult> rounds;
        rounds.reserve(static_cast<std::size_t>(options.repeat));
        for (std::uint64_t r = 1; r <= options.repeat; ++r) {
            LongResult result = runLongRound(commits, core);
            if (result.tail.samples.empty()) {
                std::cerr << "会话不可用\n";
                return kExitUnavailable;
            }
            printLongRound(r, options.repeat, result);
            rounds.push_back(std::move(result));
        }
        std::vector<double> p50s, p95s, p99s, all95s, all99s;
        for (const auto &round : rounds) {
            p50s.push_back(round.tail.p50);
            p95s.push_back(round.tail.p95);
            p99s.push_back(round.tail.p99);
            all95s.push_back(round.all.p95);
            all99s.push_back(round.all.p99);
        }
        const double longP50 = median(p50s);
        const double longP95 = median(p95s);
        const double longP99 = median(p99s);
        std::size_t worstIndex = 0;
        for (std::size_t i = 0; i < rounds.size(); ++i) {
            if (rounds[i].tail.p99 > rounds[worstIndex].tail.p99) {
                worstIndex = i;
            }
        }
        const auto &worst = rounds[worstIndex];
        std::cout << "long_samples=" << worst.tail.samples.size()
                  << " long_sample_start=17"
                  << " long_all_samples=" << worst.all.samples.size()
                  << std::fixed << std::setprecision(2)
                  << " long_p50=" << longP50 << "ms long_p95=" << longP95
                  << "ms long_p99=" << longP99 << "ms"
                  << " long_all_p95=" << median(all95s)
                  << "ms long_all_p99=" << median(all99s) << "ms\n";
        constexpr const char *names[] = {"20", "24", "30"};
        for (std::size_t i = 0; i < 3; ++i) {
            std::cout << "long_n" << names[i]
                      << " samples=" << worst.tailByLength[i].samples.size()
                      << std::fixed << std::setprecision(2)
                      << " p50=" << worst.tailByLength[i].p50
                      << "ms p95=" << worst.tailByLength[i].p95
                      << "ms p99=" << worst.tailByLength[i].p99 << "ms\n";
        }
        const double limitP95 = options.longMainP95 * 0.60;
        const double limitP99 = options.longMainP99 * 0.60;
        const bool passed =
            longP95 <= limitP95 && longP99 <= limitP99;
        std::cout << "long_main_p95=" << options.longMainP95
                  << "ms long_main_p99=" << options.longMainP99
                  << "ms limit_p95=" << limitP95
                  << "ms limit_p99=" << limitP99
                  << "ms gate=" << (passed ? 1 : 0) << '\n';
        return passed ? kExitOk : kExitGate;
    }

    bool loaded = false;
    const auto commits = loadCommits(options.logPath, options.limit, loaded);
    if (!loaded) {
        return kExitArg;
    }

    huixin::ProfMask profMask;
    const huixin::ProfDict *prof = nullptr;
    for (const char ch : options.prof) {
        if (ch == 'c') {
            profMask.code = true;
        } else if (ch == 'm') {
            profMask.med = true;
        } else if (ch == 'l') {
            profMask.law = true;
        }
    }
    if (profMask.any()) {
        prof = &core.profDict();
    }

    std::vector<RoundResult> rounds;
    rounds.reserve(static_cast<std::size_t>(options.repeat));
    for (std::uint64_t r = 1; r <= options.repeat; ++r) {
        RoundResult result = runRound(commits, core, prof, profMask);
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
    return passed ? kExitOk : kExitGate;
}
