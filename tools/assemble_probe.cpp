// huixin-assemble-probe：整串组装与多词上下文的离线断言。
// 自建 build/ 下的虚拟时钟、临时数据根与 ngram 夹具，不读用户数据。
// 输出固定前缀，便于 grep：
//   assemble: keys=wzdl parts=2 result=我知道了 learned=<0|1> same_session=<词> replay_first=<词> ok=<0|1>
//   charctx: prev=一次 keys=ba first=<词> ok=<0|1>
//   longctx: prev=再来 一次 keys=ba first=<词> ok=<0|1>
//   ctxscore: short=<分> long=<分> ok=<0|1>
//   break: prev=一次， keys=ba first=<词> ok=<0|1>
//   nocontam: prev=<无上文> keys=ba first=<词> ok=<0|1>
//   seg: keys=waijian target=外检 jianpin=wj assemble=<0|1> jianpin_learned=<0|1> same_first=<词> jp_first=<词> replay_full=<词> replay_jp=<词> ok=<0|1>
//   seg: keys=wohuituigexuexi target=我会退格学习 jianpin=whtgxx ...
//   slowreject: case=<名> keys=<串> target=<词> assemblies=<n> learned=<0|1> ok=<0|1>
//   slowasm: keys=zongjian target=综检 gap_ms=20000 assemble_learned=<0|1> jianpin=<串> learned=<0|1> jianpin_learned=<0|1> same_first=<词> replay_first=<词> ok=<0|1>
//   veto: case=<名> assemble_learned=<0|1> jianpin_learned=<0|1> ok=<0|1>
//   break: case=<名> assemble_learned=<0|1> jianpin_learned=<0|1> ok=<0|1>
//   over10: segments=10 chars=10 pattern_len=20 jianpin=yyyyyyyyyy learned=<0|1> ok=<0|1>
// 末行 total=<n> pass=<n> fail=<n>。
// 退出码：0 全过，1 有失败，3 词库或语言模型不可用。

#include "core/global_learner.h"
#include "core/pinyin_core.h"
#include "core/session_rank.h"

#include "core/platform.h"

#include <algorithm>
#include <chrono>
#include <cstdint>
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

struct VirtualClock {
    std::chrono::steady_clock::time_point now{
        std::chrono::steady_clock::time_point{}};

    void advance(std::int64_t ms) { now += std::chrono::milliseconds(ms); }
};

huixin::SessionClock clockOf(const std::shared_ptr<VirtualClock> &clock) {
    return [clock]() { return clock->now; };
}

long rankOf(const huixin::PinyinSession &session, const std::string &text) {
    const auto &candidates = session.candidates();
    for (std::size_t i = 0; i < candidates.size(); ++i) {
        if (candidates[i].text == text) {
            return static_cast<long>(i);
        }
    }
    return -1;
}

std::string firstOf(const huixin::PinyinSession &session) {
    const auto &candidates = session.candidates();
    return candidates.empty() ? std::string("(空)") : candidates.front().text;
}

/// 候选的上下文得分；找不到返回 0。
double contextOf(const huixin::PinyinSession &session,
                 const std::string &text) {
    const auto &candidates = session.candidates();
    const auto &scores = session.rankScores();
    for (std::size_t i = 0; i < candidates.size() && i < scores.size(); ++i) {
        if (candidates[i].text == text) {
            return scores[i].context;
        }
    }
    return 0.0;
}

/// 写 ngram 夹具：3 列是 unigram 前文，4 列是 bigram 前文。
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
    out << "<s>\t吧\t5\n";
    out << "<s>\t把\t5\n";
    out << "一次\t吧\t2\n";
    // 四列：两词前文。长匹配要压过只靠「一次」的短匹配。
    out << "再来\t一次\t吧\t9\n";
    return static_cast<bool>(out);
}

/// 新建会话，可选接上 ngram 的上下文查询与全局学习的三个钩子。
std::unique_ptr<huixin::PinyinSession>
makeSession(huixin::PinyinCore &core,
            const std::shared_ptr<VirtualClock> &clock,
            const huixin::BigramModel *model,
            huixin::GlobalLearner *learner) {
    auto session = std::make_unique<huixin::PinyinSession>(
        core.ime(), &core.corrector(), clockOf(clock));
    session->setLearningEnabled(true);
    session->setDualTrack(false);
    // 与引擎一致：读音表与词形表都接上，上下文资格按逐字读音判定。
    session->setCharPinyin(&core.charPinyin());
    session->setWordIndex(&core.wordIndex());
    session->setAbbrevIndex(&core.abbrevIndex());
    session->setUserDict(&core.userDict());
    if (model) {
        session->setContextLookup(
            [model](std::string_view previous, std::string_view candidate) {
                return model->score(previous, candidate);
            });
    }
    if (learner) {
        session->setGlobalLookup(
            [learner](std::string_view pattern, std::string_view target) {
                const auto record = learner->find(std::string(pattern),
                                                  std::string(target));
                return record ? std::min(1.0, record->w) : 0.0;
            });
        session->setGlobalTargets([learner](std::string_view pattern) {
            return learner->targets(pattern);
        });
        session->setGlobalPromotion([learner](std::string_view pattern,
                                              std::string_view target) {
            return learner->promotionLevel(std::string(pattern),
                                           std::string(target));
        });
    }
    return session;
}

