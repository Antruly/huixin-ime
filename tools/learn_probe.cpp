// huixin-learn-probe：全局学习的脚本化验收工具。
// 逐条执行用例，PASS / FAIL，末行汇总。
// 退出码：0 全过，1 有用例失败，3 数据目录不可写或参数不对。
// 判定全部走 GlobalLearner 的同一套代码，这里只做脚本驱动与断言。
// --dir 必须指到 build/ 下，绝不写用户目录。

#include "../src/global_learner.h"

#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

constexpr int kExitOk = 0;
constexpr int kExitFail = 1;
constexpr int kExitUnavailable = 3;

/// 去掉行尾空白和 \r。空行、注释行返回 false。
bool cleanLine(std::string &line) {
    while (!line.empty() && (line.back() == '\r' || line.back() == ' ' ||
                             line.back() == '\t')) {
        line.pop_back();
    }
    return !line.empty() && line.front() != '#';
}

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

bool parseNumber(const std::string &text, std::size_t &value) {
    try {
        std::size_t used = 0;
        const auto parsed = std::stoull(text, &used);
        if (used != text.size()) {
            return false;
        }
        value = static_cast<std::size_t>(parsed);
        return true;
    } catch (...) {
        return false;
    }
}

bool parseDouble(const std::string &text, double &value) {
    try {
        std::size_t used = 0;
        value = std::stod(text, &used);
        return used == text.size();
    } catch (...) {
        return false;
    }
}

std::chrono::system_clock::time_point parseIso(const std::string &text) {
    std::tm tm{};
    if (std::sscanf(text.c_str(), "%4d-%2d-%2dT%2d:%2d:%2d", &tm.tm_year,
                    &tm.tm_mon, &tm.tm_mday, &tm.tm_hour, &tm.tm_min,
                    &tm.tm_sec) != 6) {
        return {};
    }
    tm.tm_year -= 1900;
    tm.tm_mon -= 1;
    tm.tm_isdst = -1;
    const std::time_t secs = std::mktime(&tm);
    if (secs == static_cast<std::time_t>(-1)) {
        return {};
    }
    return std::chrono::system_clock::from_time_t(secs);
}

struct Step {
    std::vector<std::string> fields;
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
        cases.back().steps.push_back(Step{fields});
    }
    ok = true;
    return cases;
}

/// 数据目录必须在 build/ 下，且不能落在用户数据目录里。
bool safeDir(const std::string &raw, std::filesystem::path &out) {
    std::error_code ec;
    const auto absolute = std::filesystem::absolute(raw, ec);
    if (ec) {
        return false;
    }
    const auto normalized = absolute.lexically_normal();
    bool underBuild = false;
    for (const auto &part : normalized) {
        if (part == "build") {
            underBuild = true;
            break;
        }
    }
    if (!underBuild) {
        return false;
    }
    // 只挡住用户数据目录，别把 ~ 下的 build/ 也挡了。
    std::vector<std::filesystem::path> userRoots;
    if (const char *xdg = std::getenv("XDG_DATA_HOME"); xdg && *xdg) {
        userRoots.emplace_back(std::filesystem::path(xdg).lexically_normal());
    }
    if (const char *home = std::getenv("HOME"); home && *home) {
        userRoots.emplace_back(std::filesystem::path(home).lexically_normal() /
                              ".local" / "share");
    }
    auto prefix = [](const std::filesystem::path &base,
                     const std::filesystem::path &path) {
        auto b = base.begin();
        auto p = path.begin();
        for (; b != base.end(); ++b, ++p) {
            if (p == path.end() || *b != *p) {
                return false;
            }
        }
        return true;
    };
    for (const auto &root : userRoots) {
        if (!root.empty() && prefix(root, normalized)) {
            return false;
        }
    }
    out = normalized;
    return true;
}

bool hasTmp(const std::filesystem::path &dir) {
    std::error_code ec;
    if (!std::filesystem::exists(dir, ec)) {
        return false;
    }
    for (std::filesystem::recursive_directory_iterator it(dir, ec), end;
         !ec && it != end; it.increment(ec)) {
        if (it->path().extension() == ".tmp") {
            return true;
        }
    }
    return false;
}

class Runner {
public:
    Runner(std::filesystem::path dir, bool enabled, std::size_t maxEntries)
        : dir_(std::move(dir)), enabled_(enabled), initialEnabled_(enabled),
          maxEntries_(maxEntries), clock_(parseIso("2026-12-07T00:00:00")) {}

    CaseResult run(const Case &testCase, std::size_t index) {
        CaseResult result;
        result.name = testCase.name;
        caseDir_ = dir_ / ("case-" + std::to_string(index));
        std::error_code ec;
        std::filesystem::remove_all(caseDir_, ec);
        std::filesystem::create_directories(caseDir_, ec);
        edges_.clear();
        learner_.reset();
        // 每条用例从命令行给的开关起步，互不串味。
        enabled_ = initialEnabled_;
        clock_ = parseIso("2026-12-07T00:00:00");
        if (enabled_) {
            startLearner();
        }
        for (const auto &step : testCase.steps) {
            execute(step, result);
        }
        learner_.reset();
        return result;
    }

private:
    std::string weightsPath() const {
        return (caseDir_ / "learning" / "weights.tsv").string();
    }

