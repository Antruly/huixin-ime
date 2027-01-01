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
#include "core/session_rank.h"
#include "core/typo_fix.h"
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
#include <tuple>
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
    bool labelOk = true;
    bool seenFuzzy = false;
    std::vector<std::string> fuzzyTexts;
    for (std::size_t i = 0; i < list.size(); ++i) {
        const auto &candidate = list[i];
        if (candidate.fuzzy) {
            ++fuzzy;
            seenFuzzy = true;
            fuzzyTexts.push_back(candidate.text);
            if (candidate.badge != "模糊") {
                badgeOk = false;
            }
            // 显示层不拼「模」字，只留序号。
            if (huixin::candidateLabel(i, candidate.badge).find("模") !=
                std::string::npos) {
                labelOk = false;
            }
        } else {
            ++exact;
            if (seenFuzzy) {
                orderOk = false;
            }
        }
    }
    bool ok = orderOk && badgeOk && labelOk;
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
    session->setCharPinyin(&core.charPinyin());
    session->setWordIndex(&core.wordIndex());
    session->setAbbrevIndex(&core.abbrevIndex());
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

std::size_t countTypoFix(const huixin::PinyinSession &session) {
    const auto &list = session.candidates();
    return static_cast<std::size_t>(std::count_if(
        list.begin(), list.end(),
        [](const huixin::Candidate &candidate) { return candidate.typoFix; }));
}

