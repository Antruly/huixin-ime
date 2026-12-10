// huixin-undo-probe：Ctrl+Shift+Z 回滚最近一条学习的离线断言。
// 虚拟时钟 + build/ 下临时数据根，逐条打印 undo: <说明> ok=<0|1>，
// 末行 total=<n> pass=<n> fail=<n>。
// 覆盖：空栈、选择回滚、条目移除、栈空、拼装回滚、抑制回滚、
// 栈深上限、学习关闭、撤销后落盘与重读一致。
// 退出码：0 全过，1 有失败，3 数据目录写不进去。

#include "../src/global_learner.h"

#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <memory>
#include <string>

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

/// 虚拟时钟：起点固定，不读系统时间。
struct VirtualClock {
    std::chrono::system_clock::time_point now{
        std::chrono::system_clock::time_point(std::chrono::seconds(
            1799280000))};

    void tick() {
        now += std::chrono::hours(24);
    }
};

std::unique_ptr<huixin::GlobalLearner>
makeLearner(const std::filesystem::path &dir, VirtualClock &clock,
            bool enabled = true) {
    huixin::LearnConfig config;
    config.enabled = enabled;
    config.dir = dir.string();
    return std::make_unique<huixin::GlobalLearner>(
        config, [&clock] { return clock.now; });
}

std::string weightText(const huixin::LearnedRecord *record) {
    char buffer[64];
    std::snprintf(buffer, sizeof(buffer), "%.4f", record ? record->w : 0.0);
    return buffer;
}

/// 1：空表回滚什么都不做，也不建 weights.tsv。
void runEmpty(const std::filesystem::path &root) {
    VirtualClock clock;
    const auto dir = root / "empty";
    auto learner = makeLearner(dir, clock);
    const auto result = learner->undoLast();
    const bool noFile =
        !std::filesystem::exists(dir / "learning" / "weights.tsv");
    report("undo: empty found=" + std::to_string(result.found ? 1 : 0) +
               " file=" + (noFile ? "none" : "created"),
           !result.found && noFile);
}

/// 2-4：两次选择 → 回滚一层 → 条目移除 → 栈空。
void runSelectionChain(const std::filesystem::path &root) {
    VirtualClock clock;
    const auto dir = root / "selection";
    auto learner = makeLearner(dir, clock);
    const std::string pattern = "cs";
    const std::string target = "测试";

    huixin::WeakSelection selection;
    selection.pattern = pattern;
    selection.target = target;
    selection.session = 1;
    learner->noteSelection(selection);
    const auto first = learner->find(pattern, target);
    clock.tick();
    selection.session = 2;
    learner->noteSelection(selection);
    const auto second = learner->find(pattern, target);

    const auto firstUndo = learner->undoLast();
    const auto restored = learner->find(pattern, target);
    const bool oneOk =
        first && second && firstUndo.found && !firstUndo.removed &&
        firstUndo.pattern == pattern && firstUndo.target == target &&
        restored && std::abs(restored->w - first->w) <= 1e-9 &&
        std::abs(firstUndo.w - first->w) <= 1e-9;
    report("undo: selection w1=" + weightText(first ? &*first : nullptr) +
               " w2=" + weightText(second ? &*second : nullptr) +
               " w_after=" +
               weightText(restored ? &*restored : nullptr),
           oneOk);

    const auto secondUndo = learner->undoLast();
    const bool gone = !learner->find(pattern, target).has_value();
    report("undo: selection_again found=" +
               std::to_string(secondUndo.found ? 1 : 0) + " removed=" +
               std::to_string(secondUndo.removed ? 1 : 0) + " entry=" +
               (gone ? "none" : "present"),
           secondUndo.found && secondUndo.removed && gone);

    const auto thirdUndo = learner->undoLast();
    report("undo: selection_stack_empty found=" +
               std::to_string(thirdUndo.found ? 1 : 0),
           !thirdUndo.found && thirdUndo.pattern.empty());
}

/// 5：拼装一次，回滚后条目消失。
void runAssembly(const std::filesystem::path &root) {
    VirtualClock clock;
    const auto dir = root / "assembly";
    auto learner = makeLearner(dir, clock);
    learner->noteAssembly("zg", "中国");
    const bool created = learner->find("zg", "中国").has_value();
    const auto result = learner->undoLast();
    const bool gone = !learner->find("zg", "中国").has_value();
    report("undo: assembly created=" + std::to_string(created ? 1 : 0) +
               " found=" + std::to_string(result.found ? 1 : 0) + " removed=" +
               std::to_string(result.removed ? 1 : 0) + " entry=" +
               (gone ? "none" : "present"),
           created && result.found && result.removed && gone);
}

