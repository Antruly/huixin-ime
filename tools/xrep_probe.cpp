// huixin-xrep-probe：全拼 ↔ 简拼权重传递的离线断言。
// 四个场景各自一份 build/ 下的临时数据目录，不读写用户数据：
//   xrep: full=yigu pick=一股 then abbrev=yg rank_after=<n> ok=<0|1>
//       全拼里选「一股」后，同词的简拼 yg 名次上升。
//   xrep: abbrev=yg picked_rank=1 suppressed=<词> w_before=<x> w_after=<y> ok=<0|1>
//       简拼下选第 2 条，原第 1 名在同一简拼键下被抑制。
//   xrep: full_key_unaffected keys=yigu rank=<n> same_as_before=<0|1> ok=<0|1>
//       简拼侧降权不改变全拼键的候选顺序。
//   xrep: no_cross_keys keys=zg rank=<n> unchanged=<0|1> ok=<0|1>
//       不串到没有学过的键。
// 末行 total=<n> pass=<n> fail=<n>。
// 退出码：0 全过，1 有失败，3 词库或语言模型不可用 / 夹具目录写不进去。

#include "../src/global_learner.h"
#include "../src/pinyin_core.h"
#include "../src/session_rank.h"

#include <fcitx-utils/log.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <filesystem>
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
makeLearner(const std::filesystem::path &dir) {
    std::error_code ec;
    std::filesystem::remove_all(dir, ec);
    std::filesystem::create_directories(dir, ec);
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

} // namespace

int main() {
    // 命令行输出要能直接比对，日志只留告警。
    fcitx::Log::setLogRule("default=3");

    huixin::PinyinCore core;
    core.setupCorrection();
    if (!core.available()) {
        std::fprintf(stderr, "词库或语言模型不可用\n");
        return 3;
    }

    // 夹具只写 build/ 下，绝不碰用户数据目录。
    const std::filesystem::path root("build/xrep-fixture");
    std::error_code ec;
    std::filesystem::remove_all(root, ec);
    std::filesystem::create_directories(root, ec);
    if (ec) {
        std::fprintf(stderr, "夹具目录写不进去: %s\n", root.c_str());
        return 3;
    }

    runFullToAbbrev(core, root / "full-to-abbrev");
    std::string fullBefore;
    std::string zgBefore;
    std::string suppressed;
    runAbbrevDemote(core, root / "demote", fullBefore, zgBefore, suppressed);
    runFullKeyUnaffected(core, root / "demote", fullBefore);
    runNoCrossKeys(core, root / "demote", zgBefore, suppressed);

    std::filesystem::remove_all(root, ec);
    std::printf("total=%d pass=%d fail=%d\n", gTotal, gTotal - gFailures,
                gFailures);
    return gFailures == 0 ? 0 : 1;
}
