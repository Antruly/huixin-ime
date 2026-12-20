// huixin-jianpin-probe：简拼候选序的逐串夹具与学习通道验收。
//   --list <keys.txt> [--baseline <tsv>] [--dump <tsv>]
//       按清单逐条取前两条。给了 baseline 就逐条比对，只打印前两条不同的串，
//       末行 checked=<n> diffs=<n>。--dump 把本次前两条写成基线。
//   --weights <dir>
//       用该目录下的 learning/weights.tsv 接上 b16/b18 的全局权重，
//       断言 zg 首选与「中国」仍在候选内。
// 不带参数时跑静态场景与「选过 5 次后爬回第一」的学习场景；
// 两种模式的末行都是 total=<n> pass=<n> fail=<n>。
// 只读词库、清单与给定权重表，不读写用户数据目录。
// 退出码：0 全过，1 有失败，3 词库或语言模型不可用 / 参数不对。

#include "core/global_learner.h"
#include "core/pinyin_core.h"
#include "core/session_rank.h"

#include "core/platform.h"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace {

int gTotal = 0;
int gFailures = 0;

bool report(const std::string &line, bool ok) {
    ++gTotal;
    if (!ok) {
        ++gFailures;
    }
    std::printf("%s ok=%d\n", line.c_str(), ok ? 1 : 0);
    return ok;
}

/// 去掉行尾空白和 \r。空行、注释行返回 false。
bool cleanLine(std::string &line) {
    while (!line.empty() &&
           (line.back() == '\r' || line.back() == ' ' || line.back() == '\t')) {
        line.pop_back();
    }
    return !line.empty() && line.front() != '#';
}

/// 可推进的虚拟时钟，会话排序器用。
struct VirtualClock {
    std::chrono::steady_clock::time_point now{
        std::chrono::steady_clock::time_point{}};

    void advance(std::int64_t ms) { now += std::chrono::milliseconds(ms); }
};

huixin::SessionClock clockOf(const std::shared_ptr<VirtualClock> &clock) {
    return [clock]() { return clock->now; };
}

std::unique_ptr<huixin::PinyinSession> makeSession(huixin::PinyinCore &core) {
    auto clock = std::make_shared<VirtualClock>();
    auto session = std::make_unique<huixin::PinyinSession>(
        core.ime(), &core.corrector(), clockOf(clock));
    session->setLearningEnabled(true);
    session->setDualTrack(false);
    session->setAbbrevIndex(&core.abbrevIndex());
    return session;
}

/// 候选列表里找文本的位置，找不到返回 -1。
long rankOf(const huixin::PinyinSession &session, const std::string &text) {
    const auto &candidates = session.candidates();
    for (std::size_t i = 0; i < candidates.size(); ++i) {
        if (candidates[i].text == text) {
            return static_cast<long>(i);
        }
    }
    return -1;
}

std::string firstOf(const huixin::PinyinSession &session) {
    const auto &candidates = session.candidates();
    return candidates.empty() ? std::string() : candidates.front().text;
}

/// 全局权重钩子，与 huixin.cpp 的接线逐条一致：学习器关着就一律 0。
void wireLearner(huixin::PinyinSession &session,
                 huixin::GlobalLearner &learner) {
    session.setGlobalLookup([&learner](std::string_view pattern,
                                       std::string_view target) {
        if (!learner.enabled()) {
            return 0.0;
        }
        const auto record = learner.find(std::string(pattern),
                                         std::string(target));
        return record ? std::min(1.0, record->w) : 0.0;
    });
    session.setGlobalTargets([&learner](std::string_view pattern) {
        if (!learner.enabled()) {
            return std::vector<std::string>();
        }
        return learner.targets(pattern);
    });
    session.setGlobalPromotion([&learner](std::string_view pattern,
                                          std::string_view target) {
        if (!learner.enabled()) {
            return 0;
        }
        return learner.promotionLevel(std::string(pattern),
                                      std::string(target));
    });
}

/// 静态首选：如实记录，不预设答案。
void checkStatic(huixin::PinyinCore &core, const std::string &keys) {
    auto session = makeSession(core);
    if (!session->available() || !session->type(keys)) {
        report("jp: keys=" + keys + " static_first=-", false);
        return;
    }
    const std::string top = firstOf(*session);
    report("jp: keys=" + keys + " static_first=" + (top.empty() ? "-" : top),
           !top.empty());
}

