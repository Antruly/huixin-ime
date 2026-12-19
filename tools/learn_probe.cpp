// huixin-learn-probe：全局学习的脚本化验收工具。
// 逐条执行用例，PASS / FAIL，末行汇总。
//   --cases <tsv>       逐条执行脚本用例
//   --scenario frequency 跑高频选择场景，打印目标词前后名次
// 退出码：0 全过，1 有用例失败，3 数据目录不可写或参数不对。
// 判定全部走 GlobalLearner 的同一套代码，这里只做脚本驱动与断言。
// --dir 必须指到 build/ 下，绝不写用户目录。

#include "core/global_learner.h"
#include "core/pinyin_core.h"
#include "core/session_rank.h"

#include <fcitx-utils/log.h>

#include <algorithm>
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

// ---- 备份与读盘回退：三条断言，夹具落在 --dir 下，跑完删掉 ----

int gChecks = 0;
int gCheckFailures = 0;

/// 与其余探针同一口径：PASS/FAIL\t名字\t细节，返回值便于串接。
bool check(const std::string &name, bool ok, const std::string &detail) {
    ++gChecks;
    if (!ok) {
        ++gCheckFailures;
    }
    std::printf("%s\t%s\t%s\n", ok ? "PASS" : "FAIL", name.c_str(),
                detail.c_str());
    return ok;
}

bool writeBytes(const std::filesystem::path &path, const std::string &text) {
    std::ofstream out(path, std::ios::out | std::ios::trunc | std::ios::binary);
    if (!out) {
        return false;
    }
    out << text;
    out.flush();
    return static_cast<bool>(out);
}

std::string readBytes(const std::filesystem::path &path) {
    std::ifstream input(path, std::ios::in | std::ios::binary);
    return std::string((std::istreambuf_iterator<char>(input)),
                       std::istreambuf_iterator<char>());
}

std::string sha256Of(const std::filesystem::path &path) {
    const std::string command = "sha256sum '" + path.string() + "' 2>/dev/null";
    std::FILE *pipe = ::popen(command.c_str(), "r");
    if (!pipe) {
        return {};
    }
    char buffer[256] = {};
    std::string out;
    while (std::fgets(buffer, sizeof(buffer), pipe)) {
        out += buffer;
    }
    ::pclose(pipe);
    const auto space = out.find(' ');
    return space == std::string::npos ? std::string() : out.substr(0, space);
}

/// 一条合法权重行：pattern、target、w、nEff、sessions、first、last、source、picks。
constexpr const char *kGoodRow =
    "wrzs\t无人值守\t1.0000\t3\t3\t2026-12-07T21:06:42\t"
    "2026-12-07T21:06:42\timport\t0\n";

/// 建一份只含 dataRoot/learning 的夹具目录。返回 weights.tsv 的路径。
std::filesystem::path makeFixture(const std::filesystem::path &dataRoot,
                                  const std::string &body,
                                  const std::string &backup) {
    std::error_code ec;
    std::filesystem::remove_all(dataRoot, ec);
    std::filesystem::create_directories(dataRoot / "learning", ec);
    const auto weights = dataRoot / "learning" / "weights.tsv";
    writeBytes(weights, body);
    if (!backup.empty()) {
        writeBytes(std::filesystem::path(weights.string() + ".bak"), backup);
    }
    return weights;
}

