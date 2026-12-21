// huixin-deleted-memory-probe：B321 删除 / 退格短时记忆的离线断言。
// 自建虚拟时钟与临时数据根（build/ 下），不读也不写用户数据。
// 覆盖：Delete 路径、退格路径、不同键、TTL 过期、简拼命中、一次性消费、
// 多条按时间近者优先、表上限 / 过期清理、密码框关闭、冷却不记第二条，
// 以及 ProbeEngine 的 Delete / 退格按键链。
// 输出固定前缀，便于 grep：
//   deleted: case=<name> ... deleted_boost=<ctx|none> ok=<0|1>
// 末行 total=<n> pass=<n> fail=<n>。
// 退出码：0 全过，1 有失败，3 词库或语言模型不可用。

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

/// 探针标记：命中短时记忆时打印 ctx，否则 none。
std::string boostMarker(const huixin::PinyinSession &session) {
    for (const auto &row : session.rankScores()) {
        if (row.deleted) {
            return "ctx";
        }
    }
    return "none";
}

std::unique_ptr<huixin::PinyinSession>
makeSession(huixin::PinyinCore &core,
            const std::shared_ptr<VirtualClock> &clock) {
    auto session = std::make_unique<huixin::PinyinSession>(
        core.ime(), &core.corrector(), clockOf(clock));
    session->setLearningEnabled(true);
    session->setDualTrack(false);
    // 与引擎一致：简拼与读音表都挂上。
    session->setCharPinyin(&core.charPinyin());
    session->setWordIndex(&core.wordIndex());
    session->setAbbrevIndex(&core.abbrevIndex());
    return session;
}

/// 在候选里挑一条不在首位的目标，词库版本变了也不写死词。
std::string pickTarget(huixin::PinyinSession &session, std::size_t index) {
    const auto &candidates = session.candidates();
    if (candidates.size() <= index) {
        return {};
    }
    return candidates[index].text;
}

/// Delete（候选按键）后重打同 keys。
void runDeleteKeys(huixin::PinyinCore &core) {
    auto clock = std::make_shared<VirtualClock>();
    auto session = makeSession(core, clock);
    if (!session->available() || !session->type("yigu") ||
        session->candidates().size() < 3) {
        report("deleted: case=delete_keys deleted_boost=none", false);
        return;
    }
    const std::string target = pickTarget(*session, 2);
    const long before = rankOf(*session, target);
    const std::string keys = session->keys();
    session->unlearn(keys, target);
    // Delete 当下还在这轮组合里：不能立刻把刚降权的词顶回第一。
    const long afterUnlearn = rankOf(*session, target);
    const std::string markerUnlearn = boostMarker(*session);
    const std::size_t memoryCount = session->ranker().deletedMemoryCount();

    clock->advance(200);
    session->clear();
    if (!session->type(keys)) {
        report("deleted: case=delete_keys deleted_boost=none", false);
        return;
    }
    const long after = rankOf(*session, target);
    const std::string marker = boostMarker(*session);
    const std::string label = huixin::candidateLabel(
        0, session->candidates().empty() ? std::string()
                                         : session->candidates()[0].badge);
    const auto &scores = session->rankScores();
    const bool scoreOk =
        !scores.empty() && scores[0].deleted && scores[0].session == 1.0 &&
        std::abs(scores[0].context - 1.0) < 1e-9 &&
        std::abs(scores[0].global - huixin::kDeletedGlobalBoost) < 1e-9 &&
        scores[0].suppress == 0.0;
    const bool ok = before > 0 && afterUnlearn > 0 &&
                    markerUnlearn == "none" && memoryCount == 1 &&
                    after == 0 && marker == "ctx" && label == "1●" && scoreOk;
    report("deleted: case=delete_keys keys=" + keys + " target=" + target +
               " before_rank=" + std::to_string(before) +
               " after_unlearn_rank=" + std::to_string(afterUnlearn) +
               " after_rank=" + std::to_string(after) + " label=" + label +
               " memory=" + std::to_string(memoryCount) +
               " deleted_boost=" + marker,
           ok);
}

/// Delete 后打不同的键：无加成。
void runOtherKeys(huixin::PinyinCore &core) {
    auto clock = std::make_shared<VirtualClock>();
    auto session = makeSession(core, clock);
    if (!session->available() || !session->type("yigu") ||
        session->candidates().size() < 3) {
        report("deleted: case=other_keys deleted_boost=none", false);
        return;
    }
    const std::string target = pickTarget(*session, 2);
    session->unlearn(session->keys(), target);
    session->clear();
    if (!session->type("zhongguo")) {
        report("deleted: case=other_keys deleted_boost=none", false);
        return;
    }
    const std::string marker = boostMarker(*session);
    const bool ok = marker == "none";
    report("deleted: case=other_keys keys=yigu other=zhongguo target=" +
               target + " deleted_boost=" + marker,
           ok);
}

