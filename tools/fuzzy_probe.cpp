// huixin-fuzzy-probe：模糊音展开与候选合并的离线断言。
// 只读词库，不碰用户配置，也不改任何文件。
// 输出固定前缀，便于 grep：
//   rule:  name=<zcs|nl|nasal> on=<0|1> keys=<k> variants=<n> first=<v> ok=<0|1>
//   merge: keys=<k> exact=<n> fuzzy=<n> first=<text> badge=<text|-> ok=<0|1>
//   delay: case=<name> ... ok=<0|1>
//   perf:  expand_us=<n> max=<n> ok=<0|1>
// 退出码：0 全过，1 有失败，3 词库或语言模型不可用。

#include "core/correction.h"
#include "core/fuzzy.h"
#include "core/global_learner.h"
#include "core/pinyin_core.h"
#include "probe_engine.h"

#include <algorithm>
#include <chrono>
#include <cmath>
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

bool report(const char *line, bool ok) {
    ++gTotal;
    if (!ok) {
        ++gFailures;
    }
    std::printf("%s ok=%d\n", line, ok ? 1 : 0);
    return ok;
}

bool contains(const std::vector<std::string> &items,
              std::string_view needle) {
    return std::find(items.begin(), items.end(), needle) != items.end();
}

struct RuleCase {
    const char *name;
    std::string keys;
    bool on;
    std::string expectVariant;
};

void runRuleCase(const RuleCase &testCase) {
    huixin::FuzzyOptions options;
    if (std::string_view(testCase.name) == "zcs") {
        options.zhiChiShi = testCase.on;
    } else if (std::string_view(testCase.name) == "nl") {
        options.nl = testCase.on;
    } else {
        options.nasal = testCase.on;
    }
    const auto variants = huixin::expand(testCase.keys, options);
    bool ok = !variants.empty() && variants.front() == testCase.keys;
    if (testCase.on) {
        ok = ok && variants.size() >= 2 &&
             contains(variants, testCase.expectVariant);
    } else {
        ok = ok && variants.size() == 1;
    }
    std::string line = std::string("rule: name=") + testCase.name + " on=" +
                       (testCase.on ? "1" : "0") + " keys=" + testCase.keys +
                       " variants=" + std::to_string(variants.size()) +
                       " first=" + (variants.empty() ? "-" : variants.front());
    report(line.c_str(), ok);
}

struct MergeCase {
    huixin::FuzzyOptions options;
    bool on;
    std::string keys;
    std::string expectFuzzy;
};

/// 一次合并：关时只有精确组；开时精确组逐条不变，模糊组接在后面。
void runMergeCase(huixin::PinyinSession &session, const MergeCase &testCase) {
    session.setFuzzy(testCase.options);
    session.clear();
    if (!session.type(testCase.keys)) {
        report("merge: type=failed", false);
        return;
    }
    const auto &list = session.candidates();
    std::size_t exact = 0;
    std::size_t fuzzy = 0;
    bool orderOk = true;
    bool badgeOk = true;
    bool seenFuzzy = false;
    std::vector<std::string> fuzzyTexts;
    for (const auto &candidate : list) {
        if (candidate.fuzzy) {
            ++fuzzy;
            seenFuzzy = true;
            fuzzyTexts.push_back(candidate.text);
            if (candidate.badge != "模糊") {
                badgeOk = false;
            }
        } else {
            ++exact;
            if (seenFuzzy) {
                orderOk = false;
            }
        }
    }
    bool ok = orderOk && badgeOk;
    if (testCase.on) {
        ok = ok && fuzzy > 0 && contains(fuzzyTexts, testCase.expectFuzzy);
    } else {
        ok = ok && fuzzy == 0;
    }
    const std::string first = list.empty() ? "-" : list.front().text;
    const std::string badge =
        list.empty() || list.front().badge.empty() ? "-" : list.front().badge;
    std::string line = "merge: keys=" + testCase.keys +
                       " exact=" + std::to_string(exact) +
                       " fuzzy=" + std::to_string(fuzzy) + " first=" + first +
                       " badge=" + badge;
    if (testCase.on) {
        line += " expect=" + testCase.expectFuzzy;
    }
    report(line.c_str(), ok);
}

