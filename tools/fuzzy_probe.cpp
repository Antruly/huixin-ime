// huixin-fuzzy-probe：模糊音展开与候选合并的离线断言。
// 只读词库，不碰用户配置，也不改任何文件。
// 输出固定前缀，便于 grep：
//   rule:  name=<zcs|nl|nasal> on=<0|1> keys=<k> variants=<n> first=<v> ok=<0|1>
//   merge: keys=<k> exact=<n> fuzzy=<n> first=<text> badge=<text|-> ok=<0|1>
//   perf:  expand_us=<n> max=<n> ok=<0|1>
// 退出码：0 全过，1 有失败，3 词库或语言模型不可用。

#include "../src/correction.h"
#include "../src/fuzzy.h"
#include "../src/pinyin_core.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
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

} // namespace

int main() {
    huixin::PinyinCore core;
    if (!core.available()) {
        std::printf("fuzzy: core unavailable\n");
        return 3;
    }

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

    std::printf("total=%d pass=%d fail=%d\n", gTotal, gTotal - gFailures,
                gFailures);
    return gFailures == 0 ? 0 : 1;
}
