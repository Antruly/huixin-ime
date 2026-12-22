// huixin-context-probe：上文重排的离线断言。
//   （无参数）      自建临时 ngram 夹具，不读用户真实数据。
//   --ngram <path>  直接读该文件当 ngram（user-ngram.tsv 原格式或导入产物）。
//   --dump=<dal,dl> 额外打印这些串的上文完整候选与逐项得分，算例用。
// 每行：case: name=then-dal ctx=然后 keys=dal first=打了 ok=1
// 末行 total=<n> pass=<n> fail=<n>。
// 退出码：0 全过，1 有失败，2 参数错，3 词库或 ngram 不可用。

#include "core/pinyin_core.h"
#include "core/session_rank.h"

#include "core/platform.h"

#include <chrono>
#include <cmath>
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
    std::printf("case: %s ok=%d\n", line.c_str(), ok ? 1 : 0);
    return ok;
}

std::string firstText(const huixin::PinyinSession &session) {
    const auto &candidates = session.candidates();
    return candidates.empty() ? std::string() : candidates.front().text;
}

std::string join(const std::string &ctx, const std::string &keys) {
    std::string out;
    if (!ctx.empty()) {
        out += "ctx=" + ctx + " ";
    }
    out += "keys=" + keys;
    return out;
}

/// 写夹具：<root>/learning/ngram.tsv。数量与真实数据同量级，
/// 「大量」也留在表里，确认不是靠删掉对手才赢。
bool writeFixture(const std::filesystem::path &root) {
    const auto learning = root / "learning";
    std::error_code ec;
    std::filesystem::remove_all(root, ec);
    std::filesystem::create_directories(learning, ec);
    if (ec) {
        return false;
    }
    std::ofstream out(learning / "ngram.tsv", std::ios::out | std::ios::trunc);
    if (!out) {
        return false;
    }
    out << "# 前文\t后词\t次数\n";
    // 与真实数据同形：「然后」的后词很多，最高是「还有」；
    // 「打」排在后面，「大量」根本不是「然后」的后词。
    out << "然后\t还有\t8\n";
    out << "然后\t帮\t4\n";
    out << "然后\t这个\t4\n";
    out << "然后\t打\t2\n";
    // 「打」再接「了」，让二阶链能把 `dal` / `dl` 接到「打了」。
    out << "打\t了\t2\n";
    out << "打\t字\t2\n";
    // 另一个前文，防止夹具只有一个上下文时误判成通用规则。
    out << "大量\t的\t3\n";
    return static_cast<bool>(out);
}

/// 与引擎一致：上下文查询、补词、单字读音表与词形表都接上。
void wire(huixin::PinyinSession &session,
          const huixin::BigramModel *model,
          const huixin::PinyinCore &core,
          bool withPredict = true) {
    if (model) {
        session.setContextLookup(
            [model](std::string_view previous, std::string_view candidate) {
                return model->score(previous, candidate);
            });
        if (withPredict) {
            session.setContextPredict(
                [model](std::string_view previous) {
                    return model->successors(previous);
                });
        }
    }
    session.setCharPinyin(&core.charPinyin());
    session.setWordIndex(&core.wordIndex());
    session.setAbbrevIndex(&core.abbrevIndex());
}

bool checkCase(huixin::PinyinCore &core,
               const huixin::BigramModel *model, const std::string &name,
               const std::string &ctx, const std::string &keys,
               const std::string &expect) {
    huixin::PinyinSession session(core.ime(), &core.corrector());
    session.setLearningEnabled(true);
    wire(session, model, core);
    if (!ctx.empty()) {
        // 与真实上屏一样写进 tracker：lastCommittedText 只在整段上屏后更新。
        session.tracker().noteCommit(ctx, "ranhou",
                                     huixin::SourceKind::Full);
    }
    if (!session.type(keys)) {
        report("name=" + name + " " + join(ctx, keys) + " first=<无法输入>",
               false);
        return false;
    }
    const std::string first = firstText(session);
    const bool ok = first == expect;
    report("name=" + name + " " + join(ctx, keys) + " first=" + first, ok);
    return ok;
}