/// 打 keys、找到 text 整段上屏。找不到或上屏文本不符返回 false。
bool commitWord(huixin::PinyinSession &session, const std::string &keys,
                const std::string &text) {
    if (!session.type(keys)) {
        return false;
    }
    const long rank = rankOf(session, text);
    if (rank < 0) {
        session.clear();
        return false;
    }
    std::string chosen;
    bool complete = false;
    if (!session.select(static_cast<std::size_t>(rank), chosen, &complete) ||
        chosen != text || !complete) {
        session.clear();
        return false;
    }
    session.clear();
    return true;
}

/// A. 同一次输入分两次选词，拼出「我知道了」；重放同串应排第一。
void runAssemble(huixin::PinyinCore &core,
                 const std::filesystem::path &root) {
    auto clock = std::make_shared<VirtualClock>();
    huixin::LearnConfig config;
    config.enabled = true;
    config.dir = root.string();
    huixin::GlobalLearner learner(config);

    auto session = makeSession(core, clock, core.bigram(), &learner);
    if (!session->available()) {
        return;
    }
    if (!session->type("wzdl")) {
        report("assemble: keys=wzdl parts=2 result=我知道了 learned=0 "
               "replay_first=(空)",
               false);
        return;
    }
    // 选「我知道」，剩下 l；再选第 1 条「了」。
    std::string firstText;
    bool firstComplete = true;
    const long first = rankOf(*session, "我知道");
    if (first < 0 ||
        !session->select(static_cast<std::size_t>(first), firstText,
                         &firstComplete) ||
        firstComplete || firstText != "我知道") {
        report("assemble: keys=wzdl parts=2 result=我知道了 learned=0 "
               "replay_first=(空)",
               false);
        return;
    }
    std::string secondText;
    bool secondComplete = false;
    const long second = rankOf(*session, "了");
    if (second < 0 ||
        !session->select(static_cast<std::size_t>(second), secondText,
                         &secondComplete) ||
        !secondComplete || secondText != "了") {
        report("assemble: keys=wzdl parts=2 result=我知道了 learned=0 "
               "replay_first=(空)",
               false);
        return;
    }
    session->clear();
    // 整串走 1 秒干净窗口：没被退格打断才发布。
    clock->advance(1000);

    // 拼装信号要交给学习器；真引擎在每次上屏后取走。
    const auto assemblies = session->tracker().takeAssemblies();
    bool emitted = false;
    for (const auto &assembly : assemblies) {
        if (assembly.pattern == "wzdl" && assembly.target == "我知道了") {
            learner.noteAssembly(assembly.pattern, assembly.target);
            emitted = true;
        }
    }
    learner.flush();
    const bool learned =
        learner.find("wzdl", "我知道了").has_value();

    // 同会话再打一次：拼装时已经打过置顶，第一条应当直接是它。
    const bool sameTyped = session->type("wzdl");
    const std::string sameFirst =
        sameTyped ? firstOf(*session) : std::string("(无法输入)");
    session->clear();

    // 模拟重开应用：新学习器从盘上读回，新会话不继承置顶与拼装表。
    huixin::LearnConfig reopen;
    reopen.enabled = false;
    reopen.dir = root.string();
    huixin::GlobalLearner reread(reopen);
    reread.reload();
    auto replay = makeSession(core, clock, core.bigram(), &reread);
    const bool typed = replay->type("wzdl");
    const std::string replayFirst = typed ? firstOf(*replay)
                                          : std::string("(无法输入)");
    const bool ok = emitted && learned && sameFirst == "我知道了" &&
                    replayFirst == "我知道了";
    report("assemble: keys=wzdl parts=2 result=我知道了 learned=" +
               std::to_string(learned ? 1 : 0) + " same_session=" +
               sameFirst + " replay_first=" + replayFirst,
           ok);
}

