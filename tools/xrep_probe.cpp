// huixin-xrep-probe：全拼 ↔ 简拼权重传递的离线断言。
// 每个场景各自一份数据目录，不读写用户数据：
//   xrep: full=yigu pick=一股 then abbrev=yg rank_after=<n> ok=<0|1>
//       全拼里选「一股」后，同词的简拼 yg 名次上升。
//   xrep: abbrev=yg picked_rank=1 suppressed=<词> w_before=<x> w_after=<y> ok=<0|1>
//       简拼下选第 2 条，原第 1 名在同一简拼键下被抑制。
//   xrep: full_key_unaffected keys=yigu rank=<n> same_as_before=<0|1> ok=<0|1>
//       简拼侧降权不改变全拼键的候选顺序。
//   xrep: no_cross_keys keys=zg rank=<n> unchanged=<0|1> ok=<0|1>
//       不串到没有学过的键。
//   xrep: cold_start pick=yigu->一股 file=<n> yg_rank=<n> ok=<0|1>
//       写盘后新建 PinyinCore（新进程同一条路），yg 前三里有「一股」。
//   xrep: cold_start_my my->没有 file=<n> same=<0|1> retype_row=<0|1> my_top=<词> ok=<0|1>
//       退格删掉「密钥」再重打选「没有」后，同会话与新实例的 my 首条都是
//       「没有」，「密钥」仍在候选里、权重表里有 `my→没有 retype`。
// 末行 total=<n> pass=<n> fail=<n>。
// 退出码：0 全过，1 有失败，3 词库或语言模型不可用 / 夹具目录写不进去。
// 用法：huixin-xrep-probe [--dir <夹具根目录>]
//   --dir 默认 build/xrep-fixture，必须落在 build/ 下，绝不写用户目录。

#include "core/global_learner.h"
#include "core/pinyin_core.h"
#include "core/session_rank.h"

#include "core/platform.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace {

int gTotal = 0;
int gFailures = 0;

bool report(const std::string &line, bool ok) {
    ++gTotal;
    if (!ok) {
        ++gFailures;
    }
    std::printf("%s ok=%d\n", line.c_str(), ok ? 1 : 0);
    return ok;
}

/// 候选列表里找文本的位置，找不到返回 -1。
long rankOf(const huixin::PinyinSession &session, const std::string &text) {
    const auto &candidates = session.candidates();
    for (std::size_t i = 0; i < candidates.size(); ++i) {
        if (candidates[i].text == text) {
            return static_cast<long>(i);
        }
    }
    return -1;
}

/// 候选文本序列，用来逐条比对「顺序一个字节没动」。
std::vector<std::string> textsOf(huixin::PinyinSession &session,
                                 const std::string &keys) {
    std::vector<std::string> out;
    if (!session.available() || !session.type(keys)) {
        return out;
    }
    for (const auto &candidate : session.candidates()) {
        out.push_back(candidate.text);
    }
    return out;
}

/// 与 huixin.cpp 逐条一致的全局钩子；学习器关着时一律 0 / 空。
void wireLearner(huixin::PinyinSession &session,
                 huixin::GlobalLearner &learner) {
    session.setGlobalLookup([&learner](std::string_view pattern,
                                       std::string_view target) {
        if (!learner.enabled()) {
            return 0.0;
        }
        const auto record = learner.find(std::string(pattern),
                                         std::string(target));
        return record ? std::min(1.0, record->w) : 0.0;
    });
    session.setGlobalTargets([&learner](std::string_view pattern) {
        if (!learner.enabled()) {
            return std::vector<std::string>();
        }
        return learner.targets(pattern);
    });
    session.setGlobalPromotion([&learner](std::string_view pattern,
                                          std::string_view target) {
        if (!learner.enabled()) {
            return 0;
        }
        return learner.promotionLevel(std::string(pattern),
                                      std::string(target));
    });
    session.setGlobalSuppress([&learner](std::string_view pattern,
                                         std::string_view target) {
        if (!learner.enabled()) {
            return 0.0;
        }
        return learner.suppression(std::string(pattern),
                                   std::string(target));
    });
    session.setCorrectionHook([&learner](std::string_view pattern,
                                         std::string_view target,
                                         std::string_view rejected) {
        if (!learner.enabled()) {
            return;
        }
        learner.noteCorrection(std::string(pattern), std::string(target),
                               std::string(rejected));
    });
}

