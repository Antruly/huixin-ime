// huixin-session-probe：会话学习的脚本化验收工具。
//   --trace <tsv> 逐步执行脚本，打印每步候选前 5 条与会话证据条数
//   --cases <tsv> 批量跑，逐条 PASS / FAIL，末行汇总
//   --scenario retype|retract|split|all
//                 跑内置的三个学习场景，打印目标词前后名次
//   --dual 0|1    默认单轨；用例里的 dual 指令可单独覆盖
// 退出码：0 全过，1 有用例失败，3 词库或语言模型不可用。
// 虚拟时钟由 idle 指令推进，不走真实 sleep。
// 会话判定全部走 PinyinSession 里的同一套代码，这里只做脚本驱动与断言。
//
// 指令：type / backspace / select / enter / delete / idle / dual /
//       select-text / expect-top1 / expect-contains /
//       expect-list / expect-marks / expect-label /
//       expect-empty-evidence / expect-buffer / expect-commit /
//       expect-pending / expect-clean。
// select 与引擎一致：整段选完才清缓冲，只选了一部分就保留剩余拼音。
// enter 模拟回车原样上屏。expect-commit 比对本用例累计上屏的文本，
// expect-buffer 比对当前原始按键缓冲。

#include "core/pinyin_core.h"
#include "core/session_rank.h"

#include "core/platform.h"

#include <chrono>
#include <cstddef>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <limits>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

constexpr int kExitOk = 0;
constexpr int kExitFail = 1;
constexpr int kExitUnavailable = 3;

/// 可推进的虚拟时钟，ranker 与 tracker 共用。
struct VirtualClock {
    std::chrono::steady_clock::time_point now{
        std::chrono::steady_clock::time_point{}};

    void advance(std::int64_t ms) {
        now += std::chrono::milliseconds(ms);
    }
};

huixin::SessionClock clockOf(const std::shared_ptr<VirtualClock> &clock) {
    return [clock]() { return clock->now; };
}

/// 去掉行尾空白和 \r。空行、注释行返回 false。
bool cleanLine(std::string &line) {
    while (!line.empty() && (line.back() == '\r' || line.back() == ' ' ||
                             line.back() == '\t')) {
        line.pop_back();
    }
    return !line.empty() && line.front() != '#';
}

/// 按 tab 拆列。
std::vector<std::string> splitTabs(const std::string &line) {
    std::vector<std::string> fields;
    std::string::size_type start = 0;
    for (;;) {
        const auto tab = line.find('\t', start);
        if (tab == std::string::npos) {
            fields.push_back(line.substr(start));
            return fields;
        }
        fields.push_back(line.substr(start, tab - start));
        start = tab + 1;
    }
}

std::vector<std::string> splitComma(const std::string &line) {
    std::vector<std::string> fields;
    std::string::size_type start = 0;
    for (;;) {
        const auto comma = line.find(',', start);
        if (comma == std::string::npos) {
            fields.push_back(line.substr(start));
            return fields;
        }
        fields.push_back(line.substr(start, comma - start));
        start = comma + 1;
    }
}

struct Step {
    std::string command;
    std::string argument;
};

struct Case {
    std::string name;
    std::vector<Step> steps;
};

struct CaseResult {
    std::string name;
    std::vector<std::string> failures;
};

std::vector<Case> loadCases(const std::string &path, bool &ok) {
    ok = false;
    std::ifstream input(path);
    if (!input) {
        std::cerr << "打不开用例文件: " << path << '\n';
        return {};
    }
    std::vector<Case> cases;
    std::string line;
    while (std::getline(input, line)) {
        if (!cleanLine(line)) {
            continue;
        }
        const auto fields = splitTabs(line);
        if (fields[0] == "case") {
            Case next;
            next.name = fields.size() > 1 ? fields[1] : "";
            cases.push_back(std::move(next));
            continue;
        }
        if (cases.empty()) {
            std::cerr << "第一条指令不是 case: " << line << '\n';
            return {};
        }
        cases.back().steps.push_back(
            Step{fields[0], fields.size() > 1 ? fields[1] : ""});
    }
    ok = true;
    return cases;
}

