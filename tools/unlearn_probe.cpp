// huixin-unlearn-probe：候选上按 Delete 撤销学习权重的离线断言。
// 两段：
//   1. PinyinSession / GlobalLearner 直接驱动：撤销会话置顶与全局权重，
//      没有权重时改记抑制，抑制按半衰期衰减；不影响别的串。
//   2. 真实 Engine + 假输入框：Delete 作用于候选时吞键、候选仍在但换标记；
//      没有候选时 Delete 必须原样交给应用。
// 不连输入法、不碰用户桌面：XDG 目录都指向临时目录，权重夹具写在 build/ 下。
// 输出固定前缀，便于 grep：
//   unlearn: keys=<k> word=<t> before_rank=<n> after_rank=<n> ok=<0|1>
//   unlearn: keys=<k> pinned_before=<0|1> pinned_after=<0|1> ok=<0|1>
//   unlearn: other_keys=<k> word=<t> rank_before=<n> rank_after=<n> ok=<0|1>
//   unlearn: global keys=<k> word=<t> had_weight=<0|1> suppressed=<0|1> ok=<0|1>
//   unlearn: suppress before=<x> after_decay=<x> ok=<0|1>
//   unlearn: engine keys=<k> word=<t> badge=<x> rank_after=<n> ok=<0|1>
//   unlearn: cooldown blocked=<0|1> ok=<0|1>
//   unlearn: cap blocked=<0|1> used=<n> ok=<0|1>
//   unlearn: reset after_commit count=<n> ok=<0|1>
//   unlearn: no_candidate delete_passthrough=<0|1> ok=<0|1>
// 末行 total=<n> pass=<n> fail=<n>。
// 退出码：0 全过，1 有失败，3 词库或语言模型不可用。

#include "core/global_learner.h"
#include "core/pinyin_core.h"
#include "core/platform.h"
#include "core/session_rank.h"
#include "probe_engine.h"

#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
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

/// 可推进的虚拟时钟，ranker 与 tracker 共用。
struct VirtualClock {
    std::chrono::steady_clock::time_point now{
        std::chrono::steady_clock::time_point{}};

    void advance(std::int64_t ms) { now += std::chrono::milliseconds(ms); }
};

