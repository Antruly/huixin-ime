// huixin-session-probe：会话学习的脚本化验收工具。
//   --trace <tsv> 逐步执行脚本，打印每步候选前 5 条与会话证据条数
//   --cases <tsv> 批量跑，逐条 PASS / FAIL，末行汇总
// 退出码：0 全过，1 有用例失败，3 词库或语言模型不可用。
// 虚拟时钟由 idle 指令推进，不走真实 sleep。
// 会话判定全部走 PinyinSession 里的同一套代码，这里只做脚本驱动与断言。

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

/// 候选文本；没有这一条时用 `-`。
std::string textAt(const std::vector<huixin::Candidate> &candidates,
                   std::size_t index) {
    return index < candidates.size() ? candidates[index].text : "-";
}

/// 候选标记；空标记显示为 `-`，与用例里的写法一致。
std::string markAt(const std::vector<huixin::Candidate> &candidates,
                   std::size_t index) {
    if (index >= candidates.size() || candidates[index].badge.empty()) {
        return "-";
    }
    return candidates[index].badge;
}

/// 候选前 5 条的得分细节。
void printTop(const huixin::PinyinSession &session) {
    const auto &candidates = session.candidates();
    const auto &scores = session.rankScores();
    const std::size_t count = std::min<std::size_t>(5, candidates.size());
    if (count == 0) {
        std::cout << "    (无候选)\n";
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
    std::cout << "    cand0=" << textAt(candidates, 0)
              << "|mark0=" << markAt(candidates, 0)
              << " cand1=" << textAt(candidates, 1)
              << "|mark1=" << markAt(candidates, 1) << '\n';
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

/// 跑完一个用例；trace 为 true 时逐步打印。
CaseResult runCase(const Case &testCase, bool trace, bool dual,
                   huixin::PinyinCore &core) {
    CaseResult result;
    result.name = testCase.name;

    auto clock = std::make_shared<VirtualClock>();
    auto session = std::make_unique<huixin::PinyinSession>(
        core.ime(), &core.corrector(), clockOf(clock));
    session->setLearningEnabled(true);
    session->setDualTrack(dual);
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
            if (!session->select(index, text)) {
                fail("select 越界或失败: " + step.argument);
            } else {
                session->clear();
            }
            if (trace) {
                std::cout << "  select\t" << step.argument << "\t-> " << text
                          << '\n';
                printEvidence(*session);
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
        } else if (step.command == "dual") {
            if (step.argument == "0" || step.argument == "1") {
                session->setDualTrack(step.argument == "1");
            } else {
                fail("dual 参数只能是 0 或 1: " + step.argument);
            }
            if (trace) {
                std::cout << "  dual\t" << step.argument << '\n';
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
        } else if (step.command == "expect-marks") {
            const auto &candidates = session->candidates();
            const auto want = splitComma(step.argument);
            if (want.size() < 2) {
                fail("expect-marks 需要两个标记: " + step.argument);
                continue;
            }
            const std::string got = markAt(candidates, 0) + "," +
                                    markAt(candidates, 1);
            const std::string expected = want[0] + "," + want[1];
            if (got != expected) {
                fail("expect-marks got=" + got + " want=" + expected);
            }
            if (trace) {
                std::cout << "  expect-marks\t" << expected << "\tgot=" << got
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

int runAll(const std::vector<Case> &cases, bool trace, bool dual,
           huixin::PinyinCore &core) {
    std::size_t passed = 0;
    std::size_t failed = 0;
    for (const auto &testCase : cases) {
        const auto result = runCase(testCase, trace, dual, core);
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
    std::cerr << "用法: huixin-session-probe --trace <tsv> [--dual 0|1]\n"
                 "      huixin-session-probe --cases <tsv> [--dual 0|1]\n";
}

} // namespace

int main(int argc, char **argv) {
    // 命令行输出要能直接比对，日志只留告警。
    fcitx::Log::setLogRule("default=3");
    std::string mode;
    std::string path;
    bool dual = false;
    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        if (arg == "--dual") {
            if (i + 1 >= argc) {
                usage();
                return kExitFail;
            }
            const std::string value = argv[++i];
            if (value != "0" && value != "1") {
                usage();
                return kExitFail;
            }
            dual = value == "1";
        } else if ((arg == "--trace" || arg == "--cases") && mode.empty() &&
                   i + 1 < argc) {
            mode = arg;
            path = argv[++i];
        } else {
            usage();
            return kExitFail;
        }
    }
    if (mode.empty()) {
        usage();
        return kExitFail;
    }

    bool ok = false;
    const auto cases = loadCases(path, ok);
    if (!ok) {
        return kExitUnavailable;
    }

    huixin::PinyinCore core;
    if (!core.available()) {
        std::cerr << "词库或语言模型不可用\n";
        return kExitUnavailable;
    }
    core.setupCorrection();

    return runAll(cases, mode == "--trace", dual, core);
}