/// 候选前 5 条的得分细节。
void printTop(const huixin::PinyinSession &session) {
    const auto &candidates = session.candidates();
    const auto &scores = session.rankScores();
    const std::size_t count = std::min<std::size_t>(5, candidates.size());
    if (count == 0) {
        std::cout << "    (无候选)\n";
        return;
    }
    for (std::size_t i = 0; i < count; ++i) {
        const auto &candidate = candidates[i];
        std::cout << "    [" << i << "] " << candidate.text;
        if (i < scores.size()) {
            const auto &row = scores[i];
            std::cout << "\tscore=" << row.score
                      << "\tbase=" << row.base
                      << "\tsrc=+" << row.source
                      << "\tsess=+" << row.session
                      << "\tpen=-" << row.penalty
                      << "\tbaseIdx=" << row.baseIndex;
        }
        std::cout << '\n';
    }
    // 前两条的标记单独成行，给验收直接比对。
    const std::string mark0 = candidates.size() > 0 ? candidates[0].badge : "";
    const std::string mark1 = candidates.size() > 1 ? candidates[1].badge : "";
    std::cout << "    cand0=" << (candidates.size() > 0 ? candidates[0].text : "")
              << "|mark0=" << mark0
              << " cand1=" << (candidates.size() > 1 ? candidates[1].text : "")
              << "|mark1=" << mark1 << '\n';
}

void printEvidence(const huixin::PinyinSession &session) {
    std::cout << "    evidence=" << session.tracker().evidenceCount()
              << " prefix=" << session.tracker().prefixTruncations()
              << '\n';
}

bool parseNumber(const std::string &text, std::size_t &value) {
    if (text.empty()) {
        return false;
    }
    std::size_t result = 0;
    constexpr std::size_t maxValue = std::numeric_limits<std::size_t>::max();
    for (char ch : text) {
        if (ch < '0' || ch > '9') {
            return false;
        }
        const std::size_t digit = static_cast<std::size_t>(ch - '0');
        if (result > (maxValue - digit) / 10) {
            return false;
        }
        result = result * 10 + digit;
    }
    value = result;
    return true;
}