/// 候选表里出现目标即可：简拼补档只要求低频词进表，不要求名次。
void checkContains(huixin::PinyinCore &core, const std::string &keys,
                   const std::string &target) {
    auto session = makeSession(core);
    if (!session->available() || !session->type(keys)) {
        report("jp: keys=" + keys + " contains=" + target, false);
        return;
    }
    report("jp: keys=" + keys + " contains=" + target,
           rankOf(*session, target) >= 0);
}

/// 简拼补档选过一次后，同串再打走全局学习注入，目标应进前 2。
void checkAbbrevLearned(huixin::PinyinCore &core, const std::string &keys,
                        const std::string &target,
                        const std::filesystem::path &dir) {
    std::error_code ec;
    std::filesystem::remove_all(dir, ec);
    std::filesystem::create_directories(dir, ec);
    if (ec) {
        report("jp: keys=" + keys + " learned=" + target + " first=-", false);
        return;
    }

    huixin::LearnConfig config;
    config.enabled = true;
    config.dir = dir.string();
    huixin::GlobalLearner learner(config);
    {
        auto session = makeSession(core);
        if (!session->available() || !session->type(keys)) {
            report("jp: keys=" + keys + " learned=" + target + " first=-",
                   false);
            return;
        }
        const long rank = rankOf(*session, target);
        if (rank < 0) {
            report("jp: keys=" + keys + " learned=" + target + " first=-",
                   false);
            return;
        }
        std::string text;
        if (!session->select(static_cast<std::size_t>(rank), text) ||
            text != target) {
            report("jp: keys=" + keys + " learned=" + target + " first=-",
                   false);
            return;
        }
        session->tracker().settlePendingSelections(true);
        const auto clean = session->tracker().takeCleanSelections();
        if (clean.size() != 1 || clean.front().target != target) {
            report("jp: keys=" + keys + " learned=" + target + " first=-",
                   false);
            return;
        }
        huixin::WeakSelection weak;
        weak.pattern = clean.front().pattern;
        weak.target = clean.front().target;
        weak.sibling = clean.front().sibling;
        weak.primary = clean.front().primary;
        weak.session = 1;
        learner.noteSelection(weak);
    }
    learner.flush();

    huixin::PinyinSession session(core.ime(), &core.corrector());
    session.setLearningEnabled(true);
    session.setAbbrevIndex(&core.abbrevIndex());
    session.setCharPinyin(&core.charPinyin());
    session.setWordIndex(&core.wordIndex());
    wireLearner(session, learner);
    if (!session.available() || !session.type(keys)) {
        report("jp: keys=" + keys + " learned=" + target + " first=-", false);
        return;
    }
    const std::string top = firstOf(session);
    const long rank = rankOf(session, target);
    // 学过一次后目标由全局权重注入接在首条之后，所以它是第 2 位，
    // 而不是第 1 位；这里只要求进前 2。
    report("jp: keys=" + keys + " learned=" + target + " first=" +
               (top.empty() ? "-" : top) + " target_rank=" +
               std::to_string(rank),
           rank >= 0 && rank < 2);
}

/// 用户自己选出来的权重：zg 首选「这个」，「中国」仍在候选内。
/// 先拷到 build/ 下的临时目录再读：学习器会 flush 写盘，不能让它改到给定目录。
void checkWithWeights(huixin::PinyinCore &core,
                      const std::filesystem::path &weightsDir) {
    const std::filesystem::path scratch = "build/jianpin-weights";
    std::error_code ec;
    std::filesystem::remove_all(scratch, ec);
    std::filesystem::create_directories(scratch / "learning", ec);
    std::filesystem::copy_file(weightsDir / "learning" / "weights.tsv",
                               scratch / "learning" / "weights.tsv",
                               std::filesystem::copy_options::overwrite_existing,
                               ec);
    if (ec) {
        report("jp: keys=zg weights_first=-", false);
        return;
    }

    huixin::LearnConfig config;
    config.enabled = true;
    config.dir = scratch.string();
    huixin::GlobalLearner learner(config);
    if (!learner.setEnabled(true)) {
        report("jp: keys=zg weights_first=-", false);
        return;
    }

    huixin::PinyinSession session(core.ime(), &core.corrector());
    session.setLearningEnabled(true);
    wireLearner(session, learner);
    if (!session.available() || !session.type("zg")) {
        report("jp: keys=zg weights_first=-", false);
        return;
    }
    const std::string top = firstOf(session);
    report("jp: keys=zg weights_first=" + (top.empty() ? "-" : top),
           top == "这个");
    report("jp: keys=zg contains=中国", rankOf(session, "中国") >= 0);
    report("jp: keys=zg china_rank=" +
               std::to_string(rankOf(session, "中国")),
           rankOf(session, "中国") == 1);
}