/// 起一个接上简拼补档的会话；caller 负责接全局钩子。
std::unique_ptr<huixin::PinyinSession>
makeSession(huixin::PinyinCore &core) {
    auto session = std::make_unique<huixin::PinyinSession>(
        core.ime(), &core.corrector());
    session->setLearningEnabled(true);
    session->setDualTrack(false);
    session->setAbbrevIndex(&core.abbrevIndex());
    return session;
}

/// 打字并从候选里整段选中 target；选不中就返回 false。
bool pick(huixin::PinyinSession &session, const std::string &keys,
          const std::string &target) {
    if (!session.available() || !session.type(keys)) {
        return false;
    }
    const long rank = rankOf(session, target);
    if (rank < 0) {
        return false;
    }
    std::string text;
    bool complete = false;
    if (!session.select(static_cast<std::size_t>(rank), text, &complete) ||
        !complete || text != target) {
        return false;
    }
    return true;
}

/// 把会话里已转正的干净选择交给学习器，字段与引擎传法一致。
void feedSelections(huixin::PinyinSession &session,
                    huixin::GlobalLearner &learner) {
    session.tracker().settlePendingSelections(true);
    for (const auto &clean : session.tracker().takeCleanSelections()) {
        huixin::WeakSelection weak;
        weak.pattern = clean.pattern;
        weak.target = clean.target;
        weak.session = clean.session;
        weak.leading = clean.leading;
        weak.sibling = clean.sibling;
        weak.primary = clean.primary;
        learner.noteSelection(weak);
    }
}

std::unique_ptr<huixin::GlobalLearner>
makeLearner(const std::filesystem::path &dir, bool reset = true) {
    if (reset) {
        std::error_code ec;
        std::filesystem::remove_all(dir, ec);
    }
    std::error_code ec;
    std::filesystem::create_directories(dir / "learning", ec);
    huixin::LearnConfig config;
    config.enabled = true;
    config.dir = dir.string();
    return std::make_unique<huixin::GlobalLearner>(config);
}

/// 全拼 yigu 选「一股」→ yg 里「一股」名次上升。
void runFullToAbbrev(huixin::PinyinCore &core,
                     const std::filesystem::path &dir) {
    std::vector<std::string> ygBefore;
    long before = -1;
    {
        auto session = makeSession(core);
        ygBefore = textsOf(*session, "yg");
        before = rankOf(*session, "一股");
    }
    auto learner = makeLearner(dir);
    if (!learner->enabled()) {
        report("xrep: full=yigu pick=一股 then abbrev=yg rank_after=-1", false);
        return;
    }
    {
        auto session = makeSession(core);
        wireLearner(*session, *learner);
        if (!pick(*session, "yigu", "一股")) {
            report("xrep: full=yigu pick=一股 then abbrev=yg rank_after=-1",
                   false);
            return;
        }
        feedSelections(*session, *learner);
    }
    learner->flush();

    auto session = makeSession(core);
    wireLearner(*session, *learner);
    if (!session->available() || !session->type("yg")) {
        report("xrep: full=yigu pick=一股 then abbrev=yg rank_after=-1", false);
        return;
    }
    const long after = rankOf(*session, "一股");
    const bool ok = before > 0 && after >= 0 && after < before;
    report("xrep: full=yigu pick=一股 then abbrev=yg rank_after=" +
               std::to_string(after),
           ok);
}