/// 跑完一个用例；trace 为 true 时逐步打印。defaultDual 是命令行给的初值，
/// 用例里的 dual 指令可以覆盖。
CaseResult runCase(const Case &testCase, bool trace,
                   huixin::PinyinCore &core, bool defaultDual) {
    CaseResult result;
    result.name = testCase.name;

    auto clock = std::make_shared<VirtualClock>();
    auto session = std::make_unique<huixin::PinyinSession>(
        core.ime(), &core.corrector(), clockOf(clock));
    session->setLearningEnabled(true);
    session->setDualTrack(defaultDual);
    // 与引擎一致：简拼补档与上下文资格都要读音表 / 词形表。
    session->setCharPinyin(&core.charPinyin());
    session->setWordIndex(&core.wordIndex());
    session->setAbbrevIndex(&core.abbrevIndex());
    if (!session->available()) {
        result.failures.push_back("会话不可用");
        return result;
    }

    if (trace) {
        std::cout << "case\t" << testCase.name << '\n';
    }

    auto fail = [&result](const std::string &message) {
        result.failures.push_back(message);
    };

    /// 本用例累计上屏的文本，expect-commit 比对用。
    std::string committed;

    for (const auto &step : testCase.steps) {
        if (step.command == "type") {
            if (!session->type(step.argument)) {
                fail("无法输入: " + step.argument);
            }
            if (trace) {
                std::cout << "  type\t" << step.argument << '\n';
                printTop(*session);
                printEvidence(*session);
            }
        } else if (step.command == "backspace") {
            std::size_t count = 0;
            if (!parseNumber(step.argument, count)) {
                fail("backspace 参数不是数字: " + step.argument);
                continue;
            }
            for (std::size_t i = 0; i < count; ++i) {
                if (!session->backspace()) {
                    // 缓冲已空，这一下删的是已上屏的字。
                    session->deleteCommitted(1);
                }
            }
            if (trace) {
                std::cout << "  backspace\t" << count << '\n';
                printTop(*session);
                printEvidence(*session);
            }
        } else if (step.command == "select") {
            std::size_t index = 0;
            if (!parseNumber(step.argument, index)) {
                fail("select 参数不是数字: " + step.argument);
                continue;
            }
            std::string text;
            bool complete = false;
            if (!session->select(index, text, &complete)) {
                fail("select 越界或失败: " + step.argument);
            } else {
                committed += text;
                // 与引擎一致：只有整段选完才清缓冲。
                if (complete) {
                    session->clear();
                }
            }
            if (trace) {
                std::cout << "  select\t" << step.argument << "\t-> " << text
                          << "\tcomplete=" << (complete ? 1 : 0)
                          << "\tbuffer=" << session->keys() << '\n';
                printEvidence(*session);
            }
        } else if (step.command == "enter") {
            // 回车原样上屏；与引擎一致，空缓冲不吞回车。
            if (!session->empty()) {
                committed += session->keys();
                session->clear();
                if (trace) {
                    std::cout << "  enter\t-> " << committed << '\n';
                }
            } else if (trace) {
                std::cout << "  enter\t(缓冲为空)\n";
            }
        } else if (step.command == "expect-buffer") {
            const std::string got = session->keys();
            if (got != step.argument) {
                fail("expect-buffer got=" + got + " want=" + step.argument);
            }
            if (trace) {
                std::cout << "  expect-buffer\t" << step.argument
                          << "\tgot=" << got << '\n';
            }
        } else if (step.command == "expect-commit") {
            if (committed != step.argument) {
                fail("expect-commit got=" + committed +
                     " want=" + step.argument);
            }
            if (trace) {
                std::cout << "  expect-commit\t" << step.argument
                          << "\tgot=" << committed << '\n';
            }
        } else if (step.command == "delete") {
            std::size_t count = 0;
            if (!parseNumber(step.argument, count)) {
                fail("delete 参数不是数字: " + step.argument);
                continue;
            }
            session->deleteCommitted(count);
            if (trace) {
                std::cout << "  delete\t" << count << '\n';
                printEvidence(*session);
            }
        } else if (step.command == "idle") {
            std::int64_t ms = 0;
            try {
                ms = std::stoll(step.argument);
            } catch (...) {
                fail("idle 参数不是数字: " + step.argument);
                continue;
            }
            clock->advance(ms);
            if (trace) {
                std::cout << "  idle\t" << ms << '\n';
                printEvidence(*session);
            }
        } else if (step.command == "expect-top1") {
            const auto &candidates = session->candidates();
            const std::string got =
                candidates.empty() ? "(空)" : candidates.front().text;
            if (candidates.empty() ||
                candidates.front().text != step.argument) {
                fail("expect-top1 got=" + got + " want=" + step.argument);
            }
            if (trace) {
                std::cout << "  expect-top1\t" << step.argument << "\tgot="
                          << got << '\n';
            }
        } else if (step.command == "select-text") {
            // 按文本选中，不按固定名次：夹具里目标的顺序随词库版本变。
            std::size_t index = 0;
            const auto &candidates = session->candidates();
            bool found = false;
            for (; index < candidates.size(); ++index) {
                if (candidates[index].text == step.argument) {
                    found = true;
                    break;
                }
            }
            if (!found) {
                fail("select-text 找不到: " + step.argument);
                continue;
            }
            std::string text;
            bool complete = false;
            if (!session->select(index, text, &complete) ||
                text != step.argument) {
                fail("select-text 选中不符: " + step.argument);
            }
            if (complete) {
                session->clear();
            }
            if (trace) {
                std::cout << "  select-text\t" << step.argument << "\tindex="
                          << index << '\n';
            }
        } else if (step.command == "expect-contains") {
            // 候选里必须有这一条：用来断言「只降位、不删除」。
            const auto &candidates = session->candidates();
            bool found = false;
            for (const auto &candidate : candidates) {
                if (candidate.text == step.argument) {
                    found = true;
                    break;
                }
            }
            if (!found) {
                fail("expect-contains 缺 " + step.argument);
            }
            if (trace) {
                std::cout << "  expect-contains\t" << step.argument << "\t"
                          << (found ? "PASS" : "FAIL") << '\n';
            }
        } else if (step.command == "expect-list") {
            const auto &candidates = session->candidates();
            const auto want = splitComma(step.argument);
            bool same = candidates.size() == want.size();
            for (std::size_t i = 0; same && i < want.size(); ++i) {
                if (candidates[i].text != want[i]) {
                    same = false;
                }
            }
            if (!same) {
                std::string got;
                for (const auto &candidate : candidates) {
                    if (!got.empty()) {
                        got.push_back(',');
                    }
                    got += candidate.text;
                }
                fail("expect-list got=" + got);
            }
            if (trace) {
                std::cout << "  expect-list\t" << (same ? "PASS" : "FAIL")
                          << '\n';
            }
        } else if (step.command == "dual") {
            std::size_t value = 0;
            if (!parseNumber(step.argument, value)) {
                fail("dual 参数不是数字: " + step.argument);
                continue;
            }
            session->setDualTrack(value != 0);
            if (trace) {
                std::cout << "  dual\t" << value << '\n';
            }
        } else if (step.command == "expect-marks") {
            // 只比较候选 0、1 的标记，空串表示没有。
            const auto &candidates = session->candidates();
            const auto want = splitComma(step.argument);
            std::vector<std::string> got;
            got.push_back(candidates.size() > 0 ? candidates[0].badge : "");
            got.push_back(candidates.size() > 1 ? candidates[1].badge : "");
            std::string gotText;
            std::string wantText;
            for (std::size_t i = 0; i < got.size(); ++i) {
                if (i > 0) {
                    gotText.push_back(',');
                    wantText.push_back(',');
                }
                gotText += got[i];
                wantText += i < want.size() ? want[i] : "";
            }
            if (gotText != wantText) {
                fail("expect-marks got=" + gotText + " want=" + wantText);
            }
            if (trace) {
                std::cout << "  expect-marks\t" << wantText << "\tgot="
                          << gotText << '\n';
            }
        } else if (step.command == "expect-label") {
            // 候选标签必须保留序号，标记只能拼在序号后。
            std::size_t index = 0;
            if (!parseNumber(step.argument, index)) {
                fail("expect-label 参数不是数字: " + step.argument);
                continue;
            }
            const auto &candidates = session->candidates();
            std::string got;
            if (index < candidates.size()) {
                const std::size_t pageSize =
                    static_cast<std::size_t>(session->pageSize());
                got = huixin::candidateLabel(pageSize > 0 ? index % pageSize
                                                          : index,
                                             candidates[index].badge);
            }
            const bool hasDigit =
                !got.empty() && got.front() >= '1' && got.front() <= '5';
            // 标签一直打出来，便于验收直接比对。
            std::cout << "label: index=" << index << " label=" << got
                      << " digits=" << (hasDigit ? 1 : 0) << '\n';
            if (!hasDigit) {
                fail("expect-label 缺少序号: " + got);
            }
            if (trace) {
                std::cout << "  expect-label\t" << index << "\tgot=" << got
                          << '\n';
            }
        } else if (step.command == "expect-clean") {
            // 干净学习：[退格打断后，非 0] 已转正条数 / 最后一条目标。
            // 参数 "<count>,<target>"，target 为空表示没有目标。
            const auto want = splitComma(step.argument);
            std::size_t wantCount = 0;
            if (want.empty() || !parseNumber(want[0], wantCount)) {
                fail("expect-clean 参数不是数字: " + step.argument);
                continue;
            }
            const std::size_t got = session->tracker().cleanSelectionCount();
            const std::string gotTarget =
                session->tracker().lastCleanTarget();
            const std::string wantTarget = want.size() > 1 ? want[1] : "";
            if (got != wantCount || gotTarget != wantTarget) {
                fail("expect-clean got=" + std::to_string(got) + "/" +
                     gotTarget + " want=" + std::to_string(wantCount) + "/" +
                     wantTarget);
            }
            if (trace) {
                std::cout << "  expect-clean\t" << step.argument
                          << "\tgot=" << got << "/" << gotTarget << '\n';
            }
        } else if (step.command == "expect-pending") {
            // 待定选择条数：上屏后立刻是 1，退格 / 删除之后是 0。
            std::size_t want = 0;
            if (!parseNumber(step.argument, want)) {
                fail("expect-pending 参数不是数字: " + step.argument);
                continue;
            }
            const std::size_t got = session->tracker().pendingSelectionCount();
            if (got != want) {
                fail("expect-pending got=" + std::to_string(got) +
                     " want=" + std::to_string(want));
            }
            if (trace) {
                std::cout << "  expect-pending\t" << want << "\tgot=" << got
                          << '\n';
            }
        } else if (step.command == "expect-empty-evidence") {
            const auto count = session->tracker().evidenceCount();
            if (count != 0) {
                fail("expect-empty-evidence got=" + std::to_string(count));
            }
            if (trace) {
                std::cout << "  expect-empty-evidence\t"
                          << (count == 0 ? "PASS" : "FAIL") << '\n';
            }
        } else {
            fail("未知指令 " + step.command);
        }
    }
    return result;
}