huixin::SessionClock clockOf(const std::shared_ptr<VirtualClock> &clock) {
    return [clock]() { return clock->now; };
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

std::string badgeOf(const huixin::PinyinSession &session,
                    const std::string &text) {
    const auto &candidates = session.candidates();
    for (const auto &candidate : candidates) {
        if (candidate.text == text) {
            return candidate.badge;
        }
    }
    return {};
}

std::unique_ptr<huixin::PinyinSession>
makeSession(huixin::PinyinCore &core,
            const std::shared_ptr<VirtualClock> &clock) {
    auto session = std::make_unique<huixin::PinyinSession>(
        core.ime(), &core.corrector(), clockOf(clock));
    session->setLearningEnabled(true);
    session->setDualTrack(false);
    return session;
}

/// 打错删空 → 重打同串 → 上屏 target。用来制造一次重打置顶。
bool retypeTo(huixin::PinyinSession &session,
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
    clock->advance(500);
    if (!session.type(keys)) {
        return false;
    }
    const long rank = rankOf(session, target);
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

/// 场景一：重打置顶后按 Delete，置顶与加成一起撤，候选仍在但换标记。
void runSessionPin(huixin::PinyinCore &core) {
    auto clock = std::make_shared<VirtualClock>();
    auto session = makeSession(core, clock);
    if (!session->available()) {
        return;
    }
    session->type("zg");
    if (session->candidates().empty()) {
        return;
    }
    // 词库首位随 libime 数据版本不同，取运行时首条当目标，别写死词。
    const std::string target = session->candidates()[0].text;
    const long before = rankOf(*session, target);
    session->clear();
    if (!retypeTo(*session, clock, "zg", target)) {
        report("unlearn: keys=zg word=" + target + " before_rank=" +
                   std::to_string(before) + " after_rank=-1",
               false);
        return;
    }
    clock->advance(200);
    session->type("zg");
    const long pinnedBefore = rankOf(*session, target);
    const bool pinned =
        !session->ranker().retopTarget("zg").empty() && pinnedBefore == 0;
    const std::string labelBefore =
        pinned ? huixin::candidateLabel(0, badgeOf(*session, target))
               : std::string();

    // 按 Delete：撤的是当前光标所在候选，这里就是第一条。
    session->unlearn(session->keys(), target);
    const long after = rankOf(*session, target);
    const bool pinnedAfter =
        !session->ranker().retopTarget("zg").empty() && after == 0;
    const std::string labelAfter =
        after >= 0
            ? huixin::candidateLabel(static_cast<std::size_t>(after),
                                     badgeOf(*session, target))
            : std::string();

    // 撤销后本条仍在候选里，排在后面，标记变成 ´；重打同一个串才回原位。
    const bool lineOk = before == 0 && after > 0 && after != -1;
    report("unlearn: keys=zg word=" + target + " before_rank=" +
               std::to_string(before) + " after_rank=" +
               std::to_string(after),
           lineOk);
    report("unlearn: keys=zg pinned_before=" +
               std::to_string(pinned ? 1 : 0) + " pinned_after=" +
               std::to_string(pinnedAfter ? 1 : 0) + " label_before=" +
               (labelBefore.empty() ? "-" : labelBefore) + " label_after=" +
               (labelAfter.empty() ? "-" : labelAfter),
           pinned && !pinnedAfter && labelBefore == "1●" &&
               labelAfter.size() >= 2 && labelAfter.ends_with("´"));
}

/// 场景二：撤销一个串不动别的串的置顶。
void runOtherKeys(huixin::PinyinCore &core) {
    auto clock = std::make_shared<VirtualClock>();
    auto session = makeSession(core, clock);
    if (!session->available()) {
        return;
    }
    session->type("yg");
    if (session->candidates().empty()) {
        return;
    }
    const std::string target = session->candidates()[0].text;
    session->clear();
    if (!retypeTo(*session, clock, "yg", target)) {
        report("unlearn: other_keys=yg word=" + target +
                   " rank_before=-1 rank_after=-1",
               false);
        return;
    }
    clock->advance(200);
    session->type("yg");
    const long before = rankOf(*session, target);
    // 撤另一个串：zg 的目标词，与 yg 无关。
    session->unlearn("zg", "中国");
    const long after = rankOf(*session, target);
    const bool stillPinned =
        !session->ranker().retopTarget("yg").empty() && after == 0;
    report("unlearn: other_keys=yg word=" + target + " rank_before=" +
               std::to_string(before) + " rank_after=" +
               std::to_string(after),
           before == 0 && after == 0 && stillPinned);
}

/// 场景三：全局权重清零；没有权重时不写权重，改记抑制，抑制按半衰期衰减。
void runGlobal(const std::filesystem::path &root) {
    auto systemNow = std::chrono::system_clock::time_point{};
    huixin::LearnConfig config;
    config.enabled = true;
    config.dir = (root / "global").string();
    huixin::GlobalLearner learner(
        config, [&systemNow] { return systemNow; });
    if (!learner.enabled()) {
        report("unlearn: global keys=zg word=中国 had_weight=0 suppressed=0",
               false);
        return;
    }
    const auto fmt = [](double value, int digits) {
        char buffer[32] = {};
        std::snprintf(buffer, sizeof(buffer), "%.*f", digits, value);
        return std::string(buffer);
    };
    // 攒够跨会话选择：全局层与应用层都有正向权重。
    for (std::uint64_t session = 1; session <= 6; ++session) {
        huixin::WeakSelection selection;
        selection.pattern = "zg";
        selection.target = "中国";
        selection.session = session;
        selection.app = "editor";
        learner.noteSelection(selection);
    }
    const auto beforeGlobal = learner.find("zg", "中国");
    const auto beforeApp = learner.findApp("editor", "zg", "中国");
    const bool hadWeight = beforeGlobal.has_value();
    const bool hadApp = beforeApp.has_value();
    const int levelBefore = learner.promotionLevel("zg", "中国");
    const int levelAppBefore = learner.promotionLevelApp("editor", "zg", "中国");
    // 连续三次 Delete：应用层首击最重，之后 /2、/3；全局层固定微调。
    std::vector<huixin::UnlearnResult> results;
    for (int hit = 0; hit < 3; ++hit) {
        results.push_back(learner.unlearn("zg", "中国", "editor"));
    }
    const auto afterGlobal = learner.find("zg", "中国");
    const auto afterApp = learner.findApp("editor", "zg", "中国");
    const double suppression = learner.suppression("zg", "中国");
    const int levelAfter = learner.promotionLevel("zg", "中国");
    report("unlearn: global keys=zg word=中国 had_weight=" +
               std::to_string(hadWeight ? 1 : 0) + " suppressed=" +
               std::to_string(results.front().suppressed ? 1 : 0) +
               " weight_after=" + (afterGlobal ? "1" : "0") +
               " suppress=" + fmt(suppression, 4) +
               " level_before=" + std::to_string(levelBefore) +
               " level_after=" + std::to_string(levelAfter),
           hadWeight && results.front().hadWeight &&
               results.front().hadApp && results.front().hadGlobal &&
               results.front().appApplied && results.front().globalApplied &&
               afterGlobal.has_value() && afterGlobal->w > 0.0 &&
               afterGlobal->w < beforeGlobal->w && afterApp.has_value() &&
               afterApp->w > 0.0 && afterApp->w < beforeApp->w &&
               results.front().suppressed && suppression > 0.0 &&
               levelBefore > 0 && levelAppBefore > 0);
    for (std::size_t i = 0; i < results.size(); ++i) {
        const auto &row = results[i];
        const bool ok =
            row.hadApp == (hadApp && beforeApp->w > 0.0) &&
            row.hadGlobal == (hadWeight && beforeGlobal->w > 0.0) &&
            row.appHit == i + 1 && row.appAfter > 0.0 &&
            row.globalAfter > 0.0 &&
            row.appDelta > row.globalDelta &&
            row.appDelta > 0.0 && row.globalDelta > 0.0;
        report("unlearn: delete hit=" + std::to_string(i + 1) +
                   " app_before=" + fmt(row.appBefore, 6) +
                   " app_after=" + fmt(row.appAfter, 6) +
                   " app_delta=" + fmt(row.appDelta, 6) +
                   " global_before=" + fmt(row.globalBefore, 6) +
                   " global_after=" + fmt(row.globalAfter, 6) +
                   " global_delta=" + fmt(row.globalDelta, 6),
               ok);
    }
    const double appD1 = results[0].appDelta;
    const double appD2 = results[1].appDelta;
    const double appD3 = results[2].appDelta;
    const double gD1 = results[0].globalDelta;
    const double gD2 = results[1].globalDelta;
    const double gD3 = results[2].globalDelta;
    const bool layered =
        appD1 > appD2 && appD2 > appD3 &&
        std::abs(appD1 - config.stepDelApp) < 1e-6 &&
        std::abs(appD2 - config.stepDelApp / 2.0) < 1e-6 &&
        std::abs(appD3 - config.stepDelApp / 3.0) < 1e-6 &&
        std::abs(gD1 - config.delGlobal) < 1e-6 &&
        std::abs(gD2 - config.delGlobal) < 1e-6 &&
        std::abs(gD3 - config.delGlobal) < 1e-6 &&
        config.stepDelApp >= config.delGlobal * 10.0;
    report("unlearn: layered app_d1=" + fmt(appD1, 6) +
               " app_d2=" + fmt(appD2, 6) +
               " app_d3=" + fmt(appD3, 6) +
               " global_d1=" + fmt(gD1, 6) +
               " global_d2=" + fmt(gD2, 6) +
               " global_d3=" + fmt(gD3, 6) +
               " ratio=" + fmt(config.stepDelApp / config.delGlobal, 1),
           layered);

    // 抑制不是永久拉黑：30 天后按半衰期减半。
    systemNow += std::chrono::hours(24 * 30);
    const double decayed = learner.suppression("zg", "中国");
    report("unlearn: suppress before=" + std::to_string(suppression) +
               " after_decay=" + std::to_string(decayed),
           suppression > 0.0 && decayed > 0.0 && decayed < suppression &&
               std::abs(decayed - suppression / 2.0) < 0.01);

    // 没有权重的词（本来就靠词库排第一）直接走抑制分支。
    const auto fresh = learner.unlearn("zg", "这个");
    report("unlearn: global keys=zg word=这个 had_weight=0 suppressed=" +
               std::to_string(fresh.suppressed ? 1 : 0) + " suppress=" +
               std::to_string(learner.suppression("zg", "这个")),
           !fresh.hadWeight && fresh.suppressed &&
               learner.suppression("zg", "这个") > 0.0 &&
               !learner.find("zg", "这个").has_value());
}

/// 场景三：1 秒冷却。0.5 秒内第二次 Delete 不生效，过了冷却才放行。
void runCooldown(huixin::PinyinCore &core) {
    auto clock = std::make_shared<VirtualClock>();
    auto session = makeSession(core, clock);
    if (!session->available()) {
        return;
    }
    if (!session->type("zg") || session->candidates().size() < 2) {
        report("unlearn: cooldown blocked=0 ok=0", false);
        return;
    }
    session->unlearn(session->keys(), session->candidates()[0].text);
    const int usedAfterFirst = session->unlearnUsed();

    // 0.5 秒后再按 Delete：冷却挡下，候选序与标记都不动。
    clock->advance(500);
    const std::string second = session->candidates()[1].text;
    const long before = rankOf(*session, second);
    session->unlearn(session->keys(), second);
    const long after = rankOf(*session, second);
    const bool blocked = session->unlearnUsed() == usedAfterFirst &&
                         !session->suppressed("zg", second) && before == after;

    // 再等 0.6 秒（距上次有效撤销 1.1 秒），同一目标这次能撤。
    clock->advance(600);
    session->unlearn(session->keys(), second);
    const bool passed = session->unlearnUsed() == usedAfterFirst + 1 &&
                        session->suppressed("zg", second);
    const bool ok = usedAfterFirst == 1 && blocked && passed;
    report("unlearn: cooldown blocked=" + std::to_string(blocked ? 1 : 0),
           ok);
}

/// 场景四：单次输入最多撤 3 个，第 4 次无动作。
void runCap(huixin::PinyinCore &core) {
    auto clock = std::make_shared<VirtualClock>();
    auto session = makeSession(core, clock);
    if (!session->available() || !session->type("zg") ||
        session->candidates().size() < 4) {
        report("unlearn: cap blocked=0 used=0 ok=0", false);
        return;
    }
    // 先把下手的 4 条文本取下来：撤销会重排，之后按文本找不回去。
    std::vector<std::string> texts;
    for (std::size_t i = 0; i < 4; ++i) {
        texts.push_back(session->candidates()[i].text);
    }
    for (std::size_t i = 0; i < 3; ++i) {
        if (i > 0) {
            clock->advance(1100);
        }
        session->unlearn(session->keys(), texts[i]);
    }
    clock->advance(1100);
    session->unlearn(session->keys(), texts[3]);
    const bool blocked = session->unlearnUsed() == 3 &&
                         !session->suppressed("zg", texts[3]);
    const bool ok = blocked && session->suppressed("zg", texts[0]) &&
                    session->suppressed("zg", texts[1]) &&
                    session->suppressed("zg", texts[2]);
    report("unlearn: cap blocked=" + std::to_string(blocked ? 1 : 0) +
               " used=" + std::to_string(session->unlearnUsed()),
           ok);
}

/// 场景五：整段上屏后撤销额度复位，下一串可以再撤 3 个。
void runResetAfterCommit(huixin::PinyinCore &core) {
    auto clock = std::make_shared<VirtualClock>();
    auto session = makeSession(core, clock);
    if (!session->available() || !session->type("zg") ||
        session->candidates().empty()) {
        report("unlearn: reset after_commit count=-1 ok=0", false);
        return;
    }
    session->unlearn(session->keys(), session->candidates()[0].text);
    const int usedBeforeCommit = session->unlearnUsed();
    // 上屏一次：组句结束，额度清零。
    std::string text;
    const bool committed = session->select(0, text) && !text.empty();
    session->clear();
    const int afterCommit = session->unlearnUsed();

    // 重新起串，冷却与额度都从零算：连撤 3 个都能过。
    bool usable = session->type("zg") && session->candidates().size() >= 3;
    for (std::size_t i = 0; usable && i < 3; ++i) {
        if (i > 0) {
            clock->advance(1100);
        }
        usable = !session->candidates().empty();
        if (usable) {
            session->unlearn(session->keys(), session->candidates()[0].text);
        }
    }
    const int used = session->unlearnUsed();
    const bool ok = usedBeforeCommit == 1 && committed && afterCommit == 0 &&
                    usable && used == 3;
    report("unlearn: reset after_commit count=" +
               std::to_string(afterCommit),
           ok);
}

bool press(probe::ProbeEngine &engine,
           probe::ProbeInputContext &inputContext, huixin::KeySym sym) {
    return engine.keyEvent(inputContext, sym);
}

void typeWord(probe::ProbeEngine &engine,
              probe::ProbeInputContext &inputContext,
              const std::string &letters) {
    for (const char letter : letters) {
        press(engine, inputContext, static_cast<huixin::KeySym>(letter));
    }
}

/// 候选条里找文本，返回页内下标；找不到返回 -1。
long listRank(probe::ProbeInputContext &inputContext,
              const std::string &text) {
    for (int i = 0; i < inputContext.panel.size(); ++i) {
        if (inputContext.panel.textAt(i) == text) {
            return i;
        }
    }
    return -1;
}

std::string listLabel(probe::ProbeInputContext &inputContext, int index) {
    return inputContext.panel.labelAt(index);
}

/// 删掉客户端 surroundingText 里光标前的一个 UTF-8 字符，模拟应用收到退格。
void erasePrevChar(probe::ProbeInputContext &inputContext) {
    if (!inputContext.surroundingText) {
        return;
    }
    std::string &text = inputContext.surrounding;
    std::size_t cursor = std::min(inputContext.surroundingCursor, text.size());
    if (cursor == 0) {
        return;
    }
    std::size_t start = cursor - 1;
    while (start > 0 &&
           (static_cast<unsigned char>(text[start]) & 0xC0) == 0x80) {
        --start;
    }
    text.erase(start, cursor - start);
    inputContext.surroundingCursor = start;
}

void eraseLastChar(probe::ProbeInputContext &inputContext) {
    if (!inputContext.surroundingText || inputContext.surrounding.empty()) {
        return;
    }
    inputContext.surroundingCursor = inputContext.surrounding.size();
    erasePrevChar(inputContext);
}

/// 在候选面板里按文本选词；找不到返回 false。
bool selectText(probe::ProbeEngine &engine,
                probe::ProbeInputContext &inputContext,
                const std::string &text) {
    for (int i = 0; i < inputContext.panel.size() && i < 9; ++i) {
        if (inputContext.panel.textAt(i) == text) {
            return press(engine, inputContext,
                         static_cast<huixin::KeySym>('1' + i));
        }
    }
    return false;
}

/// 打一个词并选第一条上屏，顺便验证上屏文本。
bool commitFirst(probe::ProbeEngine &engine,
                 probe::ProbeInputContext &inputContext,
                 const std::string &keys, const std::string &expected) {
    typeWord(engine, inputContext, keys);
    if (inputContext.panel.empty() ||
        inputContext.panel.textAt(0) != expected) {
        return false;
    }
    press(engine, inputContext, static_cast<huixin::KeySym>('1'));
    return true;
}

/// 光标回移删掉 `大不明白`，再打 dabumb 选 `打不明白`。
/// 返回是否已生成并应用回溯纠正。
bool runBacktrackSequence(probe::ProbeEngine &engine,
                          probe::ProbeInputContext &inputContext,
                          bool seedOldWeight) {
    inputContext.setSurroundingText("");
    auto *learner = engine.learner();
    if (learner == nullptr) {
        return false;
    }
    if (seedOldWeight) {
        // 让旧词先有正向权重，验证退格会把旧词学习按 Delete 降权。
        learner->noteCorrection("dabumb", "大不明白", "", "probe");
    }
    if (!commitFirst(engine, inputContext, "dazi", "打字") ||
        !commitFirst(engine, inputContext, "dou", "都") ||
        !commitFirst(engine, inputContext, "dabumb", "大不明白")) {
        return false;
    }
    if (inputContext.surrounding != "打字都大不明白") {
        return false;
    }
    // 鼠标 / 左右键移到「大」后面（词内部，第 4 个字符之后）。
    inputContext.surroundingCursor = 12;
    // 退格删「大」：光标在刚上屏的词内部，命中 surrounding+光标路径。
    press(engine, inputContext, probe::kKeyBackSpace);
    erasePrevChar(inputContext);
    // 光标挪到词尾，继续退格删掉「不明白」。
    inputContext.surroundingCursor = inputContext.surrounding.size();
    for (int i = 0; i < 3; ++i) {
        press(engine, inputContext, probe::kKeyBackSpace);
        eraseLastChar(inputContext);
    }
    if (inputContext.surrounding != "打字都") {
        return false;
    }
    // 1 秒连续操作期内重打 dabumb，改选正确词「打不明白」。
    typeWord(engine, inputContext, "dabumb");
    return selectText(engine, inputContext, "打不明白");
}

/// 场景四：探针引擎的一条按键链。
void runEngine(probe::ProbeEngine &engine,
               probe::ProbeInputContext &inputContext) {
    // 没有候选：Delete 不吞键，照旧交给应用。
    const bool emptyFiltered = press(engine, inputContext, probe::kKeyDelete);
    report("unlearn: no_candidate delete_passthrough=" +
               std::to_string(emptyFiltered ? 0 : 1),
           !emptyFiltered && inputContext.take().empty());

    // 有候选：取首条当目标，词库随 libime 数据版本不同，不写死词。
    typeWord(engine, inputContext, "zg");
    if (inputContext.panel.empty()) {
        return;
    }
    const std::string target = inputContext.panel.textAt(0);
    const long before = listRank(inputContext, target);
    const bool deleteFiltered =
        press(engine, inputContext, probe::kKeyDelete);
    const std::string committed = inputContext.take();
    const long after = listRank(inputContext, target);
    const std::string labelAfter =
        after >= 0 ? listLabel(inputContext, static_cast<int>(after))
                   : std::string();
    // 本条仍在候选里，标记换成 ´；缓冲不清，用户接着打别的串。
    report("unlearn: engine keys=zg word=" + target + " badge=" +
               (labelAfter.empty() ? "-" : labelAfter) + " rank_after=" +
               std::to_string(after),
           before == 0 && deleteFiltered && committed.empty() && after > 0 &&
               labelAfter.size() >= 2 && labelAfter.ends_with("´"));

    // 重打同一个串：B321 删除短时记忆命中，目标回到首条并带 ●；
    // 撤销时的 ´ 标记本次被顶格加成压过。
    press(engine, inputContext, probe::kKeyEscape);
    typeWord(engine, inputContext, "zg");
    const long retyped = listRank(inputContext, target);
    const std::string retypedLabel =
        retyped >= 0 ? listLabel(inputContext, static_cast<int>(retyped))
                     : std::string();
    report("unlearn: engine keys=zg word=" + target + " before_rank=" +
               std::to_string(before) + " after_retype_rank=" +
               std::to_string(retyped),
           before == 0 && retyped == 0 && retypedLabel == "1●");
}

void runBacktrackMain(probe::ProbeEngine &engine,
                      probe::ProbeInputContext &inputContext) {
    auto *learner = engine.learner();
    if (learner == nullptr) {
        report("b324: main old_weight_delta=0 new_ctx=0 new_app=0 "
               "new_global=0 jianpin_added=0 ok=0",
               false);
        return;
    }
    // 先给旧词种一份正向权重：退格后应看到它被 Delete 降权。
    learner->noteCorrection("dabumb", "大不明白", "", "probe");
    const auto beforeOld = learner->find("dabumb", "大不明白");
    const auto beforeOldApp =
        learner->findApp("probe", "dabumb", "大不明白");
    const double oldGlobalBefore = beforeOld ? beforeOld->w : 0.0;
    const double oldAppBefore = beforeOldApp ? beforeOldApp->w : 0.0;
    if (!runBacktrackSequence(engine, inputContext, false)) {
        report("b324: main sequence_failed=1 ok=0", false);
        return;
    }
    const auto record = inputContext.state.backtrack.lastCorrection;
    const bool hasRecord = inputContext.state.backtrack.hasLastCorrection &&
                           record.oldText == "大不明白" &&
                           record.newText == "打不明白" &&
                           record.keys == "dabumb" &&
                           record.jianpin == "dbmb" &&
                           record.app == "probe";
    const auto afterOld = learner->find("dabumb", "大不明白");
    const auto afterOldApp =
        learner->findApp("probe", "dabumb", "大不明白");
    const double oldGlobalAfter = afterOld ? afterOld->w : 0.0;
    const double oldAppAfter = afterOldApp ? afterOldApp->w : 0.0;
    const double oldGlobalDelta = oldGlobalAfter - oldGlobalBefore;
    const double oldAppDelta = oldAppAfter - oldAppBefore;
    auto *session = inputContext.state.session();
    const std::string contextRetop = session->ranker().retopTarget("dabumb");
    const std::string jianpinRetop = session->ranker().retopTarget("dbmb");
    const std::size_t newContext = session->ranker().evidenceCount();
    const auto newGlobal = learner->find("dabumb", "打不明白");
    const auto newApp =
        learner->findApp("probe", "dabumb", "打不明白");
    const auto newJianpin = learner->find("dbmb", "打不明白");
    const double newGlobalWeight = newGlobal ? newGlobal->w : 0.0;
    const double newAppWeight = newApp ? newApp->w : 0.0;
    const int jianpinAdded = newJianpin ? 1 : 0;

    const bool mainOk =
        hasRecord && oldGlobalDelta <= 0.0 && oldAppDelta <= 0.0 &&
        newContext > 0 && contextRetop == "打不明白" &&
        jianpinRetop == "打不明白" && newAppWeight > 0.0 &&
        newGlobalWeight > 0.0 && jianpinAdded == 1 &&
        newGlobal && newGlobal->source == "retype";
    report("b324: main old_text=" + record.oldText + " new_text=" +
               record.newText + " keys=" + record.keys + " jianpin=" +
               record.jianpin + " old_weight_delta=" +
               std::to_string(oldGlobalDelta) + " old_app_delta=" +
               std::to_string(oldAppDelta) + " new_ctx=" +
               std::to_string(newContext) + " new_app=" +
               std::to_string(newAppWeight) + " new_global=" +
               std::to_string(newGlobalWeight) + " jianpin_added=" +
               std::to_string(jianpinAdded),
           mainOk);

    // 下次再打 dabumb：第一条必须是新词，带 1●。
    typeWord(engine, inputContext, "dabumb");
    const std::string firstText = inputContext.panel.textAt(0);
    const std::string firstLabel = inputContext.panel.labelAt(0);
    report("b324: next_first keys=dabumb first=" + firstText +
               " label=" + firstLabel,
           firstText == "打不明白" && firstLabel == "1●");
    press(engine, inputContext, probe::kKeyEscape);
}

void runBacktrackVeto(probe::ProbeEngine &engine,
                      probe::ProbeInputContext &inputContext) {
    auto *learner = engine.learner();
    if (learner == nullptr) {
        report("b324: veto new_ctx_before=0 new_ctx_after=0 ok=0", false);
        return;
    }
    // 全新输入框的上下文证据起点为 0。
    const std::size_t originalContext = 0;
    if (!runBacktrackSequence(engine, inputContext, false)) {
        report("b324: veto sequence_failed=1 ok=0", false);
        return;
    }
    auto *session = inputContext.state.session();
    const std::size_t contextBefore = session->ranker().evidenceCount();
    const bool hadGlobal = learner->find("dabumb", "打不明白").has_value();
    const bool hadApp =
        learner->findApp("probe", "dabumb", "打不明白").has_value();
    const bool hadJianpin = learner->find("dbmb", "打不明白").has_value();
    // 立刻再退格新词：1 秒一票否决，纠正学习整段作废。
    press(engine, inputContext, probe::kKeyBackSpace);
    eraseLastChar(inputContext);
    const std::size_t contextAfter = session->ranker().evidenceCount();
    const bool retopGone =
        session->ranker().retopTarget("dabumb").empty() &&
        session->ranker().retopTarget("dbmb").empty();
    const bool globalGone =
        !learner->find("dabumb", "打不明白").has_value() &&
        !learner->findApp("probe", "dabumb", "打不明白").has_value() &&
        !learner->find("dbmb", "打不明白").has_value();
    const bool ok = originalContext == 0 && contextBefore > 0 &&
                    contextAfter == originalContext && retopGone &&
                    hadGlobal && hadApp && hadJianpin && globalGone;
    report("b324: veto new_ctx_before=" +
               std::to_string(contextBefore) + " new_ctx_after=" +
               std::to_string(contextAfter) + " original_ctx=" +
               std::to_string(originalContext) + " retop_gone=" +
               std::to_string(retopGone ? 1 : 0) + " global_gone=" +
               std::to_string(globalGone ? 1 : 0),
           ok);
}

void runBacktrackFallback(probe::ProbeEngine &engine,
                          probe::ProbeInputContext &inputContext) {
    auto *learner = engine.learner();
    if (learner == nullptr) {
        report("b324: fallback old_text=- new_text=- new_global=0 ok=0",
               false);
        return;
    }
    // 客户端不给 surroundingText：退格删已上屏字符直接走通用回退路径。
    if (!commitFirst(engine, inputContext, "dazi", "打字") ||
        !commitFirst(engine, inputContext, "dou", "都") ||
        !commitFirst(engine, inputContext, "dabumb", "大不明白")) {
        report("b324: fallback sequence_failed=1 ok=0", false);
        return;
    }
    press(engine, inputContext, probe::kKeyBackSpace);
    typeWord(engine, inputContext, "dabumb");
    if (!selectText(engine, inputContext, "打不明白")) {
        report("b324: fallback select_failed=1 ok=0", false);
        return;
    }
    const auto record = inputContext.state.backtrack.lastCorrection;
    const bool hasRecord = inputContext.state.backtrack.hasLastCorrection &&
                           record.oldText == "大不明白" &&
                           record.newText == "打不明白" &&
                           record.keys == "dabumb" &&
                           record.jianpin == "dbmb";
    const auto newGlobal = learner->find("dabumb", "打不明白");
    const auto newApp =
        learner->findApp("probe", "dabumb", "打不明白");
    const auto newJianpin = learner->find("dbmb", "打不明白");
    const double newGlobalWeight = newGlobal ? newGlobal->w : 0.0;
    const std::size_t newContext =
        inputContext.state.session()->ranker().evidenceCount();
    const bool ok = hasRecord && newGlobalWeight > 0.0 && newApp &&
                    newJianpin && newContext > 0;
    report("b324: fallback old_text=" + record.oldText + " new_text=" +
               record.newText + " keys=" + record.keys + " new_ctx=" +
               std::to_string(newContext) + " new_global=" +
               std::to_string(newGlobalWeight) + " jianpin_added=" +
               std::to_string(newJianpin ? 1 : 0),
           ok);
}

} // namespace

int main() {
    // 命令行输出要能直接比对，日志只留告警。
    huixin::platform::setLogLevel(huixin::platform::LogLevel::Error);

    // 夹具落在 build/ 下，不读也不写用户数据目录。
    const std::filesystem::path root("build/unlearn-probe-fixture");
    std::error_code ec;
    std::filesystem::remove_all(root, ec);
    std::filesystem::create_directories(root / "learning", ec);
    if (ec) {
        std::fprintf(stderr, "夹具目录写不进去: %s\n", root.c_str());
        return 3;
    }
    huixin::PinyinCore core(root.string());
    if (!core.available()) {
        std::fprintf(stderr, "词库或语言模型不可用\n");
        return 3;
    }
    core.setupCorrection();

    runSessionPin(core);
    runOtherKeys(core);
    runCooldown(core);
    runCap(core);
    runResetAfterCommit(core);
    runGlobal(root);

    // Engine 段：所有 XDG 目录指向临时目录，学习打开。
    const std::filesystem::path work =
        std::filesystem::temp_directory_path() / "huixin-unlearn-probe";
    std::filesystem::remove_all(work);
    const std::filesystem::path configHome = work / "config";
    const std::filesystem::path dataHome = work / "data";
    const std::filesystem::path cacheHome = work / "cache";
    std::filesystem::create_directories(configHome);
    std::filesystem::create_directories(dataHome);
    std::filesystem::create_directories(cacheHome);
    ::setenv("XDG_CONFIG_HOME", configHome.c_str(), 1);
    ::setenv("XDG_DATA_HOME", dataHome.c_str(), 1);
    ::setenv("XDG_CACHE_HOME", cacheHome.c_str(), 1);
    ::setenv("HUIXIN_LEARN", "1", 1);

    {
        probe::ProbeEngine engine;
        // 一页 9 条：撤销后「中国」仍在当前页里，能直接核对标记与名次。
        probe::RawConfig raw;
        raw["PageSize"] = "9";
        engine.setConfig(raw);
        probe::ProbeInputContext inputContext;
        runEngine(engine, inputContext);
    }

    // B324 光标回溯纠正：主流程与一票否决各用一份独立数据目录。
    const std::filesystem::path backtrackWork =
        std::filesystem::temp_directory_path() / "huixin-backtrack-probe";
    std::filesystem::remove_all(backtrackWork);
    for (const char *name : {"main", "veto", "fallback"}) {
        const std::filesystem::path base = backtrackWork / name;
        const std::filesystem::path configDir = base / "config";
        const std::filesystem::path dataDir = base / "data";
        const std::filesystem::path cacheDir = base / "cache";
        std::filesystem::create_directories(configDir);
        std::filesystem::create_directories(dataDir);
        std::filesystem::create_directories(cacheDir);
        ::setenv("XDG_CONFIG_HOME", configDir.c_str(), 1);
        ::setenv("XDG_DATA_HOME", dataDir.c_str(), 1);
        ::setenv("XDG_CACHE_HOME", cacheDir.c_str(), 1);
        probe::ProbeEngine engine;
        probe::RawConfig raw;
        raw["PageSize"] = "9";
        engine.setConfig(raw);
        probe::ProbeInputContext inputContext;
        if (std::string_view(name) == "main") {
            runBacktrackMain(engine, inputContext);
        } else if (std::string_view(name) == "veto") {
            runBacktrackVeto(engine, inputContext);
        } else {
            runBacktrackFallback(engine, inputContext);
        }
    }
    std::filesystem::remove_all(backtrackWork);

    std::filesystem::remove_all(work);
    std::filesystem::remove_all(root, ec);
    std::printf("total=%d pass=%d fail=%d\n", gTotal, gTotal - gFailures,
                gFailures);
    return gFailures == 0 ? 0 : 1;
}