/// 简拼 yg 选第 2 条：原第 1 名在同一简拼键下被抑制。
void runAbbrevDemote(huixin::PinyinCore &core,
                     const std::filesystem::path &dir,
                     std::string &fullBefore, std::string &zgBefore,
                     std::string &suppressed) {
    auto learner = makeLearner(dir);
    if (!learner->enabled()) {
        report("xrep: abbrev=yg picked_rank=1 suppressed=- w_before=- "
               "w_after=-",
               false);
        return;
    }
    // 先记下全拼与无关键的候选序，B 场景结束后逐条比对。
    // 两次都必须接上学习钩子：裸串提位只在接了全局查询时才生效，
    // 一遍接一遍不接的比法会把提位差当成学习串键。
    {
        auto baseline = makeLearner(dir.string() + "-baseline");
        auto session = makeSession(core);
        wireLearner(*session, *baseline);
        for (const auto &text : textsOf(*session, "yigu")) {
            fullBefore += text;
            fullBefore.push_back('\x1f');
        }
        session = makeSession(core);
        wireLearner(*session, *baseline);
        for (const auto &text : textsOf(*session, "zg")) {
            zgBefore += text;
            zgBefore.push_back('\x1f');
        }
    }
    std::string leading;
    double weightBefore = 0.0;
    {
        auto session = makeSession(core);
        wireLearner(*session, *learner);
        if (!session->available() || !session->type("yg")) {
            report("xrep: abbrev=yg picked_rank=1 suppressed=- w_before=- "
                   "w_after=-",
                   false);
            return;
        }
        const auto &candidates = session->candidates();
        if (candidates.size() < 2) {
            report("xrep: abbrev=yg picked_rank=1 suppressed=- w_before=- "
                   "w_after=-",
                   false);
            return;
        }
        leading = candidates.front().text;
        weightBefore = learner->suppression("yg", leading);
        std::string text;
        bool complete = false;
        if (!session->select(1, text, &complete) || !complete ||
            text == leading) {
            report("xrep: abbrev=yg picked_rank=1 suppressed=- w_before=- "
                   "w_after=-",
                   false);
            return;
        }
        suppressed = leading;
        feedSelections(*session, *learner);
    }
    learner->flush();
    const double weightAfter = learner->suppression("yg", suppressed);
    char before[32];
    char after[32];
    std::snprintf(before, sizeof(before), "%.4f", weightBefore);
    std::snprintf(after, sizeof(after), "%.4f", weightAfter);
    const bool ok = !suppressed.empty() && weightBefore == 0.0 &&
                    weightAfter > 0.0;
    report("xrep: abbrev=yg picked_rank=1 suppressed=" + suppressed +
               " w_before=" + before + " w_after=" + after,
           ok);
}

/// 简拼侧降权后，全拼键的候选顺序与之前逐条相同。
void runFullKeyUnaffected(huixin::PinyinCore &core,
                          const std::filesystem::path &dir,
                          const std::string &fullBefore) {
    auto learner = makeLearner(dir);
    // 重放 B 场景：同一个学习器里既有正向转记，也有简拼降权。
    {
        auto session = makeSession(core);
        wireLearner(*session, *learner);
        if (session->available() && session->type("yg")) {
            std::string text;
            bool complete = false;
            if (session->select(1, text, &complete) && complete) {
                feedSelections(*session, *learner);
            }
        }
    }
    auto session = makeSession(core);
    wireLearner(*session, *learner);
    std::string fullAfter;
    long rank = -1;
    if (session->available() && session->type("yigu")) {
        rank = rankOf(*session, "一股");
        for (const auto &candidate : session->candidates()) {
            fullAfter += candidate.text;
            fullAfter.push_back('\x1f');
        }
    }
    const bool same = !fullBefore.empty() && fullBefore == fullAfter;
    const bool noCross = !learner->find("yigu", "一个").has_value() &&
                         learner->suppression("yigu", "一个") == 0.0;
    report("xrep: full_key_unaffected keys=yigu rank=" + std::to_string(rank) +
               " same_as_before=" + (same ? "1" : "0"),
           rank >= 0 && same && noCross);
}