int runAll(const std::vector<Case> &cases, bool trace,
           huixin::PinyinCore &core, bool defaultDual) {
    std::size_t passed = 0;
    std::size_t failed = 0;
    for (const auto &testCase : cases) {
        const auto result = runCase(testCase, trace, core, defaultDual);
        if (result.failures.empty()) {
            if (!trace) {
                std::cout << "PASS\t" << result.name << '\n';
            } else {
                std::cout << "  -> PASS\t" << result.name << '\n';
            }
            ++passed;
        } else {
            std::cout << "FAIL\t" << result.name;
            for (const auto &failure : result.failures) {
                std::cout << "\t" << failure;
            }
            std::cout << '\n';
            ++failed;
        }
    }
    std::cout << "total=" << (passed + failed) << " pass=" << passed
              << " fail=" << failed << '\n';
    return failed == 0 ? kExitOk : kExitFail;
}

/// 场景里的一步。只用到 type / backspace / select / idle / delete。
struct Scenario {
    std::string name;
    std::string keys;
    std::string target;
    /// 取样前：把会话带到「用户看到初选名次」的位置。
    std::vector<Step> warmup;
    /// 取样后、终测前：退回与重选动作。
    std::vector<Step> actions;
};

/// 在候选列表里找文本的位置，找不到返回 -1。
long rankOf(const huixin::PinyinSession &session, const std::string &text) {
    const auto &candidates = session.candidates();
    for (std::size_t i = 0; i < candidates.size(); ++i) {
        if (candidates[i].text == text) {
            return static_cast<long>(i);
        }
    }
    return -1;
}

