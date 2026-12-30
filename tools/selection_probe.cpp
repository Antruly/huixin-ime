// huixin-selection-probe：数字选择键的离线断言。
// 走只依赖 core 的探针引擎与假输入框：
//   PageSize=9：按 6–9 选中当页第 6–9 条；
//   PageSize=7：按 6–7 选中第 6–7 条；
//   PageSize=5：6–9 不吞键、不上屏候选，数字记进 contextTail，
//               缓冲非空时仍落 Passthrough 日志。
// 不连输入法、不碰用户配置：XDG 目录都指向临时目录。
// 逐条打印 PASS / FAIL，末行 total=<n> pass=<n> fail=<n>。
// 退出码：0 全过，1 有失败。

#include "probe_engine.h"

#include "core/global_learner.h"
#include "core/pinyin_core.h"
#include "core/platform.h"
#include "core/session_rank.h"

#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <memory>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace {

int gTotal = 0;
int gFailures = 0;

void check(const char *name, bool ok, const std::string &detail) {
    ++gTotal;
    if (!ok) {
        ++gFailures;
    }
    std::printf("%s\t%s\t%s\n", ok ? "PASS" : "FAIL", name, detail.c_str());
}

std::string flag(bool value) { return value ? "1" : "0"; }

bool press(probe::ProbeEngine &engine, probe::ProbeInputContext &inputContext,
           huixin::KeySym sym) {
    return engine.keyEvent(inputContext, sym);
}

void typeWord(probe::ProbeEngine &engine,
              probe::ProbeInputContext &inputContext,
              const std::string &letters) {
    for (const char letter : letters) {
        press(engine, inputContext, static_cast<huixin::KeySym>(letter));
    }
}

/// 取消当前缓冲，保证每组从空串起。
void clearBuffer(probe::ProbeEngine &engine,
                 probe::ProbeInputContext &inputContext) {
    press(engine, inputContext, probe::kKeyEscape);
}

bool endsWith(const std::string &text, char tail) {
    return !text.empty() && text.back() == tail;
}

std::string candidateText(probe::ProbeInputContext &inputContext, int index) {
    return inputContext.panel.textAt(index);
}

struct VirtualSessionClock {
    std::chrono::steady_clock::time_point now{};

    void advance(std::chrono::milliseconds ms) { now += ms; }
};