/// 简拼 yg 的降权不串到无关的 zg。
void runNoCrossKeys(huixin::PinyinCore &core,
                    const std::filesystem::path &dir,
                    const std::string &zgBefore,
                    const std::string &suppressed) {
    auto learner = makeLearner(dir);
    {
        auto session = makeSession(core);
        wireLearner(*session, *learner);
        if (session->available() && session->type("yg")) {
            std::string text;
            bool complete = false;
            if (session->select(1, text, &complete) && complete) {
                feedSelections(*session, *learner);
            }
        }
    }
    auto session = makeSession(core);
    wireLearner(*session, *learner);
    std::string zgAfter;
    long rank = -1;
    if (session->available() && session->type("zg")) {
        rank = rankOf(*session, "中国");
        for (const auto &candidate : session->candidates()) {
            zgAfter += candidate.text;
            zgAfter.push_back('\x1f');
        }
    }
    const bool unchanged = !zgBefore.empty() && zgBefore == zgAfter;    const bool noCross = !suppressed.empty() &&
                         learner->suppression("zg", suppressed) == 0.0 &&
                         !learner->find("zg", suppressed).has_value();
    report("xrep: no_cross_keys keys=zg rank=" + std::to_string(rank) +
               " unchanged=" + (unchanged ? "1" : "0"),
           rank >= 0 && unchanged && noCross);
}

/// 冷启动 A：全拼选「一股」→ 权重落盘 → 新实例（同一条加载路径）
/// 重读同一目录，yg 前三里必须有「一股」。
void runColdStartFullToAbbrev(const std::filesystem::path &root) {
    auto learner = makeLearner(root);
    if (!learner->enabled()) {
        report("xrep: cold_start pick=yigu->一股 file=0 yg_rank=-1", false);
        return;
    }
    {
        huixin::PinyinCore core(root.string());
        core.setupCorrection();
        if (!core.available()) {
            report("xrep: cold_start pick=yigu->一股 file=0 yg_rank=-1", false);
            return;
        }
        auto session = makeSession(core);
        wireLearner(*session, *learner);
        if (!pick(*session, "yigu", "一股")) {
            report("xrep: cold_start pick=yigu->一股 file=0 yg_rank=-1",
                   false);
            return;
        }
        feedSelections(*session, *learner);
    }
    learner->flush();
    const bool fileOk =
        std::filesystem::is_regular_file(learner->path());
    // 新实例：不共用内存表，只从同一目录读盘，等价于重启后的第一次按键。
    huixin::PinyinCore fresh(root.string());
    fresh.setupCorrection();
    long rank = -1;
    if (fresh.available()) {
        auto session = makeSession(fresh);
        if (session->available() && session->type("yg")) {
            rank = rankOf(*session, "一股");
        }
    }
    const bool ok = fileOk && rank >= 0 && rank < 3;
    report("xrep: cold_start pick=yigu->一股 file=" + std::to_string(fileOk)
               + " yg_rank=" + std::to_string(rank),
           ok);
}

/// 冷启动 A′：同键下已有一条权重更高的学习目标，它本身就在系统词形里
/// （`yg→一个`）时，全拼选「一股」仍要落盘并被新实例前置。这条专门盯
/// 「前置名额被候选表里已有的词白占、跨表示授过权的低频词进不来」这个
/// 卡点：只保留一个名额、且优先给 `yg→一个` 的写法在这里必然失败。
void runColdStartPromoteSlot(const std::filesystem::path &root) {
    std::error_code ec;
    std::filesystem::create_directories(root / "learning", ec);
    {
        std::ofstream out(root / "learning" / "weights.tsv");
        // 一个来自当场纠正（档 3、权重高），但它本来就在 yg 的系统词形里。
        out << "yg\t一个\t0.3095\t7\t4\ta\tb\tretype\t6\n";
    }
    auto learner = makeLearner(root, false);
    if (!learner->enabled()) {
        report("xrep: cold_start_slot pick=yigu->一股 file=0 yg_rank=-1",
               false);
        return;
    }
    {
        huixin::PinyinCore core(root.string());
        core.setupCorrection();
        if (!core.available()) {
            report("xrep: cold_start_slot pick=yigu->一股 file=0 yg_rank=-1",
                   false);
            return;
        }
        auto session = makeSession(core);
        wireLearner(*session, *learner);
        if (!pick(*session, "yigu", "一股")) {
            report("xrep: cold_start_slot pick=yigu->一股 file=0 yg_rank=-1",
                   false);
            return;
        }
        feedSelections(*session, *learner);
    }
    learner->flush();
    const bool fileOk = std::filesystem::is_regular_file(learner->path());
    huixin::PinyinCore fresh(root.string());
    fresh.setupCorrection();
    long rank = -1;
    if (fresh.available()) {
        auto session = makeSession(fresh);
        if (session->available() && session->type("yg")) {
            rank = rankOf(*session, "一股");
        }
    }
    const bool ok = fileOk && rank >= 0 && rank < 3;
    report("xrep: cold_start_slot pick=yigu->一股 file=" +
               std::to_string(fileOk) + " yg_rank=" + std::to_string(rank),
           ok);
}