/// B/C/D. 上下文按词取后缀，长者优先；没有上文时顺序不受影响。
void runContext(huixin::PinyinCore &core) {
    const huixin::BigramModel *model = core.bigram();
    double shortScore = 0.0;
    double longScore = 0.0;
    // 单次上屏：上文只有「一次」，短匹配就够。
    {
        auto clock = std::make_shared<VirtualClock>();
        auto session = makeSession(core, clock, model, nullptr);
        if (!session->available()) {
            return;
        }
        const bool committed =
            commitWord(*session, "yici", "一次") &&
            session->type("ba");
        const std::string first =
            committed ? firstOf(*session) : std::string("(无法输入)");
        shortScore = committed ? contextOf(*session, "吧") : 0.0;
        report("charctx: prev=一次 keys=ba first=" + first,
               committed && first == "吧");
    }
    // 两词上文：长匹配的四列行要把「吧」继续压住。
    {
        auto clock = std::make_shared<VirtualClock>();
        auto session = makeSession(core, clock, model, nullptr);
        if (!session->available()) {
            return;
        }
        const bool committed =
            commitWord(*session, "zailai", "再来") &&
            commitWord(*session, "yici", "一次") &&
            session->type("ba");
        const std::string first =
            committed ? firstOf(*session) : std::string("(无法输入)");
        longScore = committed ? contextOf(*session, "吧") : 0.0;
        report("longctx: prev=再来 一次 keys=ba first=" + first,
               committed && first == "吧");
    }
    // 同一候选，四词前文的条件分必须高于只有「一次」时的两词前文。
    char shortText[16];
    char longText[16];
    std::snprintf(shortText, sizeof(shortText), "%.3f", shortScore);
    std::snprintf(longText, sizeof(longText), "%.3f", longScore);
    report("ctxscore: short=" + std::string(shortText) +
               " long=" + std::string(longText),
           shortScore > 0.0 && longScore > shortScore);
    // 标点断链：最后一个句读之前的搭配全部作废。
    {
        auto clock = std::make_shared<VirtualClock>();
        auto session = makeSession(core, clock, model, nullptr);
        if (!session->available()) {
            return;
        }
        const bool committed = commitWord(*session, "yici", "一次");
        session->tracker().noteContext("，");
        const bool typed = committed && session->type("ba");
        const std::string first =
            typed ? firstOf(*session) : std::string("(无法输入)");
        report("break: prev=一次， keys=ba first=" + first,
               typed && first == "把");
    }
    // 没有上文就不该被上面任何匹配带动，仍是语言模型原序。
    {
        auto clock = std::make_shared<VirtualClock>();
        auto session = makeSession(core, clock, model, nullptr);
        if (!session->available()) {
            return;
        }
        const bool typed = session->type("ba");
        const std::string first =
            typed ? firstOf(*session) : std::string("(无法输入)");
        report("nocontam: prev=<无上文> keys=ba first=" + first,
               typed && first == "把");
    }
}

/// 打 keys、按文本选中并整段上屏；找不到返回 false。
bool pickExact(huixin::PinyinSession &session, const std::string &keys,
               const std::string &text) {
    if (!session.type(keys)) {
        return false;
    }
    const long rank = rankOf(session, text);
    if (rank < 0) {
        session.clear();
        return false;
    }
    std::string chosen;
    bool complete = false;
    if (!session.select(static_cast<std::size_t>(rank), chosen, &complete) ||
        chosen != text || !complete) {
        session.clear();
        return false;
    }
    session.clear();
    return true;
}

/// 新建一个独立数据目录与学习器。
std::unique_ptr<huixin::GlobalLearner>
freshLearner(const std::filesystem::path &dir) {
    std::error_code ec;
    std::filesystem::remove_all(dir, ec);
    std::filesystem::create_directories(dir / "learning", ec);
    huixin::LearnConfig config;
    config.enabled = true;
    config.dir = dir.string();
    return std::make_unique<huixin::GlobalLearner>(config);
}

/// 词库把「检」排在 jian 的前 20 之外；先给一条既有选择把它补进候选，
/// 模拟用户在候选里翻页选中它，不改变本次要验证的学习口径。
void seedJian(huixin::GlobalLearner &learner) {
    huixin::WeakSelection seed;
    seed.pattern = "jian";
    seed.target = "检";
    seed.session = 1;
    learner.noteSelection(seed);
}