/// 学习优先：同一个 (串, 目标) 跨 5 个会话各选一次，
/// 由 b16/b18 的全局提位把它顶到第一条；静态序本身不动。
void checkLearnedFirst(huixin::PinyinCore &core, const std::string &keys,
                       const std::string &target,
                       const std::filesystem::path &dir) {
    std::error_code ec;
    std::filesystem::remove_all(dir, ec);
    std::filesystem::create_directories(dir, ec);
    if (ec) {
        report("jp: keys=" + keys + " learned first=-", false);
        return;
    }

    // 虚拟时钟每次前进一天，会话序号因此每次都不同。
    const auto base = std::chrono::system_clock::time_point{
        std::chrono::seconds{1796083200}};
    auto systemNow = base;

    huixin::LearnConfig config;
    config.enabled = true;
    config.dir = dir.string();
    huixin::GlobalLearner learner(config, [&systemNow] { return systemNow; });

    for (int pick = 0; pick < 5; ++pick) {
        auto session = makeSession(core);
        if (!session->available() || !session->type(keys)) {
            report("jp: keys=" + keys + " learned first=-", false);
            return;
        }
        const long rank = rankOf(*session, target);
        if (rank < 0) {
            report("jp: keys=" + keys + " learned first=-", false);
            return;
        }
        std::string text;
        if (!session->select(static_cast<std::size_t>(rank), text) ||
            text != target) {
            report("jp: keys=" + keys + " learned first=-", false);
            return;
        }
        session->tracker().settlePendingSelections(true);
        const auto clean = session->tracker().takeCleanSelections();
        if (clean.size() != 1 || clean.front().target != target) {
            report("jp: keys=" + keys + " learned first=-", false);
            return;
        }
        huixin::WeakSelection weak;
        weak.pattern = clean.front().pattern;
        weak.target = clean.front().target;
        weak.session = static_cast<std::uint64_t>(pick) + 1;
        learner.noteSelection(weak);
        systemNow += std::chrono::hours(24);
    }
    learner.flush();

    huixin::PinyinSession session(core.ime(), &core.corrector());
    session.setLearningEnabled(true);
    wireLearner(session, learner);
    if (!session.available() || !session.type(keys)) {
        report("jp: keys=" + keys + " learned first=-", false);
        return;
    }
    const std::string top = firstOf(session);
    report("jp: keys=" + keys + " learned=" + target + " first=" +
               (top.empty() ? "-" : top),
           top == target);
    report("jp: keys=" + keys + " learned=" + target + " contains=1",
           rankOf(session, target) >= 0);
}

void runScenarios(huixin::PinyinCore &core, const std::string &workDir) {
    const std::filesystem::path root(workDir);
    // 静态首选如实记录：解码层给什么就是什么。
    checkStatic(core, "zg");
    checkStatic(core, "sm");
    checkStatic(core, "shihou");
    checkStatic(core, "yinwei");
    checkStatic(core, "zhongguo");
    checkStatic(core, "zhege");
    // 简拼补档：同键低频词进表，选过一次后同串再打进前 2。
    checkContains(core, "yg", "一股");
    checkContains(core, "my", "木有");
    checkAbbrevLearned(core, "yg", "一股", root / "jianpin-abbrev");
    // 学习通道：选过 5 次之后提位。
    checkLearnedFirst(core, "zg", "这个", root / "jianpin-learn");
}

std::vector<std::string> readLines(const std::string &path) {
    std::vector<std::string> lines;
    std::ifstream input(path);
    std::string line;
    while (std::getline(input, line)) {
        if (cleanLine(line)) {
            lines.push_back(line);
        }
    }
    return lines;
}

struct Pair {
    std::string first;
    std::string second;
};

Pair pairOf(huixin::PinyinCore &core, const std::string &keys) {
    auto session = makeSession(core);
    if (!session->available() || !session->type(keys)) {
        return {};
    }
    const auto &list = session->candidates();
    return Pair{list.empty() ? std::string() : list[0].text,
                list.size() > 1 ? list[1].text : std::string()};
}

std::string pairLine(const std::string &keys, const Pair &pair) {
    return keys + "\t" + pair.first + "\t" + pair.second;
}

