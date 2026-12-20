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
#include "fcitx5/huixin.h"
#include "core/pinyin_core.h"
#include "core/session_rank.h"

#include <fcitx-utils/key.h>
#include <fcitx-utils/keysym.h>
#include <fcitx-utils/log.h>
#include <fcitx/candidatelist.h>
#include <fcitx/inputcontext.h>
#include <fcitx/inputcontextmanager.h>
#include <fcitx/inputmethodentry.h>
#include <fcitx/inputpanel.h>
#include <fcitx/instance.h>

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
    const long before = rankOf(*session, "中国");
    session->clear();
    if (!retypeTo(*session, clock, "zg", "中国")) {
        report("unlearn: keys=zg word=中国 before_rank=" +
                   std::to_string(before) + " after_rank=-1",
               false);
        return;
    }
    clock->advance(200);
    session->type("zg");
    const long pinnedBefore = rankOf(*session, "中国");
    const bool pinned =
        !session->ranker().retopTarget("zg").empty() && pinnedBefore == 0;
    const std::string labelBefore =
        pinned ? huixin::candidateLabel(0, badgeOf(*session, "中国"))
               : std::string();

    // 按 Delete：撤的是当前光标所在候选，这里就是第一条「中国」。
    session->unlearn(session->keys(), "中国");
    const long after = rankOf(*session, "中国");
    const bool pinnedAfter =
        !session->ranker().retopTarget("zg").empty() && after == 0;
    const std::string labelAfter =
        after >= 0
            ? huixin::candidateLabel(static_cast<std::size_t>(after),
                                     badgeOf(*session, "中国"))
            : std::string();

    // 撤销后本条仍在候选里，排在后面，标记变成 ´；重打同一个串才回原位。
    const bool lineOk = before == 0 && after > 0 && after != -1;
    report("unlearn: keys=zg word=中国 before_rank=" +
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
    if (!retypeTo(*session, clock, "yg", "因果")) {
        report("unlearn: other_keys=yg word=因果 rank_before=-1 rank_after=-1",
               false);
        return;
    }
    clock->advance(200);
    session->type("yg");
    const long before = rankOf(*session, "因果");
    // 撤另一个串：zg → 中国，与 yg 无关。
    session->unlearn("zg", "中国");
    const long after = rankOf(*session, "因果");
    const bool stillPinned =
        !session->ranker().retopTarget("yg").empty() && after == 0;
    report("unlearn: other_keys=yg word=因果 rank_before=" +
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

/// 探针自己的输入框，只记上屏文本。
class FakeInputContext final : public fcitx::InputContext {
public:
    explicit FakeInputContext(fcitx::InputContextManager &manager)
        : fcitx::InputContext(manager, "huixin-unlearn-probe") {
        created();
    }
    ~FakeInputContext() override { destroy(); }

    const char *frontend() const override { return "probe"; }
    void commitStringImpl(const std::string &text) override {
        committed += text;
    }
    void deleteSurroundingTextImpl(int, unsigned int) override {}
    void forwardKeyImpl(const fcitx::ForwardKeyEvent &) override {}
    void updatePreeditImpl() override {}

    std::string take() {
        std::string out = std::move(committed);
        committed.clear();
        return out;
    }

private:
    std::string committed;
};

bool press(huixin::Engine &engine, const fcitx::InputMethodEntry &entry,
           fcitx::InputContext &inputContext, FcitxKeySym sym) {
    fcitx::KeyEvent event(&inputContext, fcitx::Key(sym));
    engine.keyEvent(entry, event);
    return event.filtered();
}

void typeWord(huixin::Engine &engine, const fcitx::InputMethodEntry &entry,
              fcitx::InputContext &inputContext, const std::string &letters) {
    for (const char letter : letters) {
        press(engine, entry, inputContext, static_cast<FcitxKeySym>(letter));
    }
}

/// 候选条里找文本，返回页内下标；找不到返回 -1。
long listRank(fcitx::InputContext &inputContext, const std::string &text) {
    const auto list = inputContext.inputPanel().candidateList();
    if (!list) {
        return -1;
    }
    for (int i = 0; i < list->size(); ++i) {
        if (list->candidate(i).text().toString() == text) {
            return i;
        }
    }
    return -1;
}

std::string listLabel(fcitx::InputContext &inputContext, int index) {
    const auto list = inputContext.inputPanel().candidateList();
    if (!list || index < 0 || index >= list->size()) {
        return {};
    }
    const auto &candidate = list->candidate(index);
    return candidate.hasCustomLabel() ? candidate.customLabel().toString()
                                      : std::string();
}

/// 场景四：真实 Engine 的一条按键链。
void runEngine(huixin::Engine &engine, const fcitx::InputMethodEntry &entry,
               FakeInputContext &inputContext) {
    // 没有候选：Delete 不吞键，照旧交给应用。
    const bool emptyFiltered = press(engine, entry, inputContext,
                                     FcitxKey_Delete);
    report("unlearn: no_candidate delete_passthrough=" +
               std::to_string(emptyFiltered ? 0 : 1),
           !emptyFiltered && inputContext.take().empty());

    // 有候选：zg 第一条是「中国」。
    typeWord(engine, entry, inputContext, "zg");
    const long before = listRank(inputContext, "中国");
    const bool deleteFiltered =
        press(engine, entry, inputContext, FcitxKey_Delete);
    const std::string committed = inputContext.take();
    const long after = listRank(inputContext, "中国");
    const std::string labelAfter =
        after >= 0 ? listLabel(inputContext, static_cast<int>(after))
                   : std::string();
    // 本条仍在候选里，标记换成 ´；缓冲不清，用户接着打别的串。
    report("unlearn: engine keys=zg word=中国 badge=" +
               (labelAfter.empty() ? "-" : labelAfter) + " rank_after=" +
               std::to_string(after),
           before == 0 && deleteFiltered && committed.empty() && after > 0 &&
               labelAfter.size() >= 2 && labelAfter.ends_with("´"));

    // 重打同一个串：「中国」不再占第一。
    press(engine, entry, inputContext, FcitxKey_Escape);
    typeWord(engine, entry, inputContext, "zg");
    const long retyped = listRank(inputContext, "中国");
    report("unlearn: engine keys=zg word=中国 before_rank=" +
               std::to_string(before) + " after_retype_rank=" +
               std::to_string(retyped),
           before == 0 && retyped > 0);
}

} // namespace

int main() {
    // 命令行输出要能直接比对，日志只留告警。
    fcitx::Log::setLogRule("default=3");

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

    char arg0[] = "huixin-unlearn-probe";
    char *argv[] = {arg0, nullptr};
    fcitx::Instance instance(1, argv);
    const fcitx::InputMethodEntry entry("huixin", "会心", "zh_CN", "huixin");
    {
        huixin::Engine engine(&instance);
        // 一页 9 条：撤销后「中国」仍在当前页里，能直接核对标记与名次。
        fcitx::RawConfig raw;
        raw["PageSize"] = "9";
        engine.setConfig(raw);
        FakeInputContext inputContext(instance.inputContextManager());
        runEngine(engine, entry, inputContext);
    }

    std::filesystem::remove_all(work);
    std::filesystem::remove_all(root, ec);
    std::printf("total=%d pass=%d fail=%d\n", gTotal, gTotal - gFailures,
                gFailures);
    return gFailures == 0 ? 0 : 1;
}