bool applyScenarioStep(const Step &step, huixin::PinyinSession &session,
                       const std::shared_ptr<VirtualClock> &clock,
                       std::string &error) {
    if (step.command == "type") {
        if (!session.type(step.argument)) {
            error = "无法输入: " + step.argument;
            return false;
        }
        return true;
    }
    if (step.command == "backspace") {
        std::size_t count = 0;
        if (!parseNumber(step.argument, count)) {
            error = "backspace 参数不是数字: " + step.argument;
            return false;
        }
        for (std::size_t i = 0; i < count; ++i) {
            if (!session.backspace()) {
                // 缓冲已空，这一下删的是已上屏的字。
                session.deleteCommitted(1);
            }
        }
        return true;
    }
    if (step.command == "select") {
        std::size_t index = 0;
        if (!parseNumber(step.argument, index)) {
            error = "select 参数不是数字: " + step.argument;
            return false;
        }
        std::string text;
        bool complete = false;
        if (!session.select(index, text, &complete)) {
            error = "select 越界或失败: " + step.argument;
            return false;
        }
        if (complete) {
            session.clear();
        }
        return true;
    }
    if (step.command == "idle") {
        try {
            clock->advance(std::stoll(step.argument));
        } catch (...) {
            error = "idle 参数不是数字: " + step.argument;
            return false;
        }
        return true;
    }
    if (step.command == "delete") {
        std::size_t count = 0;
        if (!parseNumber(step.argument, count)) {
            error = "delete 参数不是数字: " + step.argument;
            return false;
        }
        session.deleteCommitted(count);
        return true;
    }
    error = "场景不支持指令 " + step.command;
    return false;
}