/// B347：单音节 160 候选时基础名次跨度封顶 19，抑制不再把首位推远。
void runRankSpanChecks() {
    auto clock = std::make_shared<VirtualSessionClock>();
    const auto clockFn = [clock]() { return clock->now; };

    std::vector<std::string> texts;
    texts.reserve(160);
    for (int i = 0; i < 160; ++i) {
        texts.push_back("候选" + std::to_string(i));
    }
    std::vector<huixin::RankItem> items;
    items.reserve(texts.size());
    for (const auto &text : texts) {
        huixin::RankItem item;
        item.text = text;
        item.source = huixin::SourceKind::Full;
        items.push_back(item);
    }
    const auto positionOf = [](const std::vector<huixin::RankedIndex> &rows,
                               std::size_t baseIndex) {
        for (std::size_t i = 0; i < rows.size(); ++i) {
            if (rows[i].baseIndex == baseIndex) {
                return static_cast<long>(i);
            }
        }
        return -1L;
    };

    // 1. 160 条：index 0 抑制 0.3、index 1 全局 0.3，index 0 仍在第 4 名内。
    {
        huixin::SessionRanker ranker(clockFn);
        ranker.setGlobalSuppress(
            [&texts](std::string_view, std::string_view target) {
                return target == texts[0] ? 0.3 : 0.0;
            });
        ranker.setGlobalLookup(
            [&texts](std::string_view, std::string_view target) {
                return target == texts[1] ? 0.3 : 0.0;
            });
        const auto ranked = ranker.rank(items, "wei");
        const long pos0 = positionOf(ranked, 0);
        check("rank span 160 suppress keeps #1 in top 4",
              ranked.size() == 160 && pos0 >= 0 && pos0 < 4 &&
                  ranked[0].baseIndex == 1,
              "pos0=" + std::to_string(pos0) +
                  " first=" +
                  std::to_string(ranked.empty() ? -1
                                                : static_cast<long>(
                                                      ranked[0].baseIndex)));
    }

    // 2. 无信号时 160 条顺序原样。
    {
        huixin::SessionRanker ranker(clockFn);
        const auto ranked = ranker.rank(items, "wei");
        bool same = ranked.size() == items.size();
        for (std::size_t i = 0; same && i < ranked.size(); ++i) {
            same = ranked[i].baseIndex == i;
        }
        check("rank span 160 without signals keeps order", same,
              "size=" + std::to_string(ranked.size()) +
                  " first=" +
                  std::to_string(ranked.empty() ? -1
                                                : static_cast<long>(
                                                      ranked[0].baseIndex)));
    }

    // 3. 20 条候选沿用旧间距 (19 - i) / 19。
    {
        std::vector<huixin::RankItem> shortItems(items.begin(),
                                                 items.begin() + 20);
        huixin::SessionRanker ranker(clockFn);
        const auto ranked = ranker.rank(shortItems, "wei");
        bool ok = ranked.size() == 20;
        for (std::size_t i = 0; ok && i < ranked.size(); ++i) {
            const double expected =
                static_cast<double>(19 - i) / 19.0;
            ok = ranked[i].baseIndex == i &&
                 std::abs(ranked[i].base - expected) < 1e-12;
        }
        check("rank span 20 keeps classic spacing", ok,
              "size=" + std::to_string(ranked.size()) +
                  " base0=" +
                  std::to_string(ranked.empty() ? 0.0 : ranked[0].base) +
                  " base19=" +
                  std::to_string(ranked.size() < 20 ? 0.0
                                                    : ranked[19].base));
    }

    // 4. 20 条有信号时的相对名次与旧版一致：0.3 抑制让 index 0 退到第 2。
    {
        std::vector<huixin::RankItem> shortItems(items.begin(),
                                                 items.begin() + 20);
        huixin::SessionRanker ranker(clockFn);
        ranker.setGlobalSuppress(
            [&texts](std::string_view, std::string_view target) {
                return target == texts[0] ? 0.3 : 0.0;
            });
        const auto ranked = ranker.rank(shortItems, "wei");
        const long pos0 = positionOf(ranked, 0);
        check("rank span 20 suppress order unchanged",
              pos0 == 1 && ranked[0].baseIndex == 1,
              "pos0=" + std::to_string(pos0) +
                  " first=" +
                  std::to_string(ranked.empty() ? -1
                                                : static_cast<long>(
                                                      ranked[0].baseIndex)));
    }
}

/// B347：重新选中目标清掉所有 pattern 下的同名抑制。
void runSuppressClearCheck(const std::filesystem::path &dataHome) {
    const auto dir = dataHome / "learn-suppress-clear";
    std::error_code ec;
    std::filesystem::remove_all(dir, ec);
    std::filesystem::create_directories(dir, ec);
    huixin::LearnConfig config;
    config.enabled = true;
    config.dir = dir.string();
    const auto sysNow = std::chrono::system_clock::time_point(
        std::chrono::seconds(1799280000));
    huixin::GlobalLearner learner(config, [&sysNow] { return sysNow; });
    const auto unlearned = learner.unlearn("sjk", "数据库");
    const double before = learner.suppression("sjk", "数据库");
    huixin::WeakSelection selection;
    selection.pattern = "shujk";
    selection.target = "数据库";
    selection.session = 1;
    learner.noteSelection(selection);
    const double after = learner.suppression("sjk", "数据库");
    const bool positive = learner.find("shujk", "数据库").has_value();
    check("suppress cleared across patterns on reselect",
          unlearned.suppressed && before > 0.0 && after == 0.0 && positive,
          "before=" + std::to_string(before) +
              " after=" + std::to_string(after) +
              " positive=" + std::to_string(positive ? 1 : 0));
}

