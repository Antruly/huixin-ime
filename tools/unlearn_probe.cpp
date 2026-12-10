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
//   unlearn: no_candidate delete_passthrough=<0|1> ok=<0|1>
// 末行 total=<n> pass=<n> fail=<n>。
// 退出码：0 全过，1 有失败，3 词库或语言模型不可用。

#include "../src/global_learner.h"
#include "../src/huixin.h"
#include "../src/pinyin_core.h"
#include "../src/session_rank.h"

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
    // 攒够跨会话选择：得到正向权重，提位等级到 2。
    for (std::uint64_t session = 1; session <= 6; ++session) {
        huixin::WeakSelection selection;
        selection.pattern = "zg";
        selection.target = "中国";
        selection.session = session;
        learner.noteSelection(selection);
    }
    const auto beforeRecord = learner.find("zg", "中国");
    const bool hadWeight = beforeRecord.has_value();
    const int levelBefore = learner.promotionLevel("zg", "中国");
    const auto result = learner.unlearn("zg", "中国");
    const auto afterRecord = learner.find("zg", "中国");
    const double suppression = learner.suppression("zg", "中国");
    const int levelAfter = learner.promotionLevel("zg", "中国");
    report("unlearn: global keys=zg word=中国 had_weight=" +
               std::to_string(hadWeight ? 1 : 0) + " suppressed=" +
               std::to_string(result.suppressed ? 1 : 0) +
               " weight_after=" + (afterRecord ? "1" : "0") +
               " suppress=" + std::to_string(suppression) +
               " level_before=" + std::to_string(levelBefore) +
               " level_after=" + std::to_string(levelAfter),
           hadWeight && result.hadWeight && !afterRecord &&
               result.suppressed && suppression > 0.0 && levelBefore > 0 &&
               levelAfter == 0);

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