/// 列出首条与 target 的逐项得分，文档里的算例直接用这里打印的数字。
void printRow(const huixin::PinyinSession &session, const std::string &target) {
    const auto &candidates = session.candidates();
    const auto &scores = session.rankScores();
    for (std::size_t i = 0; i < candidates.size(); ++i) {
        if (i >= scores.size()) {
            break;
        }
        if (candidates[i].text != target && i != 0) {
            continue;
        }
        const auto &row = scores[i];
        std::printf("row: rank=%zu text=%s base=%.4f source=%.4f "
                    "session=%.4f global=%.4f context=%.4f score=%.4f "
                    "baseIdx=%zu\n",
                    i, candidates[i].text.c_str(), row.base, row.source,
                    row.session, row.global, row.context, row.score,
                    row.baseIndex);
    }
}

/// 全列表逐条打印，算例要看清目标与对手各自落在哪一名。
void dumpAll(const huixin::PinyinSession &session, const std::string &keys) {
    const auto &candidates = session.candidates();
    const auto &scores = session.rankScores();
    std::printf("dump: keys=%s count=%zu\n", keys.c_str(), candidates.size());
    for (std::size_t i = 0; i < candidates.size(); ++i) {
        if (i >= scores.size()) {
            break;
        }
        const auto &row = scores[i];
        std::printf("dump: rank=%zu text=%s base=%.4f source=%.4f "
                    "session=%.4f global=%.4f context=%.4f score=%.4f "
                    "baseIdx=%zu\n",
                    i, candidates[i].text.c_str(), row.base, row.source,
                    row.session, row.global, row.context, row.score,
                    row.baseIndex);
    }
}

// ---- B328 贪心长效衰减探针 ----

struct VirtualClock {
    std::chrono::steady_clock::time_point now{
        std::chrono::steady_clock::time_point{}};

    void advanceMs(std::int64_t ms) {
        now += std::chrono::milliseconds(ms);
    }
};

huixin::SessionClock clockOf(const std::shared_ptr<VirtualClock> &clock) {
    return [clock]() { return clock->now; };
}

std::unique_ptr<huixin::PinyinSession>
makeDecaySession(huixin::PinyinCore &core,
                 const huixin::BigramModel *model,
                 const std::shared_ptr<VirtualClock> &clock) {
    auto session = std::make_unique<huixin::PinyinSession>(
        core.ime(), &core.corrector(), clockOf(clock));
    session->setLearningEnabled(true);
    session->setDualTrack(false);
    wire(*session, model, core);
    return session;
}

long rankIn(const huixin::PinyinSession &session, const std::string &text) {
    const auto &candidates = session.candidates();
    for (std::size_t i = 0; i < candidates.size(); ++i) {
        if (candidates[i].text == text) {
            return static_cast<long>(i);
        }
    }
    return -1;
}

struct RowCheck {
    long rank = -1;
    double context = 0.0;
    double decay = 0.0;
    bool retop = false;
};

RowCheck rowOf(const huixin::PinyinSession &session,
               const std::string &target) {
    RowCheck out;
    const auto &candidates = session.candidates();
    const auto &scores = session.rankScores();
    for (std::size_t i = 0; i < candidates.size() && i < scores.size(); ++i) {
        if (candidates[i].text != target) {
            continue;
        }
        out.rank = static_cast<long>(i);
        out.context = scores[i].context;
        out.decay = scores[i].decay;
        out.retop = scores[i].retop;
        break;
    }
    return out;
}

long baselineRank(huixin::PinyinCore &core, const huixin::BigramModel *model,
                  const std::string &keys, const std::string &target) {
    auto clock = std::make_shared<VirtualClock>();
    auto session = makeDecaySession(core, model, clock);
    if (!session->type(keys)) {
        return -1;
    }
    return rankIn(*session, target);
}