bool runScenario(const Scenario &scenario, huixin::PinyinCore &core,
                 bool &valid, long &rankBefore, long &rankAfter,
                 std::string &error) {
    valid = false;
    rankBefore = -1;
    rankAfter = -1;
    auto clock = std::make_shared<VirtualClock>();
    huixin::PinyinSession session(core.ime(), &core.corrector(),
                                  clockOf(clock));
    session.setLearningEnabled(true);
    session.setDualTrack(false);
    if (!session.available()) {
        error = "会话不可用";
        return false;
    }
    for (const auto &step : scenario.warmup) {
        if (!applyScenarioStep(step, session, clock, error)) {
            return false;
        }
    }
    rankBefore = rankOf(session, scenario.target);
    for (const auto &step : scenario.actions) {
        if (!applyScenarioStep(step, session, clock, error)) {
            return false;
        }
    }
    // 动作做完后再输入同一 keys，取第二次名次。
    if (!session.type(scenario.keys)) {
        error = "无法重新输入: " + scenario.keys;
        return false;
    }
    rankAfter = rankOf(session, scenario.target);
    // 预热名次 < 1 说明目标本来就靠前，证明不了前进。
    valid = rankBefore >= 1;
    return true;
}

std::vector<Scenario> builtinScenarios() {
    return {
        Scenario{"retype", "shijie", "视界",
                 {{"type", "shijie"},
                  {"backspace", "6"},
                  {"type", "shijie"}},
                 {{"select", "3"}}},
        Scenario{"retract", "shijie", "视界",
                 {{"type", "shijie"}},
                 {{"select", "0"},
                  {"idle", "500"},
                  {"backspace", "1"},
                  {"type", "shijie"},
                  {"select", "3"}}},
        Scenario{"split", "shijian", "事件",
                 {{"type", "shijian"}},
                 {{"backspace", "7"},
                  {"type", "shi"},
                  {"select", "3"},
                  {"type", "jian"},
                  {"select", "1"}}},
    };
}

