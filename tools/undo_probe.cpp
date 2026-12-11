// huixin-undo-probe：Ctrl+Shift+Z 回滚最近一条学习的离线断言。
// 虚拟时钟 + build/ 下临时数据根，逐条打印 undo: <说明> ok=<0|1>，
// 末行 total=<n> pass=<n> fail=<n>。
// 覆盖：空栈、选择回滚、条目移除、栈空、拼装回滚、抑制回滚、
// 栈深上限、学习关闭、撤销后落盘与重读一致；
// 跨实例回滚选择 / 恢复旧值 / 回滚抑制、跨实例栈深、undo.tsv 截断容错、
// learn drop（undo()）删掉的行跨实例回滚。
// 退出码：0 全过，1 有失败，3 数据目录写不进去。

#include "../src/global_learner.h"

#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <memory>
#include <sstream>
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

/// 10：实例 A 学一条并落盘，实例 B 接着回滚，条目整个删掉。
void runCrossSelection(const std::filesystem::path &root) {
    VirtualClock clock;
    const auto dir = root / "cross-selection";
    const std::string pattern = "cs";
    const std::string target = "测试";
    {
        auto learner = makeLearner(dir, clock);
        huixin::WeakSelection selection;
        selection.pattern = pattern;
        selection.target = target;
        selection.session = 1;
        learner->noteSelection(selection);
        learner->flush();
    }
    auto fresh = makeLearner(dir, clock);
    const std::size_t depth = fresh->historySize();
    const auto result = fresh->undoLast();
    const bool ok = depth == 1 && result.found && result.removed &&
                    result.pattern == pattern && result.target == target &&
                    fresh->size() == 0;
    report("undo: cross_selection depth=" + std::to_string(depth) +
               " found=" + std::to_string(result.found ? 1 : 0) +
               " removed=" + std::to_string(result.removed ? 1 : 0) +
               " size=" + std::to_string(fresh->size()),
           ok);
}

/// 11：同一 (pattern,target) 连学两次后落盘，B 回滚到第一次的值。
void runCrossRestore(const std::filesystem::path &root) {
    VirtualClock clock;
    const auto dir = root / "cross-restore";
    const std::string pattern = "cs";
    const std::string target = "测试";
    std::string firstWeight;
    {
        auto learner = makeLearner(dir, clock);
        huixin::WeakSelection selection;
        selection.pattern = pattern;
        selection.target = target;
        selection.session = 1;
        learner->noteSelection(selection);
        const auto first = learner->find(pattern, target);
        firstWeight = weightText(first ? &*first : nullptr);
        clock.tick();
        selection.session = 2;
        learner->noteSelection(selection);
        learner->flush();
    }
    auto fresh = makeLearner(dir, clock);
    const auto result = fresh->undoLast();
    const auto restored = fresh->find(pattern, target);
    const std::string restoredWeight =
        weightText(restored ? &*restored : nullptr);
    const bool ok = result.found && !result.removed && restored &&
                    restoredWeight == firstWeight;
    report("undo: cross_restore found=" +
               std::to_string(result.found ? 1 : 0) + " removed=" +
               std::to_string(result.removed ? 1 : 0) + " w=" +
               restoredWeight + " w_first=" + firstWeight,
           ok);
}

/// 12：A 上 Delete 造出抑制后落盘，B 回滚后抑制消失、正向条目回来。
void runCrossSuppress(const std::filesystem::path &root) {
    VirtualClock clock;
    const auto dir = root / "cross-suppress";
    const std::string pattern = "cs";
    const std::string target = "测试";
    {
        auto learner = makeLearner(dir, clock);
        huixin::WeakSelection selection;
        selection.pattern = pattern;
        selection.target = target;
        selection.session = 1;
        learner->noteSelection(selection);
        learner->unlearn(pattern, target);
        learner->flush();
    }
    auto fresh = makeLearner(dir, clock);
    const auto result = fresh->undoLast();
    const double suppression = fresh->suppression(pattern, target);
    const auto restored = fresh->find(pattern, target);
    const bool ok = result.found && !result.removed && suppression == 0.0 &&
                    restored.has_value();
    report("undo: cross_suppress found=" +
               std::to_string(result.found ? 1 : 0) + " removed=" +
               std::to_string(result.removed ? 1 : 0) + " suppress=" +
               std::to_string(static_cast<int>(suppression)) +
               " entry=" + (restored ? "present" : "none") +
               " w=" + weightText(restored ? &*restored : nullptr),
           ok);
}

