// huixin-fuzzy-probe：模糊音展开与候选合并的离线断言。
// 只读词库，不碰用户配置，也不改任何文件。
// 输出固定前缀，便于 grep：
//   rule:  name=<zcs|nl|nasal> on=<0|1> keys=<k> variants=<n> first=<v> ok=<0|1>
//   merge: keys=<k> exact=<n> fuzzy=<n> first=<text> badge=<text|-> ok=<0|1>
//   perf:  expand_us=<n> max=<n> ok=<0|1>
// 退出码：0 全过，1 有失败，3 词库或语言模型不可用。

#include "core/correction.h"
#include "core/fuzzy.h"
#include "core/pinyin_core.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <fstream>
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

    runPerf();
    runTransposeChecks(core);

    std::printf("total=%d pass=%d fail=%d\n", gTotal, gTotal - gFailures,
                gFailures);
    return gFailures == 0 ? 0 : 1;
}