/// 关时的精确组要逐条等于开时的前缀，精确组之间不许被模糊组插队。
bool exactPrefixSame(huixin::PinyinSession &session,
                     const huixin::FuzzyOptions &off,
                     const huixin::FuzzyOptions &on,
                     const std::string &keys) {
    session.setFuzzy(off);
    session.clear();
    session.type(keys);
    std::vector<std::string> baseline;
    for (const auto &candidate : session.candidates()) {
        baseline.push_back(candidate.text);
    }
    session.setFuzzy(on);
    session.clear();
    session.type(keys);
    std::vector<std::string> prefix;
    for (const auto &candidate : session.candidates()) {
        if (candidate.fuzzy) {
            break;
        }
        prefix.push_back(candidate.text);
    }
    if (prefix.size() > baseline.size()) {
        return false;
    }
    // 开时的精确组是关时列表的前缀，长度可因总量上限少几条。
    return std::equal(prefix.begin(), prefix.end(), baseline.begin());
}

struct VirtualClock {
    std::chrono::steady_clock::time_point now{
        std::chrono::steady_clock::time_point{}};

    void advance(std::int64_t ms) { now += std::chrono::milliseconds(ms); }
};

huixin::SessionClock clockOf(const std::shared_ptr<VirtualClock> &clock) {
    return [clock]() { return clock->now; };
}

std::unique_ptr<huixin::PinyinSession>
makeDelaySession(huixin::PinyinCore &core,
                 const std::shared_ptr<VirtualClock> &clock) {
    auto session = std::make_unique<huixin::PinyinSession>(
        core.ime(), &core.corrector(), clockOf(clock));
    session->setLearningEnabled(true);
    session->setDualTrack(false);
    session->setFuzzyDelay(true);
    huixin::FuzzyOptions zcs;
    zcs.zhiChiShi = true;
    session->setFuzzy(zcs);
    return session;
}

long findFuzzy(const huixin::PinyinSession &session,
               const std::string &text, std::string *shown = nullptr) {
    const auto &list = session.candidates();
    for (std::size_t i = 0; i < list.size(); ++i) {
        if (!list[i].fuzzy) {
            continue;
        }
        const std::string plain =
            list[i].plainText.empty() ? list[i].text : list[i].plainText;
        if (text.empty() || plain == text) {
            if (shown) {
                *shown = list[i].text;
            }
            return static_cast<long>(i);
        }
    }
    return -1;
}

std::size_t countFuzzy(const huixin::PinyinSession &session) {
    const auto &list = session.candidates();
    return static_cast<std::size_t>(std::count_if(
        list.begin(), list.end(),
        [](const huixin::Candidate &candidate) { return candidate.fuzzy; }));
}

bool textContains(const huixin::PinyinSession &session,
                  const std::string &needle) {
    const auto &list = session.candidates();
    for (const auto &candidate : list) {
        if (candidate.text.find(needle) != std::string::npos) {
            return true;
        }
    }
    return false;
}