/// 分段单打「外」「检」：整串与简拼都学进去，同会话与重开都对。
void runSegmented(huixin::PinyinCore &core,
                  const std::filesystem::path &root) {
    const std::filesystem::path dir = root / "b323-waijian";
    auto learner = freshLearner(dir);
    seedJian(*learner);
    auto clock = std::make_shared<VirtualClock>();
    auto session = makeSession(core, clock, core.bigram(), learner.get());
    if (!session->available() || !learner->enabled()) {
        report("seg: keys=waijian target=外检 assemble_learned=0 "
               "jianpin_learned=0",
               false);
        return;
    }
    bool picked = pickExact(*session, "wai", "外");
    clock->advance(200);
    picked = picked && pickExact(*session, "jian", "检");
    const bool beforeIdle =
        session->tracker().draftSegmentCount() == 2 &&
        session->tracker().takeAssemblies().empty();
    clock->advance(1000);
    const auto assemblies = session->tracker().takeAssemblies();
    bool emitted = assemblies.size() == 1 &&
                   assemblies[0].pattern == "waijian" &&
                   assemblies[0].target == "外检" &&
                   assemblies[0].jianpin == "wj";
    for (const auto &assembly : assemblies) {
        learner->noteAssembly(assembly.pattern, assembly.target, {},
                              assembly.jianpin);
    }
    learner->flush();
    const bool learned = learner->find("waijian", "外检").has_value();
    const bool jianpinLearned = learner->find("wj", "外检").has_value();
    const int level = learner->promotionLevel("waijian", "外检");
    const int jpLevel = learner->promotionLevel("wj", "外检");

    session->type("waijian");
    const std::string sameFirst = firstOf(*session);
    session->clear();
    session->type("wj");
    const std::string jpFirst = firstOf(*session);
    session->clear();

    // 模拟重开：新学习器读盘，新词库核心把简拼学习表并进索引。
    huixin::LearnConfig reopen;
    reopen.enabled = false;
    reopen.dir = dir.string();
    huixin::GlobalLearner reread(reopen);
    reread.reload();
    huixin::PinyinCore cold(dir.string());
    cold.setupCorrection();
    std::string replayFull = "(不可用)";
    std::string replayJp = "(不可用)";
    if (cold.available()) {
        auto replay = makeSession(cold, clock, cold.bigram(), &reread);
        replay->type("waijian");
        replayFull = firstOf(*replay);
        replay->clear();
        replay->type("wj");
        replayJp = firstOf(*replay);
    }
    const bool coldTable =
        cold.learnedAbbrevStats().rows >= 2 &&
        cold.learnedAbbrevStats().keys >= 1;
    const bool ok = picked && beforeIdle && emitted && learned &&
                    jianpinLearned && level == 2 && jpLevel == 2 &&
                    sameFirst == "外检" && jpFirst == "外检" &&
                    replayFull == "外检" && replayJp == "外检" && coldTable;
    report("seg: keys=waijian target=外检 jianpin=wj assemble_learned=" +
               std::to_string(emitted ? 1 : 0) + " jianpin_learned=" +
               std::to_string(jianpinLearned ? 1 : 0) + " same_first=" +
               sameFirst + " jp_first=" + jpFirst + " replay_full=" +
               replayFull + " replay_jp=" + replayJp,
           ok);
}

/// 慢速分段单打：两段间隔 4 秒（超过 1 秒干净窗口）也要学成整串。
void runSlowSegmented(huixin::PinyinCore &core,
                      const std::filesystem::path &root) {
    // xian 选「显」→ 等 4 秒 → shi 选「式」→ 等 4 秒。
    {
        const std::filesystem::path dir = root / "b344-xianshi";
        auto learner = freshLearner(dir);
        auto clock = std::make_shared<VirtualClock>();
        auto session = makeSession(core, clock, core.bigram(), learner.get());
        if (!session->available() || !learner->enabled()) {
            report("slow: keys=xianshi target=显式 gap_ms=4000 "
                   "assemble_learned=0 learned=0 first=(不可用)",
                   false);
            return;
        }
        bool picked = pickExact(*session, "xian", "显");
        clock->advance(4000);
        picked = picked && pickExact(*session, "shi", "式");
        clock->advance(4000);
        const auto assemblies = session->tracker().takeAssemblies();
        bool emitted = false;
        for (const auto &assembly : assemblies) {
            if (assembly.pattern == "xianshi" && assembly.target == "显式") {
                learner->noteAssembly(assembly.pattern, assembly.target, {},
                                      assembly.jianpin);
                emitted = true;
            }
        }
        learner->flush();
        const bool learned = learner->find("xianshi", "显式").has_value();
        auto replay = makeSession(core, clock, core.bigram(), learner.get());
        const bool typed = replay->available() && replay->type("xianshi");
        const std::string first =
            typed ? firstOf(*replay) : std::string("(无法输入)");
        const bool ok = picked && assemblies.size() == 1 && emitted &&
                        learned && first == "显式";
        report("slow: keys=xianshi target=显式 gap_ms=4000 assemble_learned=" +
                   std::to_string(emitted ? 1 : 0) + " learned=" +
                   std::to_string(learned ? 1 : 0) + " first=" + first,
               ok);
    }
    // wai 选「外」→ 等 4 秒 → jian 选「检」→ 等 4 秒。
    {
        const std::filesystem::path dir = root / "b344-waijian";
        auto learner = freshLearner(dir);
        seedJian(*learner);
        auto clock = std::make_shared<VirtualClock>();
        auto session = makeSession(core, clock, core.bigram(), learner.get());
        if (!session->available() || !learner->enabled()) {
            report("slow: keys=waijian target=外检 gap_ms=4000 "
                   "assemble_learned=0 learned=0 jianpin=0",
                   false);
            return;
        }
        bool picked = pickExact(*session, "wai", "外");
        clock->advance(4000);
        picked = picked && pickExact(*session, "jian", "检");
        clock->advance(4000);
        const auto assemblies = session->tracker().takeAssemblies();
        bool emitted = false;
        bool jianpinOk = false;
        for (const auto &assembly : assemblies) {
            if (assembly.pattern == "waijian" && assembly.target == "外检") {
                jianpinOk = assembly.jianpin == "wj";
                learner->noteAssembly(assembly.pattern, assembly.target, {},
                                      assembly.jianpin);
                emitted = true;
            }
        }
        learner->flush();
        const bool learned = learner->find("waijian", "外检").has_value();
        const bool jpLearned = learner->find("wj", "外检").has_value();
        const bool ok = picked && assemblies.size() == 1 && emitted &&
                        jianpinOk && learned && jpLearned;
        report("slow: keys=waijian target=外检 gap_ms=4000 assemble_learned=" +
                   std::to_string(emitted ? 1 : 0) + " learned=" +
                   std::to_string(learned ? 1 : 0) + " jianpin=" +
                   std::to_string(jpLearned ? 1 : 0),
               ok);
    }
}