/// 主文件正常 → main；主文件全坏 + .bak 有一条合法行 → bak 且表非空；
/// 连写两次 → .bak 正好是第一次写盘后的主文件（按字节与 sha256 比）。
void runBackupChecks(const std::filesystem::path &dir) {
    const auto clock = [] { return parseIso("2026-12-07T00:00:00"); };
    const auto makeLearner = [&clock](const std::filesystem::path &dataRoot) {
        huixin::LearnConfig config;
        config.enabled = true;
        config.dir = dataRoot.string();
        return std::make_unique<huixin::GlobalLearner>(config, clock);
    };

    // 1. 主文件有一条合法行：用主文件，不看 .bak。
    const auto mainRoot = dir / "backup-main-ok";
    makeFixture(mainRoot, kGoodRow, "garbage\n");
    std::size_t mainCount = 0;
    std::string mainSource;
    {
        auto learner = makeLearner(mainRoot);
        mainCount = learner->size();
        mainSource = learner->loadSource();
    }
    check("读盘来源 main", mainSource == "main" && mainCount == 1,
          "source=" + mainSource + " entries=" + std::to_string(mainCount));

    // 2. 主文件整份是坏行、.bak 有一条：回退到备份，表不为空。
    const auto fallbackRoot = dir / "backup-fallback";
    makeFixture(fallbackRoot, "garbage\n!!!!\nnope\n", kGoodRow);
    std::size_t fallbackCount = 0;
    std::string fallbackSource;
    {
        auto learner = makeLearner(fallbackRoot);
        fallbackCount = learner->size();
        fallbackSource = learner->loadSource();
    }
    check("主文件全坏回退 .bak", fallbackSource == "bak" && fallbackCount == 1,
          "source=" + fallbackSource +
              " entries=" + std::to_string(fallbackCount));

    // 2b. 主文件和 .bak 都是坏行：一份也交不出合法行时不许报 bak，只能是 none。
    const auto deadRoot = dir / "backup-both-bad";
    makeFixture(deadRoot, "garbage\n!!!!\n", "junk\n");
    std::size_t deadCount = 0;
    std::string deadSource;
    {
        auto learner = makeLearner(deadRoot);
        deadCount = learner->size();
        deadSource = learner->loadSource();
    }
    check("主/备都不可用报 none", deadSource == "none" && deadCount == 0,
          "source=" + deadSource + " entries=" + std::to_string(deadCount));

    // 3. 连写两次：第二次写盘前把第一次的主文件复制成 .bak。
    const auto flushRoot = dir / "backup-flush";
    const auto weights = makeFixture(flushRoot, "", "");
    std::string firstBytes;
    std::string expectedSha;
    std::string bakSha;
    std::string secondBytes;
    bool bakPresent = false;
    {
        auto learner = makeLearner(flushRoot);
        huixin::WeakSelection first;
        first.pattern = "wrzs";
        first.target = "无人值守";
        first.session = 1;
        learner->noteSelection(first);
        learner->flush();
        firstBytes = readBytes(weights);
        expectedSha = sha256Of(weights);

        huixin::WeakSelection second;
        second.pattern = "nihao";
        second.target = "你好";
        second.session = 2;
        learner->noteSelection(second);
        learner->flush();

        const std::filesystem::path bak(weights.string() + ".bak");
        bakPresent = std::filesystem::exists(bak);
        bakSha = sha256Of(bak);
        secondBytes = readBytes(bak);
    }
    check("两次 flush 后 .bak 是上一代",
          bakPresent && !expectedSha.empty() && bakSha == expectedSha &&
              secondBytes == firstBytes,
          "bak_present=" + std::to_string(bakPresent ? 1 : 0) +
              " first=" + expectedSha + " bak=" + bakSha);

    std::error_code ec;
    std::filesystem::remove_all(mainRoot, ec);
    std::filesystem::remove_all(fallbackRoot, ec);
    std::filesystem::remove_all(deadRoot, ec);
    std::filesystem::remove_all(flushRoot, ec);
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
        if (command == "select") {
            // 干净选择的弱信号：pattern / target / 会话序号。
            bool ok = false;
            need(step, 4, result, ok);
            if (!ok) {
                return;
            }
            std::size_t session = 0;
            if (!parseNumber(arg(3), session)) {
                fail(result, "select 会话号不是数字: " + arg(3));
                return;
            }
            if (learner_) {
                huixin::WeakSelection selection;
                selection.pattern = arg(1);
                selection.target = arg(2);
                selection.session = session;
                learner_->noteSelection(selection);
            }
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
                 "      huixin-learn-probe --scenario single|clean|frequency "
                 "[--keys <串>] [--target <词>] [--dir <目录>]\n"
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

long rankOf(const huixin::PinyinSession &session,
            const std::string &text);

// ---- 单次选择场景与干净口径断言 ----

/// 可推进的会话虚拟时钟；GlobalLearner 用单独的系统时钟。
struct VirtualSessionClock {
    std::chrono::steady_clock::time_point now{};

    void advance(std::chrono::milliseconds delta) { now += delta; }
};

huixin::SessionClock sessionClockOf(
    const std::shared_ptr<VirtualSessionClock> &clock) {
    return [clock] { return clock->now; };
}

std::string formatWeight(double value) {
    char buffer[32] = {};
    std::snprintf(buffer, sizeof(buffer), "%.4f", value);
    return buffer;
}

/// 与引擎同一套全局钩子：权重、补词、提位、抑制。
void wireLearner(huixin::PinyinSession &session,
                 const huixin::GlobalLearner &learner) {
    session.setGlobalLookup([&learner](std::string_view pattern,
                                       std::string_view target) {
        const auto record = learner.find(std::string(pattern),
                                         std::string(target));
        return record ? std::min(1.0, record->w) : 0.0;
    });
    session.setGlobalTargets([&learner](std::string_view pattern) {
        return learner.targets(pattern);
    });
    session.setGlobalPromotion([&learner](std::string_view pattern,
                                          std::string_view target) {
        return learner.promotionLevel(std::string(pattern),
                                      std::string(target));
    });
    session.setGlobalSuppress([&learner](std::string_view pattern,
                                         std::string_view target) {
        return learner.suppression(std::string(pattern),
                                   std::string(target));
    });
}

std::string candidateBadgeAt(const huixin::PinyinSession &session,
                             long rank) {
    if (rank < 0 ||
        static_cast<std::size_t>(rank) >= session.candidates().size()) {
        return {};
    }
    return session.candidates()[static_cast<std::size_t>(rank)].badge;
}

std::string candidateLabelAt(const huixin::PinyinSession &session,
                             long rank) {
    if (rank < 0 ||
        static_cast<std::size_t>(rank) >= session.candidates().size()) {
        return {};
    }
    const auto idx = static_cast<std::size_t>(rank);
    return huixin::candidateLabel(idx, session.candidates()[idx].badge);
}

/// 单次选择：打印 rank_before / rank_after_same / rank_after_reload、
/// 权重 w 与本次增量，并断言标签非 ●、retop 为空。
int runSingle(huixin::PinyinCore &core, const std::filesystem::path &dir,
              const std::string &keys, const std::string &target) {
    const auto caseDir = dir / "single";
    std::error_code ec;
    std::filesystem::remove_all(caseDir, ec);
    std::filesystem::create_directories(caseDir, ec);
    if (ec) {
        std::cerr << "建目录失败: " << caseDir.string() << '\n';
        return kExitUnavailable;
    }

    auto sysNow = parseIso("2026-12-01T00:00:00");
    huixin::LearnConfig config;
    config.enabled = true;
    config.dir = caseDir.string();

    long rankBefore = -1;
    long rankAfterSame = -1;
    long rankAfterReload = -1;
    std::string pattern = keys;
    std::string badgeSame;
    std::string labelSame;
    std::string retopSame;
    std::size_t retopCountSame = 0;
    double weight = 0.0;
    double delta = 0.0;
    std::size_t picks = 0;
    std::size_t sessions = 0;
    std::string source;
    bool recordOk = false;
    bool labelOk = false;
    bool reloadRecordOk = false;

    {
        huixin::GlobalLearner learner(config,
                                      [&sysNow] { return sysNow; });
        huixin::PinyinSession session(core.ime(), &core.corrector());
        session.setLearningEnabled(true);
        wireLearner(session, learner);
        if (!session.available() || !session.type(keys)) {
            std::cerr << "无法输入: " << keys << '\n';
            return kExitUnavailable;
        }
        rankBefore = rankOf(session, target);
        if (rankBefore < 1) {
            std::cerr << "选前名次不在第 2 条以后，证明不了前进: "
                      << rankBefore << '\n';
            return kExitUnavailable;
        }

        std::string text;
        bool complete = false;
        if (!session.select(static_cast<std::size_t>(rankBefore), text,
                            &complete) ||
            text != target) {
            std::cerr << "选择目标失败: " << target << '\n';
            return kExitFail;
        }
        if (complete) {
            session.clear();
        }
        if (session.tracker().pendingSelectionCount() != 1) {
            std::cerr << "选择没有挂成待定\n";
            return kExitFail;
        }
        session.tracker().settlePendingSelections(true);
        const auto clean = session.tracker().takeCleanSelections();
        if (clean.size() != 1 || clean.front().target != target) {
            std::cerr << "待定选择没有转正\n";
            return kExitFail;
        }
        pattern = clean.front().pattern;
        huixin::WeakSelection weak;
        weak.pattern = clean.front().pattern;
        weak.target = clean.front().target;
        weak.session = 1;
        weak.leading = clean.front().leading;
        weak.sibling = clean.front().sibling;
        weak.primary = clean.front().primary;
        learner.noteSelection(weak);
        const auto record = learner.find(pattern, target);
        if (record) {
            recordOk = true;
            weight = record->w;
            delta = weight;
            picks = record->picks;
            sessions = record->sessions;
            source = record->source;
        }
        learner.flush();

        // 同一个会话对象再打同一个串，模拟「下次再打 cha」。
        if (!session.type(keys)) {
            std::cerr << "无法重新输入: " << keys << '\n';
            return kExitFail;
        }
        rankAfterSame = rankOf(session, target);
        badgeSame = candidateBadgeAt(session, rankAfterSame);
        labelSame = candidateLabelAt(session, rankAfterSame);
        retopSame = session.ranker().retopTarget(keys);
        retopCountSame = session.ranker().retopCount();
        labelOk = rankAfterSame >= 0 && rankAfterSame <= 1 &&
                  badgeSame.find("●") == std::string::npos &&
                  labelSame.find("●") == std::string::npos &&
                  retopSame.empty() && retopCountSame == 0;
    }

    {
        huixin::GlobalLearner reloaded(config,
                                       [&sysNow] { return sysNow; });
        const auto record = reloaded.find(pattern, target);
        reloadRecordOk = record.has_value() && record->picks == picks &&
                         record->sessions == sessions &&
                         std::abs(record->w - weight) < 1e-9;
        huixin::PinyinSession session(core.ime(), &core.corrector());
        session.setLearningEnabled(true);
        wireLearner(session, reloaded);
        if (!session.available() || !session.type(keys)) {
            std::cerr << "读盘后无法输入: " << keys << '\n';
            return kExitFail;
        }
        rankAfterReload = rankOf(session, target);
    }

    const bool ok = rankBefore >= 1 && rankAfterSame >= 0 &&
                    rankAfterSame <= 1 && rankAfterReload >= 0 &&
                    rankAfterReload <= 1 && recordOk && reloadRecordOk &&
                    labelOk;
    std::cout << "case: name=single keys=" << keys
              << " target=" << target << " rank_before=" << rankBefore
              << " rank_after_same=" << rankAfterSame
              << " rank_after_reload=" << rankAfterReload
              << " w=" << formatWeight(weight)
              << " delta=" << formatWeight(delta) << " picks=" << picks
              << " sessions=" << sessions << " source=" << source
              << " ok=" << (ok ? 1 : 0) << '\n';
    check("全局提位标签非●且retop为空", labelOk,
          "rank_after_same=" + std::to_string(rankAfterSame) +
              " label=" + labelSame + " badge=" + badgeSame +
              " retop_count=" + std::to_string(retopCountSame) +
              " retop_target=" + retopSame +
              " reload_record=" + (reloadRecordOk ? "1" : "0"));
    return ok ? kExitOk : kExitFail;
}

/// 干净口径：待定期间退格/删除作废、5 秒结算、删后重选只学最后一个。
/// 全局与局部都走 SessionTracker 的同一份待定队列。
int runClean(huixin::PinyinCore &core, const std::filesystem::path &dir,
             const std::string &keys, const std::string &target) {
    int failures = 0;
    int total = 0;
    const auto report = [&failures, &total](const std::string &name, bool ok,
                                            const std::string &detail) {
        ++total;
        std::printf("%s\t%s\t%s\n", ok ? "PASS" : "FAIL", name.c_str(),
                    detail.c_str());
        if (!ok) {
            ++failures;
        }
    };
    const auto freshDir = [&dir](const std::string &name) {
        const auto path = dir / "clean" / name;
        std::error_code ec;
        std::filesystem::remove_all(path, ec);
        std::filesystem::create_directories(path, ec);
        return path;
    };
    auto sysNow = parseIso("2026-12-01T00:00:00");
    const auto makeLearner = [&sysNow](const std::filesystem::path &root) {
        huixin::LearnConfig config;
        config.enabled = true;
        config.dir = root.string();
        return std::make_unique<huixin::GlobalLearner>(
            config, [&sysNow] { return sysNow; });
    };
    const auto makeSession = [&core](const std::shared_ptr<VirtualSessionClock>
                                          &clock,
                                      const huixin::GlobalLearner &learner) {
        auto session = std::make_unique<huixin::PinyinSession>(
            core.ime(), &core.corrector(), sessionClockOf(clock));
        session->setLearningEnabled(true);
        wireLearner(*session, learner);
        return session;
    };
    const auto pickIndex = [&](huixin::PinyinSession &session,
                               std::size_t index, std::string &text) {
        bool complete = false;
        if (!session.select(index, text, &complete)) {
            return false;
        }
        if (complete) {
            session.clear();
        }
        return true;
    };

    // 1. 5 秒结算：不足 5 秒不转正，满 5 秒转正。
    {
        auto learner = makeLearner(freshDir("settle"));
        auto vclock = std::make_shared<VirtualSessionClock>();
        auto session = makeSession(vclock, *learner);
        if (!session->available() || !session->type(keys)) {
            std::cerr << "无法输入: " << keys << '\n';
            return kExitUnavailable;
        }
        const long rank = rankOf(*session, target);
        if (rank < 1) {
            std::cerr << "目标不在第 2 条以后: " << target << '\n';
            return kExitUnavailable;
        }
        std::string text;
        const bool picked =
            pickIndex(*session, static_cast<std::size_t>(rank), text);
        const bool pending0 =
            session->tracker().pendingSelectionCount() == 1 &&
            session->tracker().cleanSelectionCount() == 0;
        vclock->advance(std::chrono::milliseconds(4000));
        session->tracker().noteActivity();
        const bool pending4 =
            session->tracker().pendingSelectionCount() == 1 &&
            session->tracker().cleanSelectionCount() == 0;
        vclock->advance(std::chrono::milliseconds(1000));
        session->tracker().noteActivity();
        const bool settled =
            session->tracker().pendingSelectionCount() == 0 &&
            session->tracker().cleanSelectionCount() == 1 &&
            session->tracker().lastCleanTarget() == target;
        report("待定选择5秒结算", picked && pending0 && pending4 && settled,
               "pending_0s=1 clean_0s=0 pending_4s=" +
                   std::to_string(pending4 ? 1 : 0) +
                   " pending_5s=0 clean_5s=" +
                   std::to_string(session->tracker().cleanSelectionCount()) +
                   " target=" + session->tracker().lastCleanTarget());
    }

    // 2. 退格删掉刚上屏的字：待定作废，等 5 秒也不复活；全局与局部都不记。
    {
        auto learner = makeLearner(freshDir("backspace"));
        auto vclock = std::make_shared<VirtualSessionClock>();
        auto session = makeSession(vclock, *learner);
        if (!session->available() || !session->type(keys)) {
            std::cerr << "无法输入: " << keys << '\n';
            return kExitUnavailable;
        }
        const long rank = rankOf(*session, target);
        if (rank < 1) {
            std::cerr << "目标不在第 2 条以后: " << target << '\n';
            return kExitUnavailable;
        }
        std::string text;
        const bool picked =
            pickIndex(*session, static_cast<std::size_t>(rank), text);
        const bool pendingBefore =
            session->tracker().pendingSelectionCount() == 1;
        if (!session->backspace()) {
            session->deleteCommitted(1);
        }
        const bool pendingAfter =
            session->tracker().pendingSelectionCount() == 0 &&
            session->tracker().cleanSelectionCount() == 0;
        vclock->advance(std::chrono::milliseconds(6000));
        session->tracker().noteActivity();
        const auto clean = session->tracker().takeCleanSelections();
        const bool noneAfterWait = pendingAfter && clean.empty() &&
                                   session->tracker().cleanSelectionCount() == 0;
        const bool globalEmpty =
            learner->size() == 0 && !learner->find(keys, target).has_value();
        const bool localNone =
            session->ranker().retopCount() == 0 &&
            session->ranker().retopTarget(keys).empty() &&
            session->tracker().evidenceCount() == 0;
        report("退格作废(全局)", picked && pendingBefore && noneAfterWait &&
                                     globalEmpty,
               "pending=0 clean=0 settle_wait=0 learner_entries=" +
                   std::to_string(learner->size()));
        report("退格作废(局部)", picked && pendingBefore && noneAfterWait &&
                                     localNone,
               "pending=0 clean=0 retop_count=" +
                   std::to_string(session->ranker().retopCount()) +
                   " retop_target=" + session->ranker().retopTarget(keys) +
                   " evidence=" +
                   std::to_string(session->tracker().evidenceCount()));

        // 再干净地选一次同一个目标：退格那次不能算进重复次数。
        if (!session->type(keys)) {
            report("退格那次不计(全局)", false, "type 失败");
            report("退格那次不计(局部)", false, "type 失败");
            return kExitFail;
        }
        const long rank2 = rankOf(*session, target);
        std::string text2;
        const bool picked2 =
            rank2 >= 1 &&
            pickIndex(*session, static_cast<std::size_t>(rank2), text2);
        vclock->advance(std::chrono::milliseconds(5000));
        session->tracker().noteActivity();
        const auto clean2 = session->tracker().takeCleanSelections();
        const bool one = picked2 && clean2.size() == 1 &&
                         clean2.front().target == target;
        if (one) {
            huixin::WeakSelection weak;
            weak.pattern = clean2.front().pattern;
            weak.target = clean2.front().target;
            weak.session = 1;
            weak.leading = clean2.front().leading;
            weak.sibling = clean2.front().sibling;
            weak.primary = clean2.front().primary;
            learner->noteSelection(weak);
        }
        const auto record = one ? learner->find(clean2.front().pattern, target)
                                : std::nullopt;
        const bool globalOne =
            record.has_value() && record->picks == 1 &&
            record->sessions == 1;
        const bool localOne =
            session->ranker().retopCount() == 0 &&
            session->ranker().retopTarget(keys).empty() &&
            session->tracker().evidenceCount() == 0;
        report("退格那次不计(全局)", globalOne,
               "picks=" + std::to_string(record ? record->picks : 0) +
                   " sessions=" +
                   std::to_string(record ? record->sessions : 0));
        report("退格那次不计(局部)", one && localOne,
               "retop_count=" +
                   std::to_string(session->ranker().retopCount()) +
                   " retop_target=" + session->ranker().retopTarget(keys) +
                   " evidence=" +
                   std::to_string(session->tracker().evidenceCount()));
    }

    // 3. 删除刚上屏的字：同样作废，全局与局部都不记。
    {
        auto learner = makeLearner(freshDir("delete"));
        auto vclock = std::make_shared<VirtualSessionClock>();
        auto session = makeSession(vclock, *learner);
        if (!session->available() || !session->type(keys)) {
            std::cerr << "无法输入: " << keys << '\n';
            return kExitUnavailable;
        }
        const long rank = rankOf(*session, target);
        if (rank < 1) {
            std::cerr << "目标不在第 2 条以后: " << target << '\n';
            return kExitUnavailable;
        }
        std::string text;
        const bool picked =
            pickIndex(*session, static_cast<std::size_t>(rank), text);
        const bool pendingBefore =
            session->tracker().pendingSelectionCount() == 1;
        session->deleteCommitted(1);
        const bool pendingAfter =
            session->tracker().pendingSelectionCount() == 0 &&
            session->tracker().cleanSelectionCount() == 0;
        vclock->advance(std::chrono::milliseconds(6000));
        session->tracker().noteActivity();
        const auto clean = session->tracker().takeCleanSelections();
        const bool globalEmpty =
            learner->size() == 0 && !learner->find(keys, target).has_value();
        const bool localNone =
            session->ranker().retopCount() == 0 &&
            session->ranker().retopTarget(keys).empty() &&
            session->tracker().evidenceCount() == 0;
        report("删除作废(全局)", picked && pendingBefore && pendingAfter &&
                                    clean.empty() && globalEmpty,
               "pending=0 clean=0 learner_entries=" +
                   std::to_string(learner->size()));
        report("删除作废(局部)", picked && pendingBefore && pendingAfter &&
                                    clean.empty() && localNone,
               "pending=0 clean=0 retop_count=" +
                   std::to_string(session->ranker().retopCount()) +
                   " retop_target=" + session->ranker().retopTarget(keys) +
                   " evidence=" +
                   std::to_string(session->tracker().evidenceCount()));
    }

    // 4. 删后重选别的候选：只学最后上屏的那个。
    {
        auto learner = makeLearner(freshDir("reselect"));
        auto vclock = std::make_shared<VirtualSessionClock>();
        auto session = makeSession(vclock, *learner);
        if (!session->available() || !session->type(keys)) {
            std::cerr << "无法输入: " << keys << '\n';
            return kExitUnavailable;
        }
        const long rank = rankOf(*session, target);
        if (rank < 1) {
            std::cerr << "目标不在第 2 条以后: " << target << '\n';
            return kExitUnavailable;
        }
        std::string firstText;
        pickIndex(*session, static_cast<std::size_t>(rank), firstText);
        if (!session->backspace()) {
            session->deleteCommitted(1);
        }
        if (!session->type(keys)) {
            std::cerr << "无法重新输入: " << keys << '\n';
            return kExitFail;
        }
        const std::size_t altIndex = rank == 1 ? 2 : 1;
        if (altIndex >= session->candidates().size()) {
            report("删后重选只学最后一个", false, "候选不够");
            return kExitFail;
        }
        const std::string altText =
            session->candidates()[altIndex].text;
        std::string secondText;
        const bool picked2 = pickIndex(*session, altIndex, secondText) &&
                             secondText == altText && altText != target;
        vclock->advance(std::chrono::milliseconds(5000));
        session->tracker().noteActivity();
        const auto clean = session->tracker().takeCleanSelections();
        const bool onlyLast =
            picked2 && clean.size() == 1 &&
            clean.front().target == altText;
        if (onlyLast) {
            huixin::WeakSelection weak;
            weak.pattern = clean.front().pattern;
            weak.target = clean.front().target;
            weak.session = 1;
            weak.leading = clean.front().leading;
            weak.sibling = clean.front().sibling;
            weak.primary = clean.front().primary;
            learner->noteSelection(weak);
        }
        const bool globalOnlyLast =
            onlyLast && learner->find(keys, altText).has_value() &&
            !learner->find(keys, target).has_value();
        // 删后改选会被会话认定为撤回：局部只给最后上屏的新目标记证据
        // 与置顶，旧目标既不在全局表里，也没有局部重打门 / 置顶。
        const bool localClean =
            !session->ranker().wasRetyped(keys, target) &&
            session->ranker().wasRetyped(keys, altText) &&
            session->ranker().retopTarget(keys) == altText;
        report("删后重选只学最后一个", globalOnlyLast && localClean,
               "clean=" + std::to_string(clean.size()) +
                   " target=" + (clean.empty() ? std::string()
                                               : clean.front().target) +
                   " old_target_missing=" +
                   std::to_string(!learner->find(keys, target).has_value()
                                      ? 1
                                      : 0) +
                   " old_retyped=" +
                   std::to_string(session->ranker().wasRetyped(keys, target)
                                      ? 1
                                      : 0) +
                   " last_retyped=" +
                   std::to_string(session->ranker().wasRetyped(keys, altText)
                                      ? 1
                                      : 0) +
                   " retop=" + session->ranker().retopTarget(keys));
    }

    std::cout << "total=" << total << " pass=" << (total - failures)
              << " fail=" << failures << '\n';
    return failures == 0 ? kExitOk : kExitFail;
}

// ---- frequency 场景：同一 keys 反复选同一个目标，看名次 ----

/// 名次：0 起；-1 表示没定位到。
long rankOf(const huixin::PinyinSession &session, const std::string &text) {
    const auto &candidates = session.candidates();
    for (std::size_t i = 0; i < candidates.size(); ++i) {
        if (candidates[i].text == text) {
            return static_cast<long>(i);
        }
    }
    return -1;
}

/// 按 keys 起一个会话，确认目标不在第 1 条上，选中并把干净选择取出来。
/// 选中第 idx 条才算「不是默认」，与引擎的弱信号口径一致。
bool pickTarget(huixin::PinyinCore &core, const std::string &keys,
                const std::string &target,
                huixin::CleanSelection &selection, std::string &error) {
    huixin::PinyinSession session(core.ime(), &core.corrector());
    session.setLearningEnabled(true);
    if (!session.available()) {
        error = "会话不可用";
        return false;
    }
    if (!session.type(keys)) {
        error = "无法输入: " + keys;
        return false;
    }
    const long rank = rankOf(session, target);
    if (rank < 0) {
        error = "目标不在候选里: " + target;
        return false;
    }
    if (rank == 0) {
        // 第 1 条是默认，选了也没有信息量，换一条也不符合场景。
        error = "目标本来就在第 1 条";
        return false;
    }
    std::string text;
    bool complete = false;
    if (!session.select(static_cast<std::size_t>(rank), text, &complete)) {
        error = "选择失败";
        return false;
    }
    // 干净学习：先确认这次选择真的挂成了待定；没有退格，
    // 下一次上屏（或超时）才转正。这里显式模拟那个结算点。
    if (session.tracker().pendingSelectionCount() != 1) {
        error = "选择没有挂成待定";
        return false;
    }
    session.tracker().settlePendingSelections(true);
    auto clean = session.tracker().takeCleanSelections();
    if (clean.size() != 1 || clean.front().target != target) {
        error = "待定选择没有转正";
        return false;
    }
    selection = std::move(clean.front());
    return true;
}

/// 跑一档 picks：每档新建 learner 与数据目录。picks 转正后
/// 新起一个会话重新输入同一 keys，取目标名次。
long runFrequencyCase(huixin::PinyinCore &core, const std::string &keys,
                      const std::string &target, std::size_t picks,
                      const std::filesystem::path &caseDir,
                      std::string &error) {
    std::error_code ec;
    std::filesystem::remove_all(caseDir, ec);
    std::filesystem::create_directories(caseDir, ec);
    if (ec) {
        error = "建目录失败: " + caseDir.string();
        return -1;
    }

    // 虚拟时钟，每次选择隔一天：会话序号因此每次都不同。
    static const auto kBase = parseIso("2026-12-01T00:00:00");
    auto clock = kBase;

    huixin::LearnConfig config;
    config.enabled = true;
    config.dir = caseDir.string();
    huixin::GlobalLearner learner(config, [&clock] { return clock; });

    for (std::size_t i = 0; i < picks; ++i) {
        huixin::CleanSelection selection;
        if (!pickTarget(core, keys, target, selection, error)) {
            return -1;
        }
        huixin::WeakSelection weak;
        weak.pattern = selection.pattern;
        weak.target = selection.target;
        // 每次选择都换一个会话号，模拟「隔一段时间再选一次」。
        weak.session = i + 1;
        learner.noteSelection(weak);
        clock += std::chrono::hours(24);
    }
    learner.flush();

    // 结算后新起会话，重新输入同一 keys，看目标现在排第几。
    huixin::PinyinSession session(core.ime(), &core.corrector());
    session.setLearningEnabled(true);
    session.setGlobalLookup([&learner](std::string_view pattern,
                                       std::string_view candidate) {
        const auto record = learner.find(std::string(pattern),
                                         std::string(candidate));
        return record ? std::min(1.0, record->w) : 0.0;
    });
    session.setGlobalTargets([&learner](std::string_view pattern) {
        return learner.targets(pattern);
    });
    session.setGlobalPromotion([&learner](std::string_view pattern,
                                          std::string_view candidate) {
        return learner.promotionLevel(std::string(pattern),
                                      std::string(candidate));
    });
    if (!session.available() || !session.type(keys)) {
        error = "无法重新输入: " + keys;
        return -1;
    }
    return rankOf(session, target);
}

int runFrequency(huixin::PinyinCore &core, const std::filesystem::path &dir) {
    const std::string keys = "cs";
    const std::string target = "测试";
    const long rankBefore = [&core, &keys, &target]() {
        huixin::PinyinSession session(core.ime(), &core.corrector());
        session.setLearningEnabled(true);
        if (!session.available() || !session.type(keys)) {
            return -1L;
        }
        return rankOf(session, target);
    }();
    if (rankBefore < 1) {
        std::cerr << "预热名次不在第 2 条以后，证明不了前进: " << rankBefore
                  << '\n';
        return kExitUnavailable;
    }

    const std::size_t pickSteps[] = {1, 3, 5, 7};
    std::size_t passed = 0;
    std::size_t failed = 0;
    long previousRank = rankBefore;
    for (const std::size_t picks : pickSteps) {
        const auto caseDir = dir / ("frequency-" + std::to_string(picks));
        std::string error;
        const long rankAfter =
            runFrequencyCase(core, keys, target, picks, caseDir, error);
        // 1 次允许不变；3 次进前 2；5 次第 1；名次随次数单调不升。
        bool ok = rankAfter >= 0 && rankAfter <= previousRank;
        if (picks >= 3) {
            ok = ok && rankAfter <= 1;
        }
        if (picks >= 5) {
            ok = ok && rankAfter == 0;
        }
        if (rankAfter >= 0) {
            previousRank = rankAfter;
        }
        if (ok) {
            ++passed;
        } else {
            ++failed;
        }
        std::cout << "case: name=frequency picks=" << picks
                  << " rank_before=" << rankBefore
                  << " rank_after=" << rankAfter
                  << " ok=" << (ok ? 1 : 0);
        if (!error.empty()) {
            std::cout << " error=" << error;
        }
        std::cout << '\n';
    }
    std::cout << "total=" << (passed + failed) << " pass=" << passed
              << " fail=" << failed << '\n';
    return failed == 0 ? kExitOk : kExitFail;
}

} // namespace

int main(int argc, char **argv) {
    std::string casesPath;
    std::string scenario;
    std::string dirArg = "build/learn-db";
    std::string keysArg = "cha";
    std::string targetArg = "差";
    bool enabled = false;
    std::size_t maxEntries = 2000;

    for (int i = 1; i < argc; ++i) {
        const std::string_view arg(argv[i]);
        const auto value = [&]() -> std::string {
            return i + 1 < argc ? std::string(argv[++i]) : std::string();
        };
        if (arg == "--cases") {
            casesPath = value();
        } else if (arg == "--scenario") {
            scenario = value();
        } else if (arg == "--dir") {
            dirArg = value();
        } else if (arg == "--keys") {
            keysArg = value();
        } else if (arg == "--target") {
            targetArg = value();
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
    if (casesPath.empty() && scenario.empty()) {
        usage();
        return kExitFail;
    }
    if (!casesPath.empty() && !scenario.empty()) {
        usage();
        return kExitFail;
    }

    std::filesystem::path dir;
    if (!safeDir(dirArg, dir)) {
        std::cerr << "--dir 必须指到 build/ 下，且不能是用户目录: " << dirArg
                  << '\n';
        return kExitUnavailable;
    }
    std::error_code ec;

    if (!scenario.empty()) {
        if (scenario != "frequency" && scenario != "single" &&
            scenario != "clean") {
            std::cerr << "未知场景: " << scenario << '\n';
            usage();
            return kExitFail;
        }
        if ((scenario == "single" || scenario == "clean") &&
            (keysArg.empty() || targetArg.empty())) {
            usage();
            return kExitFail;
        }
        // 只建根，不清空：--dir 可能指到 build 根，别把构建产物删掉。
        if (!checkWritable(dir)) {
            return kExitUnavailable;
        }
        // 名次判据要真实解码与排序，词库缺失时直接报不可用。
        fcitx::Log::setLogRule("default=3");
        huixin::PinyinCore core;
        if (!core.available()) {
            std::cerr << "词库或语言模型不可用\n";
            return kExitUnavailable;
        }
        core.setupCorrection();
        if (scenario == "single") {
            return runSingle(core, dir, keysArg, targetArg);
        }
        if (scenario == "clean") {
            return runClean(core, dir, keysArg, targetArg);
        }
        return runFrequency(core, dir);
    }

    bool ok = false;
    const auto cases = loadCases(casesPath, ok);
    if (!ok) {
        return kExitUnavailable;
    }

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
    // 备份与回退的夹具独立于用例目录，跑完即删；命令行一条没给失败时也照样跑。
    runBackupChecks(dir);
    passed += static_cast<std::size_t>(gChecks - gCheckFailures);
    failed += static_cast<std::size_t>(gCheckFailures);
    std::cout << "total=" << (passed + failed) << " pass=" << passed
              << " fail=" << failed << '\n';
    return failed == 0 ? kExitOk : kExitFail;
}
