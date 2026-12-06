// huixin-session-probe：会话学习的脚本化验收工具。
//   --trace <tsv> 逐步执行脚本，打印每步候选前 5 条与会话证据条数
//   --cases <tsv> 批量跑，逐条 PASS / FAIL，末行汇总
// 退出码：0 全过，1 有用例失败，3 词库或语言模型不可用。
// 虚拟时钟由 idle 指令推进，不走真实 sleep。

#include "../src/pinyin_core.h"
#include "../src/session_rank.h"

#include <fcitx-utils/log.h>

#include <chrono>
#include <cstddef>
#include <fstream>
#include <iostream>
#include <memory>
#include <sstream>
#include <string>
#include <string_view>
#include <unordered_map>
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
    bool ran = false;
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
}

void printEvidence(const huixin::PinyinSession &session) {
    std::cout << "    evidence=" << session.tracker().evidenceCount()
              << " prefix=" << session.tracker().prefixTruncations()
              << '\n';
}

/// 跑完一个用例；trace 为 true 时逐步打印。
CaseResult runCase(const Case &testCase, bool trace,
                   huixin::PinyinCore &core) {
    CaseResult result;
    result.name = testCase.name;
    result.ran = true;

    auto clock = std::make_shared<VirtualClock>();
    auto session = std::make_unique<huixin::PinyinSession>(
        core.ime(), &core.corrector(), clockOf(clock));
    if (!session->available()) {
        result.failures.push_back("会话不可用");
        return result;
    }
    session->setLearningEnabled(true);

    if (trace) {
        std::cout << "case\t" << testCase.name << '\n';
    }

    auto fail = [&result](const std::string &message) {
        result.failures.push_back(message);
    };

    for (const auto &step : testCase.steps) {
        const auto now = clock->now;
        (void)now;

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
            try {
                count = static_cast<std::size_t>(
                    std::stoul(step.argument));
            } catch (...) {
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
            try {
                index = static_cast<std::size_t>(
                    std::stoul(step.argument));
            } catch (...) {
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
            try {
                count = static_cast<std::size_t>(
                    std::stoul(step.argument));
            } catch (...) {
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
            if (candidates.empty() || candidates.front().text != step.argument) {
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
        } else if (step.command == "expect-empty-evidence") {
            const auto count = session->tracker().evidenceCount();
            if (count != 0) {
                fail("expect-empty-evidence got=" + std::to_string(count));
            }
            if (trace) {
                std::cout << "  expect-empty-evidence\t" << (count == 0 ? "PASS" : "FAIL")
                          << '\n';
            }
        } else {
            fail("未知指令 " + step.command);
        }
    }
    return result;
}

int runAll(const std::vector<Case> &cases, bool trace,
           huixin::PinyinCore &core) {
    std::size_t passed = 0;
    std::size_t failed = 0;
    for (const auto &testCase : cases) {
        const auto result = runCase(testCase, trace, core);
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
    std::cerr << "用法: huixin-session-probe --trace <tsv> | --cases <tsv>\n";
}

} // namespace

int main(int argc, char **argv) {
    // 命令行输出要能直接比对，日志只留告警。
    fcitx::Log::setLogRule("default=3");
    if (argc != 3) {
        usage();
        return kExitFail;
    }
    const std::string mode = argv[1];
    if (mode != "--trace" && mode != "--cases") {
        usage();
        return kExitFail;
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

    return runAll(cases, mode == "--trace", core);
}