/// B325 延迟模糊：首轮严格、停顿 / 翻页 / 重复尝试后追加带标注模糊候选、
/// 开关关系、选中上屏与学习来源标记。
void runDelayChecks(huixin::PinyinCore &core) {
    using namespace huixin;

    // 1. 立刻查 zhiti：严格候选，无模糊、无标注；首条与关模糊时一致。
    {
        auto clock = std::make_shared<VirtualClock>();
        auto session = makeDelaySession(core, clock);
        if (!session->type("zhiti")) {
            report("delay: case=immediate type=0", false);
        } else {
            const auto &list = session->candidates();
            const std::string first =
                list.empty() ? std::string("-") : list.front().text;
            const bool ok = !list.empty() && list.front().text == "肢体" &&
                            countFuzzy(*session) == 0 &&
                            !textContains(*session, "(zi)") &&
                            session->fuzzyDelayPending() &&
                            !session->fuzzyDelayedRevealed();
            report(("delay: case=immediate keys=zhiti first=" + first +
                    " fuzzy=0")
                       .c_str(),
                   ok);
        }
    }

    // 2. 停顿 1 秒后查：字体出现且带 (zi) 标注；首条仍严格候选。
    {
        auto clock = std::make_shared<VirtualClock>();
        auto session = makeDelaySession(core, clock);
        session->type("zhiti");
        const auto &before = session->candidates();
        const std::string strictFirst =
            before.empty() ? std::string() : before.front().text;
        clock->advance(kFuzzyDelayPause.count());
        const long rank = findFuzzy(*session, "字体");
        std::string shown;
        findFuzzy(*session, "字体", &shown);
        const auto &list = session->candidates();
        const std::string first =
            list.empty() ? std::string("-") : list.front().text;
        const bool ok = rank >= 0 && rank <= 2 && first == strictFirst &&
                        shown == "字(zi)体" &&
                        session->fuzzyDelayedRevealed();
        report(("delay: case=pause keys=zhiti first=" + first +
                " fuzzy_rank=" + std::to_string(rank) + " shown=" +
                (shown.empty() ? "-" : shown))
                   .c_str(),
               ok);
    }

    // 3. 权重高时模糊候选可往前挪，但不能改首条。
    {
        auto clock = std::make_shared<VirtualClock>();
        auto session = makeDelaySession(core, clock);
        session->setGlobalLookup([](std::string_view pattern,
                                    std::string_view target) {
            return pattern == "zhiti" && target == "字体" ? 0.9 : 0.0;
        });
        session->type("zhiti");
        const std::string strictFirst = session->candidates().front().text;
        clock->advance(kFuzzyDelayPause.count());
        const long rank = findFuzzy(*session, "字体");
        const std::string first = session->candidates().front().text;
        const bool ok = rank >= 1 && rank <= 2 && first == strictFirst;
        report(("delay: case=weight keys=zhiti first=" + first +
                " fuzzy_rank=" + std::to_string(rank))
                   .c_str(),
               ok);
    }

    // 4. 翻页触发。
    {
        auto clock = std::make_shared<VirtualClock>();
        auto session = makeDelaySession(core, clock);
        session->type("zhiti");
        const bool before = countFuzzy(*session) == 0;
        const bool triggered = session->noteFuzzyPageTurn();
        const bool after = findFuzzy(*session, "字体") >= 0 &&
                           textContains(*session, "(zi)");
        report(("delay: case=page keys=zhiti triggered=" +
                std::to_string(triggered ? 1 : 0) +
                " annotated=" + std::to_string(after ? 1 : 0))
                   .c_str(),
               before && triggered && after);
    }

    // 5. 同串放弃后重打第 2 次触发；退格重打也触发。
    {
        auto clock = std::make_shared<VirtualClock>();
        auto session = makeDelaySession(core, clock);
        session->type("zhiti");
        session->clear();
        session->type("zhiti");
        const bool retyped = findFuzzy(*session, "字体") >= 0 &&
                             textContains(*session, "(zi)");
        report(("delay: case=repeat_clear keys=zhiti annotated=" +
                std::to_string(retyped ? 1 : 0))
                   .c_str(),
               retyped);
    }
    {
        auto clock = std::make_shared<VirtualClock>();
        auto session = makeDelaySession(core, clock);
        session->type("zhiti");
        session->backspace();
        session->type("i");
        const bool retyped = findFuzzy(*session, "字体") >= 0 &&
                             textContains(*session, "(zi)");
        report(("delay: case=repeat_backspace keys=zhiti annotated=" +
                std::to_string(retyped ? 1 : 0))
                   .c_str(),
               retyped);
    }

    // 6. 开关关系：FuzzyDelay=false 回到旧的立即追加、纯文本；
    // 模糊规则全关时，延迟开也不出任何模糊候选。
    {
        auto clock = std::make_shared<VirtualClock>();
        auto session = makeDelaySession(core, clock);
        session->setFuzzyDelay(false);
        session->resetSession();
        session->type("zhiti");
        const long rank = findFuzzy(*session, "字体");
        const bool plainOnly = rank >= 0 && !textContains(*session, "(zi)");
        // 停顿 / 翻页 / 重打都不改变旧口径，也不产生延迟标注。
        clock->advance(kFuzzyDelayPause.count());
        session->noteFuzzyPageTurn();
        const bool stillPlain = !textContains(*session, "(zi)") &&
                                findFuzzy(*session, "字体") >= 0;
        report(("delay: case=switch_off keys=zhiti legacy_rank=" +
                std::to_string(rank) +
                " annotated=" + std::to_string(stillPlain ? 0 : 1))
                   .c_str(),
               plainOnly && stillPlain);
    }
    {
        auto clock = std::make_shared<VirtualClock>();
        auto session = makeDelaySession(core, clock);
        session->setFuzzy(FuzzyOptions{});
        session->resetSession();
        session->type("zhiti");
        clock->advance(kFuzzyDelayPause.count());
        const bool paused = countFuzzy(*session) == 0;
        session->noteFuzzyPageTurn();
        const bool paged = countFuzzy(*session) == 0;
        session->clear();
        session->type("zhiti");
        const bool repeated = countFuzzy(*session) == 0;
        report(("delay: case=switch_on_rules_off keys=zhiti fuzzy=0 "
                "pause=" + std::to_string(paused ? 0 : 1) +
                " page=" + std::to_string(paged ? 0 : 1) +
                " repeat=" + std::to_string(repeated ? 0 : 1))
                   .c_str(),
               paused && paged && repeated);
    }

    // 7. 选模糊候选：上屏纯文本、学习记 fuzzy 来源，遵守 1 s 干净窗口；
    // 窗口内退格作废。
    {
        auto clock = std::make_shared<VirtualClock>();
        auto session = makeDelaySession(core, clock);
        session->type("zhiti");
        clock->advance(kFuzzyDelayPause.count());
        const auto &list = session->candidates();
        std::size_t pick = list.size();
        for (std::size_t i = 0; i < list.size(); ++i) {
            if (list[i].fuzzy &&
                (list[i].plainText.empty() ? list[i].text
                                           : list[i].plainText) == "字体") {
                pick = i;
                break;
            }
        }
        std::string committed;
        bool complete = false;
        const bool selected =
            pick < list.size() &&
            session->select(pick, committed, &complete) && complete &&
            committed == "字体";
        const bool pending = session->tracker().pendingSelectionCount() == 1;
        clock->advance(1000);
        const auto clean = session->tracker().takeCleanSelections();
        const bool cleanOk = clean.size() == 1 &&
                             clean[0].pattern == "zhiti" &&
                             clean[0].target == "字体" &&
                             clean[0].source == "fuzzy";
        bool learned = false;
        std::string source;
        if (cleanOk) {
            const std::filesystem::path dir =
                std::filesystem::temp_directory_path() /
                "huixin-fuzzy-probe-b325-learner";
            std::filesystem::remove_all(dir);
            {
                LearnConfig config;
                config.enabled = true;
                config.dir = dir.string();
                GlobalLearner learner(config);
                WeakSelection weak;
                weak.pattern = clean[0].pattern;
                weak.target = clean[0].target;
                weak.session = clean[0].session;
                weak.leading = clean[0].leading;
                weak.sibling = clean[0].sibling;
                weak.primary = clean[0].primary;
                weak.source = clean[0].source;
                learner.noteSelection(weak);
                learner.flush();
                const auto record = learner.find("zhiti", "字体");
                learned = record.has_value() && record->source == "fuzzy";
                if (record) {
                    source = record->source;
                }
            }
            std::filesystem::remove_all(dir);
        }
        report(("delay: case=select commit=" +
                (committed.empty() ? "-" : committed) + " complete=" +
                std::to_string(complete ? 1 : 0) + " pending=" +
                std::to_string(pending ? 1 : 0) + " clean=" +
                std::to_string(cleanOk ? 1 : 0) + " source=" +
                (source.empty() ? "-" : source))
                   .c_str(),
               selected && pending && cleanOk && learned);
    }
    {
        auto clock = std::make_shared<VirtualClock>();
        auto session = makeDelaySession(core, clock);
        session->type("zhiti");
        clock->advance(kFuzzyDelayPause.count());
        const long fuzzyRank = findFuzzy(*session, "字体");
        std::string text;
        bool complete = false;
        const bool selected =
            fuzzyRank >= 0 &&
            session->select(static_cast<std::size_t>(fuzzyRank), text,
                            &complete);
        session->backspace();
        clock->advance(1000);
        const auto clean = session->tracker().takeCleanSelections();
        const bool dropped = clean.empty();
        report(("delay: case=select_backspace_void commit=" +
                (text.empty() ? "-" : text) + " kept=" +
                std::to_string(clean.size()))
                   .c_str(),
               selected && complete && text == "字体" && dropped);
    }
}