/// B349：同一串分次选词，中间翻页 20 秒也拼成整串，不被 kRunGap 切开。
void runSlowAssembly(huixin::PinyinCore &core,
                     const std::filesystem::path &root) {
    const std::filesystem::path dir = root / "b349-zongjian";
    auto learner = freshLearner(dir);
    seedJian(*learner);
    auto clock = std::make_shared<VirtualClock>();
    auto session = makeSession(core, clock, core.bigram(), learner.get());
    if (!session->available() || !learner->enabled() ||
        !session->type("zongjian")) {
        report("slowasm: keys=zongjian target=综检 gap_ms=20000 "
               "assemble_learned=0 jianpin=- learned=0 jianpin_learned=0 "
               "same_first=(不可用) replay_first=(不可用)",
               false);
        return;
    }
    const long zongRank = rankOf(*session, "综");
    std::string firstText;
    bool firstComplete = true;
    const bool firstOk =
        zongRank >= 0 &&
        session->select(static_cast<std::size_t>(zongRank), firstText,
                        &firstComplete) &&
        !firstComplete && firstText == "综";
    const std::string remaining = session->keys();
    clock->advance(20000);
    const long jianRank = rankOf(*session, "检");
    std::string secondText;
    bool secondComplete = false;
    const bool secondOk =
        jianRank >= 0 &&
        session->select(static_cast<std::size_t>(jianRank), secondText,
                        &secondComplete) &&
        secondComplete && secondText == "检";
    session->clear();
    clock->advance(1000);

    const auto assemblies = session->tracker().takeAssemblies();
    bool emitted = false;
    std::string jianpin;
    for (const auto &assembly : assemblies) {
        if (assembly.pattern == "zongjian" && assembly.target == "综检") {
            emitted = true;
            jianpin = assembly.jianpin;
            learner->noteAssembly(assembly.pattern, assembly.target, {},
                                  assembly.jianpin);
        }
    }
    learner->flush();
    const bool learned = learner->find("zongjian", "综检").has_value();
    const bool jianpinLearned = learner->find("zj", "综检").has_value();

    const bool sameTyped = session->type("zongjian");
    const std::string sameFirst =
        sameTyped ? firstOf(*session) : std::string("(无法输入)");
    session->clear();
    auto replay = makeSession(core, clock, core.bigram(), learner.get());
    const bool replayTyped = replay->available() && replay->type("zongjian");
    const std::string replayFirst =
        replayTyped ? firstOf(*replay) : std::string("(无法输入)");
    const bool ok = firstOk && remaining == "jian" && secondOk &&
                    assemblies.size() == 1 && emitted && jianpin == "zj" &&
                    learned && jianpinLearned && sameFirst == "综检" &&
                    replayFirst == "综检";
    report("slowasm: keys=zongjian target=综检 gap_ms=20000 "
           "assemble_learned=" +
               std::to_string(emitted ? 1 : 0) + " jianpin=" +
               (jianpin.empty() ? "-" : jianpin) + " learned=" +
               std::to_string(learned ? 1 : 0) + " jianpin_learned=" +
               std::to_string(jianpinLearned ? 1 : 0) + " same_first=" +
               sameFirst + " replay_first=" + replayFirst,
           ok);
}