/// 重打流程建立会话置顶（yg → 因果），返回是否成功。
bool establishGreedy(huixin::PinyinSession &session,
                     const std::shared_ptr<VirtualClock> &clock,
                     const std::string &keys, const std::string &target) {
    if (!session.type(keys)) {
        return false;
    }
    while (!session.empty()) {
        if (!session.backspace()) {
            break;
        }
    }
    clock->advanceMs(500);
    if (!session.type(keys)) {
        return false;
    }
    const long rank = rankIn(session, target);
    if (rank < 0) {
        session.clear();
        return false;
    }
    std::string text;
    if (!session.select(static_cast<std::size_t>(rank), text) ||
        text != target) {
        session.clear();
        return false;
    }
    session.clear();
    return true;
}

void printDecayEntries(const huixin::PinyinSession &session) {
    for (const auto &entry : session.ranker().greedyDecayEntries()) {
        std::printf("greedy_decay: word=%s pattern=%s factor=%.2f "
                    "weight=%.2f effective=%.2f pinned=%d chars=%zu "
                    "elapsed=%.0f\n",
                    entry.word.c_str(), entry.pattern.c_str(), entry.factor,
                    entry.weight, entry.effective, entry.pinned ? 1 : 0,
                    entry.chars, entry.elapsedSeconds);
    }
}

bool closeEnough(double got, double want, double tolerance = 0.02) {
    return std::fabs(got - want) <= tolerance;
}