/// 冷启动 B：my → 上屏密钥 → 退格删掉 → 重打 my 选「没有」→ 同会话再打 →
/// 权重落盘 → 新实例第一条是「没有」，且「密钥」还在候选里，只是降位。
/// 这条走的是会话的真实纠正判定：deleteCommitted 之后 5 秒内重打同串改选，
/// noteCommit 的撤回门把它定性为纠正；钩子写一条 retype 正向、一条旧词抑制。
/// 预置一条权重远高于「没有」的 `my→密钥`：不预置的话，干净词库里
/// 「没有」本来就排第 1，用例分不出纠正到底有没有生效。
void runColdStartRetype(const std::filesystem::path &root) {
    // 先预置一条高权重 `my→密钥`：干净词库里「没有」本来就排第 1，
    // 不预置的话纠正前后第一条都一样，用例分不出纠正到底有没有生效。
    // 预置后「密钥」在新实例里排第 1；纠正成功，「没有」必须把它顶下去。
    std::error_code ec;
    std::filesystem::create_directories(root / "learning", ec);
    {
        std::ofstream out(root / "learning" / "weights.tsv");
        out << "my\t密钥\t0.9000\t6\t6\ta\tb\tselect\t6\n";
    }
    auto learner = makeLearner(root, false);
    if (!learner->enabled()) {
        report("xrep: cold_start_my my->没有 file=0 my_top=(空)", false);
        return;
    }
    bool committed = false;
    bool sameOk = false;
    std::size_t retracts = 0;
    std::size_t retypes = 0;
    {
        huixin::PinyinCore core(root.string());
        core.setupCorrection();
        if (!core.available()) {
            report("xrep: cold_start_my my->没有 file=0 my_top=(空)", false);
            return;
        }
        auto session = makeSession(core);
        wireLearner(*session, *learner);
        // 第一次：选「密钥」，模拟用户最初的上屏。它在干净词库里排得深，
        // 按文本找，不写死名次。
        if (!pick(*session, "my", "密钥")) {
            report("xrep: cold_start_my my->没有 file=0 my_top=(空)", false);
            return;
        }
        feedSelections(*session, *learner);
        // 上屏后缓冲清掉（引擎在 commitCandidate 里做同一件事）。
        session->clear();
        // 退格删掉刚上屏的字：缓冲是空的，删的是已上屏文本。
        session->deleteCommitted(1);
        // 重打 my，选「没有」。这一次是当场纠正，走 noteCommit 的重打门。
        if (!pick(*session, "my", "没有")) {
            report("xrep: cold_start_my my->没有 file=0 my_top=(空)", false);
            return;
        }
        committed = true;
        feedSelections(*session, *learner);
        retracts = session->tracker().retractSignals();
        retypes = session->tracker().retypeSignals();
        // 不重启，同一会话再打一次 my：纠正必须当场生效。
        session->clear();
        std::string sameTop;
        if (session->available() && session->type("my") &&
            !session->candidates().empty()) {
            sameTop = session->candidates().front().text;
        }
        sameOk = sameTop == "没有";
        session->clear();
    }
    learner->flush();
    bool retypeRow = false;
    {
        std::ifstream in(learner->path());
        std::string line;
        while (std::getline(in, line)) {
            if (line.rfind("my\t没有\t", 0) == 0 &&
                line.find("\tretype\t") != std::string::npos) {
                retypeRow = true;
                std::printf("weights_my: %s\n", line.c_str());
            }
        }
    }
    const bool fileOk = std::filesystem::is_regular_file(learner->path());
    huixin::PinyinCore fresh(root.string());
    fresh.setupCorrection();
    std::string top;
    long keptRank = -1;
    bool kept = false;
    if (fresh.available()) {
        // 新实例要接上从盘上重读的学习器：引擎每次启动都会接，
        // 不接就没有全局加成与提位，测不出「重启后仍生效」。
        auto cold = makeLearner(root, false);
        auto session = makeSession(fresh);
        wireLearner(*session, *cold);
        if (session->available() && session->type("my")) {
            const auto &candidates = session->candidates();
            if (!candidates.empty()) {
                top = candidates.front().text;
            }
            keptRank = rankOf(*session, "密钥");
            kept = keptRank >= 0;
        }
    }
    const bool ok = committed && fileOk && top == "没有" && kept && sameOk &&
                    retypeRow && retracts + retypes > 0;
    report("xrep: cold_start_my my->没有 file=" + std::to_string(fileOk) +
               " same=" + (sameOk ? "1" : "0") +
               " retype_row=" + (retypeRow ? "1" : "0") +
               " miyao_rank=" + std::to_string(keptRank) +
               " my_top=" + (top.empty() ? std::string("(空)") : top),
           ok);
}

} // namespace