Pair parsePair(const std::string &line) {
    Pair out;
    std::string::size_type start = 0;
    std::string::size_type tab = line.find('\t');
    if (tab == std::string::npos) {
        return out;
    }
    start = tab + 1;
    tab = line.find('\t', start);
    out.first = line.substr(start, tab == std::string::npos
                                       ? std::string::npos
                                       : tab - start);
    if (tab == std::string::npos) {
        return out;
    }
    start = tab + 1;
    tab = line.find('\t', start);
    out.second = line.substr(start, tab == std::string::npos
                                        ? std::string::npos
                                        : tab - start);
    return out;
}

/// 清单模式：主序与基线逐条比对前两条。
int runList(huixin::PinyinCore &core, const std::string &keysPath,
            const std::string &baselinePath, const std::string &dumpPath) {
    const auto keys = readLines(keysPath);
    if (keys.empty()) {
        std::fprintf(stderr, "清单为空或打不开: %s\n", keysPath.c_str());
        return 3;
    }
    std::vector<std::string> baseline;
    if (!baselinePath.empty()) {
        baseline = readLines(baselinePath);
        if (baseline.size() != keys.size()) {
            std::fprintf(stderr, "基线条数 %zu 与清单 %zu 不一致\n",
                         baseline.size(), keys.size());
            return 3;
        }
    }
    std::ofstream dump;
    if (!dumpPath.empty()) {
        dump.open(dumpPath);
        if (!dump) {
            std::fprintf(stderr, "写不了基线: %s\n", dumpPath.c_str());
            return 3;
        }
    }

    std::size_t diffs = 0;
    for (std::size_t i = 0; i < keys.size(); ++i) {
        const Pair pair = pairOf(core, keys[i]);
        if (dump) {
            dump << pairLine(keys[i], pair) << '\n';
        }
        if (baseline.empty()) {
            std::printf("%s\n", pairLine(keys[i], pair).c_str());
            continue;
        }
        const Pair before = parsePair(baseline[i]);
        ++gTotal;
        if (before.first == pair.first && before.second == pair.second) {
            continue;
        }
        ++diffs;
        ++gFailures;
        std::printf("diff: keys=%s base=%s/%s now=%s/%s\n", keys[i].c_str(),
                    before.first.c_str(), before.second.c_str(),
                    pair.first.c_str(), pair.second.c_str());
    }
    if (!baseline.empty()) {
        std::printf("checked=%zu diffs=%zu\n",
                    static_cast<std::size_t>(gTotal), diffs);
    }
    return gFailures == 0 ? 0 : 1;
}

void usage() {
    std::fprintf(stderr,
                 "用法: huixin-jianpin-probe [--list <keys.txt> "
                 "[--baseline <tsv>] [--dump <tsv>]\n"
                 "       huixin-jianpin-probe --weights <dir>\n");
}

} // namespace

int main(int argc, char **argv) {
    // 命令行输出要能直接比对，日志只留告警。
    huixin::platform::setLogLevel(huixin::platform::LogLevel::Error);

    std::string keysPath;
    std::string baselinePath;
    std::string dumpPath;
    std::string weightsPath;
    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        if (arg == "--list" && i + 1 < argc) {
            keysPath = argv[++i];
        } else if (arg == "--baseline" && i + 1 < argc) {
            baselinePath = argv[++i];
        } else if (arg == "--dump" && i + 1 < argc) {
            dumpPath = argv[++i];
        } else if (arg == "--weights" && i + 1 < argc) {
            weightsPath = argv[++i];
        } else if (arg == "--help" || arg == "-h") {
            usage();
            return 0;
        } else {
            usage();
            return 3;
        }
    }

    // 夹具落在 build/ 下：不读用户权重，候选序可复现。
    const std::filesystem::path fixture("build/jianpin-fixture");
    std::error_code fixtureEc;
    std::filesystem::remove_all(fixture, fixtureEc);
    std::filesystem::create_directories(fixture / "learning", fixtureEc);
    if (fixtureEc) {
        std::fprintf(stderr, "夹具目录写不进去: %s\n", fixture.c_str());
        return 3;
    }
    huixin::PinyinCore core(fixture.string());
    core.setupCorrection();
    if (!core.available()) {
        std::fprintf(stderr, "词库或语言模型不可用\n");
        return 3;
    }

    if (!keysPath.empty()) {
        return runList(core, keysPath, baselinePath, dumpPath);
    }
    if (!weightsPath.empty()) {
        checkWithWeights(core, weightsPath);
    } else {
        // 学习夹具只写 build/ 下，绝不碰用户数据目录。
        runScenarios(core, "build");
    }
    std::printf("total=%d pass=%d fail=%d\n", gTotal, gTotal - gFailures,
                gFailures);
    return gFailures == 0 ? 0 : 1;
}
