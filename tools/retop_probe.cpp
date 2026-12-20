// huixin-retop-probe：重打置顶的离线断言。
// 自建虚拟时钟与临时数据根（build/ 下），不读也不写用户数据。
// 输出固定前缀，便于 grep：
//   retop: keys=<k> target=<t> before_rank=<n> after_rank=<n> ok=<0|1>
//   retop: expire=<n>s before_expire_rank=<n> after_expire_rank=<n> ok=<0|1>
//   retop: other_keys=<k> target=<t> rank=<n> ok=<0|1>
//   retop: disabled after_rank=<n> ok=<0|1>
// 末行 total=<n> pass=<n> fail=<n>。
// 退出码：0 全过，1 有失败，3 词库或语言模型不可用。

#include "core/pinyin_core.h"
#include "core/session_rank.h"

#include "core/platform.h"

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

/// 新会话。每种场景独立一份，证据不互相污染。
std::unique_ptr<huixin::PinyinSession>
makeSession(huixin::PinyinCore &core,
            const std::shared_ptr<VirtualClock> &clock) {
    auto session = std::make_unique<huixin::PinyinSession>(
        core.ime(), &core.corrector(), clockOf(clock));
    session->setLearningEnabled(true);
    session->setDualTrack(false);
    return session;
}

/// 打错删空 → 重打同串 → 上屏 target。返回是否成功。
bool retypeTo(huixin::PinyinSession &session,
              const std::shared_ptr<VirtualClock> &clock,
              const std::string &keys, const std::string &target) {
    if (!session.type(keys)) {
        return false;
    }
    // 删到空：abandoned 记下原串，重打同一串上屏才算重打。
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

/// 场景一：一次重打就让目标在下次同串输入排第一。
void runOnce(huixin::PinyinCore &core) {
    auto clock = std::make_shared<VirtualClock>();
    auto session = makeSession(core, clock);
    if (!session->available()) {
        return;
    }
    session->type("yg");
    const long before = rankOf(*session, "因果");
    session->clear();
    if (!retypeTo(*session, clock, "yg", "因果")) {
        report("retop: keys=yg target=因果 before_rank=" +
                   std::to_string(before) + " after_rank=-1",
               false);
        return;
    }
    clock->advance(200);
    session->type("yg");
    const long after = rankOf(*session, "因果");
    const auto &candidates = session->candidates();
    const std::string label =
        candidates.empty()
            ? std::string()
            : huixin::candidateLabel(0, candidates[0].badge);
    report("retop: keys=yg target=因果 before_rank=" +
               std::to_string(before) + " after_rank=" +
               std::to_string(after),
           before > 0 && after == 0 && label == "1●");
    report("retop: label=index=0 label=" + label, label == "1●");
}

/// 场景二：用户实测串的同样形状。先选错，删掉改选「一个」，
/// 再删掉重打，下一次同串输入第一条就是它，且带 1●。
void runUserFlow(huixin::PinyinCore &core) {
    auto clock = std::make_shared<VirtualClock>();
    auto session = makeSession(core, clock);
    if (!session->available()) {
        return;
    }
    // 第一轮：选一个不是「一个」的词。用 index 3（员工）。
    session->type("yg");
    const long before = rankOf(*session, "一个");
    std::string wrong;
    if (!session->select(3, wrong)) {
        report("retop: keys=yg target=一个 before_rank=" +
                   std::to_string(before) + " after_rank=-1",
               false);
        return;
    }
    session->clear();
    clock->advance(300);
    // 删掉刚上屏的字，重打同一串改选「一个」。
    session->deleteCommitted(1);
    if (!session->type("yg")) {
        report("retop: keys=yg target=一个 before_rank=" +
                   std::to_string(before) + " after_rank=-1",
               false);
        return;
    }
    long pick = rankOf(*session, "一个");
    std::string chosen;
    if (pick < 0 || !session->select(static_cast<std::size_t>(pick), chosen) ||
        chosen != "一个") {
        report("retop: keys=yg target=一个 before_rank=" +
                   std::to_string(before) + " after_rank=-1",
               false);
        return;
    }
    session->clear();
    clock->advance(300);
    // 再删掉刚上屏的字，第三次 yg：第一条必须就是「一个」，且带 1●。
    session->deleteCommitted(1);
    session->type("yg");
    const long after = rankOf(*session, "一个");
    const auto &candidates = session->candidates();
    const std::string label =
        candidates.empty()
            ? std::string()
            : huixin::candidateLabel(0, candidates[0].badge);
    report("retop: keys=yg target=一个 before_rank=" +
               std::to_string(before) + " after_rank=" +
               std::to_string(after) + " label=" + label,
           after == 0 && label == "1●");
}

/// 场景三：过期后回到加权排序。
void runExpire(huixin::PinyinCore &core) {
    auto clock = std::make_shared<VirtualClock>();
    auto session = makeSession(core, clock);
    if (!session->available()) {
        return;
    }
    session->setRetopSeconds(huixin::kRetopSecondsDefault);
    session->type("yg");
    const long before = rankOf(*session, "因果");
    session->clear();
    if (!retypeTo(*session, clock, "yg", "因果")) {
        report("retop: expire=90s before_expire_rank=-1 "
               "after_expire_rank=-1",
               false);
        return;
    }
    clock->advance(89000);
    session->type("yg");
    const long beforeExpire = rankOf(*session, "因果");
    session->clear();
    // 刚好过期到预期失效：slow clock 下 91 秒。
    clock->advance(2000);
    session->type("yg");
    const long afterExpire = rankOf(*session, "因果");
    // 90 秒内仍是第一；过 91 秒回落到加权的 1 号位（会话加成仍在，
    // 但不再是 0），且顺序不再是置顶的「必须第一」。
    report("retop: expire=90s before_expire_rank=" +
               std::to_string(beforeExpire) + " after_expire_rank=" +
               std::to_string(afterExpire),
           beforeExpire == 0 && afterExpire != 0 && afterExpire == before);
}

/// 场景四：置顶不跨串。
void runOtherKeys(huixin::PinyinCore &core) {
    auto clock = std::make_shared<VirtualClock>();
    auto session = makeSession(core, clock);
    if (!session->available()) {
        return;
    }
    if (!retypeTo(*session, clock, "yg", "因果")) {
        report("retop: other_keys=yguo target=因果 rank=-1", false);
        return;
    }
    clock->advance(200);
    // yguo 里「因果」本来排第 2，置顶只作用于 yg，这里不能被顶到第一。
    session->type("yguo");
    const long rank = rankOf(*session, "因果");
    report("retop: other_keys=yguo target=因果 rank=" + std::to_string(rank),
           rank > 0);
    // 同一个串仍被顶住：串没被别的输入挤掉。
    session->clear();
    session->type("yg");
    report("retop: same_keys_kept target=因果 rank=" +
               std::to_string(rankOf(*session, "因果")),
           rankOf(*session, "因果") == 0);
}

/// 场景五：置顶关掉后退回加权排序，第一条回到基础序。
void runDisabled(huixin::PinyinCore &core) {
    auto clock = std::make_shared<VirtualClock>();
    auto session = makeSession(core, clock);
    if (!session->available()) {
        return;
    }
    session->setRetopSeconds(0);
    if (!retypeTo(*session, clock, "yg", "因果")) {
        report("retop: disabled after_rank=-1", false);
        return;
    }
    clock->advance(200);
    session->type("yg");
    const long after = rankOf(*session, "因果");
    report("retop: disabled after_rank=" + std::to_string(after),
           after != 0);
}

} // namespace

int main() {
    // 命令行输出要能直接比对，日志只留告警。
    huixin::platform::setLogLevel(huixin::platform::LogLevel::Error);

    // 夹具落在 build/ 下，不读也不写用户数据目录。
    const std::filesystem::path root("build/retop-probe-fixture");
    std::error_code ec;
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

    runOnce(core);
    runUserFlow(core);
    runExpire(core);
    runOtherKeys(core);
    runDisabled(core);

    std::printf("total=%d pass=%d fail=%d\n", gTotal, gTotal - gFailures,
                gFailures);
    return gFailures == 0 ? 0 : 1;
}