    void startLearner() {
        huixin::LearnConfig config;
        config.enabled = true;
        config.dir = caseDir_.string();
        config.maxEntries = maxEntries_;
        learner_ = std::make_unique<huixin::GlobalLearner>(
            config, [this] { return clock_; });
    }

    void fail(CaseResult &result, const std::string &message) {
        result.failures.push_back(message);
    }

    static void need(const Step &step, std::size_t count, CaseResult &result,
                     bool &ok) {
        ok = step.fields.size() >= count;
        if (!ok) {
            result.failures.push_back("参数不够: " + step.fields[0]);
        }
    }

    void execute(const Step &step, CaseResult &result) {
        const std::string &command = step.fields[0];
        const auto arg = [&step](std::size_t i) -> const std::string & {
            static const std::string empty;
            return i < step.fields.size() ? step.fields[i] : empty;
        };

        if (command == "enable") {
            enabled_ = true;
            if (!learner_) {
                startLearner();
            }
            return;
        }
        if (command == "disable") {
            enabled_ = false;
            learner_.reset();
            return;
        }
        if (command == "session-begin") {
            edges_.clear();
            return;
        }
        if (command == "signal") {
            bool ok = false;
            need(step, 4, result, ok);
            if (!ok) {
                return;
            }
            if (arg(1) != "retract" && arg(1) != "split" &&
                arg(1) != "retype") {
                fail(result, "未知信号种类: " + arg(1));
                return;
            }
            huixin::LearnedEdge edge;
            edge.source = arg(1);
            edge.pattern = arg(2);
            edge.target = arg(3);
            edges_.push_back(std::move(edge));
            return;
        }
        if (command == "session-end") {
            if (learner_) {
                learner_->endSession(edges_);
            }
            edges_.clear();
            return;
        }
        if (command == "commits") {
            std::size_t count = 0;
            if (!parseNumber(arg(1), count)) {
                fail(result, "commits 参数不是数字: " + arg(1));
                return;
            }
            if (learner_) {
                for (std::size_t i = 0; i < count; ++i) {
                    learner_->noteCommit();
                }
            }
            return;
        }
        if (command == "clock") {
            const auto stamp = parseIso(arg(1));
            if (stamp == std::chrono::system_clock::time_point{}) {
                fail(result, "clock 参数不是时间: " + arg(1));
                return;
            }
            clock_ = stamp;
            return;
        }
        if (command == "decay") {
            double days = 0.0;
            if (!parseDouble(arg(1), days)) {
                fail(result, "decay 参数不是数字: " + arg(1));
                return;
            }
            clock_ += std::chrono::duration_cast<std::chrono::system_clock::duration>(
                std::chrono::duration<double>(days * 86400.0));
            if (learner_) {
                learner_->decay(clock_);
            }
            return;
        }
        if (command == "flush") {
            if (learner_) {
                learner_->flush();
            }
            return;
        }
        if (command == "max-entries") {
            // 用例内改上限，两条命令行走同一份用例。
            std::size_t limit = 0;
            if (!parseNumber(arg(1), limit) || limit == 0) {
                fail(result, "max-entries 参数不对: " + arg(1));
                return;
            }
            maxEntries_ = limit;
            if (learner_) {
                startLearner();
            }
            return;
        }
        if (command == "reload") {
            if (learner_ && !learner_->reload()) {
                fail(result, "reload 失败");
            }
            return;
        }
        if (command == "undo") {
            bool ok = false;
            need(step, 3, result, ok);
            if (!ok) {
                return;
            }
            if (!learner_ || !learner_->undo(arg(1), arg(2))) {
                fail(result, "undo 没删掉: " + arg(1) + "/" + arg(2));
            }
            return;
        }
        if (command == "expect-entry") {
            bool ok = false;
            need(step, 6, result, ok);
            if (!ok) {
                return;
            }
            double wantW = 0.0;
            std::size_t wantN = 0;
            std::size_t wantSessions = 0;
            if (!parseDouble(arg(3), wantW) || !parseNumber(arg(4), wantN) ||
                !parseNumber(arg(5), wantSessions)) {
                fail(result, "expect-entry 数值不对");
                return;
            }
            const auto record =
                learner_ ? learner_->find(arg(1), arg(2)) : std::nullopt;
            if (!record) {
                fail(result, "expect-entry 缺条目: " + arg(1) + "/" + arg(2));
                return;
            }
            if (std::abs(record->w - wantW) > 0.01) {
                fail(result, "expect-entry w got=" + std::to_string(record->w) +
                                 " want=" + std::to_string(wantW));
            }
            if (record->nEff != wantN) {
                fail(result, "expect-entry n_eff got=" +
                                 std::to_string(record->nEff) +
                                 " want=" + std::to_string(wantN));
            }
            if (record->sessions != wantSessions) {
                fail(result, "expect-entry sessions got=" +
                                 std::to_string(record->sessions) +
                                 " want=" + std::to_string(wantSessions));
            }
            return;
        }
        if (command == "expect-missing") {
            bool ok = false;
            need(step, 3, result, ok);
            if (!ok) {
                return;
            }
            const auto record =
                learner_ ? learner_->find(arg(1), arg(2)) : std::nullopt;
            if (record) {
                fail(result, "expect-missing 还有条目: " + arg(1) + "/" +
                                 arg(2));
            }
            return;
        }
        if (command == "expect-count") {
            std::size_t want = 0;
            if (!parseNumber(arg(1), want)) {
                fail(result, "expect-count 参数不是数字: " + arg(1));
                return;
            }
            const std::size_t got = learner_ ? learner_->size() : 0;
            if (got != want) {
                fail(result, "expect-count got=" + std::to_string(got) +
                                 " want=" + std::to_string(want));
            }
            return;
        }
        if (command == "expect-file") {
            const bool exists = std::filesystem::exists(weightsPath());
            const bool want = arg(1) == "1";
            if (exists != want) {
                fail(result, std::string("expect-file got=") +
                                 (exists ? "1" : "0") + " want=" + arg(1));
            }
            return;
        }
        if (command == "expect-no-tmp") {
            if (hasTmp(caseDir_)) {
                fail(result, "目录里还有 .tmp");
            }
            return;
        }
        fail(result, "未知指令 " + command);
    }