/// B346：慢速多字词与慢速全默认单字都不该学成整串。
void runSlowReject(huixin::PinyinCore &core,
                   const std::filesystem::path &root) {
    // 慢速多字词：xieru 选「写入」→ 4 秒 → bxiao 选「报销」→ 4 秒。
    {
        const std::filesystem::path dir = root / "b346-xieru";
        auto learner = freshLearner(dir);
        auto clock = std::make_shared<VirtualClock>();
        auto session = makeSession(core, clock, core.bigram(), learner.get());
        if (!session->available() || !learner->enabled()) {
            report("slowreject: case=multiword keys=xierubxiao target=写入报销 "
                   "assemblies=0 learned=0",
                   false);
            return;
        }
        bool picked = pickExact(*session, "xieru", "写入");
        clock->advance(4000);
        picked = picked && pickExact(*session, "bxiao", "报销");
        clock->advance(4000);
        const auto assemblies = session->tracker().takeAssemblies();
        bool emitted = false;
        for (const auto &assembly : assemblies) {
            if (assembly.target == "写入报销") {
                learner->noteAssembly(assembly.pattern, assembly.target, {},
                                      assembly.jianpin);
                emitted = true;
            }
        }
        learner->flush();
        const bool learned =
            learner->find("xierubxiao", "写入报销").has_value() ||
            learner->find("xierubaoxiao", "写入报销").has_value();
        const bool ok = picked && assemblies.empty() && !emitted && !learned;
        report("slowreject: case=multiword keys=xierubxiao target=写入报销 "
               "assemblies=" +
                   std::to_string(assemblies.size()) + " learned=" +
                   std::to_string(learned ? 1 : 0),
               ok);
    }
    // 慢速全默认单字：yi 选「一」→ 4 秒 → de 选「的」→ 4 秒。
    {
        const std::filesystem::path dir = root / "b346-yide";
        auto learner = freshLearner(dir);
        auto clock = std::make_shared<VirtualClock>();
        auto session = makeSession(core, clock, core.bigram(), learner.get());
        if (!session->available() || !learner->enabled()) {
            report("slowreject: case=default_single keys=yide target=一的 "
                   "assemblies=0 learned=0",
                   false);
            return;
        }
        bool picked = pickExact(*session, "yi", "一");
        clock->advance(4000);
        picked = picked && pickExact(*session, "de", "的");
        clock->advance(4000);
        const auto assemblies = session->tracker().takeAssemblies();
        bool emitted = false;
        for (const auto &assembly : assemblies) {
            if (assembly.target == "一的") {
                learner->noteAssembly(assembly.pattern, assembly.target, {},
                                      assembly.jianpin);
                emitted = true;
            }
        }
        learner->flush();
        const bool learned = learner->find("yide", "一的").has_value();
        const bool ok = picked && assemblies.empty() && !emitted && !learned;
        report("slowreject: case=default_single keys=yide target=一的 "
               "assemblies=" +
                   std::to_string(assemblies.size()) + " learned=" +
                   std::to_string(learned ? 1 : 0),
               ok);
    }
    // B349 反例：不带 continuingAssembly 的普通上屏仍按 3 秒门槛切断，
    // 久等后的最后一段不会被当成同一个 run。
    {
        auto clock = std::make_shared<VirtualClock>();
        huixin::SessionRanker ranker(clockOf(clock));
        huixin::SessionTracker tracker(ranker, clockOf(clock));
        tracker.notePartial("综", "zongjian");
        clock->advance(20000);
        tracker.noteCommit("检", "zongjian", huixin::SourceKind::Full,
                           nullptr);
        clock->advance(1000);
        const auto assemblies = tracker.takeAssemblies();
        report("slowreject: case=partial_default_false keys=zongjian "
               "target=综检 assemblies=" +
                   std::to_string(assemblies.size()) + " learned=0",
               assemblies.empty());
    }
}