/// 6：Delete 造出的抑制，回滚后回到未生成状态。
void runUnlearn(const std::filesystem::path &root) {
    VirtualClock clock;
    const auto dir = root / "unlearn";
    auto learner = makeLearner(dir, clock);
    const auto unlearned = learner->unlearn("zg", "这个");
    const double before = learner->suppression("zg", "这个");
    const auto result = learner->undoLast();
    const double after = learner->suppression("zg", "这个");
    const bool ok = unlearned.suppressed && before > 0.0 && result.found &&
                    after == 0.0;
    report("undo: unlearn suppress_before=" + std::to_string(before) +
               " suppress_after=" + std::to_string(after) +
               " found=" + std::to_string(result.found ? 1 : 0),
           ok);
}

/// 7：40 次选择压栈，只保留最近 32 层。
void runDepthCap(const std::filesystem::path &root) {
    VirtualClock clock;
    const auto dir = root / "depth";
    auto learner = makeLearner(dir, clock);
    const std::string pattern = "cs";
    const std::string target = "测试";
    for (std::uint64_t session = 1; session <= 40; ++session) {
        huixin::WeakSelection selection;
        selection.pattern = pattern;
        selection.target = target;
        selection.session = session;
        learner->noteSelection(selection);
        clock.tick();
    }
    std::size_t undone = 0;
    for (std::size_t i = 0; i < 33; ++i) {
        if (!learner->undoLast().found) {
            break;
        }
        ++undone;
    }
    const auto record = learner->find(pattern, target);
    const bool ok = undone == 32 && record &&
                    std::abs(record->w - 0.0) > 0.0 &&
                    record->sessions == 8;
    report("undo: depth_cap undone=" + std::to_string(undone) +
               " sessions_left=" +
               std::to_string(record ? record->sessions : 0),
           ok);
}

/// 8：学习关着，回滚无动作也不写盘。
void runDisabled(const std::filesystem::path &root) {
    VirtualClock clock;
    const auto dir = root / "disabled";
    auto learner = makeLearner(dir, clock, false);
    const auto result = learner->undoLast();
    learner->flush();
    const bool noFile =
        !std::filesystem::exists(dir / "learning" / "weights.tsv");
    report("undo: disabled found=" + std::to_string(result.found ? 1 : 0) +
               " file=" + (noFile ? "none" : "created"),
           !result.found && noFile);
}

/// 9：撤销后落盘，新实例读同一目录与内存一致。
void runReload(const std::filesystem::path &root) {
    VirtualClock clock;
    const auto dir = root / "reload";
    const std::string pattern = "zg";
    const std::string target = "中国";
    {
        auto learner = makeLearner(dir, clock);
        for (std::uint64_t session = 1; session <= 3; ++session) {
            huixin::WeakSelection selection;
            selection.pattern = pattern;
            selection.target = target;
            selection.session = session;
            learner->noteSelection(selection);
            clock.tick();
        }
        learner->undoLast();
        learner->flush();
        const auto memory = learner->find(pattern, target);
        auto reloaded = makeLearner(dir, clock);
        const auto disk = reloaded->find(pattern, target);
        const bool ok = memory && disk &&
                        std::abs(disk->w - memory->w) <= 1e-4 &&
                        disk->nEff == memory->nEff &&
                        disk->sessions == memory->sessions &&
                        disk->source == memory->source;
        report("undo: reload memory_w=" +
                   weightText(memory ? &*memory : nullptr) + " disk_w=" +
                   weightText(disk ? &*disk : nullptr) +
                   " memory_sessions=" +
                   std::to_string(memory ? memory->sessions : 0) +
                   " disk_sessions=" +
                   std::to_string(disk ? disk->sessions : 0),
               ok);
    }
}

} // namespace

int main() {
    // 夹具落在 build/ 下，不读也不写用户数据目录。
    const std::filesystem::path root("build/undo-probe-fixture");
    std::error_code ec;
    std::filesystem::remove_all(root, ec);
    std::filesystem::create_directories(root, ec);
    if (ec) {
        std::fprintf(stderr, "夹具目录写不进去: %s\n", root.c_str());
        return 3;
    }

    runEmpty(root);
    runSelectionChain(root);
    runAssembly(root);
    runUnlearn(root);
    runDepthCap(root);
    runDisabled(root);
    runReload(root);

    std::filesystem::remove_all(root, ec);
    std::printf("total=%d pass=%d fail=%d\n", gTotal, gTotal - gFailures,
                gFailures);
    return gFailures == 0 ? 0 : 1;
}