void runDecayChecks(huixin::PinyinCore &core, const huixin::BigramModel *model) {
    const std::string keys = "yg";
    const std::string target = "因果";
    const long baseRank = baselineRank(core, model, keys, target);

    // 1. off：切上下文后立即失效，上下文加成 = 0，置顶与衰减条目都不留。
    {
        auto clock = std::make_shared<VirtualClock>();
        auto session = makeDecaySession(core, model, clock);
        session->setGreedyDecayMode(huixin::GreedyDecayType::off);
        const bool built = establishGreedy(*session, clock, keys, target);
        session->resetSession();
        const bool cleared =
            session->ranker().greedyDecayCount() == 0 &&
            session->ranker().retopTarget(keys).empty();
        clock->advanceMs(200);
        const bool typed = session->type(keys);
        const RowCheck row = typed ? rowOf(*session, target) : RowCheck{};
        const bool ok = built && cleared && typed && row.rank == baseRank &&
                        row.context == 0.0 && row.decay == 0.0 &&
                        !row.retop;
        report("decay: name=off target=" + target + " context=" +
                   std::to_string(row.context) + " decay=" +
                   std::to_string(row.decay) + " retop=" +
                   (row.retop ? "1" : "0") + " entries=" +
                   std::to_string(session->ranker().greedyDecayCount()),
               ok);
    }

    // 2. time + 3600s：1800s 时因子≈0.5，权重减半但仍在；3600s 到 0 移除。
    {
        auto clock = std::make_shared<VirtualClock>();
        auto session = makeDecaySession(core, model, clock);
        session->setGreedyDecayMode(huixin::GreedyDecayType::time);
        session->setGreedyDecayTime(3600);
        const bool built = establishGreedy(*session, clock, keys, target);
        session->resetSession();
        const bool kept = session->ranker().greedyDecayCount() == 1;
        clock->advanceMs(1800LL * 1000);
        const double halfFactor = session->ranker().greedyDecayFactor(target);
        const bool typedHalf = session->type(keys);
        const RowCheck half = typedHalf ? rowOf(*session, target) : RowCheck{};
        std::printf("decay: name=time_half elapsed=1800s\n");
        printDecayEntries(*session);
        const bool halfOk = built && kept && typedHalf &&
                            closeEnough(halfFactor, 0.5) &&
                            closeEnough(half.context, 0.5) &&
                            closeEnough(half.decay, 0.5) && half.rank == 0 &&
                            half.retop;
        report("decay: name=time_half factor=" + std::to_string(halfFactor) +
                   " context=" + std::to_string(half.context) +
                   " rank=" + std::to_string(half.rank),
               halfOk);
        session->clear();
        // 衰减中再次置顶同一词后切换，不重置进度、不放大。
        session->ranker().noteRetype(keys, target);
        session->resetSession();
        const double remFactor = session->ranker().greedyDecayFactor(target);
        const bool notAmplified =
            session->ranker().greedyDecayCount() == 1 &&
            closeEnough(remFactor, 0.5);
        clock->advanceMs(1800LL * 1000);
        const bool expired = session->ranker().greedyDecayCount() == 0 &&
                             session->ranker().retopTarget(keys).empty();
        const bool typedEnd = session->type(keys);
        const RowCheck end = typedEnd ? rowOf(*session, target) : RowCheck{};
        const bool endOk = typedEnd && end.rank == baseRank &&
                           end.context == 0.0 && end.decay == 0.0 &&
                           !end.retop;
        // 超期后再切一次也不复活。
        session->resetSession();
        const bool noRevive = session->ranker().greedyDecayCount() == 0 &&
                              session->ranker().greedyDecayFactor(target) ==
                                  0.0;
        report(std::string("decay: name=time_end not_amplified=") +
                   (notAmplified ? "1" : "0") + " expired=" +
                   (expired ? "1" : "0") + " no_revive=" +
                   (noRevive ? "1" : "0") + " rank=" +
                   std::to_string(end.rank),
               notAmplified && expired && endOk && noRevive);
    }

    // 3. chars + 1000：打 100 字因子≈0.9 仍有效；1000 字到 0 移除。
    {
        auto clock = std::make_shared<VirtualClock>();
        auto session = makeDecaySession(core, model, clock);
        session->setGreedyDecayMode(huixin::GreedyDecayType::chars);
        session->setGreedyDecayChars(1000);
        const bool built = establishGreedy(*session, clock, keys, target);
        session->resetSession();
        const bool kept = session->ranker().greedyDecayCount() == 1;
        std::string hundred;
        for (int i = 0; i < 100; ++i) {
            hundred += "字";
        }
        session->tracker().noteCommit(hundred, "zi",
                                      huixin::SourceKind::Full);
        const double factor900 = session->ranker().greedyDecayFactor(target);
        const bool typedMid = session->type(keys);
        const RowCheck mid = typedMid ? rowOf(*session, target) : RowCheck{};
        std::printf("decay: name=chars_mid committed=100\n");
        printDecayEntries(*session);
        // 字数模式不看时间：过一天因子仍保持 0.9。
        clock->advanceMs(86400LL * 1000);
        const double afterDay = session->ranker().greedyDecayFactor(target);
        session->clear();
        const bool midOk = built && kept && typedMid &&
                           closeEnough(factor900, 0.9) &&
                           closeEnough(mid.context, 0.9) &&
                           closeEnough(mid.decay, 0.9) && mid.rank == 0 &&
                           mid.retop && closeEnough(afterDay, 0.9);
        report("decay: name=chars_mid factor=" + std::to_string(factor900) +
                   " context=" + std::to_string(mid.context) +
                   " after_day=" + std::to_string(afterDay) + " rank=" +
                   std::to_string(mid.rank),
               midOk);
        std::string nineHundred;
        for (int i = 0; i < 900; ++i) {
            nineHundred += "字";
        }
        session->tracker().noteCommit(nineHundred, "zi",
                                      huixin::SourceKind::Full);
        const bool removed = session->ranker().greedyDecayCount() == 0 &&
                             session->ranker().retopTarget(keys).empty();
        const bool typedEnd = session->type(keys);
        const RowCheck end = typedEnd ? rowOf(*session, target) : RowCheck{};
        const bool endOk = typedEnd && end.rank == baseRank &&
                           end.context == 0.0 && end.decay == 0.0 &&
                           !end.retop;
        report("decay: name=chars_end removed=" + std::string(removed ? "1" : "0") +
                   " rank=" + std::to_string(end.rank) + " context=" +
                   std::to_string(end.context),
               midOk && removed && endOk);
    }

    // 4. 切应用保留同一份衰减态：换 app 不清条目，进度继续。
    {
        auto clock = std::make_shared<VirtualClock>();
        auto session = makeDecaySession(core, model, clock);
        session->setGreedyDecayMode(huixin::GreedyDecayType::time);
        session->setGreedyDecayTime(3600);
        const bool built = establishGreedy(*session, clock, keys, target);
        session->noteApp("app-b");
        const bool keptAfterApp =
            session->ranker().greedyDecayCount() == 1 &&
            session->ranker().retopTarget(keys) == target;
        clock->advanceMs(1800LL * 1000);
        const bool typed = session->type(keys);
        const RowCheck row = typed ? rowOf(*session, target) : RowCheck{};
        session->clear();
        session->noteApp("app-c");
        const double afterSecondApp =
            session->ranker().greedyDecayFactor(target);
        const bool keptAcrossApps =
            session->ranker().greedyDecayCount() == 1 &&
            closeEnough(afterSecondApp, 0.5);
        std::printf("decay: name=app_switch\n");
        printDecayEntries(*session);
        report("decay: name=app_switch context=" +
                   std::to_string(row.context) + " factor=" +
                   std::to_string(afterSecondApp) + " entries=" +
                   std::to_string(session->ranker().greedyDecayCount()),
               built && keptAfterApp && typed && closeEnough(row.context, 0.5) &&
                   row.rank == 0 && keptAcrossApps);
    }

    // 5. 上下文 bigram 加成也按词迁入衰减（换上下文后仍留存并衰减）。
    {
        auto clock = std::make_shared<VirtualClock>();
        auto session = makeDecaySession(core, model, clock);
        session->setGreedyDecayMode(huixin::GreedyDecayType::time);
        session->setGreedyDecayTime(3600);
        session->tracker().noteCommit("然后", "ranhou",
                                      huixin::SourceKind::Full);
        const bool typed = session->type("dal");
        const std::string first = firstText(*session);
        session->resetSession();
        clock->advanceMs(1800LL * 1000);
        // 新上下文下「打了」仍拿一半的贪心加成。
        session->clear();
        const bool typedAgain = session->type("dal");
        const RowCheck row = typedAgain ? rowOf(*session, "打了") : RowCheck{};
        const bool any = rowOf(*session, first).rank >= 0;
        std::printf("decay: name=context_retain first=%s\n", first.c_str());
        printDecayEntries(*session);
        report("decay: name=context_retain decayed=" +
                   std::to_string(row.decay) + " context=" +
                   std::to_string(row.context) + " rank=" +
                   std::to_string(row.rank),
               typed && any && typedAgain && row.decay > 0.0 &&
                   row.decay < 1.0 && row.context >= row.decay - 1e-9);
    }

    // 6. 配置读取口径：非法模式经 sanitize 回退 chars，合法值原样保留。
    {
        std::string invalid = "bogus";
        const bool sanitized =
            huixin::sanitizeConfigEntry("GreedyDecayMode", invalid) &&
            invalid == "chars";
        std::string valid = "time";
        const bool kept =
            huixin::sanitizeConfigEntry("GreedyDecayMode", valid) &&
            valid == "time";
        huixin::GreedyDecayType mode = huixin::GreedyDecayType::chars;
        const bool parsed =
            huixin::parseGreedyDecayMode("chars", mode) &&
            mode == huixin::GreedyDecayType::chars;
        report("decay: name=mode_parse invalid=" + invalid +
                   " fallback=chars valid=" + valid,
               sanitized && kept && parsed);
    }

    // 7. 设置中心操作：reset 把 factor 拉回 1，remove 让条目数减一。
    {
        auto clock = std::make_shared<VirtualClock>();
        auto session = makeDecaySession(core, model, clock);
        session->setGreedyDecayMode(huixin::GreedyDecayType::time);
        session->setGreedyDecayTime(3600);
        const bool built = establishGreedy(*session, clock, keys, target);
        session->resetSession();
        const std::size_t beforeReset =
            session->ranker().greedyDecayCount();
        clock->advanceMs(1800LL * 1000);
        const double decayed = session->ranker().greedyDecayFactor(target);
        const bool resetHit =
            session->ranker().resetGreedyDecayFactor(target);
        const double afterReset =
            session->ranker().greedyDecayFactor(target);
        std::printf("decay: name=remove_reset\n");
        printDecayEntries(*session);
        const std::size_t beforeRemove =
            session->ranker().greedyDecayCount();
        const bool removed =
            session->ranker().removeGreedyDecay(target);
        const std::size_t afterRemove =
            session->ranker().greedyDecayCount();
        const bool removedAgain =
            session->ranker().removeGreedyDecay(target);
        report("decay: name=remove_reset count=" +
                   std::to_string(beforeReset) + "->" +
                   std::to_string(beforeRemove) + "->" +
                   std::to_string(afterRemove) + " decayed=" +
                   std::to_string(decayed) + " after_reset=" +
                   std::to_string(afterReset) + " reset_hit=" +
                   (resetHit ? "1" : "0") + " removed=" +
                   (removed ? "1" : "0") + " second_remove=" +
                   (removedAgain ? "1" : "0"),
               built && beforeReset == 1 && beforeRemove == 1 &&
                   closeEnough(decayed, 0.5) && resetHit &&
                   afterReset == 1.0 && removed && afterRemove + 1 ==
                   beforeRemove && !removedAgain);
    }
}

} // namespace

