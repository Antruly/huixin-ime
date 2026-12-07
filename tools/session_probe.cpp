// huixin-session-probe：会话学习的脚本化验收工具。
//   --trace <tsv> 逐步执行脚本，打印每步候选前 5 条与会话证据条数
//   --cases <tsv> 批量跑，逐条 PASS / FAIL，末行汇总
//   --dual 0|1    默认单轨；用例里的 dual 指令可单独覆盖
// 退出码：0 全过，1 有用例失败，3 词库或语言模型不可用。
// 虚拟时钟由 idle 指令推进，不走真实 sleep。
// 会话判定全部走 PinyinSession 里的同一套代码，这里只做脚本驱动与断言。
//
// 指令：type / backspace / select / enter / delete / idle / dual /
//       expect-top1 / expect-list / expect-marks / expect-empty-evidence /
//       expect-buffer / expect-commit。
// select 与引擎一致：整段选完才清缓冲，只选了一部分就保留剩余拼音。
// enter 模拟回车原样上屏。expect-commit 比对本用例累计上屏的文本，
// expect-buffer 比对当前原始按键缓冲。

#include "../src/pinyin_core.h"
#include "../src/session_rank.h"

#include <fcitx-utils/log.h>

#include <chrono>
#include <cstddef>
#include <fstream>
#include <iostream>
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
    try {
        value = static_cast<std::size_t>(std::stoul(text));
        return true;
    } catch (...) {
        return false;
    }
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

void usage() {
    std::cerr << "用法: huixin-session-probe --trace <tsv> | --cases <tsv>"
                 " [--dual 0|1]\n";
}

} // namespace

int main(int argc, char **argv) {
    // 命令行输出要能直接比对，日志只留告警。
    fcitx::Log::setLogRule("default=3");
    if (argc != 3 && argc != 5) {
        usage();
        return kExitFail;
    }
    const std::string mode = argv[1];
    if (mode != "--trace" && mode != "--cases") {
        usage();
        return kExitFail;
    }
    bool defaultDual = false;
    if (argc == 5) {
        if (std::string(argv[3]) != "--dual") {
            usage();
            return kExitFail;
        }
        const std::string value = argv[4];
        if (value != "0" && value != "1") {
            usage();
            return kExitFail;
        }
        defaultDual = value == "1";
    }

    bool ok = false;
    const auto cases = loadCases(argv[2], ok);
    if (!ok) {
        return kExitUnavailable;
    }

    huixin::PinyinCore core;
    if (!core.available()) {
        std::cerr << "词库或语言模型不可用\n";
        return kExitUnavailable;
    }
    core.setupCorrection();

    return runAll(cases, mode == "--trace", core, defaultDual);
}