/// TTL 过期后：无加成。
void runExpire(huixin::PinyinCore &core) {
    auto clock = std::make_shared<VirtualClock>();
    auto session = makeSession(core, clock);
    if (!session->available() || !session->type("yigu") ||
        session->candidates().size() < 3) {
        report("deleted: case=expire deleted_boost=none", false);
        return;
    }
    const std::string target = pickTarget(*session, 2);
    const std::string keys = session->keys();
    session->unlearn(keys, target);
    clock->advance(
        static_cast<std::int64_t>(huixin::kDeletedMemoryTtlSeconds) * 1000 + 1);
    session->clear();
    if (!session->type(keys)) {
        report("deleted: case=expire deleted_boost=none", false);
        return;
    }
    const long after = rankOf(*session, target);
    const std::string marker = boostMarker(*session);
    const bool ok = marker == "none" && after != 0;
    report("deleted: case=expire ttl=" +
               std::to_string(huixin::kDeletedMemoryTtlSeconds) +
               "s target=" + target + " after_rank=" +
               std::to_string(after) + " deleted_boost=" + marker,
           ok);
}

/// 全拼键 Delete 后打简拼：命中同词。
void runJianpin(huixin::PinyinCore &core) {
    auto clock = std::make_shared<VirtualClock>();
    auto session = makeSession(core, clock);
    if (!session->available() || !session->type("yinguo")) {
        report("deleted: case=jianpin deleted_boost=none", false);
        return;
    }
    const std::string target = "因果";
    const long before = rankOf(*session, target);
    session->unlearn(session->keys(), target);
    session->clear();
    if (!session->type("yg")) {
        report("deleted: case=jianpin deleted_boost=none", false);
        return;
    }
    const long after = rankOf(*session, target);
    const std::string marker = boostMarker(*session);
    const std::string label = huixin::candidateLabel(
        0, session->candidates().empty() ? std::string()
                                         : session->candidates()[0].badge);
    const bool ok = before >= 0 && after == 0 && marker == "ctx" &&
                    label == "1●";
    report("deleted: case=jianpin keys=yinguo target=" + target +
               " before_rank=" + std::to_string(before) +
               " jianpin=yg after_rank=" + std::to_string(after) +
               " label=" + label + " deleted_boost=" + marker,
           ok);
}

/// 直接在简拼串上按 Delete，再打同一简拼：也命中。
void runDeleteAtJianpin(huixin::PinyinCore &core) {
    auto clock = std::make_shared<VirtualClock>();
    auto session = makeSession(core, clock);
    if (!session->available() || !session->type("yg") ||
        session->candidates().size() < 3) {
        report("deleted: case=delete_at_jianpin deleted_boost=none", false);
        return;
    }
    const std::string target = pickTarget(*session, 1);
    const long before = rankOf(*session, target);
    session->unlearn("yg", target);
    session->clear();
    if (!session->type("yg")) {
        report("deleted: case=delete_at_jianpin deleted_boost=none", false);
        return;
    }
    const long after = rankOf(*session, target);
    const std::string marker = boostMarker(*session);
    const bool ok = before > 0 && after == 0 && marker == "ctx";
    report("deleted: case=delete_at_jianpin keys=yg target=" + target +
               " before_rank=" + std::to_string(before) +
               " after_rank=" + std::to_string(after) +
               " deleted_boost=" + marker,
           ok);
}

/// 退格删掉刚上屏的词，再打同 keys：命中。
void runBackspaceKeys(huixin::PinyinCore &core) {
    auto clock = std::make_shared<VirtualClock>();
    auto session = makeSession(core, clock);
    if (!session->available() || !session->type("yigu") ||
        session->candidates().size() < 3) {
        report("deleted: case=backspace_keys deleted_boost=none", false);
        return;
    }
    const std::string target = pickTarget(*session, 2);
    const long before = rankOf(*session, target);
    const std::string keys = session->keys();
    std::string chosen;
    bool complete = false;
    if (!session->select(static_cast<std::size_t>(before), chosen,
                         &complete) ||
        chosen != target || !complete) {
        report("deleted: case=backspace_keys deleted_boost=none", false);
        return;
    }
    session->clear();
    clock->advance(300);
    session->deleteCommitted(1);
    const std::size_t memoryCount = session->ranker().deletedMemoryCount();
    if (!session->type(keys)) {
        report("deleted: case=backspace_keys deleted_boost=none", false);
        return;
    }
    const long after = rankOf(*session, target);
    const std::string marker = boostMarker(*session);
    const bool ok = before > 0 && memoryCount == 1 && after == 0 &&
                    marker == "ctx";
    report("deleted: case=backspace_keys keys=" + keys + " target=" +
               target + " before_rank=" + std::to_string(before) +
               " after_rank=" + std::to_string(after) +
               " memory=" + std::to_string(memoryCount) +
               " deleted_boost=" + marker,
           ok);
}