int main(int argc, char **argv) {
    // 命令行输出要能直接比对，日志只留告警。
    huixin::platform::setLogLevel(huixin::platform::LogLevel::Error);

    std::string ngramPath;
    std::vector<std::string> dumpKeys;
    bool decayMode = false;
    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        if (arg == "--decay") {
            decayMode = true;
        } else if (arg == "--ngram" && i + 1 < argc) {
            ngramPath = argv[++i];
        } else if (arg.rfind("--ngram=", 0) == 0) {
            ngramPath = arg.substr(std::string("--ngram=").size());
        } else if (arg.rfind("--dump=", 0) == 0) {
            std::string list = arg.substr(std::string("--dump=").size());
            std::string::size_type start = 0;
            for (;;) {
                const auto comma = list.find(',', start);
                const std::string item = list.substr(start, comma - start);
                if (!item.empty()) {
                    dumpKeys.push_back(item);
                }
                if (comma == std::string::npos) {
                    break;
                }
                start = comma + 1;
            }
        } else {
            std::fprintf(stderr, "用法: huixin-context-probe [--ngram <path>]"
                                 " [--dump=<串,串>] [--decay]\n");
            return 2;
        }
    }
    if (argc > 1 && ngramPath.empty() && dumpKeys.empty() && !decayMode) {
        std::fprintf(stderr, "用法: huixin-context-probe [--ngram <path>]"
                             " [--dump=<串,串>] [--decay]\n");
        return 2;
    }

    // 真实 ngram 也拷进 build/ 下的临时根，不读也不碰用户数据目录。
    // 夹具固定落在 build/ 下。
    const std::filesystem::path root("build/context-fixture");
    const std::filesystem::path learning = root / "learning";
    std::error_code ec;
    std::filesystem::remove_all(root, ec);
    std::filesystem::create_directories(learning, ec);
    if (ec) {
        std::fprintf(stderr, "夹具目录建不出来: %s\n", root.string().c_str());
        return 3;
    }
    const std::filesystem::path target = learning / "ngram.tsv";
    if (ngramPath.empty()) {
        if (!writeFixture(root)) {
            std::fprintf(stderr, "夹具写不进去: %s\n", target.string().c_str());
            return 3;
        }
        std::printf("ngram=自造夹具\n");
    } else {
        if (!std::filesystem::is_regular_file(ngramPath, ec) || ec) {
            std::fprintf(stderr, "读不到 ngram: %s\n", ngramPath.c_str());
            return 3;
        }
        std::filesystem::copy_file(ngramPath, target,
                                   std::filesystem::copy_options::overwrite_existing,
                                   ec);
        if (ec) {
            std::fprintf(stderr, "ngram 拷不进临时根: %s\n",
                         ngramPath.c_str());
            return 3;
        }
        std::printf("ngram=%s\n", ngramPath.c_str());
    }

    huixin::PinyinCore core(root.string());
    if (!core.available()) {
        std::fprintf(stderr, "词库或语言模型不可用\n");
        return 3;
    }
    core.setupCorrection();
    const huixin::BigramModel *model = core.bigram();
    if (!model) {
        std::fprintf(stderr, "ngram 没加载上\n");
        return 3;
    }
    std::printf("ngram_rows=%zu\n", model->size());

    if (decayMode) {
        runDecayChecks(core, model);
        std::printf("total=%d pass=%d fail=%d\n", gTotal,
                    gTotal - gFailures, gFailures);
        return gFailures == 0 ? 0 : 1;
    }

    checkCase(core, model, "then-dal", "然后", "dal", "打了");
    checkCase(core, model, "then-dl", "然后", "dl", "打了");
    // 合法全拼：只有整串吃完按键的候选才拿上下文分，「打」吃不下 `le`。
    checkCase(core, model, "then-dale", "然后", "dale", "打了");

    // 逐项算例：上下文接上后的首条与目标的得分明细。
    // 先接全部钩子跑一遍（生产路径），再只接打分、不接补词跑一遍，
    // 分清「候选原本就在」与「补词补进来」两条来源。
    // 每块先打一行标签，文档里的算例直接对得上号。
    std::printf("trace: name=then-dal-full ctx=然后 keys=dal\n");
    {
        huixin::PinyinSession session(core.ime(), &core.corrector());
        session.setLearningEnabled(true);
        wire(session, model, core);
        session.tracker().noteCommit("然后", "ranhou",
                                     huixin::SourceKind::Full);
        session.type("dal");
        printRow(session, "打了");
    }
    std::printf("trace: name=then-dl-full ctx=然后 keys=dl\n");
    {
        huixin::PinyinSession session(core.ime(), &core.corrector());
        session.setLearningEnabled(true);
        wire(session, model, core);
        session.tracker().noteCommit("然后", "ranhou",
                                     huixin::SourceKind::Full);
        session.type("dl");
        printRow(session, "打了");
    }
    std::printf("trace: name=then-dal-noinject ctx=然后 keys=dal\n");
    {
        huixin::PinyinSession session(core.ime(), &core.corrector());
        session.setLearningEnabled(true);
        wire(session, model, core, /*withPredict=*/false);
        session.tracker().noteCommit("然后", "ranhou",
                                     huixin::SourceKind::Full);
        session.type("dal");
        printRow(session, "打了");
    }

    // --dump：整个列表逐条打印，含上文的同一会话里跑一遍。
    for (const auto &keys : dumpKeys) {
        huixin::PinyinSession session(core.ime(), &core.corrector());
        session.setLearningEnabled(true);
        wire(session, model, core);
        session.tracker().noteCommit("然后", "ranhou",
                                     huixin::SourceKind::Full);
        if (!session.type(keys)) {
            std::printf("dump: keys=%s 无法输入\n", keys.c_str());
            continue;
        }
        dumpAll(session, keys);
    }

    // 无上文：不接任何钩子，必须回到语言模型的原始顺序。
    std::string baseline;
    {
        huixin::PinyinSession bare(core.ime(), &core.corrector());
        bare.setLearningEnabled(true);
        bare.type("dal");
        baseline = firstText(bare);
    }
    {
        huixin::PinyinSession session(core.ime(), &core.corrector());
        session.setLearningEnabled(true);
        wire(session, model, core);
        session.type("dal");
        const std::string first = firstText(session);
        report("name=no-ctx keys=dal first=" + first + " base=" + baseline,
               !first.empty() && first == baseline);
    }

    std::printf("total=%d pass=%d fail=%d\n", gTotal, gTotal - gFailures,
                gFailures);
    return gFailures == 0 ? 0 : 1;
}