void runPerf() {
    using Clock = std::chrono::steady_clock;
    huixin::FuzzyOptions options;
    options.zhiChiShi = true;
    options.nl = true;
    options.nasal = true;
    const std::vector<std::string> keys = {
        "zhangshang", "nongliang", "xinxiang", "sanliang", "zhiheng",
        "zhangshangzhangshang", "shipinshipinshipin"};
    std::size_t expansions = 0;
    std::int64_t totalUs = 0;
    std::int64_t maxUs = 0;
    constexpr int kRounds = 200;
    for (int round = 0; round < kRounds; ++round) {
        for (const auto &key : keys) {
            const auto start = Clock::now();
            const auto variants = huixin::expand(key, options);
            const auto elapsed =
                std::chrono::duration_cast<std::chrono::microseconds>(
                    Clock::now() - start)
                    .count();
            expansions += variants.size();
            totalUs += elapsed;
            maxUs = std::max<std::int64_t>(maxUs, elapsed);
        }
    }
    const std::int64_t calls =
        static_cast<std::int64_t>(kRounds * keys.size());
    const std::int64_t average = calls > 0 ? totalUs / calls : 0;
    // 一次展开在微秒量级；上限给得宽，只挡住数量级退化。
    const bool ok = average <= 200 && maxUs <= 5000 && expansions > 0;
    std::string line = "perf: expand_us=" + std::to_string(average) +
                       " max=" + std::to_string(maxUs);
    report(line.c_str(), ok);
}