/// 退格删掉刚上屏的词，再打简拼：命中。
void runBackspaceJianpin(huixin::PinyinCore &core) {
    auto clock = std::make_shared<VirtualClock>();
    auto session = makeSession(core, clock);
    if (!session->available() || !session->type("yinguo")) {
        report("deleted: case=backspace_jianpin deleted_boost=none", false);
        return;
    }
    const std::string target = "因果";
    const long before = rankOf(*session, target);
    std::string chosen;
    bool complete = false;
    if (!session->select(static_cast<std::size_t>(before), chosen,
                         &complete) ||
        chosen != target || !complete) {
        report("deleted: case=backspace_jianpin deleted_boost=none", false);
        return;
    }
    session->clear();
    clock->advance(300);
    session->deleteCommitted(1);
    if (!session->type("yg")) {
        report("deleted: case=backspace_jianpin deleted_boost=none", false);
        return;
    }
    const long after = rankOf(*session, target);
    const std::string marker = boostMarker(*session);
    const bool ok = before >= 0 && after == 0 && marker == "ctx";
    report("deleted: case=backspace_jianpin keys=yinguo target=" + target +
               " jianpin=yg after_rank=" + std::to_string(after) +
               " deleted_boost=" + marker,
           ok);
}

/// 记忆条目用一次就消费：紧接着第二次重打同 keys 无加成。
void runConsumeOnce(huixin::PinyinCore &core) {
    auto clock = std::make_shared<VirtualClock>();
    auto session = makeSession(core, clock);
    if (!session->available() || !session->type("yigu") ||
        session->candidates().size() < 3) {
        report("deleted: case=consume_once deleted_boost=none", false);
        return;
    }
    const std::string target = pickTarget(*session, 2);
    const std::string keys = session->keys();
    session->unlearn(keys, target);
    session->clear();
    session->type(keys);
    const long first = rankOf(*session, target);
    const std::string firstMarker = boostMarker(*session);
    const std::size_t afterFirst = session->ranker().deletedMemoryCount();
    session->clear();
    clock->advance(200);
    session->type(keys);
    const long second = rankOf(*session, target);
    const std::string secondMarker = boostMarker(*session);
    const bool ok = first == 0 && firstMarker == "ctx" && afterFirst == 0 &&
                    secondMarker == "none" && second != 0;
    report("deleted: case=consume_once target=" + target +
               " first_rank=" + std::to_string(first) +
               " first_boost=" + firstMarker +
               " second_rank=" + std::to_string(second) +
               " second_boost=" + secondMarker,
           ok);
}

/// 多条同键记忆：时间近者优先，旧条目留到下一次。
void runRecency(huixin::PinyinCore &core) {
    auto clock = std::make_shared<VirtualClock>();
    auto session = makeSession(core, clock);
    if (!session->available() || !session->type("yigu") ||
        session->candidates().size() < 5) {
        report("deleted: case=recency deleted_boost=none", false);
        return;
    }
    const std::string older = pickTarget(*session, 2);
    const std::string newer = pickTarget(*session, 4);
    const std::string keys = session->keys();
    session->unlearn(keys, older);
    clock->advance(1100);
    session->unlearn(keys, newer);
    const std::size_t memoryCount = session->ranker().deletedMemoryCount();
    session->clear();
    session->type(keys);
    const long firstRank = rankOf(*session, newer);
    const std::string firstMarker = boostMarker(*session);
    const std::size_t afterFirst = session->ranker().deletedMemoryCount();
    session->clear();
    clock->advance(100);
    session->type(keys);
    const long secondRank = rankOf(*session, older);
    const std::string secondMarker = boostMarker(*session);
    const bool ok = memoryCount == 2 && firstRank == 0 &&
                    firstMarker == "ctx" && afterFirst == 1 &&
                    secondRank == 0 && secondMarker == "ctx";
    report("deleted: case=recency older=" + older + " newer=" + newer +
               " first_rank=" + std::to_string(firstRank) +
               " first_boost=" + firstMarker +
               " memory_after_first=" + std::to_string(afterFirst) +
               " second_rank=" + std::to_string(secondRank) +
               " second_boost=" + secondMarker,
           ok);
}