/// 显示标签不含「模」，内部 badge 仍是「模糊」。
bool fuzzyLabelOk(const huixin::PinyinSession &session) {
    const auto &list = session.candidates();
    for (std::size_t i = 0; i < list.size(); ++i) {
        if (!list[i].fuzzy) {
            continue;
        }
        if (list[i].badge != "模糊") {
            return false;
        }
        if (huixin::candidateLabel(i, list[i].badge).find("模") !=
            std::string::npos) {
            return false;
        }
    }
    return true;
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

    // 2. 停顿 1 秒不出现；2 秒后只出现 1 条带 (zi) 标注的模糊候选，
    //    位置在第 2 或第 3 位（index 1/2），首条仍严格候选。
    {
        auto clock = std::make_shared<VirtualClock>();
        auto session = makeDelaySession(core, clock);
        session->type("zhiti");
        const auto &before = session->candidates();
        const std::string strictFirst =
            before.empty() ? std::string() : before.front().text;
        clock->advance(1000);
        const bool early = countFuzzy(*session) == 0 &&
                           !session->fuzzyDelayedRevealed();
        clock->advance(kFuzzyDelayPause.count() - 1000);
        std::string shown;
        const long rank = findFuzzy(*session, "字体", &shown);
        const auto &list = session->candidates();
        const std::string first =
            list.empty() ? std::string("-") : list.front().text;
        const std::size_t added = countFuzzy(*session);
        const bool ok = early && added == 1 && rank >= 1 && rank <= 2 &&
                        first == strictFirst && shown == "字(zi)体" &&
                        fuzzyLabelOk(*session) &&
                        session->fuzzyDelayedRevealed();
        report(("delay: case=pause keys=zhiti early=0 added=" +
                std::to_string(added) + " fuzzy_rank=" +
                std::to_string(rank) + " first=" + first + " shown=" +
                (shown.empty() ? "-" : shown))
                   .c_str(),
               ok);
    }

    // 3. 权重高时模糊候选可往前挪，仍不能改首条，也只出一条。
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
        const std::size_t added = countFuzzy(*session);
        const bool ok = added == 1 && rank >= 1 && rank <= 2 &&
                        first == strictFirst && fuzzyLabelOk(*session);
        report(("delay: case=weight keys=zhiti first=" + first +
                " added=" + std::to_string(added) + " fuzzy_rank=" +
                std::to_string(rank))
                   .c_str(),
               ok);
    }

    // 4. 翻页触发：同样只加 1 条，位置 index 1/2。
    {
        auto clock = std::make_shared<VirtualClock>();
        auto session = makeDelaySession(core, clock);
        session->type("zhiti");
        const bool before = countFuzzy(*session) == 0;
        const bool triggered = session->noteFuzzyPageTurn();
        const long rank = findFuzzy(*session, "字体");
        const std::size_t added = countFuzzy(*session);
        const bool after = rank >= 1 && rank <= 2 && added == 1 &&
                           textContains(*session, "(zi)") &&
                           fuzzyLabelOk(*session);
        report(("delay: case=page keys=zhiti triggered=" +
                std::to_string(triggered ? 1 : 0) +
                " added=" + std::to_string(added) + " fuzzy_rank=" +
                std::to_string(rank) +
                " annotated=" + std::to_string(after ? 1 : 0))
                   .c_str(),
               before && triggered && after);
    }

    // 5. 同串放弃后重打第 2 次触发；退格重打也触发。都只加 1 条。
    {
        auto clock = std::make_shared<VirtualClock>();
        auto session = makeDelaySession(core, clock);
        session->type("zhiti");
        session->clear();
        session->type("zhiti");
        const std::size_t added = countFuzzy(*session);
        const bool retyped = findFuzzy(*session, "字体") >= 0 &&
                             textContains(*session, "(zi)") && added == 1 &&
                             fuzzyLabelOk(*session);
        report(("delay: case=repeat_clear keys=zhiti added=" +
                std::to_string(added) + " annotated=" +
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
        const std::size_t added = countFuzzy(*session);
        const bool retyped = findFuzzy(*session, "字体") >= 0 &&
                             textContains(*session, "(zi)") && added == 1 &&
                             fuzzyLabelOk(*session);
        report(("delay: case=repeat_backspace keys=zhiti added=" +
                std::to_string(added) + " annotated=" +
                std::to_string(retyped ? 1 : 0))
                   .c_str(),
               retyped);
    }

    // 5.1 shiba：完整匹配优先（只吃 shi 的「是」不在第 1）+ 模糊只留
    //     1 条最合适，落在 index 1/2，标注保留、标签不带「模」。
    {
        auto clock = std::make_shared<VirtualClock>();
        auto session = makeDelaySession(core, clock);
        session->type("shiba");
        const auto &strict = session->candidates();
        const std::string firstStrict =
            strict.empty() ? std::string("-") : strict.front().text;
        const bool strictOk =
            countFuzzy(*session) == 0 && !strict.empty() &&
            strict.front().text != "是" &&
            textConsumesKeys(strict.front().plainText.empty()
                                 ? strict.front().text
                                 : strict.front().plainText,
                             "shiba", core.charPinyin());
        clock->advance(1000);
        const bool early = countFuzzy(*session) == 0;
        clock->advance(kFuzzyDelayPause.count() - 1000);
        const auto &list = session->candidates();
        const std::size_t added = countFuzzy(*session);
        long fuzzyRank = -1;
        std::string shown;
        std::string fuzzyBadge;
        for (std::size_t i = 0; i < list.size(); ++i) {
            if (list[i].fuzzy) {
                fuzzyRank = static_cast<long>(i);
                shown = list[i].text;
                fuzzyBadge = list[i].badge;
                break;
            }
        }
        const std::string first =
            list.empty() ? std::string("-") : list.front().text;
        const bool labelOk = fuzzyBadge == "模糊" && fuzzyLabelOk(*session);
        // 普通解码候选里，部分消费的不得排在完整消费之前；
        // 纠错补词、模糊与常错提示按各自落位规则，不参与这条。
        bool fullBeforePartial = true;
        bool seenPartial = false;
        for (const auto &candidate : list) {
            if (candidate.fuzzy || candidate.correction ||
                candidate.typoFix) {
                continue;
            }
            const std::string plain = candidate.plainText.empty()
                                          ? candidate.text
                                          : candidate.plainText;
            const bool full =
                textConsumesKeys(plain, "shiba", core.charPinyin());
            if (!full) {
                seenPartial = true;
            } else if (seenPartial) {
                fullBeforePartial = false;
            }
        }
        const bool ok = strictOk && early && added == 1 && fuzzyRank >= 1 &&
                        fuzzyRank <= 2 &&
                        shown.find("(si)") != std::string::npos &&
                        first != "是" && labelOk && fullBeforePartial;
        report(("delay: case=shiba keys=shiba early=0 added=" +
                std::to_string(added) + " fuzzy_rank=" +
                std::to_string(fuzzyRank) + " first=" + first +
                " strict_first=" + firstStrict + " shown=" +
                (shown.empty() ? "-" : shown) + " full_order=" +
                std::to_string(fullBeforePartial ? 1 : 0))
                   .c_str(),
               ok);
    }

    // 6. 开关关系：FuzzyDelay=false 回到旧的立即追加、纯文本，但同样只剩
    //    1 条最合适的模糊候选，标签不带「模」。
    //    模糊规则全关时，延迟开也不出任何模糊候选。
    {
        auto clock = std::make_shared<VirtualClock>();
        auto session = makeDelaySession(core, clock);
        session->setFuzzyDelay(false);
        session->resetSession();
        session->type("zhiti");
        const long rank = findFuzzy(*session, "字体");
        const std::size_t added = countFuzzy(*session);
        const bool plainOnly = rank >= 0 && added == 1 &&
                               !textContains(*session, "(zi)") &&
                               fuzzyLabelOk(*session);
        // 停顿 / 翻页 / 重打都不改变旧口径，也不产生延迟标注。
        clock->advance(kFuzzyDelayPause.count());
        session->noteFuzzyPageTurn();
        const std::size_t stillAdded = countFuzzy(*session);
        const bool stillPlain = !textContains(*session, "(zi)") &&
                                findFuzzy(*session, "字体") >= 0 &&
                                stillAdded == 1 && fuzzyLabelOk(*session);
        report(("delay: case=switch_off keys=zhiti added=" +
                std::to_string(added) + " legacy_rank=" +
                std::to_string(rank) + " annotated=" +
                std::to_string(stillPlain ? 0 : 1))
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


/// B326 常错表：退格改对的纠正对、阈值 2、2 秒停顿提示、开关与选中。
std::unique_ptr<huixin::PinyinSession>
makeTypoSession(huixin::PinyinCore &core,
                const std::shared_ptr<VirtualClock> &clock) {
    auto session = std::make_unique<huixin::PinyinSession>(
        core.ime(), &core.corrector(), clockOf(clock));
    session->setLearningEnabled(true);
    session->setDualTrack(false);
    session->setCharPinyin(&core.charPinyin());
    session->setWordIndex(&core.wordIndex());
    session->setAbbrevIndex(&core.abbrevIndex());
    session->setTypoFixStore(&core.typoFix());
    session->setFuzzyDelay(true);
    return session;
}

long findTypoFix(huixin::PinyinSession &session, std::string *plain = nullptr,
                 std::string *shown = nullptr) {
    const auto &list = session.candidates();
    for (std::size_t i = 0; i < list.size(); ++i) {
        if (!list[i].typoFix) {
            continue;
        }
        if (plain) {
            *plain = list[i].plainText;
        }
        if (shown) {
            *shown = list[i].text;
        }
        return static_cast<long>(i);
    }
    return -1;
}

/// 模拟一次 pingyin 退格回 ping、改成 yin 上屏拼音的纠正。
bool learnTypoPair(huixin::PinyinCore &core,
                   const std::shared_ptr<VirtualClock> &clock,
                   const std::string &wrongKeys,
                   const std::string &rightKeys,
                   const std::string &rightText,
                   std::size_t backspaces = 4) {
    auto session = makeTypoSession(core, clock);
    if (!session->type(wrongKeys)) {
        return false;
    }
    for (std::size_t i = 0; i < backspaces; ++i) {
        if (!session->backspace()) {
            return false;
        }
    }
    const std::string remain = session->keys();
    if (!remain.empty() && rightKeys.rfind(remain, 0) == 0) {
        if (!session->type(
                std::string_view(rightKeys).substr(remain.size()))) {
            return false;
        }
    } else {
        session->clear();
        if (!session->type(rightKeys)) {
            return false;
        }
    }
    const auto &list = session->candidates();
    std::size_t pick = list.size();
    for (std::size_t i = 0; i < list.size(); ++i) {
        if (list[i].text == rightText && !list[i].typoFix) {
            pick = i;
            break;
        }
    }
    if (pick >= list.size()) {
        return false;
    }
    std::string text;
    bool complete = false;
    if (!session->select(pick, text, &complete) || !complete ||
        text != rightText) {
        return false;
    }
    session->clear();
    clock->advance(1000);
    session->tracker().settlePendingTypoFixes(false);
    return true;
}

void runTypoFixChecks(huixin::PinyinCore &core,
                      const std::filesystem::path &dataRoot) {
    using namespace huixin;

    // 1. 第一次退格改对只记 count=1，未达阈值不提示。
    const auto clock1 = std::make_shared<VirtualClock>();
    const bool learned1 =
        learnTypoPair(core, clock1, "pingyin", "pinyin", "拼音");
    const std::size_t count1 =
        core.typoFix().countOf("pingyin", "pinyin", "拼音");
    bool prompt1 = false;
    {
        auto session = makeTypoSession(core, clock1);
        session->type("pingyin");
        clock1->advance(kTypoFixDelay.count());
        prompt1 = findTypoFix(*session) >= 0;
    }
    report(("typo_fix: case=learn_once wrong=pingyin right=pinyin text=拼音 "
            "count=" +
            std::to_string(count1) + " prompt=" +
            std::to_string(prompt1 ? 1 : 0))
               .c_str(),
           learned1 && count1 == 1 && !prompt1);

    // 2. 第二次退格改对累计到阈值 2。
    const auto clock2 = std::make_shared<VirtualClock>();
    const bool learned2 =
        learnTypoPair(core, clock2, "pingyin", "pinyin", "拼音");
    const std::size_t count2 =
        core.typoFix().countOf("pingyin", "pinyin", "拼音");
    report(("typo_fix: case=learn_second count=" +
            std::to_string(count2) + " threshold=" +
            std::to_string(kTypoFixThreshold))
               .c_str(),
           learned2 && count2 == 2 && count2 >= kTypoFixThreshold);

    // 3. 下次打 pingyin：1 秒不出现，2 秒后出现恰好 1 条带 (pin) 标注的
    //    附加项，位置第 2/3 位（index 1/2），原有首条不变、不抢首条。
    {
        auto clock = std::make_shared<VirtualClock>();
        auto session = makeTypoSession(core, clock);
        session->type("pingyin");
        const std::string strictFirst = session->candidates().front().text;
        clock->advance(1000);
        const bool early =
            findTypoFix(*session) < 0 && countTypoFix(*session) == 0;
        clock->advance(kTypoFixDelay.count() - 1000);
        std::string plain;
        std::string shown;
        const long rank = findTypoFix(*session, &plain, &shown);
        const std::size_t added = countTypoFix(*session);
        const std::string firstAfter = session->candidates().front().text;
        const bool ok = early && added == 1 && rank >= 1 && rank <= 2 &&
                        plain == "拼音" && shown == "拼(pin)音" &&
                        firstAfter == strictFirst &&
                        session->typoFixDelayedRevealed();
        report(("typo_fix: case=prompt keys=pingyin early=0 added=" +
                std::to_string(added) + " first=" + strictFirst +
                " rank=" + std::to_string(rank) + " shown=" +
                (shown.empty() ? "-" : shown) + " same_first=" +
                std::to_string(firstAfter == strictFirst ? 1 : 0))
                   .c_str(),
               ok);
    }

    // 4. 2 秒内继续打字或退格：提示立即取消，不出现。
    {
        auto clock = std::make_shared<VirtualClock>();
        auto session = makeTypoSession(core, clock);
        session->type("pingyin");
        clock->advance(1000);
        session->backspace();
        clock->advance(kTypoFixDelay.count());
        const bool backspaceGone =
            findTypoFix(*session) < 0 && !session->typoFixDelayedRevealed();
        report("typo_fix: case=cancel_backspace shown=0",
               backspaceGone);
    }
    {
        auto clock = std::make_shared<VirtualClock>();
        auto session = makeTypoSession(core, clock);
        session->type("pingyin");
        clock->advance(1000);
        session->type("g");
        clock->advance(kTypoFixDelay.count());
        const bool typedGone = findTypoFix(*session) < 0;
        report("typo_fix: case=cancel_type keys=pingying shown=0",
               typedGone);
    }

    // 5. 阈值关掉 / 总开关关掉：不出现。
    {
        auto clock = std::make_shared<VirtualClock>();
        auto session = makeTypoSession(core, clock);
        session->setTypoFixThreshold(3);
        session->type("pingyin");
        clock->advance(kTypoFixDelay.count());
        const bool thresholdBlocked = findTypoFix(*session) < 0;
        session->clear();
        session->setTypoFixThreshold(0);
        session->type("pingyin");
        clock->advance(kTypoFixDelay.count());
        const bool disabledBlocked = findTypoFix(*session) < 0;
        report(("typo_fix: case=threshold_off threshold=3,0 shown=" +
                std::to_string(disabledBlocked ? 0 : 1))
                   .c_str(),
               thresholdBlocked && disabledBlocked);
    }
    {
        auto clock = std::make_shared<VirtualClock>();
        auto session = makeTypoSession(core, clock);
        session->setFuzzyDelay(false);
        const std::size_t before =
            core.typoFix().countOf("pingyin", "pinyin", "拼音");
        session->type("pingyin");
        clock->advance(kTypoFixDelay.count());
        const bool masterBlocked = findTypoFix(*session) < 0 &&
                                   !session->typoFixDelayPending();
        // 退回主开关后，同样的 pingyin → pinyin 也不再记纠正对。
        session->clear();
        session->type("pingyin");
        for (int i = 0; i < 4; ++i) {
            session->backspace();
        }
        session->type("yin");
        std::string text;
        bool complete = false;
        const bool selected = session->select(0, text, &complete);
        session->clear();
        clock->advance(1000);
        session->tracker().settlePendingTypoFixes(false);
        const std::size_t after =
            core.typoFix().countOf("pingyin", "pinyin", "拼音");
        report(("typo_fix: case=master_off shown=0 record=" +
                std::to_string(after - before) + " selected=" +
                std::to_string(selected && complete && text == "拼音" ? 1 : 0))
                   .c_str(),
               masterBlocked && selected && complete && text == "拼音" &&
                   after == before);
    }

    // 6. 选中提示：上屏纯文本 拼音，干净窗口写学习 source=typo，
    //    纠正对计数 +1。
    {
        auto clock = std::make_shared<VirtualClock>();
        auto session = makeTypoSession(core, clock);
        session->type("pingyin");
        clock->advance(kTypoFixDelay.count());
        const long rank = findTypoFix(*session);
        const std::size_t before =
            core.typoFix().countOf("pingyin", "pinyin", "拼音");
        std::string text;
        bool complete = false;
        const bool selected =
            rank >= 0 && session->select(static_cast<std::size_t>(rank),
                                          text, &complete) &&
            complete && text == "拼音";
        session->clear();
        clock->advance(1000);
        session->tracker().settlePendingTypoFixes(false);
        const auto clean = session->tracker().takeCleanSelections();
        const bool cleanOk =
            clean.size() >= 1 && clean.front().pattern == "pingyin" &&
            clean.front().target == "拼音" && clean.front().source == "typo";
        const std::size_t after =
            core.typoFix().countOf("pingyin", "pinyin", "拼音");
        report(("typo_fix: case=select commit=" +
                (text.empty() ? "-" : text) + " complete=" +
                std::to_string(complete ? 1 : 0) + " count_before=" +
                std::to_string(before) + " count_after=" +
                std::to_string(after) + " clean_source=" +
                (cleanOk ? "typo" : "-"))
                   .c_str(),
               selected && cleanOk && after == before + 1);
    }

    // 7. 改对后 1 秒内退格删掉：一票否决，这次不计。
    {
        auto clock = std::make_shared<VirtualClock>();
        auto session = makeTypoSession(core, clock);
        session->type("pingyin");
        for (int i = 0; i < 4; ++i) {
            session->backspace();
        }
        session->type("yin");
        std::string text;
        bool complete = false;
        session->select(0, text, &complete);
        const std::size_t before =
            core.typoFix().countOf("pingyin", "pinyin", "拼音");
        session->clear();
        clock->advance(300);
        session->deleteCommitted(1);
        clock->advance(1000);
        session->tracker().settlePendingTypoFixes(false);
        const std::size_t after =
            core.typoFix().countOf("pingyin", "pinyin", "拼音");
        report(("typo_fix: case=veto count_before=" +
                std::to_string(before) + " count_after=" +
                std::to_string(after))
                   .c_str(),
               complete && text == "拼音" && after == before);
    }

    // 8. 落盘格式与启动读回。
    core.typoFix().flush();
    std::string fileText;
    {
        std::ifstream input(dataRoot / "learning" / "typo-fix.tsv");
        std::string line;
        while (std::getline(input, line)) {
            fileText += line;
            fileText.push_back('\n');
        }
    }
    const std::string expectLine = "pingyin\tpinyin\t拼音\t";
    const bool formatOk =
        fileText.find(expectLine) != std::string::npos &&
        fileText.find("\t3\n") != std::string::npos;
    huixin::TypoFixStore reloaded(core.typoFix().path());
    const std::size_t reloadedCount =
        reloaded.countOf("pingyin", "pinyin", "拼音");
    report(("typo_fix: case=store format=" +
            std::to_string(formatOk ? 1 : 0) + " reload_count=" +
            std::to_string(reloadedCount))
               .c_str(),
           formatOk && reloadedCount == 3);

    // 9. 覆盖面：学到的纠正对不依赖模糊规则开关。
    //    平翘舌 zongguo → zhongguo（中国）、相邻换位 jaing → jiang（江）。
    for (const auto &[wrong, right, text] :
         std::vector<std::tuple<std::string, std::string, std::string>>{
             {"zongguo", "zhongguo", "中国"},
             {"zongguo", "zhongguo", "中过"},
             {"jaing", "jiang", "江"}}) {
        core.typoFix().record(wrong, right, text);
        core.typoFix().record(wrong, right, text);
    }
    bool zcsOk = false;
    bool swapOk = false;
    {
        auto clock = std::make_shared<VirtualClock>();
        auto session = makeTypoSession(core, clock);
        session->type("zongguo");
        const std::string strictFirst = session->candidates().front().text;
        clock->advance(kTypoFixDelay.count());
        std::string plain;
        std::string shown;
        const long rank = findTypoFix(*session, &plain, &shown);
        const std::size_t added = countTypoFix(*session);
        zcsOk = added == 1 && rank >= 1 && rank <= 2 && plain == "中国" &&
                shown == "中(zhong)国" &&
                session->candidates().front().text == strictFirst;
    }
    {
        auto clock = std::make_shared<VirtualClock>();
        auto session = makeTypoSession(core, clock);
        session->type("jaing");
        clock->advance(kTypoFixDelay.count());
        std::string plain;
        std::string shown;
        const long rank = findTypoFix(*session, &plain, &shown);
        swapOk = rank > 0 && plain == "江" &&
                 shown.find("(jiang)") != std::string::npos;
    }
    report(("typo_fix: case=coverage nasal=1 zcs=" +
            std::to_string(zcsOk ? 1 : 0) + " transpose=" +
            std::to_string(swapOk ? 1 : 0))
               .c_str(),
           zcsOk && swapOk);
}

/// B327 高频打快错：内置表命中追加 correction=true、简拼一致性校验、
/// 学到纠正对也走同一校验、开关关闭一律不出现。
long findTypoCorrection(huixin::PinyinSession &session,
                        std::string_view text, std::string_view rule) {
    const auto &list = session.candidates();
    for (std::size_t i = 0; i < list.size(); ++i) {
        if (list[i].text == text && list[i].correction &&
            list[i].rule == rule) {
            return static_cast<long>(i);
        }
    }
    return -1;
}

bool hasText(const huixin::PinyinSession &session, std::string_view text) {
    const auto &list = session.candidates();
    for (const auto &candidate : list) {
        const std::string_view shown =
            candidate.plainText.empty()
                ? std::string_view(candidate.text)
                : std::string_view(candidate.plainText);
        if (candidate.text == text || shown == text) {
            return true;
        }
    }
    return false;
}

void runTypoCommonChecks(huixin::PinyinCore &core,
                         const std::filesystem::path &dataRoot) {
    using namespace huixin;

    // 简拼口径样例。
    const bool jpOk =
        typoJianpin("jisu") == "js" && typoJianpin("jius") == "js" &&
        typoJianpin("jiush") == "js" && typoJianpin("pingyin") == "py" &&
        typoJianpin("zhiti") == "zt" &&
        typoJianpin("shurufa") == "srf" && typoJianpin("jaing") == "j" &&
        pinyinJianpin("jiu'shi") == "js" &&
        pinyinJianpin("pin'yin") == "py";
    report(("typo_common: case=jianpin jisu=" + typoJianpin("jisu") +
            " pingyin=" + typoJianpin("pingyin") + " jius=" +
            typoJianpin("jius") + " jaing=" + typoJianpin("jaing"))
               .c_str(),
           jpOk);

    // 1. jisu：原本合法候选 激素 仍在前，就是 作为 typo-common 追加在后。
    {
        auto clock = std::make_shared<VirtualClock>();
        auto session = makeTypoSession(core, clock);
        session->type("jisu");
        const auto &list = session->candidates();
        const std::string first = list.empty() ? "-" : list.front().text;
        const long rank = findTypoCorrection(*session, "就是", "typo-common");
        const bool ok = first == "激素" && rank > 0 &&
                        list[static_cast<std::size_t>(rank)].correction;
        report(("typo_common: case=jisu first=" + first + " rank=" +
                std::to_string(rank) + " have=就是 rule=typo-common")
                   .c_str(),
               ok);
    }

    // 2. pingyin：原首条 平阴 不变，追加 拼音。
    {
        auto clock = std::make_shared<VirtualClock>();
        auto session = makeTypoSession(core, clock);
        session->type("pingyin");
        const auto &list = session->candidates();
        const std::string first = list.empty() ? "-" : list.front().text;
        const long rank = findTypoCorrection(*session, "拼音", "typo-common");
        report(("typo_common: case=pingyin first=" + first + " rank=" +
                std::to_string(rank) + " have=拼音 rule=typo-common")
                   .c_str(),
               first == "平阴" && rank > 0);
    }

    // 3. jiushi 正常打不受影响：首条就是 就是，且不是纠错候选。
    {
        auto clock = std::make_shared<VirtualClock>();
        auto session = makeTypoSession(core, clock);
        session->type("jiushi");
        const auto &list = session->candidates();
        const bool ok = !list.empty() && list.front().text == "就是" &&
                        !list.front().correction;
        report(("typo_common: case=jiushi first=" +
                (list.empty() ? std::string("-") : list.front().text) +
                " correction=" +
                std::to_string(!list.empty() && list.front().correction ? 1
                                                                        : 0))
                   .c_str(),
               ok);
    }

    // 4. jius / jiush：本身解不出合法全拼，纠正候选自然在前。
    {
        auto clock = std::make_shared<VirtualClock>();
        auto session = makeTypoSession(core, clock);
        session->type("jius");
        const auto &jiusList = session->candidates();
        const bool jiusOk = !jiusList.empty() &&
                            jiusList.front().text == "就是" &&
                            jiusList.front().correction &&
                            jiusList.front().rule == "typo-common";
        session->clear();
        session->type("jiush");
        const auto &jiushList = session->candidates();
        const bool jiushOk = !jiushList.empty() &&
                             jiushList.front().text == "就是" &&
                             jiushList.front().correction &&
                             jiushList.front().rule == "typo-common";
        report(("typo_common: case=jius_jiush jius_first=" +
                (jiusList.empty() ? std::string("-")
                                  : jiusList.front().text) +
                " jiush_first=" +
                (jiushList.empty() ? std::string("-")
                                   : jiushList.front().text) +
                " rule=typo-common")
                   .c_str(),
               jiusOk && jiushOk);
    }

    // 5. zhiti 也命中内置表，但不抢原首条。
    {
        auto clock = std::make_shared<VirtualClock>();
        auto session = makeTypoSession(core, clock);
        session->type("zhiti");
        const auto &list = session->candidates();
        const std::string first = list.empty() ? "-" : list.front().text;
        const long rank = findTypoCorrection(*session, "字体", "typo-common");
        report(("typo_common: case=zhiti first=" + first + " rank=" +
                std::to_string(rank))
                   .c_str(),
               first == "肢体" && rank > 0);
    }

    // 6. 构造简拼不一致的条目 abc → 就是：校验拒绝、不出现、不写表。
    {
        const bool consistent =
            core.typoJianpinConsistent("abc", "就是");
        auto clock = std::make_shared<VirtualClock>();
        auto session = makeTypoSession(core, clock);
        session->type("abc");
        const bool absent = !hasText(*session, "就是");
        const std::size_t before = core.typoFix().size();
        core.typoFix().record("abc", "jiushi", "就是");
        const std::size_t after = core.typoFix().size();
        const std::size_t count =
            core.typoFix().countOf("abc", "jiushi", "就是");
        core.typoFix().flush();
        std::string fileText;
        {
            std::ifstream input(dataRoot / "learning" / "typo-fix.tsv");
            std::string line;
            while (std::getline(input, line)) {
                fileText += line;
                fileText.push_back('\n');
            }
        }
        const bool notWritten =
            fileText.find("abc\tjiushi\t就是") == std::string::npos;
        report(("typo_common: case=reject_jianpin wrong=abc right=就是 "
                "consistent=" +
                std::to_string(consistent ? 1 : 0) + " shown=" +
                std::to_string(absent ? 0 : 1) + " written=" +
                std::to_string(after - before) + " count=" +
                std::to_string(count))
                   .c_str(),
               !consistent && absent && after == before && count == 0 &&
                   notWritten);
    }

    // 7. B326 学习流程给出的纠正对若简拼不一致（jisu → 拼音），拒绝写入。
    {
        auto clock = std::make_shared<VirtualClock>();
        const bool learned =
            learnTypoPair(core, clock, "jisu", "pinyin", "拼音");
        const std::size_t count =
            core.typoFix().countOf("jisu", "pinyin", "拼音");
        core.typoFix().flush();
        std::string fileText;
        {
            std::ifstream input(dataRoot / "learning" / "typo-fix.tsv");
            std::string line;
            while (std::getline(input, line)) {
                fileText += line;
                fileText.push_back('\n');
            }
        }
        const bool notWritten =
            fileText.find("jisu\tpinyin\t拼音") == std::string::npos;
        report(("typo_learned: case=reject_flow wrong=jisu right=拼音 "
                "learned=" +
                std::to_string(learned ? 1 : 0) + " count=" +
                std::to_string(count) + " written=" +
                std::to_string(notWritten ? 0 : 1))
                   .c_str(),
               learned && count == 0 && notWritten);
    }

    // 8. 学到的合法纠正对（zongguo → 中国）以 typo-learned 追加，不抢首条。
    core.typoFix().record("zongguo", "zhongguo", "中国");
    core.typoFix().record("zongguo", "zhongguo", "中国");
    {
        auto clock = std::make_shared<VirtualClock>();
        auto session = makeTypoSession(core, clock);
        session->type("zongguo");
        const auto &list = session->candidates();
        const std::string first = list.empty() ? "-" : list.front().text;
        const long rank =
            findTypoCorrection(*session, "中国", "typo-learned");
        report(("typo_learned: case=zongguo first=" + first + " rank=" +
                std::to_string(rank) + " have=中国 rule=typo-learned")
                   .c_str(),
               first == "宗国" && rank > 0);
    }

    // 9. 开关关闭：内置、学到的一律不出现。
    {
        auto clock = std::make_shared<VirtualClock>();
        auto session = makeTypoSession(core, clock);
        session->setTypoFixEnabled(false);
        session->type("jisu");
        const bool jisuGone = !hasText(*session, "就是");
        session->clear();
        session->type("pingyin");
        const bool pingyinGone = !hasText(*session, "拼音");
        session->clear();
        session->type("zongguo");
        const bool learnedGone = !hasText(*session, "中国");
        report(("typo_common: case=switch_off jisu=" +
                std::to_string(jisuGone ? 0 : 1) + " pingyin=" +
                std::to_string(pingyinGone ? 0 : 1) + " learned=" +
                std::to_string(learnedGone ? 0 : 1))
                   .c_str(),
               jisuGone && pingyinGone && learnedGone);
    }

    // 10. 文件加载 + 逐条校验：2 条里只留简拼一致的那条。
    {
        const std::filesystem::path testFile =
            dataRoot / "typo-common-test.tsv";
        {
            std::ofstream out(testFile);
            out << "jisu\t就是\n";
            out << "abc\t就是\n";
        }
        const auto entries = loadTypoCommonFile(testFile.string());
        std::size_t accepted = 0;
        std::size_t rejected = 0;
        for (const auto &entry : entries) {
            if (core.typoJianpinConsistent(entry.wrongKeys,
                                           entry.rightText)) {
                ++accepted;
            } else {
                ++rejected;
            }
        }
        report(("typo_common: case=filter entries=" +
                std::to_string(entries.size()) + " accepted=" +
                std::to_string(accepted) + " rejected=" +
                std::to_string(rejected))
                   .c_str(),
               entries.size() == 2 && accepted == 1 && rejected == 1);
    }
}

/// B340 完整匹配优先：整串吃完按键的候选在部分消费之前，
/// 强信号置顶另行处理；这里验证冷启动的 shiba / nihao / shi。
void runFullMatchChecks(huixin::PinyinCore &core) {
    auto makeSession = [&core]() {
        auto session = std::make_unique<huixin::PinyinSession>(
            core.ime(), &core.corrector());
        session->setLearningEnabled(true);
        session->setDualTrack(false);
        session->setCharPinyin(&core.charPinyin());
        session->setWordIndex(&core.wordIndex());
        session->setAbbrevIndex(&core.abbrevIndex());
        return session;
    };
    {
        auto session = makeSession();
        session->type("shiba");
        const auto &list = session->candidates();
        bool fullBeforePartial = true;
        bool seenPartial = false;
        long shiRank = -1;
        long shibaRank = -1;
        bool shibaFull = false;
        for (std::size_t i = 0; i < list.size(); ++i) {
            const std::string plain = list[i].plainText.empty()
                                          ? list[i].text
                                          : list[i].plainText;
            const bool full =
                huixin::textConsumesKeys(plain, "shiba", core.charPinyin());
            if (list[i].text == "是") {
                shiRank = static_cast<long>(i);
            }
            if (list[i].text == "是吧") {
                shibaRank = static_cast<long>(i);
                shibaFull = full;
            }
            // 纠错补词、模糊按各自的落位规则，不参与完整匹配次序断言。
            if (list[i].correction || list[i].fuzzy || list[i].typoFix) {
                continue;
            }
            if (!full) {
                seenPartial = true;
            } else if (seenPartial) {
                fullBeforePartial = false;
            }
        }
        const std::string first =
            list.empty() ? std::string("-") : list.front().text;
        const bool firstFull =
            !list.empty() &&
            huixin::textConsumesKeys(
                list.front().plainText.empty() ? list.front().text
                                               : list.front().plainText,
                "shiba", core.charPinyin());
        const bool ok = first != "是" && firstFull && fullBeforePartial &&
                        shibaRank >= 0 && shibaFull && shiRank >= 0 &&
                        shiRank > 0;
        report(("full_match: case=shiba first=" + first + " first_full=" +
                std::to_string(firstFull ? 1 : 0) + " shiba_rank=" +
                std::to_string(shibaRank) + " shi_rank=" +
                std::to_string(shiRank) + " full_order=" +
                std::to_string(fullBeforePartial ? 1 : 0))
                   .c_str(),
               ok);
    }
    {
        auto session = makeSession();
        session->type("nihao");
        const std::string first = session->candidates().empty()
                                      ? std::string("-")
                                      : session->candidates().front().text;
        const bool full =
            !session->candidates().empty() &&
            huixin::textConsumesKeys(
                session->candidates().front().plainText.empty()
                    ? session->candidates().front().text
                    : session->candidates().front().plainText,
                "nihao", core.charPinyin());
        report(("full_match: case=nihao first=" + first + " full=" +
                std::to_string(full ? 1 : 0))
                   .c_str(),
               first == "你好" && full);
    }
    {
        auto session = makeSession();
        session->type("shi");
        const std::string first = session->candidates().empty()
                                      ? std::string("-")
                                      : session->candidates().front().text;
        const bool full =
            !session->candidates().empty() &&
            huixin::textConsumesKeys(
                session->candidates().front().plainText.empty()
                    ? session->candidates().front().text
                    : session->candidates().front().plainText,
                "shi", core.charPinyin());
        report(("full_match: case=shi first=" + first + " full=" +
                std::to_string(full ? 1 : 0))
                   .c_str(),
               first == "是" && full);
    }
    // 强信号置顶（重打 1●）仍是部分消费候选的例外：仍排第 1。
    {
        auto session = makeSession();
        session->ranker().noteRetype("shiba", "是");
        session->type("shiba");
        const auto &list = session->candidates();
        const bool ok = !list.empty() && list.front().text == "是" &&
                        list.front().badge.find("●") != std::string::npos;
        report(("full_match: case=retop_partial first=" +
                (list.empty() ? std::string("-") : list.front().text) +
                " badge=" +
                (list.empty() || list.front().badge.empty()
                     ? std::string("-")
                     : list.front().badge))
                   .c_str(),
               ok);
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
    runMergeCase(session, MergeCase{nasal, true, "xin", "行"});

    // 3. 精确组与关时逐条一致。
    const bool prefixZcs = exactPrefixSame(session, off, zcs, "zongguo");
    const bool prefixNl = exactPrefixSame(session, off, nl, "liang");
    const bool prefixNasal = exactPrefixSame(session, off, nasal, "xin");
    std::string line = "merge: keys=zongguo,liang,xin exact_prefix_same=" +
                       std::to_string(prefixZcs ? 1 : 0) +
                       std::to_string(prefixNl ? 1 : 0) +
                       std::to_string(prefixNasal ? 1 : 0);
    report(line.c_str(), prefixZcs && prefixNl && prefixNasal);

    // B341：模糊候选显示标签只留序号，内部 badge 仍是「模糊」。
    {
        const bool compactOk =
            huixin::compactBadge("模糊").empty() &&
            huixin::candidateLabel(2, "模糊") == "3";
        const bool othersOk =
            huixin::candidateLabel(0, "常错") == "1错" &&
            huixin::candidateLabel(0, "短语") == "1短";
        report(("label: badge=模糊 compact_len=" +
                std::to_string(huixin::compactBadge("模糊").size()) +
                " label=" + huixin::candidateLabel(2, "模糊") +
                " others=" + std::to_string(othersOk ? 1 : 0))
                   .c_str(),
               compactOk && othersOk);
    }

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

    // 3.2 B340 完整匹配优先 + B341 模糊标签。
    runFullMatchChecks(core);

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
            {
                huixin::PinyinCore typoCore((root / "typo-data").string());
                if (!typoCore.available()) {
                    report("typo_fix: case=core_available", false);
                } else {
                    typoCore.setupCorrection();
                    runTypoFixChecks(typoCore, root / "typo-data");
                }
            }
            {
                huixin::PinyinCore commonCore(
                    (root / "typo-common-data").string());
                if (!commonCore.available()) {
                    report("typo_common: case=core_available", false);
                } else {
                    commonCore.setupCorrection();
                    std::filesystem::create_directories(
                        root / "typo-common-data");
                    runTypoCommonChecks(commonCore,
                                        root / "typo-common-data");
                }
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