/// 相邻换位（transposition）回归：jaing → jiang、zhnogguo → zhongguo，
/// 正常串不受影响；并跑 112 条 keys 的延迟分位数。
void runTransposeChecks(huixin::PinyinCore &core) {
    huixin::PinyinSession session(core.ime(), &core.corrector());
    huixin::PinyinSession plain(core.ime(), nullptr);

    const auto typeInto = [](huixin::PinyinSession &target,
                             const std::string &keys) {
        target.clear();
        return target.type(keys);
    };

    // 1. jaing：首条是 jiang 的常见词，带纠错标记，source 是换位后的 jiang。
    const bool jiangSwaps =
        huixin::Corrector::transpositions("jaing", 8).size() >= 1 &&
        huixin::Corrector::transpositions("jaing", 8).front() == "jiang";
    report(("transpose: keys=jaing swaps_to_jiang=" +
            std::to_string(jiangSwaps ? 1 : 0))
               .c_str(),
           jiangSwaps);

    const std::vector<std::string> jiangWords = {
        "将", "江", "奖", "讲", "降", "强", "蒋", "酱", "匠", "僵", "姜"};
    bool jaingOk = typeInto(session, "jaing");
    const auto &jaingList = session.candidates();
    const bool jaingHasTop =
        !jaingList.empty() && jaingList.front().correction &&
        jaingList.front().source.rfind("jiang", 0) == 0 &&
        contains(jiangWords, jaingList.front().text);
    std::size_t jiangCount = 0;
    for (const auto &candidate : jaingList) {
        if (candidate.correction &&
            candidate.source.rfind("jiang", 0) == 0 &&
            contains(jiangWords, candidate.text)) {
            ++jiangCount;
        }
    }
    jaingOk = jaingOk && jaingHasTop && jiangCount >= 2;
    const std::string jaingFirst =
        jaingList.empty() ? "-" : jaingList.front().text;
    const std::string jaingRule =
        jaingList.empty() || jaingList.front().rule.empty()
            ? "-"
            : jaingList.front().rule;
    report(("transpose: keys=jaing first=" + jaingFirst +
            " rule=" + jaingRule + " jiang_words=" +
            std::to_string(jiangCount))
               .c_str(),
           jaingOk);

    // 2. zhnogguo：首条 中国，带纠错标记。
    bool zhnogOk = typeInto(session, "zhnogguo");
    const auto &zhnogList = session.candidates();
    const bool zhnogTop =
        !zhnogList.empty() && zhnogList.front().text == "中国" &&
        zhnogList.front().correction &&
        zhnogList.front().source.rfind("zhongguo", 0) == 0;
    zhnogOk = zhnogOk && zhnogTop;
    report(("transpose: keys=zhnogguo first=" +
            (zhnogList.empty() ? std::string("-") : zhnogList.front().text) +
            " correction=" +
            std::to_string(!zhnogList.empty() &&
                                   zhnogList.front().correction
                               ? 1
                               : 0))
               .c_str(),
           zhnogOk);

    // 3. 正常输入原样：开纠错与关纠错候选逐条一致。
    const auto sameList = [&](const std::string &keys) {
        if (!typeInto(session, keys)) {
            return false;
        }
        const auto &withCorrection = session.candidates();
        std::vector<huixin::Candidate> left = withCorrection;
        if (!typeInto(plain, keys)) {
            return false;
        }
        const auto &without = plain.candidates();
        if (left.size() != without.size()) {
            return false;
        }
        for (std::size_t i = 0; i < left.size(); ++i) {
            if (left[i].text != without[i].text ||
                left[i].correction != without[i].correction ||
                left[i].rule != without[i].rule) {
                return false;
            }
        }
        return true;
    };
    const bool jianSame = sameList("jian");
    const bool separatorsSame =
        sameList("shi'jian") && sameList("xi'an");
    const std::string jianFirst = [&] {
        typeInto(session, "jian");
        const auto &list = session.candidates();
        return list.empty() ? std::string("-") : list.front().text;
    }();
    report(("transpose: keys=jian first=" + jianFirst +
            " unaffected=" + std::to_string(jianSame ? 1 : 0))
               .c_str(),
           jianSame);
    report(("transpose: keys=shi'jian,xi'an unaffected=" +
            std::to_string(separatorsSame ? 1 : 0))
               .c_str(),
           separatorsSame);

    // 4. 112 条 keys 循环的延迟分位数（只看顺序与量级，不拿忙机单次读数卡死）。
    std::vector<std::string> perfKeys;
#ifdef HUIXIN_SOURCE_DIR
    std::ifstream input(std::string(HUIXIN_SOURCE_DIR) +
                        "/tests/jianpin/keys.txt");
#else
    std::ifstream input("tests/jianpin/keys.txt");
#endif
    std::string line;
    while (std::getline(input, line) && perfKeys.size() < 112) {
        while (!line.empty() &&
               (line.back() == '\r' || line.back() == ' ')) {
            line.pop_back();
        }
        if (!line.empty()) {
            perfKeys.push_back(line);
        }
    }
    using Clock = std::chrono::steady_clock;
    std::vector<double> samples;
    constexpr int kRounds = 10;
    if (perfKeys.size() == 112) {
        for (int round = 0; round < kRounds; ++round) {
            for (const auto &key : perfKeys) {
                const auto start = Clock::now();
                session.clear();
                session.type(key);
                (void)session.candidates();
                samples.push_back(
                    std::chrono::duration<double, std::micro>(Clock::now() -
                                                              start)
                        .count());
            }
        }
        std::sort(samples.begin(), samples.end());
        const auto percentile = [&samples](int p) {
            const double raw = std::ceil(static_cast<double>(p) / 100.0 *
                                         static_cast<double>(samples.size()));
            std::size_t index =
                raw <= 0 ? 0 : static_cast<std::size_t>(raw) - 1;
            if (index >= samples.size()) {
                index = samples.size() - 1;
            }
            return samples[index];
        };
        const double p50 = percentile(50);
        const double p95 = percentile(95);
        const double p99 = percentile(99);
        const bool perfOk = p95 <= 50000.0 && p99 <= 200000.0;
        char buffer[256];
        std::snprintf(buffer, sizeof(buffer),
                      "transpose: perf keys=%zu samples=%zu p50_us=%.1f "
                      "p95_us=%.1f p99_us=%.1f",
                      perfKeys.size(), samples.size(), p50, p95, p99);
        report(buffer, perfOk);
    } else {
        report("transpose: perf keys=112 load_failed", false);
    }
}

} // namespace