/// B347：纠错/缩写串的默认首选记弱正向；普通全拼默认不记 primary。
void runCorrectedDefaultChecks(const std::filesystem::path &dataHome) {
    huixin::platform::setLogLevel(huixin::platform::LogLevel::Error);
    huixin::PinyinCore core;
    if (!core.available()) {
        check("corrected default learner available", false, "core unavailable");
        return;
    }
    core.setupCorrection();
    auto clock = std::make_shared<VirtualSessionClock>();
    const auto clockFn = [clock]() { return clock->now; };

    // shujk 默认首选「数据库」重复选择：弱正向写入学习表。
    {
        const auto dir = dataHome / "learn-corrected-default";
        std::error_code ec;
        std::filesystem::remove_all(dir, ec);
        std::filesystem::create_directories(dir, ec);
        huixin::LearnConfig config;
        config.enabled = true;
        config.dir = dir.string();
        const auto sysNow = std::chrono::system_clock::time_point(
            std::chrono::seconds(1799280000));
        huixin::GlobalLearner learner(config, [&sysNow] { return sysNow; });
        bool pickedAll = true;
        bool pendingOk = true;
        std::string source;
        for (int round = 0; round < 3 && pickedAll; ++round) {
            huixin::PinyinSession session(core.ime(), &core.corrector(),
                                          clockFn);
            session.setLearningEnabled(true);
            if (!session.available() || !session.type("shujk") ||
                session.candidates().empty() ||
                session.candidates().front().text != "数据库") {
                pickedAll = false;
                break;
            }
            std::string text;
            bool complete = false;
            if (!session.select(0, text, &complete) || !complete ||
                text != "数据库") {
                pickedAll = false;
                break;
            }
            session.clear();
            pendingOk = pendingOk && session.tracker().pendingSelectionCount() == 1;
            clock->advance(std::chrono::milliseconds(1100));
            const auto clean = session.tracker().takeCleanSelections();
            if (clean.size() != 1 || clean.front().pattern != "shujk" ||
                clean.front().target != "数据库" || !clean.front().primary) {
                pendingOk = false;
                break;
            }
            source = clean.front().source;
            huixin::WeakSelection weak;
            weak.pattern = clean.front().pattern;
            weak.target = clean.front().target;
            weak.session = clean.front().session;
            weak.leading = clean.front().leading;
            weak.sibling = clean.front().sibling;
            weak.source = clean.front().source;
            weak.primary = clean.front().primary;
            learner.noteSelection(weak);
        }
        const auto record = learner.find("shujk", "数据库");
        const bool ok = pickedAll && pendingOk && record.has_value() &&
                        record->source == "select" && record->picks == 3 &&
                        (source.empty() || source == "select" ||
                         source == "fuzzy" || source == "typo");
        check("corrected default shujk learns weak positive", ok,
              "picked=" + flag(pickedAll) + " pending=" + flag(pendingOk) +
                  " found=" + flag(record.has_value()) +
                  " source=" + (record ? record->source : std::string("-")) +
                  " picks=" + std::to_string(record ? record->picks : 0));
    }

    // sjk 默认首选「数据库」（简拼缩写）：弱正向同样入库。
    {
        const auto dir = dataHome / "learn-abbrev-default";
        std::error_code ec;
        std::filesystem::remove_all(dir, ec);
        std::filesystem::create_directories(dir, ec);
        huixin::LearnConfig config;
        config.enabled = true;
        config.dir = dir.string();
        const auto sysNow = std::chrono::system_clock::time_point(
            std::chrono::seconds(1799280000));
        huixin::GlobalLearner learner(config, [&sysNow] { return sysNow; });
        huixin::PinyinSession session(core.ime(), &core.corrector(), clockFn);
        session.setLearningEnabled(true);
        bool picked = session.available() && session.type("sjk") &&
                      !session.candidates().empty() &&
                      session.candidates().front().text == "数据库";
        std::string text;
        bool complete = false;
        if (picked) {
            picked = session.select(0, text, &complete) && complete &&
                     text == "数据库";
        }
        if (picked) {
            session.clear();
            clock->advance(std::chrono::milliseconds(1100));
        }
        const auto clean =
            picked ? session.tracker().takeCleanSelections()
                   : std::vector<huixin::CleanSelection>{};
        bool recorded = false;
        if (clean.size() == 1 && clean.front().primary &&
            clean.front().pattern == "sjk" &&
            clean.front().target == "数据库") {
            huixin::WeakSelection weak;
            weak.pattern = clean.front().pattern;
            weak.target = clean.front().target;
            weak.session = clean.front().session;
            weak.leading = clean.front().leading;
            weak.sibling = clean.front().sibling;
            weak.source = clean.front().source;
            weak.primary = clean.front().primary;
            learner.noteSelection(weak);
            recorded = learner.find("sjk", "数据库").has_value();
        }
        check("abbrev default sjk learns weak positive",
              picked && clean.size() == 1 && recorded,
              "picked=" + flag(picked) +
                  " clean=" + std::to_string(clean.size()) +
                  " recorded=" + flag(recorded));
    }

    // nihao 默认首选「你好」：普通全拼 index 0 仍不记 primary。
    {
        const auto dir = dataHome / "learn-plain-default";
        std::error_code ec;
        std::filesystem::remove_all(dir, ec);
        std::filesystem::create_directories(dir, ec);
        huixin::LearnConfig config;
        config.enabled = true;
        config.dir = dir.string();
        const auto sysNow = std::chrono::system_clock::time_point(
            std::chrono::seconds(1799280000));
        huixin::GlobalLearner learner(config, [&sysNow] { return sysNow; });
        huixin::PinyinSession session(core.ime(), &core.corrector(), clockFn);
        session.setLearningEnabled(true);
        bool picked = session.available() && session.type("nihao") &&
                      !session.candidates().empty() &&
                      session.candidates().front().text == "你好";
        std::string text;
        bool complete = false;
        if (picked) {
            picked = session.select(0, text, &complete) && complete &&
                     text == "你好";
        }
        if (picked) {
            session.clear();
            clock->advance(std::chrono::milliseconds(1100));
        }
        const auto clean =
            picked ? session.tracker().takeCleanSelections()
                   : std::vector<huixin::CleanSelection>{};
        bool cleanOk = clean.size() == 1 &&
                       clean.front().pattern == "nihao" &&
                       clean.front().target == "你好" &&
                       !clean.front().primary &&
                       clean.front().sibling == "nh";
        bool recordedPrimary = false;
        if (cleanOk) {
            huixin::WeakSelection weak;
            weak.pattern = clean.front().pattern;
            weak.target = clean.front().target;
            weak.session = clean.front().session;
            weak.leading = clean.front().leading;
            weak.sibling = clean.front().sibling;
            weak.source = clean.front().source;
            weak.primary = clean.front().primary;
            learner.noteSelection(weak);
            recordedPrimary = learner.find("nihao", "你好").has_value();
        }
        check("plain pinyin default stays unlearned", picked && cleanOk &&
                                                          !recordedPrimary,
              "clean=" + std::to_string(clean.size()) +
                  " primary=" +
                  std::to_string(clean.empty() ? -1
                                               : (clean.front().primary ? 1
                                                                        : 0)) +
                  " recorded=" + std::to_string(recordedPrimary ? 1 : 0));
    }
}