/// 分段单打 wo / hui / tuige / xuexi → 我会退格学习 + whtgxx。
void runSegmentedLong(huixin::PinyinCore &core,
                      const std::filesystem::path &root) {
    const std::filesystem::path dir = root / "b323-wohui";
    auto learner = freshLearner(dir);
    auto clock = std::make_shared<VirtualClock>();
    auto session = makeSession(core, clock, core.bigram(), learner.get());
    if (!session->available() || !learner->enabled()) {
        report("seg: keys=wohuituigexuexi target=我会退格学习 jianpin=whtgxx "
               "assemble_learned=0 jianpin_learned=0",
               false);
        return;
    }
    bool picked = pickExact(*session, "wo", "我");
    clock->advance(200);
    picked = picked && pickExact(*session, "hui", "会");
    clock->advance(200);
    picked = picked && pickExact(*session, "tuige", "退格");
    clock->advance(200);
    picked = picked && pickExact(*session, "xuexi", "学习");
    const bool beforeIdle = session->tracker().draftSegmentCount() == 4 &&
                            session->tracker().takeAssemblies().empty();
    clock->advance(1000);
    const auto assemblies = session->tracker().takeAssemblies();
    const bool emitted =
        assemblies.size() == 1 &&
        assemblies[0].pattern == "wohuituigexuexi" &&
        assemblies[0].target == "我会退格学习" &&
        assemblies[0].jianpin == "whtgxx";
    for (const auto &assembly : assemblies) {
        learner->noteAssembly(assembly.pattern, assembly.target, {},
                              assembly.jianpin);
    }
    learner->flush();
    const bool learned =
        learner->find("wohuituigexuexi", "我会退格学习").has_value();
    const bool jianpinLearned =
        learner->find("whtgxx", "我会退格学习").has_value();

    session->type("wohuituigexuexi");
    const std::string sameFirst = firstOf(*session);
    session->clear();
    session->type("whtgxx");
    const std::string jpFirst = firstOf(*session);
    session->clear();

    huixin::LearnConfig reopen;
    reopen.enabled = false;
    reopen.dir = dir.string();
    huixin::GlobalLearner reread(reopen);
    reread.reload();
    huixin::PinyinCore cold(dir.string());
    cold.setupCorrection();
    std::string replayFull = "(不可用)";
    std::string replayJp = "(不可用)";
    if (cold.available()) {
        auto replay = makeSession(cold, clock, cold.bigram(), &reread);
        replay->type("wohuituigexuexi");
        replayFull = firstOf(*replay);
        replay->clear();
        replay->type("whtgxx");
        replayJp = firstOf(*replay);
    }
    const bool coldTable = cold.learnedAbbrevStats().rows >= 2 &&
                           cold.learnedAbbrevStats().keys >= 1;
    const bool ok = picked && beforeIdle && emitted && learned &&
                    jianpinLearned && sameFirst == "我会退格学习" &&
                    jpFirst == "我会退格学习" &&
                    replayFull == "我会退格学习" &&
                    replayJp == "我会退格学习" && coldTable;
    report("seg: keys=wohuituigexuexi target=我会退格学习 jianpin=whtgxx "
           "assemble_learned=" +
               std::to_string(emitted ? 1 : 0) + " jianpin_learned=" +
               std::to_string(jianpinLearned ? 1 : 0) + " same_first=" +
               sameFirst + " jp_first=" + jpFirst + " replay_full=" +
               replayFull + " replay_jp=" + replayJp,
           ok);
}

/// 任一段上屏后立刻退格：整串与简拼都作废。
void runVeto(huixin::PinyinCore &core,
             const std::filesystem::path &root) {
    const std::filesystem::path dir = root / "b323-veto";
    auto learner = freshLearner(dir);
    seedJian(*learner);
    auto clock = std::make_shared<VirtualClock>();
    auto session = makeSession(core, clock, core.bigram(), learner.get());
    bool picked = session->available() && pickExact(*session, "wai", "外");
    clock->advance(200);
    picked = picked && pickExact(*session, "jian", "检");
    clock->advance(100);
    // 最后一段上屏后 1 秒内退格：整串和简拼都不写。
    session->deleteCommitted(1);
    clock->advance(2000);
    session->tracker().takeAssemblies();
    learner->flush();
    const bool learned = learner->find("waijian", "外检").has_value();
    const bool jianpinLearned = learner->find("wj", "外检").has_value();
    const bool ok = picked && !learned && !jianpinLearned;
    report("veto: case=backspace_after_segment assemble_learned=" +
               std::to_string(learned ? 1 : 0) + " jianpin_learned=" +
               std::to_string(jianpinLearned ? 1 : 0),
           ok);

    // 第一段上屏后立刻退格，再选第二段：旧的草稿清掉，只剩一段不学。
    const std::filesystem::path dirMid = root / "b323-veto-mid";
    auto learnerMid = freshLearner(dirMid);
    seedJian(*learnerMid);
    auto clockMid = std::make_shared<VirtualClock>();
    auto sessionMid = makeSession(core, clockMid, core.bigram(),
                                  learnerMid.get());
    bool pickedMid = sessionMid->available() &&
                     pickExact(*sessionMid, "wai", "外");
    clockMid->advance(100);
    sessionMid->deleteCommitted(1);
    clockMid->advance(200);
    pickedMid = pickedMid && pickExact(*sessionMid, "jian", "检");
    clockMid->advance(2000);
    sessionMid->tracker().takeAssemblies();
    learnerMid->flush();
    const bool learnedMid = learnerMid->find("waijian", "外检").has_value();
    const bool jpMid = learnerMid->find("wj", "外检").has_value();
    const bool okMid = pickedMid && !learnedMid && !jpMid;
    report("veto: case=backspace_first_segment assemble_learned=" +
               std::to_string(learnedMid ? 1 : 0) + " jianpin_learned=" +
               std::to_string(jpMid ? 1 : 0),
           okMid);
}