/// 表上限 8 条、TTL 到期自动清空（直接驱动 ranker）。
void runTableCap(huixin::PinyinCore &core) {
    (void)core;
    auto clock = std::make_shared<VirtualClock>();
    huixin::SessionRanker ranker(clockOf(clock));
    for (int i = 0; i < 10; ++i) {
        ranker.noteDeleted("k" + std::to_string(i), "t" + std::to_string(i),
                           {}, true);
    }
    const std::size_t capped = ranker.deletedMemoryCount();
    clock->advance(
        static_cast<std::int64_t>(huixin::kDeletedMemoryTtlSeconds) * 1000 + 1);
    const std::size_t expired = ranker.deletedMemoryCount();
    const bool ok = capped == huixin::kDeletedMemoryMax && expired == 0;
    report("deleted: case=table_cap capped=" + std::to_string(capped) +
               " max=" + std::to_string(huixin::kDeletedMemoryMax) +
               " expired=" + std::to_string(expired),
           ok);
}

/// 密码框 / 学习关闭：不记；关掉时清掉已有记忆。
void runPasswordDisabled(huixin::PinyinCore &core) {
    auto clock = std::make_shared<VirtualClock>();
    auto session = makeSession(core, clock);
    if (!session->available() || !session->type("yigu") ||
        session->candidates().size() < 3) {
        report("deleted: case=password_disabled deleted_boost=none", false);
        return;
    }
    session->setLearningEnabled(false);
    const std::string target = pickTarget(*session, 2);
    const bool unlearned = session->unlearn(session->keys(), target);
    session->deleteCommitted(1);
    const std::size_t offCount = session->ranker().deletedMemoryCount();
    session->setLearningEnabled(true);
    session->clear();
    session->type("yigu");
    const std::string marker = boostMarker(*session);

    // 正常记一条后再关学习：已有记忆要清掉。
    auto second = makeSession(core, clock);
    if (!second->available() || !second->type("yigu") ||
        second->candidates().size() < 3) {
        report("deleted: case=password_disabled deleted_boost=none", false);
        return;
    }
    second->unlearn("yigu", pickTarget(*second, 2));
    const std::size_t beforeDisable =
        second->ranker().deletedMemoryCount();
    second->setLearningEnabled(false);
    const std::size_t cleared = second->ranker().deletedMemoryCount();
    const bool ok = !unlearned && offCount == 0 && marker == "none" &&
                    beforeDisable == 1 && cleared == 0;
    report("deleted: case=password_disabled unlearn_ret=" +
               std::to_string(unlearned ? 1 : 0) +
               " off_memory=" + std::to_string(offCount) +
               " before_disable=" + std::to_string(beforeDisable) +
               " cleared=" + std::to_string(cleared) +
               " deleted_boost=" + marker,
           ok);
}

/// Delete 冷却与单次上限不变：冷却挡下的那次不记短时记忆。
void runCooldown(huixin::PinyinCore &core) {
    auto clock = std::make_shared<VirtualClock>();
    auto session = makeSession(core, clock);
    if (!session->available() || !session->type("yigu") ||
        session->candidates().size() < 4) {
        report("deleted: case=cooldown deleted_boost=none", false);
        return;
    }
    const std::string first = pickTarget(*session, 2);
    const std::string second = pickTarget(*session, 3);
    session->unlearn("yigu", first);
    const std::size_t afterFirst = session->ranker().deletedMemoryCount();
    const int usedFirst = session->unlearnUsed();
    clock->advance(500);
    session->unlearn("yigu", second);
    const std::size_t afterBlocked = session->ranker().deletedMemoryCount();
    const int usedBlocked = session->unlearnUsed();
    clock->advance(600);
    session->unlearn("yigu", second);
    const std::size_t afterPassed = session->ranker().deletedMemoryCount();
    const int usedPassed = session->unlearnUsed();
    const bool ok = afterFirst == 1 && usedFirst == 1 &&
                    afterBlocked == 1 && usedBlocked == 1 &&
                    afterPassed == 2 && usedPassed == 2;
    report("deleted: case=cooldown blocked=" +
               std::to_string(usedBlocked == usedFirst ? 1 : 0) +
               " memory_first=" + std::to_string(afterFirst) +
               " memory_blocked=" + std::to_string(afterBlocked) +
               " memory_passed=" + std::to_string(afterPassed) +
               " used=" + std::to_string(usedPassed),
           ok);
}