/// B349：模糊候选优先已学整串；没挂钩子时保持 libime 原序。
void runFuzzyLearnedChecks() {
    huixin::platform::setLogLevel(huixin::platform::LogLevel::Error);
    huixin::PinyinCore core;
    if (!core.available()) {
        check("fuzzy learned zhongjian index2", false, "core unavailable");
        check("fuzzy unlearned zhongjian index2 unchanged", false,
              "core unavailable");
        return;
    }
    core.setupCorrection();
    huixin::FuzzyOptions zcs;
    zcs.zhiChiShi = true;
    const auto makeSession = [&core, &zcs]() {
        auto session = std::make_unique<huixin::PinyinSession>(
            core.ime(), &core.corrector());
        session->setFuzzy(zcs);
        session->setFuzzyDelay(true);
        return session;
    };
    // 挂上 zongjian -> 综检 的学习目标：zhongjian 第 3 位是带标注的模糊候选。
    {
        auto session = makeSession();
        session->setGlobalTargets([](std::string_view pattern) {
            if (pattern == "zongjian") {
                return std::vector<std::string>{"综检"};
            }
            return std::vector<std::string>();
        });
        const bool typed = session->type("zhongjian");
        session->noteFuzzyPageTurn();
        const auto &list = session->candidates();
        const bool hasThird = typed && list.size() > 2;
        const huixin::Candidate *third = hasThird ? &list[2] : nullptr;
        const std::string plain =
            third ? (third->plainText.empty() ? third->text : third->plainText)
                  : std::string("-");
        std::string picked;
        bool complete = false;
        const bool pickedOk =
            hasThird &&
            session->select(2, picked, &complete) && complete &&
            picked == "综检";
        const bool ok =
            hasThird && third->fuzzy && third->rule == "fuzzy" &&
            third->badge == "模糊" && plain == "综检" &&
            third->text.find("(zong)") != std::string::npos && pickedOk;
        check("fuzzy learned zhongjian index2", ok,
              "plain=" + plain + " text=" +
                  (third ? third->text : std::string("-")) + " fuzzy=" +
                  flag(third && third->fuzzy) + " rule=" +
                  (third ? third->rule : std::string("-")) + " picked=" +
                  picked);
    }
    // 不挂钩子：第 3 位仍是 libime 原序的 总(zong)监。
    {
        auto session = makeSession();
        const bool typed = session->type("zhongjian");
        session->noteFuzzyPageTurn();
        const auto &list = session->candidates();
        const bool hasThird = typed && list.size() > 2;
        const huixin::Candidate *third = hasThird ? &list[2] : nullptr;
        const bool ok =
            hasThird && third->fuzzy && third->text == "总(zong)监" &&
            third->plainText == "总监";
        check("fuzzy unlearned zhongjian index2 unchanged", ok,
              "text=" + (third ? third->text : std::string("-")) +
                  " plain=" +
                  (third ? third->plainText : std::string("-")) +
                  " fuzzy=" + flag(third && third->fuzzy));
    }
}

} // namespace