/// 中间插入标点或切上下文：草稿清空，不学。
void runBreak(huixin::PinyinCore &core,
              const std::filesystem::path &root) {
    const std::filesystem::path dir = root / "b323-break";
    auto learner = freshLearner(dir);
    seedJian(*learner);
    auto clock = std::make_shared<VirtualClock>();
    auto session = makeSession(core, clock, core.bigram(), learner.get());
    bool picked = session->available() && pickExact(*session, "wai", "外");
    session->tracker().noteContext("，");
    clock->advance(200);
    picked = picked && pickExact(*session, "jian", "检");
    clock->advance(2000);
    session->tracker().takeAssemblies();
    learner->flush();
    const bool learned = learner->find("waijian", "外检").has_value();
    const bool jianpinLearned = learner->find("wj", "外检").has_value();
    const bool ok = picked && !learned && !jianpinLearned;
    report("break: case=punctuation assemble_learned=" +
               std::to_string(learned ? 1 : 0) + " jianpin_learned=" +
               std::to_string(jianpinLearned ? 1 : 0),
           ok);

    // 切上下文：noteBoundary 与切应用都立即清空草稿。
    const std::filesystem::path dirCtx = root / "b323-break-ctx";
    auto learnerCtx = freshLearner(dirCtx);
    seedJian(*learnerCtx);
    auto clockCtx = std::make_shared<VirtualClock>();
    auto sessionCtx = makeSession(core, clockCtx, core.bigram(),
                                  learnerCtx.get());
    bool pickedCtx = sessionCtx->available() &&
                     pickExact(*sessionCtx, "wai", "外");
    clockCtx->advance(100);
    sessionCtx->noteApp("other-app");
    clockCtx->advance(200);
    pickedCtx = pickedCtx && pickExact(*sessionCtx, "jian", "检");
    clockCtx->advance(2000);
    sessionCtx->tracker().takeAssemblies();
    learnerCtx->flush();
    const bool learnedCtx = learnerCtx->find("waijian", "外检").has_value();
    const bool jpCtx = learnerCtx->find("wj", "外检").has_value();
    const bool okCtx = pickedCtx && !learnedCtx && !jpCtx;
    report("break: case=context_switch assemble_learned=" +
               std::to_string(learnedCtx ? 1 : 0) + " jianpin_learned=" +
               std::to_string(jpCtx ? 1 : 0),
           okCtx);
}

/// 超过 10 字：按最近 10 字滑动窗口裁剪，绝不学超过 10 字的串。
void runOver10(huixin::PinyinCore &core,
               const std::filesystem::path &root) {
    const std::filesystem::path dir = root / "b323-over10";
    auto learner = freshLearner(dir);
    auto clock = std::make_shared<VirtualClock>();
    auto session = makeSession(core, clock, core.bigram(), learner.get());
    bool picked = session->available();
    for (int i = 0; picked && i < 11; ++i) {
        if (i > 0) {
            clock->advance(100);
        }
        picked = pickExact(*session, "yi", "一");
    }
    const std::size_t segments = session->tracker().draftSegmentCount();
    clock->advance(1000);
    const auto assemblies = session->tracker().takeAssemblies();
    std::string target;
    std::string pattern;
    std::string jianpin;
    if (!assemblies.empty()) {
        target = assemblies.front().target;
        pattern = assemblies.front().pattern;
        jianpin = assemblies.front().jianpin;
        learner->noteAssembly(assemblies.front().pattern,
                              assemblies.front().target, {},
                              assemblies.front().jianpin);
    }
    learner->flush();
    const bool learned = learner->find(pattern, target).has_value();
    const bool ok = picked && segments == 10 &&
                    huixin::utf8CharCount(target) == 10 &&
                    pattern.size() == 20 && jianpin == "yyyyyyyyyy" &&
                    learned;
    report("over10: segments=" + std::to_string(segments) + " chars=" +
               std::to_string(huixin::utf8CharCount(target)) +
               " pattern_len=" + std::to_string(pattern.size()) +
               " jianpin=" + (jianpin.empty() ? "-" : jianpin) +
               " learned=" + std::to_string(learned ? 1 : 0),
           ok);
}

} // namespace

int main() {
    // 命令行输出要能直接比对，日志只留告警。
    huixin::platform::setLogLevel(huixin::platform::LogLevel::Error);

    const std::filesystem::path root("build/assemble-fixture");
    if (!writeFixture(root)) {
        std::fprintf(stderr, "夹具写不进去: %s\n", root.string().c_str());
        return 3;
    }
    huixin::PinyinCore core(root.string());
    if (!core.available()) {
        std::fprintf(stderr, "词库或语言模型不可用\n");
        return 3;
    }
    core.setupCorrection();

    runAssemble(core, root);
    runContext(core);
    runSegmented(core, root);
    runSlowSegmented(core, root);
    runSlowAssembly(core, root);
    runSlowReject(core, root);
    runSegmentedLong(core, root);
    runVeto(core, root);
    runBreak(core, root);
    runOver10(core, root);

    std::printf("total=%d pass=%d fail=%d\n", gTotal, gTotal - gFailures,
                gFailures);
    return gFailures == 0 ? 0 : 1;
}