    std::filesystem::path dir_;
    std::filesystem::path caseDir_;
    bool enabled_ = false;
    bool initialEnabled_ = false;
    std::size_t maxEntries_ = 2000;
    std::chrono::system_clock::time_point clock_;
    std::unique_ptr<huixin::GlobalLearner> learner_;
    std::vector<huixin::LearnedEdge> edges_;
};

void usage() {
    std::cerr << "用法: huixin-learn-probe --cases <tsv> [--dir <目录>] "
                 "[--enable 0|1] [--max-entries N]\n"
                 "用例内可用 max-entries <N> 改上限。\n";
}

bool checkWritable(const std::filesystem::path &dir) {
    std::error_code ec;
    std::filesystem::create_directories(dir, ec);
    if (ec) {
        std::cerr << "数据目录建不出来: " << dir.string() << ": "
                  << ec.message() << '\n';
        return false;
    }
    const auto probe = dir / ".write-test";
    {
        std::ofstream out(probe, std::ios::out | std::ios::trunc);
        if (!out) {
            std::cerr << "数据目录不可写: " << dir.string() << '\n';
            return false;
        }
        out << "ok\n";
    }
    std::filesystem::remove(probe, ec);
    return true;
}

} // namespace

int main(int argc, char **argv) {
    std::string casesPath;
    std::string dirArg = "build/learn-db";
    bool enabled = false;
    std::size_t maxEntries = 2000;

    for (int i = 1; i < argc; ++i) {
        const std::string_view arg(argv[i]);
        const auto value = [&]() -> std::string {
            return i + 1 < argc ? std::string(argv[++i]) : std::string();
        };
        if (arg == "--cases") {
            casesPath = value();
        } else if (arg == "--dir") {
            dirArg = value();
        } else if (arg == "--enable") {
            const std::string flag = value();
            if (flag != "0" && flag != "1") {
                usage();
                return kExitFail;
            }
            enabled = flag == "1";
        } else if (arg == "--max-entries") {
            if (!parseNumber(value(), maxEntries)) {
                usage();
                return kExitFail;
            }
        } else {
            usage();
            return kExitFail;
        }
    }
    if (casesPath.empty()) {
        usage();
        return kExitFail;
    }

    bool ok = false;
    const auto cases = loadCases(casesPath, ok);
    if (!ok) {
        return kExitUnavailable;
    }

    std::filesystem::path dir;
    if (!safeDir(dirArg, dir)) {
        std::cerr << "--dir 必须指到 build/ 下，且不能是用户目录: " << dirArg
                  << '\n';
        return kExitUnavailable;
    }
    std::error_code ec;
    std::filesystem::remove_all(dir, ec);
    if (!checkWritable(dir)) {
        return kExitUnavailable;
    }

    Runner runner(dir, enabled, maxEntries);
    std::size_t passed = 0;
    std::size_t failed = 0;
    std::size_t index = 0;
    for (const auto &testCase : cases) {
        ++index;
        const auto result = runner.run(testCase, index);
        if (result.failures.empty()) {
            std::cout << "PASS\t" << result.name << '\n';
            ++passed;
        } else {
            std::cout << "FAIL\t" << result.name;
            for (const auto &failure : result.failures) {
                std::cout << '\t' << failure;
            }
            std::cout << '\n';
            ++failed;
        }
    }
    std::cout << "total=" << (passed + failed) << " pass=" << passed
              << " fail=" << failed << '\n';
    return failed == 0 ? kExitOk : kExitFail;
}