int runScenarios(const std::vector<std::string> &names,
                 huixin::PinyinCore &core) {
    const auto scenarios = builtinScenarios();
    std::vector<const Scenario *> selected;
    for (const auto &name : names) {
        if (name == "all") {
            for (const auto &scenario : scenarios) {
                selected.push_back(&scenario);
            }
            continue;
        }
        bool found = false;
        for (const auto &scenario : scenarios) {
            if (scenario.name == name) {
                selected.push_back(&scenario);
                found = true;
                break;
            }
        }
        if (!found) {
            std::cerr << "未知场景: " << name << '\n';
            return kExitFail;
        }
    }

    std::size_t passed = 0;
    std::size_t failed = 0;
    for (const Scenario *scenario : selected) {
        bool valid = false;
        long rankBefore = -1;
        long rankAfter = -1;
        std::string error;
        const bool ran = runScenario(*scenario, core, valid, rankBefore,
                                     rankAfter, error);
        const bool ok = ran && valid && rankAfter >= 0 &&
                        rankAfter < rankBefore;
        if (ok) {
            ++passed;
        } else {
            ++failed;
        }
        std::cout << "case: name=" << scenario->name
                  << " target=" << scenario->target
                  << " rank_before=" << rankBefore
                  << " rank_after=" << rankAfter
                  << " ok=" << (ok ? 1 : 0);
        if (!error.empty()) {
            std::cout << " error=" << error;
        } else if (ran && !valid) {
            std::cout << " error=invalid_baseline";
        }
        std::cout << '\n';
    }
    std::cout << "total=" << (passed + failed) << " pass=" << passed
              << " fail=" << failed << '\n';
    return failed == 0 ? kExitOk : kExitFail;
}

void usage() {
    std::cerr << "用法: huixin-session-probe --trace <tsv> | --cases <tsv>"
                 " [--dual 0|1]\n"
                 "      huixin-session-probe --scenario retype|retract|split|all"
                 " [--scenario ...]\n";
}

} // namespace

int main(int argc, char **argv) {
    // 命令行输出要能直接比对，日志只留告警。
    huixin::platform::setLogLevel(huixin::platform::LogLevel::Error);

    std::string mode;
    std::string path;
    std::vector<std::string> scenarios;
    bool defaultDual = false;
    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        auto value = [&](std::string &out) -> bool {
            if (i + 1 >= argc) {
                return false;
            }
            out = argv[++i];
            return true;
        };
        if (arg == "--trace" || arg == "--cases") {
            if (!mode.empty() || !value(path)) {
                usage();
                return kExitFail;
            }
            mode = arg;
        } else if (arg == "--scenario") {
            std::string name;
            if (!value(name)) {
                usage();
                return kExitFail;
            }
            scenarios.push_back(name);
        } else if (arg.rfind("--scenario=", 0) == 0) {
            scenarios.push_back(arg.substr(11));
        } else if (arg == "--dual") {
            std::string flag;
            if (!value(flag) || (flag != "0" && flag != "1")) {
                usage();
                return kExitFail;
            }
            defaultDual = flag == "1";
        } else {
            usage();
            return kExitFail;
        }
    }

    if (!scenarios.empty()) {
        if (!mode.empty() || !path.empty()) {
            usage();
            return kExitFail;
        }
        // 夹具落在 build/ 下，不读也不写用户数据目录。
        const std::filesystem::path root("build/session-scenario-fixture");
        std::error_code ec;
        std::filesystem::create_directories(root / "learning", ec);
        if (ec) {
            std::cerr << "夹具目录写不进去: " << root.string() << '\n';
            return kExitUnavailable;
        }
        huixin::PinyinCore core(root.string());
        if (!core.available()) {
            std::cerr << "词库或语言模型不可用\n";
            return kExitUnavailable;
        }
        core.setupCorrection();
        return runScenarios(scenarios, core);
    }

    if (mode.empty() || path.empty()) {
        usage();
        return kExitFail;
    }

    bool ok = false;
    const auto cases = loadCases(path, ok);
    if (!ok) {
        return kExitUnavailable;
    }

    // 批量用例用 build/ 下的空数据目录：不读用户权重，结果可复现。
    const std::filesystem::path root("build/session-cases-fixture");
    std::error_code ec;
    std::filesystem::remove_all(root, ec);
    std::filesystem::create_directories(root / "learning", ec);
    if (ec) {
        std::cerr << "夹具目录写不进去: " << root.string() << '\n';
        return kExitUnavailable;
    }
    huixin::PinyinCore core(root.string());
    if (!core.available()) {
        std::cerr << "词库或语言模型不可用\n";
        return kExitUnavailable;
    }
    core.setupCorrection();

    return runAll(cases, mode == "--trace", core, defaultDual);
}