bool press(probe::ProbeEngine &engine, probe::ProbeInputContext &context,
           huixin::KeySym sym) {
    return engine.keyEvent(context, sym);
}

void typeWord(probe::ProbeEngine &engine, probe::ProbeInputContext &context,
              const std::string &letters) {
    for (const char letter : letters) {
        press(engine, context, static_cast<huixin::KeySym>(letter));
    }
}

long panelRank(probe::ProbeInputContext &context, const std::string &text) {
    for (int i = 0; i < context.panel.size(); ++i) {
        if (context.panel.textAt(i) == text) {
            return i;
        }
    }
    return -1;
}

/// 真实 Engine 路径：候选上 Delete → 清缓冲重打同 keys → 回到首条并带 ●。
void runEngineDelete(probe::ProbeEngine &engine) {
    probe::ProbeInputContext context;
    typeWord(engine, context, "yigu");
    if (context.panel.empty()) {
        report("deleted: case=engine_delete deleted_boost=none", false);
        return;
    }
    const std::string target = context.panel.textAt(0);
    const bool filtered = press(engine, context, probe::kKeyDelete);
    const long afterDelete = panelRank(context, target);
    press(engine, context, probe::kKeyEscape);
    typeWord(engine, context, "yigu");
    const long afterRetype = panelRank(context, target);
    const std::string label =
        afterRetype >= 0 ? context.panel.labelAt(
                               static_cast<int>(afterRetype))
                         : std::string();
    const bool ok = filtered && afterDelete > 0 && afterRetype == 0 &&
                    label == "1●";
    report("deleted: case=engine_delete keys=yigu target=" + target +
               " after_delete_rank=" + std::to_string(afterDelete) +
               " after_retype_rank=" + std::to_string(afterRetype) +
               " label=" + label + " deleted_boost=" +
               (afterRetype == 0 ? "ctx" : "none"),
           ok);
}

/// 真实 Engine 路径：退格删掉刚上屏的词 → 重打同 keys → 回到首条并带 ●。
void runEngineBackspace(probe::ProbeEngine &engine) {
    probe::ProbeInputContext context;
    typeWord(engine, context, "yigu");
    if (context.panel.size() < 3) {
        report("deleted: case=engine_backspace deleted_boost=none", false);
        return;
    }
    const std::string target = context.panel.textAt(2);
    // 数字 3 选页内第 3 条（下标 2）。
    press(engine, context, static_cast<huixin::KeySym>('3'));
    const std::string committed = context.take();
    press(engine, context, probe::kKeyBackSpace);
    context.take();
    typeWord(engine, context, "yigu");
    const long after = panelRank(context, target);
    const std::string label =
        after >= 0 ? context.panel.labelAt(static_cast<int>(after))
                   : std::string();
    const bool ok = committed == target && after == 0 && label == "1●";
    report("deleted: case=engine_backspace keys=yigu target=" + target +
               " committed=" + committed +
               " after_rank=" + std::to_string(after) + " label=" + label +
               " deleted_boost=" + (after == 0 ? "ctx" : "none"),
           ok);
}

} // namespace

int main() {
    huixin::platform::setLogLevel(huixin::platform::LogLevel::Error);

    const std::filesystem::path root("build/deleted-memory-probe-fixture");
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

    runDeleteKeys(core);
    runOtherKeys(core);
    runExpire(core);
    runJianpin(core);
    runDeleteAtJianpin(core);
    runBackspaceKeys(core);
    runBackspaceJianpin(core);
    runConsumeOnce(core);
    runRecency(core);
    runTableCap(core);
    runPasswordDisabled(core);
    runCooldown(core);

    // Engine 段：所有 XDG 目录指向临时目录，学习打开。
    const std::filesystem::path work =
        std::filesystem::temp_directory_path() /
        "huixin-deleted-memory-probe";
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
        probe::RawConfig raw;
        raw["PageSize"] = "9";
        engine.setConfig(raw);
        runEngineDelete(engine);
        runEngineBackspace(engine);
    }
    std::filesystem::remove_all(work);
    std::filesystem::remove_all(root, ec);
    std::printf("total=%d pass=%d fail=%d\n", gTotal, gTotal - gFailures,
                gFailures);
    return gFailures == 0 ? 0 : 1;
}