int main() {
    // 全部 XDG 目录指向临时目录，不读也不写用户的配置、数据与缓存。
    const std::filesystem::path work =
        std::filesystem::temp_directory_path() / "huixin-selection-probe";
    std::filesystem::remove_all(work);
    const std::filesystem::path configHome = work / "config";
    const std::filesystem::path dataHome = work / "data";
    const std::filesystem::path cacheHome = work / "cache";
    std::filesystem::create_directories(configHome);
    std::filesystem::create_directories(dataHome);
    std::filesystem::create_directories(cacheHome);
    ::setenv("XDG_CONFIG_HOME", configHome.c_str(), 1);
    ::setenv("XDG_DATA_HOME", dataHome.c_str(), 1);
    ::setenv("XDG_CACHE_HOME", cacheHome.c_str(), 1);
    // 事件日志只写临时目录；退出前由探针引擎析构刷完。
    ::setenv("HUIXIN_LOG", "1", 1);

    {
        probe::ProbeEngine engine;
        probe::ProbeInputContext inputContext;

        auto setPageSize = [&engine](int size) {
            probe::RawConfig raw;
            raw["PageSize"] = std::to_string(size);
            engine.setConfig(raw);
        };

        auto selectDigit = [&](int digit) {
            return press(engine, inputContext,
                         static_cast<huixin::KeySym>('0' + digit));
        };

        // 1. PageSize=9：6–9 选中当前页第 6–9 条。
        setPageSize(9);
        {
            clearBuffer(engine, inputContext);
            typeWord(engine, inputContext, "ni");
            check("ps9 page has 9 candidates",
                  !inputContext.panel.empty() &&
                      inputContext.panel.size() >= 9,
                  "size=" + std::to_string(inputContext.panel.size()));
            for (int digit = 6; digit <= 9; ++digit) {
                clearBuffer(engine, inputContext);
                typeWord(engine, inputContext, "ni");
                const std::string expected =
                    candidateText(inputContext, digit - 1);
                const bool filtered = selectDigit(digit);
                const std::string out = inputContext.take();
                auto *state = &inputContext.state;
                const bool bufferEmpty = state && state->session()->empty();
                check(("ps9 digit" + std::to_string(digit) + " selects #" +
                       std::to_string(digit))
                          .c_str(),
                      !expected.empty() && filtered && out == expected,
                      "expected=" + expected + " out=" + out +
                          " filtered=" + flag(filtered) +
                          " bufferEmpty=" + std::to_string(bufferEmpty));
            }
        }

        // 2. PageSize=7：6–7 选中第 6–7 条。
        setPageSize(7);
        {
            clearBuffer(engine, inputContext);
            typeWord(engine, inputContext, "ni");
            check("ps7 page has 7 candidates",
                  !inputContext.panel.empty() &&
                      inputContext.panel.size() >= 7,
                  "size=" + std::to_string(inputContext.panel.size()));
            for (int digit = 6; digit <= 7; ++digit) {
                clearBuffer(engine, inputContext);
                typeWord(engine, inputContext, "ni");
                const std::string expected =
                    candidateText(inputContext, digit - 1);
                const bool filtered = selectDigit(digit);
                const std::string out = inputContext.take();
                check(("ps7 digit" + std::to_string(digit) + " selects #" +
                       std::to_string(digit))
                          .c_str(),
                      !expected.empty() && filtered && out == expected,
                      "expected=" + expected + " out=" + out +
                          " filtered=" + flag(filtered));
            }
        }

        // 3. PageSize=5：6 不上屏候选，键交给应用，尾巴记下 6。
        setPageSize(5);
        clearBuffer(engine, inputContext);
        typeWord(engine, inputContext, "ni");
        {
            check("ps5 page has 5 candidates",
                  !inputContext.panel.empty() &&
                      inputContext.panel.size() == 5,
                  "size=" + std::to_string(inputContext.panel.size()));
            const bool filtered = selectDigit(6);
            const std::string out = inputContext.take();
            auto *state = &inputContext.state;
            check("ps5 digit6 is passed through",
                  !filtered && out.empty(),
                  "filtered=" + flag(filtered) + " out=" + out);
            check("ps5 digit6 recorded in contextTail",
                  state && endsWith(state->contextTail, '6'),
                  "tail=" + (state ? state->contextTail : std::string()));
            check("ps5 buffer stays composed",
                  state && !state->session()->empty(),
                  "buffer=" + (state ? state->session()->keys()
                                     : std::string()));
        }

        // 4. PageSize=5 且缓冲非空：7–9 同样不吞键，尾巴逐位记下。
        for (int digit = 7; digit <= 9; ++digit) {
            const bool filtered = selectDigit(digit);
            const std::string out = inputContext.take();
            auto *state = &inputContext.state;
            check(("ps5 digit" + std::to_string(digit) + " is passed through")
                      .c_str(),
                  !filtered && out.empty() && state &&
                      endsWith(state->contextTail,
                               static_cast<char>('0' + digit)),
                  "filtered=" + flag(filtered) + " out=" + out +
                      " tail=" + (state ? state->contextTail : std::string()));
        }
    }
    // 探针引擎已析构：事件日志线程刷完并停掉，可以读临时目录里的 JSONL。

    int passthrough = 0;
    std::set<std::string> passthroughKeys;
    std::vector<std::string> passthroughLines;
    const std::filesystem::path logDir = dataHome / "huixin" / "logs";
    std::error_code ec;
    if (std::filesystem::exists(logDir, ec)) {
        for (const auto &entry : std::filesystem::directory_iterator(logDir,
                                                                      ec)) {
            std::ifstream input(entry.path());
            std::string line;
            while (std::getline(input, line)) {
                if (line.find("\"event\":\"passthrough\"") ==
                    std::string::npos) {
                    continue;
                }
                ++passthrough;
                passthroughLines.push_back(line);
                const auto keyAt = line.find("\"key\":\"");
                if (keyAt != std::string::npos) {
                    const auto start = keyAt + 7;
                    const auto end = line.find('"', start);
                    if (end != std::string::npos) {
                        passthroughKeys.insert(line.substr(start, end - start));
                    }
                }
            }
        }
    }

    for (const auto &line : passthroughLines) {
        std::printf("log\t%s\n", line.c_str());
    }
    check("ps5 digits 6-9 logged as Passthrough", passthrough == 4,
          "count=" + std::to_string(passthrough));
    const bool allKeys = passthroughKeys.count("6") == 1 &&
                         passthroughKeys.count("7") == 1 &&
                         passthroughKeys.count("8") == 1 &&
                         passthroughKeys.count("9") == 1;
    check("ps5 passthrough keys are 6,7,8,9", allKeys,
          "keys=" + [&passthroughKeys] {
              std::string joined;
              for (const auto &key : passthroughKeys) {
                  if (!joined.empty()) {
                      joined += ',';
                  }
                  joined += key;
              }
              return joined;
          }());

    runRankSpanChecks();
    runSuppressClearCheck(dataHome);
    runCorrectedDefaultChecks(dataHome);
    runFuzzyLearnedChecks();

    std::filesystem::remove_all(work);
    const int passed = gTotal - gFailures;
    std::printf("total=%d pass=%d fail=%d\n", gTotal, passed, gFailures);
    return gFailures == 0 ? 0 : 1;
}
