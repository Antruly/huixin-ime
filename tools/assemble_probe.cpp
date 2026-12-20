// huixin-assemble-probe：整串组装与多词上下文的离线断言。
// 自建 build/ 下的虚拟时钟、临时数据根与 ngram 夹具，不读用户数据。
// 输出固定前缀，便于 grep：
//   assemble: keys=wzdl parts=2 result=我知道了 learned=<0|1> same_session=<词> replay_first=<词> ok=<0|1>
//   charctx: prev=一次 keys=ba first=<词> ok=<0|1>
//   longctx: prev=再来 一次 keys=ba first=<词> ok=<0|1>
//   ctxscore: short=<分> long=<分> ok=<0|1>
//   break: prev=一次， keys=ba first=<词> ok=<0|1>
//   nocontam: prev=<无上文> keys=ba first=<词> ok=<0|1>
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

    std::printf("total=%d pass=%d fail=%d\n", gTotal, gTotal - gFailures,
                gFailures);
    return gFailures == 0 ? 0 : 1;
}