int main(int argc, char **argv) {
    // 命令行输出要能直接比对，日志只留告警。
    huixin::platform::setLogLevel(huixin::platform::LogLevel::Error);

    // 夹具只写 build/ 下，绝不碰用户数据目录。
    std::filesystem::path root("build/xrep-fixture");
    bool dirGiven = false;
    for (int i = 1; i < argc; ++i) {
        const std::string_view arg(argv[i]);
        if (arg == "--dir" && i + 1 < argc) {
            root = argv[++i];
            dirGiven = true;
        } else if (arg.rfind("--dir=", 0) == 0) {
            root = arg.substr(6);
            dirGiven = true;
        } else {
            std::fprintf(stderr, "用法: huixin-xrep-probe [--dir <目录>]\n");
            return 3;
        }
    }
    // 显式给的目录只认 build/ 下的，和 learn-probe 一条规矩。
    if (dirGiven) {
        std::error_code pathEc;
        const auto normalized =
            std::filesystem::weakly_canonical(root, pathEc);
        const auto buildDir =
            std::filesystem::weakly_canonical("build", pathEc);
        if (pathEc ||
            normalized.string().rfind(buildDir.string(), 0) != 0) {
            std::fprintf(stderr, "--dir 必须指到 build/ 下: %s\n",
                         root.string().c_str());
            return 3;
        }
    }
    std::error_code ec;
    std::filesystem::remove_all(root, ec);
    std::filesystem::create_directories(root, ec);
    if (ec) {
        std::fprintf(stderr, "夹具目录写不进去: %s\n", root.c_str());
        return 3;
    }

    huixin::PinyinCore core(root.string());
    core.setupCorrection();
    if (!core.available()) {
        std::fprintf(stderr, "词库或语言模型不可用\n");
        return 3;
    }

    runFullToAbbrev(core, root / "full-to-abbrev");
    std::string fullBefore;
    std::string zgBefore;
    std::string suppressed;
    runAbbrevDemote(core, root / "demote", fullBefore, zgBefore, suppressed);
    runFullKeyUnaffected(core, root / "demote", fullBefore);
    runNoCrossKeys(core, root / "demote", zgBefore, suppressed);
    runColdStartFullToAbbrev(root / "cold-full");
    runColdStartPromoteSlot(root / "cold-slot");
    runColdStartRetype(root / "cold-my");

    std::filesystem::remove_all(root, ec);
    std::printf("total=%d pass=%d fail=%d\n", gTotal, gTotal - gFailures,
                gFailures);
    return gFailures == 0 ? 0 : 1;
}