/// 13：33 次改动落盘，B 上只留最近 32 层。
void runCrossDepth(const std::filesystem::path &root) {
    VirtualClock clock;
    const auto dir = root / "cross-depth";
    const std::string pattern = "cs";
    const std::string target = "测试";
    {
        auto learner = makeLearner(dir, clock);
        for (std::uint64_t session = 1; session <= 33; ++session) {
            huixin::WeakSelection selection;
            selection.pattern = pattern;
            selection.target = target;
            selection.session = session;
            learner->noteSelection(selection);
            clock.tick();
        }
        learner->flush();
    }
    auto fresh = makeLearner(dir, clock);
    const std::size_t depth = fresh->historySize();
    std::size_t undone = 0;
    bool lastFound = true;
    for (std::size_t i = 0; i < 33; ++i) {
        lastFound = fresh->undoLast().found;
        if (!lastFound) {
            break;
        }
        ++undone;
    }
    const bool ok = depth == 32 && undone == 32 && !lastFound;
    report("undo: cross_depth depth=" + std::to_string(depth) +
               " undone=" + std::to_string(undone) + " last_found=" +
               std::to_string(lastFound ? 1 : 0),
           ok);
}

/// 14：undo.tsv 最后一行截掉一半，新实例仍能回滚前面的完整快照。
void runTruncatedJournal(const std::filesystem::path &root) {
    VirtualClock clock;
    const auto dir = root / "truncated";
    const std::string pattern = "cs";
    const std::string target = "测试";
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
        learner->flush();
    }
    const auto journal = dir / "learning" / "undo.tsv";
    std::string text;
    {
        std::ifstream input(journal, std::ios::binary);
        std::ostringstream buffer;
        buffer << input.rdbuf();
        text = buffer.str();
    }
    while (!text.empty() && text.back() == '\n') {
        text.pop_back();
    }
    const std::size_t cut = text.size() > 5 ? text.size() - 5 : 0;
    text.resize(cut);
    {
        std::ofstream output(journal, std::ios::binary | std::ios::trunc);
        output << text;
    }
    auto fresh = makeLearner(dir, clock);
    const std::size_t depth = fresh->historySize();
    const auto result = fresh->undoLast();
    const bool ok = depth == 2 && result.found && !result.removed;
    report("undo: truncated depth=" + std::to_string(depth) +
               " found=" + std::to_string(result.found ? 1 : 0) +
               " removed=" + std::to_string(result.removed ? 1 : 0),
           ok);
}

/// 15：A 上学一条再用 undo() 删掉（learn drop 的路径）并落盘，B 回滚到删前。
void runUnlearnDrop(const std::filesystem::path &root) {
    VirtualClock clock;
    const auto dir = root / "unlearn-drop";
    const std::string pattern = "cs";
    const std::string target = "测试";
    std::string beforeWeight;
    {
        auto learner = makeLearner(dir, clock);
        huixin::WeakSelection selection;
        selection.pattern = pattern;
        selection.target = target;
        selection.session = 1;
        learner->noteSelection(selection);
        const auto record = learner->find(pattern, target);
        beforeWeight = weightText(record ? &*record : nullptr);
        // learn drop 走的就是 undo()：删完立刻落盘，模拟 CLI 进程退出。
        learner->undo(pattern, target);
        learner->flush();
    }
    auto fresh = makeLearner(dir, clock);
    const auto result = fresh->undoLast();
    const auto restored = fresh->find(pattern, target);
    const std::string afterWeight =
        weightText(restored ? &*restored : nullptr);
    const bool ok = result.found && !result.removed && restored &&
                    afterWeight == beforeWeight;
    report("undo: unlearn_drop found=" +
               std::to_string(result.found ? 1 : 0) + " removed=" +
               std::to_string(result.removed ? 1 : 0) + " w=" + afterWeight +
               " w_before=" + beforeWeight,
           ok);
}

/// 16：A 上 unlearn() 造抑制、undo() 删掉并落盘，B 回滚后抑制回来。
void runUnlearnSuppress(const std::filesystem::path &root) {
    VirtualClock clock;
    const auto dir = root / "unlearn-suppress";
    const std::string pattern = "guo";
    const std::string target = "国";
    {
        auto learner = makeLearner(dir, clock);
        learner->unlearn(pattern, target);
        learner->undo(pattern, target);
        learner->flush();
    }
    auto fresh = makeLearner(dir, clock);
    const auto result = fresh->undoLast();
    const double suppression = fresh->suppression(pattern, target);
    // 这条快照本来就没有正向条目，undoLast() 会顺手清一次空表，
    // removed 因此是 1；这里只看抑制是否回来、正向表是否仍为空。
    const bool ok = result.found && suppression > 0.0 && fresh->size() == 0;
    report("undo: unlearn_suppress found=" +
               std::to_string(result.found ? 1 : 0) + " removed=" +
               std::to_string(result.removed ? 1 : 0) + " suppress=" +
               std::to_string(static_cast<int>(suppression * 100)) +
               " size=" + std::to_string(fresh->size()),
           ok);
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
    runCrossSelection(root);
    runCrossRestore(root);
    runCrossSuppress(root);
    runCrossDepth(root);
    runTruncatedJournal(root);
    runUnlearnDrop(root);
    runUnlearnSuppress(root);

    std::filesystem::remove_all(root, ec);
    std::printf("total=%d pass=%d fail=%d\n", gTotal, gTotal - gFailures,
                gFailures);
    return gFailures == 0 ? 0 : 1;
}