int main() {
    huixin::PinyinCore core;
    if (!core.available()) {
        std::printf("fuzzy: core unavailable\n");
        return 3;
    }
    core.setupCorrection();

    // 1. 单条规则：关时只剩原串，开时首条仍是原串且含目标写法。
    const std::vector<RuleCase> rules = {
        {"zcs", "zongguo", false, {}},
        {"zcs", "zongguo", true, "zhongguo"},
        {"nl", "liang", false, {}},
        {"nl", "liang", true, "niang"},
        {"nasal", "xin", false, {}},
        {"nasal", "xin", true, "xing"},
    };
    for (const auto &testCase : rules) {
        runRuleCase(testCase);
    }

    // 2. 合并：精确组在前且不改顺序，模糊组追加在后并带标记。
    huixin::PinyinSession session(core.ime(), &core.corrector());
    huixin::FuzzyOptions off;
    huixin::FuzzyOptions zcs;
    zcs.zhiChiShi = true;
    huixin::FuzzyOptions nl;
    nl.nl = true;
    huixin::FuzzyOptions nasal;
    nasal.nasal = true;

    runMergeCase(session, MergeCase{off, false, "zongguo", {}});
    runMergeCase(session, MergeCase{zcs, true, "zongguo", "中国"});
    runMergeCase(session, MergeCase{off, false, "liang", {}});
    runMergeCase(session, MergeCase{nl, true, "liang", "娘"});
    runMergeCase(session, MergeCase{off, false, "xin", {}});
    runMergeCase(session, MergeCase{nasal, true, "xin", "星"});

    // 3. 精确组与关时逐条一致。
    const bool prefixZcs = exactPrefixSame(session, off, zcs, "zongguo");
    const bool prefixNl = exactPrefixSame(session, off, nl, "liang");
    const bool prefixNasal = exactPrefixSame(session, off, nasal, "xin");
    std::string line = "merge: keys=zongguo,liang,xin exact_prefix_same=" +
                       std::to_string(prefixZcs ? 1 : 0) +
                       std::to_string(prefixNl ? 1 : 0) +
                       std::to_string(prefixNasal ? 1 : 0);
    report(line.c_str(), prefixZcs && prefixNl && prefixNasal);

    // 3.1 模糊候选可以选中上屏，学习记的是用户实际敲的串。
    session.setFuzzy(zcs);
    session.clear();
    session.type("zongguo");
    const auto &pickList = session.candidates();
    std::size_t pickIndex = pickList.size();
    for (std::size_t i = 0; i < pickList.size(); ++i) {
        if (pickList[i].fuzzy && pickList[i].text == "中国") {
            pickIndex = i;
            break;
        }
    }
    std::string picked;
    bool pickedComplete = false;
    const bool pickedOk =
        pickIndex < pickList.size() &&
        session.select(pickIndex, picked, &pickedComplete) &&
        pickedComplete && picked == "中国";
    report("merge: select_fuzzy=中国", pickedOk);

    // 4. 非 ASCII 原样返回。
    const auto nonAscii = huixin::expand("zhong国", zcs);
    report("rule: name=ascii on=1 keys=zhong国 variants=1 first=zhong国",
           nonAscii.size() == 1 && nonAscii.front() == "zhong国");

    // 5. 展开写法上限 8 条，首条是原串。
    const auto wide = huixin::expand("zhangshangnen", huixin::FuzzyOptions{
                                                    true, true, true});
    report("rule: name=zcs on=1 keys=zhangshangnen variants=8 first=zhangshangnen",
           wide.size() <= 8 && !wide.empty() && wide.front() == "zhangshangnen");

    {
        const std::filesystem::path root =
            std::filesystem::temp_directory_path() /
            "huixin-fuzzy-probe-b325";
        std::filesystem::remove_all(root);
        std::filesystem::create_directories(root / "xdg-data");
        // 纠错器的学习目标读 XDG 数据目录；指到临时目录，别读用户数据。
        std::string oldData;
        std::string oldConfig;
        bool hadData = false;
        bool hadConfig = false;
        if (const char *value = std::getenv("XDG_DATA_HOME")) {
            hadData = true;
            oldData = value;
        }
        if (const char *value = std::getenv("XDG_CONFIG_HOME")) {
            hadConfig = true;
            oldConfig = value;
        }
        ::setenv("XDG_DATA_HOME", (root / "xdg-data").c_str(), 1);
        ::setenv("XDG_CONFIG_HOME", (root / "xdg-config").c_str(), 1);
        std::filesystem::create_directories(root / "xdg-config");
        {
            huixin::PinyinCore delayCore((root / "data").string());
            if (!delayCore.available()) {
                report("delay: case=core_available", false);
            } else {
                delayCore.setupCorrection();
                runDelayChecks(delayCore);
            }
            // 引擎级翻页：真实 keyEvent 按 `=` 触发并展示带标注模糊候选。
            probe::ProbeEngine engine;
            probe::ProbeInputContext context;
            probe::RawConfig raw;
            raw["FuzzyZhiChiShi"] = "True";
            engine.setConfig(raw);
            for (const char letter : std::string("zhiti")) {
                engine.keyEvent(context,
                                static_cast<huixin::KeySym>(letter));
            }
            const std::string first = context.panel.textAt(0);
            const bool beforeFuzzy =
                first == "肢体" &&
                context.panel.textAt(2).find("(zi)") == std::string::npos;
            const bool filtered = engine.keyEvent(context, probe::kKeyEqual);
            std::string annotated;
            for (int i = 0; i < context.panel.size(); ++i) {
                const std::string text = context.panel.textAt(i);
                if (text.find("(zi)") != std::string::npos) {
                    annotated = text;
                    break;
                }
            }
            report(("delay: case=page_engine keys=zhiti first=" + first +
                    " filtered=" + std::to_string(filtered ? 1 : 0) +
                    " shown=" + (annotated.empty() ? "-" : annotated))
                       .c_str(),
                   beforeFuzzy && filtered && annotated == "字(zi)体");
        }
        if (hadData) {
            ::setenv("XDG_DATA_HOME", oldData.c_str(), 1);
        } else {
            ::unsetenv("XDG_DATA_HOME");
        }
        if (hadConfig) {
            ::setenv("XDG_CONFIG_HOME", oldConfig.c_str(), 1);
        } else {
            ::unsetenv("XDG_CONFIG_HOME");
        }
        std::filesystem::remove_all(root);
    }
    runPerf();
    runTransposeChecks(core);

    std::printf("total=%d pass=%d fail=%d\n", gTotal, gTotal - gFailures,
                gFailures);
    return gFailures == 0 ? 0 : 1;
}
