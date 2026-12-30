#include "global_learner.h"

#include "pinyin_core.h"
#include "platform.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <fstream>
#include <iterator>
#include <sstream>
#include <string_view>
#include <system_error>
#include <unordered_set>
#include <utility>
#include <vector>

namespace huixin {

namespace {

constexpr std::size_t kFlushCommits = 50;

/// 列固定八列起点；第九列 picks 可选，旧文件没有。
constexpr std::size_t kColumns = 8;
constexpr std::size_t kColumnsWithPicks = 9;

std::string formatIso(std::chrono::system_clock::time_point tp) {
    return platform::formatLocalIso(tp);
}

std::chrono::system_clock::time_point parseIso(std::string_view text) {
    const auto parsed = platform::parseLocalIso(text);
    return parsed ? *parsed : std::chrono::system_clock::time_point{};
}

std::vector<std::string> splitTabs(std::string_view line) {
    std::vector<std::string> fields;
    std::string::size_type start = 0;
    for (;;) {
        const auto tab = line.find('\t', start);
        if (tab == std::string_view::npos) {
            fields.emplace_back(line.substr(start));
            return fields;
        }
        fields.emplace_back(line.substr(start, tab - start));
        start = tab + 1;
    }
}

/// 读整份文件。文件不存在算空正文（ok=true）；打不开算失败（ok=false）。
std::string readWholeFile(const std::filesystem::path &path, bool &ok) {
    ok = true;
    std::error_code ec;
    if (!std::filesystem::exists(path, ec)) {
        return {};
    }
    std::ifstream input(path, std::ios::in | std::ios::binary);
    if (!input) {
        ok = false;
        return {};
    }
    std::string text((std::istreambuf_iterator<char>(input)),
                     std::istreambuf_iterator<char>());
    if (input.bad()) {
        ok = false;
    }
    return text;
}

/// 强信号给 0.30 档，弱信号给 0.08 档。选择与重打（按会话结算的老路径）
/// 归弱档；重打另有 noteCorrection 的当场入表路径，settle 时跳过。
bool isWeakSource(std::string_view source) {
    return source == "retype" || source == "select" ||
           source == "fuzzy" || source == "typo";
}

/// 表键：pattern 先归一到无分隔符写法，`ji'an` 与 `jian` 落到同一条。
/// 归一只动键串里的分隔符，不改切分，也不改目标文本。
std::string entryKey(std::string_view pattern, std::string_view target) {
    std::string key = stripKeySeparators(pattern);
    key.push_back('\t');
    key.append(target);
    return key;
}

/// 选择信号在表里的 source 标记。读盘时靠它区分强弱。
constexpr const char *kSelectSource = "select";

/// 一条行归到抑制表还是正向表：只看 source 列。
bool isSuppressSource(std::string_view source) {
    return source == GlobalLearner::kSuppressSource;
}

/// 抑制条目的衰减后权重，低于地板返回 0。
double suppressedWeight(double w, std::chrono::system_clock::time_point at,
                        std::chrono::system_clock::time_point now,
                        double halfLifeDays) {
    const double days =
        std::chrono::duration<double>(now - at).count() / 86400.0;
    if (days > 0.0) {
        w *= std::pow(0.5, days / halfLifeDays);
    }
    return w >= GlobalLearner::kSuppressFloor ? w : 0.0;
}


} // namespace

bool GlobalLearner::enabledFromEnv() {
    return platform::envFlag("HUIXIN_LEARN");
}

LearnConfig GlobalLearner::configFromEnv() {
    LearnConfig config;
    config.enabled = enabledFromEnv();
    config.dir = platform::dataDir();
    return config;
}

GlobalLearner::GlobalLearner(LearnConfig config, SystemClock now)
    : config_(std::move(config)), now_(std::move(now)) {
    if (config_.dir.empty()) {
        return;
    }
    path_ = std::filesystem::path(config_.dir) / "learning" / "weights.tsv";
    appPath_ = std::filesystem::path(config_.dir) / "learning" /
               "app-weights.tsv";
    journalPath_ = std::filesystem::path(config_.dir) / "learning" / "undo.tsv";
    if (!config_.enabled) {
        return;
    }
    setEnabled(true);
}

bool GlobalLearner::setEnabled(bool enabled) {
    if (enabled == enabled_.load()) {
        return true;
    }
    if (!enabled) {
        // 先把队列里的数据写完，再停线程。已学数据一条不丢。
        flush();
        stopThread();
        enabled_ = false;
        return true;
    }
    if (path_.empty()) {
        return false;
    }
    std::error_code ec;
    std::filesystem::create_directories(path_.parent_path(), ec);
    if (ec) {
        std::fprintf(stderr, "huixin: 学习目录建不出来 %s: %s\n",
                     path_.parent_path().string().c_str(),
                     ec.message().c_str());
        return false;
    }
    // 第一次打开才读盘；之后再打开沿用内存，免得把运行中的改动读回去。
    if (!startedOnce_) {
        reload();
        startedOnce_ = true;
    }
    enabled_ = true;
    startThread();
    return true;
}

std::size_t GlobalLearner::clear() {
    // 先停线程，避免删文件之后后台又把旧快照写回来。
    stopThread();
    // 从没启动过的实例内存是空的，先读盘才能报准被删条数。
    if (!startedOnce_ && !path_.empty() &&
        std::filesystem::exists(path_)) {
        reload();
        startedOnce_ = true;
    }
    std::size_t removed = 0;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        for (const auto &[key, entry] : entries_) {
            if (entry.w > 0.0) {
                ++removed;
            }
        }
        for (const auto &[key, entry] : appEntries_) {
            if (entry.w > 0.0) {
                ++removed;
            }
        }
        entries_.clear();
        suppress_.clear();
        appEntries_.clear();
        appByPattern_.clear();
        appDeleteStreak_.clear();
        syncedAppDisk_.clear();
        // 历史也跟着清：表都空了，再回滚只会把删掉的旧条目放回来。
        history_.clear();
        lastCorrection_ = CorrectionBackup{};
        commits_ = 0;
        dirty_ = false;
        // 文件随后整个删掉；同步基线跟着清零，下次写按空盘合并。
        syncedDisk_.clear();
        // 主文件与备份都删，内存里也没有数据，读盘来源回到未读。
        loadSource_ = '\0';
        fellBack_ = false;
        fallbackDisk_.clear();
        rebuildIndexLocked();
    }
    if (!path_.empty()) {
        std::error_code ec;
        std::filesystem::remove(path_, ec);
        std::filesystem::remove(path_.string() + ".tmp", ec);
        // 备份一并删：留着它下次读盘会回退，等于清了个寂寞。
        std::filesystem::remove(path_.string() + ".bak", ec);
    }
    if (!appPath_.empty()) {
        std::error_code ec;
        std::filesystem::remove(appPath_, ec);
        std::filesystem::remove(appPath_.string() + ".tmp", ec);
        std::filesystem::remove(appPath_.string() + ".bak", ec);
    }
    if (!journalPath_.empty()) {
        std::error_code ec;
        std::filesystem::remove(journalPath_, ec);
        std::filesystem::remove(journalPath_.string() + ".tmp", ec);
    }
    // 原本开着就继续开着，只是从空表重新开始。
    if (enabled_.load()) {
        startThread();
    }
    return removed;
}

void GlobalLearner::startThread() {
    if (running_) {
        return;
    }
    {
        std::lock_guard<std::mutex> lock(mutex_);
        stopping_ = false;
    }
    running_ = true;
    thread_ = std::thread(&GlobalLearner::run, this);
}

void GlobalLearner::stopThread() {
    if (!running_) {
        return;
    }
    {
        std::lock_guard<std::mutex> lock(mutex_);
        stopping_ = true;
    }
    cv_.notify_all();
    if (thread_.joinable()) {
        thread_.join();
    }
    {
        std::lock_guard<std::mutex> lock(mutex_);
        stopping_ = false;
    }
    running_ = false;
}

GlobalLearner::~GlobalLearner() {
    if (!running_) {
        return;
    }
    // 只把还没落盘的改动写完。没有改动就不重写文件，只读命令不碰 mtime。
    bool pending = false;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        pending = dirty_;
    }
    if (pending) {
        flush();
    }
    stopThread();
}

std::chrono::system_clock::time_point GlobalLearner::currentTime() const {
    return now_ ? now_() : platform::systemNow();
}

void GlobalLearner::noteCommit() {
    if (!enabled_) {
        return;
    }
    std::lock_guard<std::mutex> lock(mutex_);
    if (++commits_ < kFlushCommits) {
        return;
    }
    commits_ = 0;
    if (entries_.empty() && suppress_.empty() && appEntries_.empty()) {
        return;
    }
    // 只置脏、不在这里写盘：按键路径上的撤销与选择都靠这个节流落盘。
    requestWriteLocked();
}

void GlobalLearner::pushSnapshotLocked(const std::string &key,
                                       const std::string &pattern,
                                       const std::string &target) {
    Snapshot snapshot;
    snapshot.key = key;
    snapshot.target = target;
    if (const auto iter = entries_.find(key); iter != entries_.end()) {
        snapshot.existed = true;
        snapshot.entry = iter->second;
        snapshot.pattern = iter->second.pattern;
    } else {
        snapshot.pattern = stripKeySeparators(pattern);
    }
    if (const auto iter = suppress_.find(key); iter != suppress_.end()) {
        snapshot.hadSuppress = true;
        snapshot.suppress = iter->second;
    }
    history_.push_back(std::move(snapshot));
    if (history_.size() > kUndoDepth) {
        history_.pop_front();
    }
}

UndoResult GlobalLearner::undoLast() {
    UndoResult result;
    if (!enabled_) {
        return result;
    }
    std::lock_guard<std::mutex> lock(mutex_);
    if (history_.empty()) {
        return result;
    }
    Snapshot snapshot = std::move(history_.back());
    history_.pop_back();
    result.found = true;
    result.pattern = snapshot.pattern;
    result.target = snapshot.target;
    if (snapshot.existed) {
        entries_[snapshot.key] = std::move(snapshot.entry);
        result.w = entries_[snapshot.key].w;
    } else {
        entries_.erase(snapshot.key);
        result.removed = true;
    }
    if (snapshot.hadSuppress) {
        suppress_[snapshot.key] = std::move(snapshot.suppress);
    } else {
        suppress_.erase(snapshot.key);
    }
    rebuildIndexLocked();
    requestWriteLocked();
    return result;
}

void GlobalLearner::flush() {
    if (!enabled_) {
        return;
    }
    if (!running_) {
        writeNow();
        return;
    }
    std::unique_lock<std::mutex> lock(mutex_);
    if (!hasRowsLocked() && suppress_.empty() && appEntries_.empty() &&
        !std::filesystem::exists(path_) &&
        (appPath_.empty() || !std::filesystem::exists(appPath_))) {
        // 一条都没学到，也没落过盘：不建文件。
        return;
    }
    dirty_ = true;
    cv_.notify_one();
    cv_.wait(lock, [this] { return !dirty_ && !writing_; });
}

bool GlobalLearner::undo(const std::string &pattern,
                         const std::string &target) {
    if (!enabled_) {
        return false;
    }
    std::unique_lock<std::mutex> lock(mutex_);
    const std::string key = entryKey(pattern, target);
    const bool hasEntry = entries_.find(key) != entries_.end();
    const bool hasSuppress = suppress_.find(key) != suppress_.end();
    if (!hasEntry && !hasSuppress) {
        return false;
    }
    // 删之前先记旧状态：learn drop 走的就是这条，删掉的词也要能回滚。
    pushSnapshotLocked(key, pattern, target);
    // 删正向权重时连抑制一起撤：用户要的是「回到没学过」，
    // 留下抑制等于换一种方式继续压它。
    suppress_.erase(key);
    if (!hasEntry) {
        // 只有抑制条目时也要落盘，否则重启后它又回来了。
        if (!running_) {
            dirty_ = false;
            lock.unlock();
            writeNow();
            return true;
        }
        dirty_ = true;
        cv_.notify_one();
        cv_.wait(lock, [this] { return !dirty_ && !writing_; });
        return true;
    }
    entries_.erase(key);
    rebuildIndexLocked();
    if (!running_) {
        dirty_ = false;
        lock.unlock();
        writeNow();
        return true;
    }
    dirty_ = true;
    cv_.notify_one();
    // 撤销立即落盘，等这一次写完再返回。
    cv_.wait(lock, [this] { return !dirty_ && !writing_; });
    return true;
}

bool GlobalLearner::dropEntry(const std::string &pattern,
                              const std::string &target, bool suppressRow) {
    if (!enabled_) {
        return false;
    }
    std::unique_lock<std::mutex> lock(mutex_);
    const std::string key = entryKey(pattern, target);
    auto &table = suppressRow ? suppress_ : entries_;
    if (table.find(key) == table.end()) {
        return false;
    }
    // 删之前先记旧状态，命令行删掉的行也能回滚。
    pushSnapshotLocked(key, pattern, target);
    table.erase(key);
    if (!suppressRow) {
        rebuildIndexLocked();
    }
    if (!running_) {
        lock.unlock();
        writeNow();
        return true;
    }
    dirty_ = true;
    cv_.notify_one();
    // 与 undo 一样，等这次写完再返回，调用方随后读到的一定是新盘。
    cv_.wait(lock, [this] { return !dirty_ && !writing_; });
    return true;
}

std::string GlobalLearner::dump() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return snapshotLocked();
}

GlobalLearner::ImportStats GlobalLearner::load(std::string_view text) {
    ImportStats stats;
    if (path_.empty()) {
        return stats;
    }
    std::istringstream input{std::string(text)};
    std::string line;
    // 先解析到临时表，全读完再进锁合并：坏行只影响自己，不半途改内存。
    std::vector<Entry> incoming;
    while (std::getline(input, line)) {
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        if (line.empty() || line.front() == '#') {
            continue;
        }
        Entry entry;
        if (!parseRowLocked(line, entry)) {
            ++stats.bad;
            continue;
        }
        incoming.push_back(std::move(entry));
    }

    std::unique_lock<std::mutex> lock(mutex_);
    bool changed = false;
    for (auto &entry : incoming) {
        const std::string key = entryKey(entry.pattern, entry.target);
        // 抑制条目进抑制表，其余进正向表；两类同键互不影响。
        const bool suppressRow = isSuppressSource(entry.source);
        if (suppressRow && entry.w < kSuppressFloor) {
            // 与 reload 一致：低于地板的抑制条目直接当没有，不算坏行。
            continue;
        }
        auto &table = suppressRow ? suppress_ : entries_;
        const auto iter = table.find(key);
        if (iter == table.end()) {
            table.emplace(key, std::move(entry));
            ++stats.added;
            changed = true;
            continue;
        }
        Entry &kept = iter->second;
        // 同键合并：本机记录优先，source 不换；数值取大，时间取宽。
        if (entry.nEff > kept.nEff) {
            kept.nEff = entry.nEff;
        }
        kept.picks = std::max(kept.picks, entry.picks);
        kept.sessions = std::max(kept.sessions, entry.sessions);
        kept.w = std::max(kept.w, entry.w);
        // 解析失败的时间是 epoch，当没有；否则保留更早的 first。
        const bool keptNoFirst = kept.first.time_since_epoch().count() == 0;
        const bool entryHasFirst =
            entry.first.time_since_epoch().count() != 0;
        if (entryHasFirst && (keptNoFirst || entry.first < kept.first)) {
            kept.first = entry.first;
        }
        if (entry.last > kept.last) {
            kept.last = entry.last;
            kept.decayedAt = entry.last;
        }
        ++stats.merged;
        changed = true;
    }
    if (!changed) {
        return stats;
    }
    // 导入的值不该被导入前的快照顶掉，旧的撤销栈一并作废。
    history_.clear();
    rebuildIndexLocked();
    // 导入立刻落盘，不等节流：用户要的就是「搬过来就在」。
    if (running_) {
        dirty_ = true;
        cv_.notify_one();
        cv_.wait(lock, [this] { return !dirty_ && !writing_; });
    } else {
        const std::string local = snapshotLocked();
        const std::string outText = mergeWithDiskLocked(local);
        const std::string journal = journalLocked();
        dirty_ = false;
        lock.unlock();
        writeJournal(journal);
        if (writeFile(outText)) {
            std::lock_guard<std::mutex> done(mutex_);
            syncedDisk_ = local;
            fellBack_ = false;
            fallbackDisk_.clear();
        }
    }
    return stats;
}

UnlearnResult GlobalLearner::unlearn(const std::string &pattern,
                                     const std::string &target,
                                     const std::string &app) {
    UnlearnResult result;
    if (!enabled_ || pattern.empty() || target.empty()) {
        return result;
    }
    const auto now = currentTime();
    std::lock_guard<std::mutex> lock(mutex_);
    const std::string key = entryKey(pattern, target);
    // 改表前先记旧状态：降权与新建抑制都在这一步的回滚范围内。
    pushSnapshotLocked(key, pattern, target);
    // 应用层：首次扣最多，连续按 stepDelApp / 1、/ 2、/ 3… 递减。
    if (!app.empty()) {
        const std::string appKey = app + "\t" + key;
        if (const auto iter = appEntries_.find(appKey);
            iter != appEntries_.end() && iter->second.w > 0.0) {
            Entry &entry = iter->second;
            const std::size_t hit = ++appDeleteStreak_[appKey];
            const double dec = config_.stepDelApp / static_cast<double>(hit);
            result.hadApp = true;
            result.appHit = hit;
            result.appBefore = entry.w;
            // 地板兜底，一击不清零；权重不会越扣越高。
            const double floor = std::min(entry.w, config_.delFloorApp);
            entry.w = std::min(entry.w, std::max(floor, entry.w - dec));
            entry.last = now;
            entry.decayedAt = now;
            result.appAfter = entry.w;
            result.appDelta = result.appBefore - result.appAfter;
            result.appApplied = result.appDelta > 0.0;
        }
    }
    // 全局层：固定微调 delGlobal，不受连击次数影响，地板兜底不清零。
    if (const auto iter = entries_.find(key);
        iter != entries_.end() && iter->second.w > 0.0) {
        Entry &entry = iter->second;
        result.hadGlobal = true;
        result.globalBefore = entry.w;
        const double floor = std::min(entry.w, config_.delFloorGlobal);
        entry.w = std::min(entry.w,
                           std::max(floor, entry.w - config_.delGlobal));
        entry.last = now;
        entry.decayedAt = now;
        result.globalAfter = entry.w;
        result.globalDelta = result.globalBefore - result.globalAfter;
        result.globalApplied = result.globalDelta > 0.0;
    }
    result.hadWeight = result.hadApp || result.hadGlobal;
    // 写一条抑制：会话撤销与两层降权一起让候选让位。
    // 抑制是同一个半衰期下的普通条目，不是永久拉黑。
    auto &slot = suppress_[key];
    if (slot.pattern.empty()) {
        slot.pattern = stripKeySeparators(pattern);
        slot.target = target;
        slot.first = now;
        slot.source = std::string(kSuppressSource);
        slot.w = kSuppressWeight;
    } else {
        // 重复撤销不再叠加权重，只把时间刷到此刻，并保证不低于起始值。
        slot.w = std::max(slot.w, kSuppressWeight);
    }
    slot.last = now;
    slot.decayedAt = now;
    slot.nEff = 0;
    slot.sessions = 0;
    result.suppressed = true;
    rebuildIndexLocked();
    rebuildAppIndexLocked();
    // 写盘走原有节流：按键路径上只置脏，后台线程按提交次数/等待刷盘。
    requestWriteLocked();
    return result;
}

double GlobalLearner::suppression(const std::string &pattern,
                                  const std::string &target) const {
    if (!enabled_ || pattern.empty() || target.empty()) {
        return 0.0;
    }
    const auto now = currentTime();
    std::lock_guard<std::mutex> lock(mutex_);
    const auto iter = suppress_.find(entryKey(pattern, target));
    if (iter == suppress_.end()) {
        return 0.0;
    }
    const double w = suppressedWeight(iter->second.w,
                                      iter->second.decayedAt, now,
                                      config_.halfLifeDays);
    return std::clamp(w, 0.0, 1.0);
}

double GlobalLearner::selectionDelta(
    double step, double K, std::size_t n, double windowSeconds,
    std::chrono::system_clock::time_point now,
    std::chrono::system_clock::time_point last, std::size_t &streak) {
    const double gap =
        last.time_since_epoch().count() == 0
            ? -1.0
            : std::chrono::duration<double>(now - last).count();
    if (gap >= 0.0 && gap <= windowSeconds) {
        ++streak;
    } else {
        streak = 1;
    }
    const double amplify = static_cast<double>(std::min<std::size_t>(streak, 3)) /
                          3.0;
    const double k = K > 0.0 ? K : 1.0;
    return step * amplify / (1.0 + static_cast<double>(n) / k);
}

void GlobalLearner::clearSuppressForTargetLocked(std::string_view target) {
    if (target.empty()) {
        return;
    }
    for (auto iter = suppress_.begin(); iter != suppress_.end();) {
        if (iter->second.target == target) {
            iter = suppress_.erase(iter);
        } else {
            ++iter;
        }
    }
}

void GlobalLearner::recordSelectionLocked(std::string_view pattern,
                                          std::string_view target,
                                          std::uint64_t session,
                                          std::string_view leading,
                                          double ratio,
                                          std::string_view source,
                                          const std::string &app) {
    const auto now = currentTime();
    const std::string baseKey = entryKey(pattern, target);
    const std::string key =
        app.empty() ? baseKey : app + "\t" + baseKey;
    auto &table = app.empty() ? entries_ : appEntries_;
    if (app.empty()) {
        // 改表前先记旧状态，Ctrl+Shift+Z 一次回滚这一条。
        pushSnapshotLocked(key, std::string(pattern), std::string(target));
        // 撤销后重新选择、重新拼装：该目标在所有键下的抑制到此为止。
        clearSuppressForTargetLocked(target);
    } else {
        // 重新选择同一个应用层的词，连续 Delete 的连击链到此为止。
        appDeleteStreak_.erase(key);
    }
    auto [iter, fresh] = table.try_emplace(key);
    Entry &entry = iter->second;
    if (fresh) {
        entry.pattern = stripKeySeparators(pattern);
        entry.target = std::string(target);
        entry.app = app;
        entry.first = now;
        entry.decayedAt = now;
    } else {
        // 先补上次结算以来的衰减，再累计本次。
        const double days =
            std::chrono::duration<double>(now - entry.decayedAt).count() /
            86400.0;
        if (entry.w > 0.0 && days > 0.0) {
            entry.w *= std::pow(0.5, days / config_.halfLifeDays);
        }
        entry.decayedAt = now;
        if (entry.app.empty() && !app.empty()) {
            entry.app = app;
        }
    }
    // 同一会话同一对只算一次，重开应用才算新会话。
    if (!entry.hasSession || entry.lastSession != session) {
        entry.hasSession = true;
        entry.lastSession = session;
        ++entry.sessions;
    }
    // 第 n+1 次增量 = step / (1 + n / K) * 连续系数；n 是本次之前累计次数。
    const std::size_t n = entry.picks;
    const double step = app.empty() ? config_.stepGlobal : config_.stepApp;
    const double K = app.empty() ? config_.kGlobal : config_.kApp;
    const double wMax = app.empty() ? config_.wMaxGlobal : config_.wMaxApp;
    const double delta =
        ratio * selectionDelta(step, K, n, config_.consecutiveWindowSeconds,
                               now, entry.lastPick, entry.streak);
    entry.lastPick = now;
    ++entry.picks;
    ++entry.nEff;
    entry.last = now;
    // 选择是弱信号：source 落到来源列，读盘和强信号共用一张表。
    // 普通选择记 select；全拼转记的简拼键记 sibling。
    // 已是当场纠正（retype / retract）的条目不被一次普通选择降档，
    // 否则纠正完再点一次，重启后又回到没纠正过。
    if (entry.source.empty() || entry.source == kSelectSource ||
        (entry.source == "sibling" && source == kSelectSource)) {
        entry.source = std::string(source);
    }
    entry.w = std::min(wMax, entry.w + delta);
    if (!app.empty()) {
        // 应用层不做简拼降权抑制，那一条留在全局层统一处理。
        return;
    }
    // 简拼键下选了后面的条目：同一简拼键下给原第 1 名记一条抑制。
    // 幅度是正向增量的一半，只压「下次不轻易占第一」，不清零；
    // 只写这个简拼键，别的键（含该词的全拼键）一条都不动。
    const bool demote = isAbbreviatedKeys(pattern) && !leading.empty() &&
                        leading != target;
    if (demote) {
        const std::string leadKey = entryKey(pattern, leading);
        pushSnapshotLocked(leadKey, std::string(pattern), std::string(leading));
        auto &slot = suppress_[leadKey];
        if (slot.pattern.empty()) {
            slot.pattern = stripKeySeparators(pattern);
            slot.target = std::string(leading);
            slot.first = now;
            slot.source = std::string(kSuppressSource);
            slot.w = kAbbrevDemoteWeight;
        } else {
            // 重复降权不叠加，只把时间刷到此刻并保证不低于起始值。
            slot.w = std::max(slot.w, kAbbrevDemoteWeight);
        }
        slot.last = now;
        slot.decayedAt = now;
        slot.nEff = 0;
        slot.sessions = 0;
    }
}

void GlobalLearner::noteSelection(const WeakSelection &selection) {
    if (!enabled_ || selection.pattern.empty() || selection.target.empty()) {
        return;
    }
    std::lock_guard<std::mutex> lock(mutex_);
    const std::string sibling = stripKeySeparators(selection.sibling);
    const std::string source =
        selection.source.empty() ? std::string(kSelectSource)
                                 : selection.source;
    // 三层录制：上下文由会话排序器处理，这里写应用层与全局层。
    // 应用名非空时同一选择也记进应用层桶，速率更快、互不串应用。
    if (selection.primary) {
        recordSelectionLocked(selection.pattern, selection.target,
                              selection.session, selection.leading, 1.0,
                              source);
        if (!selection.app.empty()) {
            recordSelectionLocked(selection.pattern, selection.target,
                                  selection.session, selection.leading, 1.0,
                                  source, selection.app);
        }
    }
    // 全拼键的同一次选择转记到首字母串：全拼 → 简拼单向增强。
    // 只有调用方明确给出 sibling 才转记（引擎在真实选词时填），
    // 直接构造 WeakSelection 的老调用方行为不变。
    // 增量乘 kSiblingRatio，按同一口径边际递减，同会话只计一次。
    // 来源列记 sibling：跨表示授过权的目标在简拼键下优先级高于普通选择。
    if (!sibling.empty() && sibling != stripKeySeparators(selection.pattern)) {
        recordSelectionLocked(sibling, selection.target, selection.session,
                              std::string_view(), kSiblingRatio, "sibling");
        if (!selection.app.empty()) {
            recordSelectionLocked(sibling, selection.target,
                                  selection.session, std::string_view(),
                                  kSiblingRatio, "sibling", selection.app);
        }
    }
    applyPatternCapLocked();
    applyCapLocked();
    applyAppCapsLocked();
    rebuildIndexLocked();
    rebuildAppIndexLocked();
    requestWriteLocked();
}

void GlobalLearner::noteAssembly(const std::string &pattern,
                                 const std::string &target,
                                 const std::string &app,
                                 const std::string &jianpin) {
    if (!enabled_ || pattern.empty() || target.empty()) {
        return;
    }
    const auto now = currentTime();
    std::lock_guard<std::mutex> lock(mutex_);
    std::vector<std::string> patterns;
    patterns.push_back(stripKeySeparators(pattern));
    const std::string plainJianpin = stripKeySeparators(jianpin);
    if (!plainJianpin.empty() && plainJianpin != patterns.front()) {
        patterns.push_back(plainJianpin);
    }
    for (const auto &one : patterns) {
        if (one.empty()) {
            continue;
        }
        const std::string key = entryKey(one, target);
        pushSnapshotLocked(key, one, target);
        // 撤销后重新选择、重新拼装：该目标在所有键下的抑制到此为止。
        // 否则用户刚改回来，第一条仍被压下去。
        clearSuppressForTargetLocked(target);
        auto [iter, fresh] = entries_.try_emplace(key);
        Entry &entry = iter->second;
        if (fresh) {
            entry.pattern = one;
            entry.target = target;
            entry.first = now;
            entry.decayedAt = now;
        } else {
            // 先补上次结算以来的衰减，再累计本次。
            const double days =
                std::chrono::duration<double>(now - entry.decayedAt).count() /
                86400.0;
            if (entry.w > 0.0 && days > 0.0) {
                entry.w *= std::pow(0.5, days / config_.halfLifeDays);
            }
            entry.decayedAt = now;
        }
        // 整串拼装是强信号：与重打同档，覆盖此前的弱选择来源。
        entry.source = "assemble";
        ++entry.nEff;
        ++entry.sessions;
        entry.last = now;
        const double delta =
            config_.etaStrong * (1.0 - entry.w / config_.wMax);
        if (delta > 0.0) {
            entry.w = std::min(config_.wMax, entry.w + delta);
        }
        if (!app.empty()) {
            const std::string appKey = app + "\t" + entryKey(one, target);
            appDeleteStreak_.erase(appKey);
            auto [appIter, appFresh] = appEntries_.try_emplace(appKey);
            Entry &appEntry = appIter->second;
            if (appFresh) {
                appEntry.pattern = one;
                appEntry.target = target;
                appEntry.app = app;
                appEntry.first = now;
                appEntry.decayedAt = now;
            } else {
                const double days =
                    std::chrono::duration<double>(now - appEntry.decayedAt)
                        .count() / 86400.0;
                if (appEntry.w > 0.0 && days > 0.0) {
                    appEntry.w *=
                        std::pow(0.5, days / config_.halfLifeDays);
                }
                appEntry.decayedAt = now;
            }
            appEntry.source = "assemble";
            ++appEntry.nEff;
            ++appEntry.sessions;
            appEntry.last = now;
            const double appDelta =
                config_.etaStrong * (1.0 - appEntry.w / config_.wMaxApp);
            if (appDelta > 0.0) {
                appEntry.w = std::min(config_.wMaxApp, appEntry.w + appDelta);
            }
        }
    }
    applyPatternCapLocked();
    applyCapLocked();
    applyAppCapsLocked();
    rebuildIndexLocked();
    rebuildAppIndexLocked();
    requestWriteLocked();
}

void GlobalLearner::applyCorrectionLocked(const std::string &pattern,
                                          const std::string &target,
                                          const std::string &rejected,
                                          const std::string &app,
                                          std::chrono::system_clock::time_point now) {
    const std::string key = entryKey(pattern, target);
    pushSnapshotLocked(key, pattern, target);
    // 纠正后重新选回这个词：该目标在所有键下的抑制到此为止。
    clearSuppressForTargetLocked(target);
    auto [iter, fresh] = entries_.try_emplace(key);
    Entry &entry = iter->second;
    if (fresh) {
        entry.pattern = stripKeySeparators(pattern);
        entry.target = target;
        entry.first = now;
        entry.decayedAt = now;
    } else {
        const double days =
            std::chrono::duration<double>(now - entry.decayedAt).count() /
            86400.0;
        if (entry.w > 0.0 && days > 0.0) {
            entry.w *= std::pow(0.5, days / config_.halfLifeDays);
        }
        entry.decayedAt = now;
    }
    // 当场纠正是强信号：来源记 retype，与拼装同档，不被弱选择覆盖。
    entry.source = "retype";
    ++entry.nEff;
    ++entry.sessions;
    entry.last = now;
    const double delta = config_.etaStrong * (1.0 - entry.w / config_.wMax);
    if (delta > 0.0) {
        entry.w = std::min(config_.wMax, entry.w + delta);
    }
    applyPatternCapLocked();
    applyCapLocked();
    rebuildIndexLocked();
    // 撤回改选明确否掉了刚上屏的旧目标：给它记一条抑制，只降位不删除。
    // 旧目标的正向权重原样保留，重启后它仍在候选里，只是让位。
    // 退格重打没有否掉任何已上屏的词（rejected 为空），不写这条。
    if (!rejected.empty() && rejected != target) {
        const std::string rejectKey = entryKey(pattern, rejected);
        pushSnapshotLocked(rejectKey, pattern, rejected);
        auto &slot = suppress_[rejectKey];
        if (slot.pattern.empty()) {
            slot.pattern = stripKeySeparators(pattern);
            slot.target = rejected;
            slot.first = now;
            slot.source = std::string(kSuppressSource);
            slot.w = kSuppressWeight;
        } else {
            slot.w = std::max(slot.w, kSuppressWeight);
        }
        slot.last = now;
        slot.decayedAt = now;
        slot.nEff = 0;
        slot.sessions = 0;
    }
    if (!app.empty()) {
        const std::string appKey = app + "\t" + key;
        appDeleteStreak_.erase(appKey);
        auto [appIter, appFresh] = appEntries_.try_emplace(appKey);
        Entry &appEntry = appIter->second;
        if (appFresh) {
            appEntry.pattern = stripKeySeparators(pattern);
            appEntry.target = target;
            appEntry.app = app;
            appEntry.first = now;
            appEntry.decayedAt = now;
        } else {
            const double days =
                std::chrono::duration<double>(now - appEntry.decayedAt)
                    .count() / 86400.0;
            if (appEntry.w > 0.0 && days > 0.0) {
                appEntry.w *= std::pow(0.5, days / config_.halfLifeDays);
            }
            appEntry.decayedAt = now;
        }
        appEntry.source = "retype";
        ++appEntry.nEff;
        ++appEntry.sessions;
        appEntry.last = now;
        const double appDelta =
            config_.etaStrong * (1.0 - appEntry.w / config_.wMaxApp);
        if (appDelta > 0.0) {
            appEntry.w = std::min(config_.wMaxApp, appEntry.w + appDelta);
        }
    }
    // 记下这次当场纠正：同一会话结束结算时不再算一遍。
    corrected_.insert(key);
    applyAppCapsLocked();
    rebuildAppIndexLocked();
    requestWriteLocked();
}

void GlobalLearner::noteCorrection(const std::string &pattern,
                                   const std::string &target,
                                   const std::string &rejected,
                                   const std::string &app,
                                   const std::string &jianpin) {
    if (!enabled_ || pattern.empty() || target.empty()) {
        return;
    }
    const auto now = currentTime();
    std::lock_guard<std::mutex> lock(mutex_);
    std::vector<std::string> patterns;
    const auto addPattern = [&patterns](const std::string &raw) {
        const std::string clean = stripKeySeparators(raw);
        if (clean.empty()) {
            return;
        }
        if (std::find(patterns.begin(), patterns.end(), clean) ==
            patterns.end()) {
            patterns.push_back(clean);
        }
    };
    addPattern(pattern);
    addPattern(jianpin);
    // 改表前把新词侧旧状态存下来：1 秒内退格新词可整段恢复。
    CorrectionBackup backup;
    backup.valid = true;
    backup.app = app;
    backup.at = now;
    backup.historyBefore = history_.size();
    std::unordered_set<std::string> savedKeys;
    const auto saveSlot = [&](const std::string &key) {
        if (!savedKeys.insert(key).second) {
            return;
        }
        CorrectionBackup::Slot slot;
        slot.key = key;
        if (const auto iter = entries_.find(key); iter != entries_.end()) {
            slot.hadEntry = true;
            slot.entry = iter->second;
        }
        if (const auto iter = suppress_.find(key); iter != suppress_.end()) {
            slot.hadSuppress = true;
            slot.suppress = iter->second;
        }
        if (!app.empty()) {
            const std::string appKey = app + "\t" + key;
            if (const auto iter = appEntries_.find(appKey);
                iter != appEntries_.end()) {
                slot.hadApp = true;
                slot.appEntry = iter->second;
            }
            if (const auto iter = appDeleteStreak_.find(appKey);
                iter != appDeleteStreak_.end()) {
                slot.hadAppStreak = true;
                slot.appStreak = iter->second;
            }
        }
        backup.slots.push_back(std::move(slot));
    };
    for (const auto &one : patterns) {
        const std::string key = entryKey(one, target);
        saveSlot(key);
        CorrectionBackup::CorrectedFlag flag;
        flag.key = key;
        flag.had = corrected_.contains(key);
        backup.corrected.push_back(std::move(flag));
        if (!rejected.empty() && rejected != target) {
            saveSlot(entryKey(one, rejected));
        }
    }
    for (const auto &one : patterns) {
        applyCorrectionLocked(one, target, rejected, app, now);
    }
    backup.historyAfter = history_.size();
    lastCorrection_ = std::move(backup);
}

bool GlobalLearner::cancelLastCorrection() {
    if (!enabled_) {
        return false;
    }
    const auto now = currentTime();
    std::lock_guard<std::mutex> lock(mutex_);
    CorrectionBackup backup = std::move(lastCorrection_);
    lastCorrection_ = CorrectionBackup{};
    if (!backup.valid) {
        return false;
    }
    // 超过 1 秒或之后又写了别的学习：不回滚，免得盖掉更新的记录。
    if (now - backup.at > std::chrono::seconds(1)) {
        return false;
    }
    if (history_.size() != backup.historyAfter) {
        return false;
    }
    for (const auto &slot : backup.slots) {
        if (slot.hadEntry) {
            entries_[slot.key] = slot.entry;
        } else {
            entries_.erase(slot.key);
        }
        if (slot.hadSuppress) {
            suppress_[slot.key] = slot.suppress;
        } else {
            suppress_.erase(slot.key);
        }
        if (!backup.app.empty()) {
            const std::string appKey = backup.app + "\t" + slot.key;
            if (slot.hadApp) {
                appEntries_[appKey] = slot.appEntry;
            } else {
                appEntries_.erase(appKey);
            }
            if (slot.hadAppStreak) {
                appDeleteStreak_[appKey] = slot.appStreak;
            } else {
                appDeleteStreak_.erase(appKey);
            }
        }
    }
    for (const auto &flag : backup.corrected) {
        if (flag.had) {
            corrected_.insert(flag.key);
        } else {
            corrected_.erase(flag.key);
        }
    }
    if (history_.size() >= backup.historyBefore) {
        history_.resize(backup.historyBefore);
    }
    applyPatternCapLocked();
    applyCapLocked();
    applyAppCapsLocked();
    rebuildIndexLocked();
    rebuildAppIndexLocked();
    requestWriteLocked();
    return true;
}

void GlobalLearner::endSession(const std::vector<LearnedEdge> &edges) {
    if (!enabled_) {
        return;
    }
    const auto now = currentTime();
    std::lock_guard<std::mutex> lock(mutex_);
    // 每个 (pattern,target) 只压一层旧状态：本会话的重复边只计一次，
    // 撤销时按一次结算回滚。
    std::unordered_set<std::string> snapshotSeen;
    for (const auto &edge : edges) {
        if (edge.pattern.empty() || edge.target.empty()) {
            continue;
        }
        const std::string key = entryKey(edge.pattern, edge.target);
        if (!snapshotSeen.insert(key).second) {
            continue;
        }
        pushSnapshotLocked(key, edge.pattern, edge.target);
    }
    // 用户重新选回撤销过的词：抑制到此为止，按强信号正常累计。
    for (const auto &edge : edges) {
        if (!edge.pattern.empty() && !edge.target.empty()) {
            suppress_.erase(entryKey(edge.pattern, edge.target));
        }
    }
    if (edges.empty()) {
        return;
    }

    std::unordered_set<std::string> seen;
    std::unordered_set<std::string> touchedPatterns;
    std::vector<std::string> touched;
    for (const auto &edge : edges) {
        if (edge.pattern.empty() || edge.target.empty()) {
            continue;
        }
        const std::string key = entryKey(edge.pattern, edge.target);
        // 本会话每 (pattern,target) 只计一次。
        if (!seen.insert(key).second) {
            continue;
        }
        auto [iter, fresh] = entries_.try_emplace(key);
        Entry &entry = iter->second;
        if (fresh) {
            entry.pattern = stripKeySeparators(edge.pattern);
            entry.target = edge.target;
            entry.first = now;
            entry.decayedAt = now;
        } else {
            // 先把上次结算以来的衰减补上，再累计本次。
            const double days =
                std::chrono::duration<double>(now - entry.decayedAt).count() /
                86400.0;
            if (entry.w > 0.0 && days > 0.0) {
                entry.w *= std::pow(0.5, days / config_.halfLifeDays);
            }
            entry.decayedAt = now;
        }
        ++entry.nEff;
        ++entry.sessions;
        entry.last = now;
        if (isWeakSource(entry.source) && !isWeakSource(edge.source)) {
            entry.source = edge.source;
        } else if (entry.source.empty()) {
            entry.source = edge.source;
        }
        touched.push_back(key);
        touchedPatterns.insert(stripKeySeparators(edge.pattern));
    }
    if (touched.empty()) {
        return;
    }

    // 熵按 pattern 下各 target 的会话数分布算，含未达阈值的条目。
    std::unordered_map<std::string, std::vector<const Entry *>> groups;
    for (const auto &[key, entry] : entries_) {
        groups[entry.pattern].push_back(&entry);
    }
    std::unordered_map<std::string, double> confidence;
    for (const auto &pattern : touchedPatterns) {
        const auto iter = groups.find(pattern);
        if (iter == groups.end()) {
            continue;
        }
        std::size_t total = 0;
        for (const Entry *entry : iter->second) {
            total += entry->sessions;
        }
        if (total == 0) {
            continue;
        }
        double entropy = 0.0;
        for (const Entry *entry : iter->second) {
            if (entry->sessions == 0) {
                continue;
            }
            const double p = static_cast<double>(entry->sessions) /
                             static_cast<double>(total);
            entropy -= p * std::log2(p);
        }
        confidence[pattern] = 1.0 / (1.0 + entropy);
    }

    bool wrote = false;
    // 熵门控一旦不过，这个 pattern 之前学过的也不算：歧义变大就整串作废，
    // 否则先写的目标会一直留着，门控形同虚设。
    for (const auto &pattern : touchedPatterns) {
        const auto conf = confidence.find(pattern);
        if (conf != confidence.end() &&
            conf->second >= config_.minConfidence) {
            continue;
        }
        std::vector<std::string> doomed;
        for (const auto &[key, entry] : entries_) {
            if (entry.pattern == pattern) {
                doomed.push_back(key);
            }
        }
        for (const auto &key : doomed) {
            entries_.erase(key);
            wrote = true;
        }
    }

    for (const auto &key : touched) {
        const auto iter = entries_.find(key);
        if (iter == entries_.end()) {
            continue;
        }
        Entry &entry = iter->second;
        // 本进程里已按当场纠正入过表的键：结算不再重复记一遍。
        if (corrected_.contains(key)) {
            continue;
        }
        const auto conf = confidence.find(entry.pattern);
        if (conf == confidence.end()) {
            continue;
        }
        const bool weak = isWeakSource(entry.source);
        const std::size_t needN = weak ? config_.weakN : config_.strongN;
        const std::size_t needSessions =
            weak ? config_.weakSessions : config_.strongSessions;
        if (entry.nEff < needN || entry.sessions < needSessions) {
            continue;
        }
        if (conf->second < config_.minConfidence) {
            continue;
        }
        const double eta = weak ? config_.etaWeak : config_.etaStrong;
        const double delta =
            eta * conf->second * (1.0 - entry.w / config_.wMax);
        if (delta <= 0.0) {
            continue;
        }
        entry.w = std::min(config_.wMax, entry.w + delta);
        wrote = true;
    }
    // 应用层强信号：同一条 edge 带 app 时同步写入应用桶。
    std::unordered_set<std::string> seenApp;
    for (const auto &edge : edges) {
        if (edge.app.empty() || edge.pattern.empty() ||
            edge.target.empty()) {
            continue;
        }
        const std::string appKey =
            edge.app + "\t" + entryKey(edge.pattern, edge.target);
        if (!seenApp.insert(appKey).second) {
            continue;
        }
        auto [iter, fresh] = appEntries_.try_emplace(appKey);
        Entry &entry = iter->second;
        if (fresh) {
            entry.pattern = stripKeySeparators(edge.pattern);
            entry.target = edge.target;
            entry.app = edge.app;
            entry.first = now;
            entry.decayedAt = now;
        } else {
            const double days =
                std::chrono::duration<double>(now - entry.decayedAt).count() /
                86400.0;
            if (entry.w > 0.0 && days > 0.0) {
                entry.w *= std::pow(0.5, days / config_.halfLifeDays);
            }
            entry.decayedAt = now;
        }
        ++entry.nEff;
        ++entry.sessions;
        entry.last = now;
        if (isWeakSource(entry.source) &&
            !isWeakSource(edge.source)) {
            entry.source = edge.source;
        } else if (entry.source.empty()) {
            entry.source = edge.source;
        }
        const double eta =
            isWeakSource(edge.source) ? config_.etaWeak : config_.etaStrong;
        const double delta = eta * (1.0 - entry.w / config_.wMaxApp);
        if (delta > 0.0) {
            entry.w = std::min(config_.wMaxApp, entry.w + delta);
            wrote = true;
        }
    }
    applyCapLocked();
    applyAppCapsLocked();
    rebuildIndexLocked();
    rebuildAppIndexLocked();
    // 本会话的纠正已经结清：清掉标记，下一段会话仍可正常结算。
    corrected_.clear();
    if (wrote) {
        requestWriteLocked();
    }
}

void GlobalLearner::decay(std::chrono::system_clock::time_point now) {
    if (!enabled_) {
        return;
    }
    std::lock_guard<std::mutex> lock(mutex_);
    bool changed = false;
    for (auto &[key, entry] : entries_) {
        if (entry.w <= 0.0) {
            continue;
        }
        const double days =
            std::chrono::duration<double>(now - entry.decayedAt).count() /
            86400.0;
        if (days <= 0.0) {
            continue;
        }
        entry.w *= std::pow(0.5, days / config_.halfLifeDays);
        entry.decayedAt = now;
        changed = true;
    }
    for (auto &[key, entry] : appEntries_) {
        if (entry.w <= 0.0) {
            continue;
        }
        const double days =
            std::chrono::duration<double>(now - entry.decayedAt).count() /
            86400.0;
        if (days <= 0.0) {
            continue;
        }
        entry.w *= std::pow(0.5, days / config_.halfLifeDays);
        entry.decayedAt = now;
        changed = true;
    }
    // 抑制表同一套半衰期；缩到地板以下的条目直接丢掉。
    for (auto iter = suppress_.begin(); iter != suppress_.end();) {
        Entry &entry = iter->second;
        const double days =
            std::chrono::duration<double>(now - entry.decayedAt).count() /
            86400.0;
        if (days > 0.0) {
            entry.w *= std::pow(0.5, days / config_.halfLifeDays);
            entry.decayedAt = now;
            changed = true;
        }
        if (entry.w < kSuppressFloor) {
            iter = suppress_.erase(iter);
            changed = true;
        } else {
            ++iter;
        }
    }
    if (changed) {
        rebuildIndexLocked();
        rebuildAppIndexLocked();
        requestWriteLocked();
    }
}

std::size_t GlobalLearner::size() const {
    std::lock_guard<std::mutex> lock(mutex_);
    std::size_t count = 0;
    for (const auto &[key, entry] : entries_) {
        if (entry.w > 0.0) {
            ++count;
        }
    }
    return count;
}

std::size_t GlobalLearner::historySize() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return history_.size();
}

std::vector<UndoPreview>
GlobalLearner::undoHistory(std::size_t limit) const {
    std::vector<UndoPreview> out;
    if (!enabled_ || limit == 0) {
        return out;
    }
    std::lock_guard<std::mutex> lock(mutex_);
    out.reserve(std::min(limit, history_.size()));
    // 尾部是栈顶，从后往前给，第一条就是下一次 undo 会回滚的快照。
    for (auto iter = history_.rbegin();
         iter != history_.rend() && out.size() < limit; ++iter) {
        UndoPreview row;
        row.pattern = iter->pattern;
        row.target = iter->target;
        row.existed = iter->existed;
        row.w = iter->existed ? iter->entry.w : 0.0;
        row.hadSuppress = iter->hadSuppress;
        row.suppressW = iter->hadSuppress ? iter->suppress.w : 0.0;
        out.push_back(std::move(row));
    }
    return out;
}

std::string GlobalLearner::path() const { return path_.string(); }

std::string GlobalLearner::appPath() const { return appPath_.string(); }

double GlobalLearner::layerStep(LearnScope scope) const {
    switch (scope) {
    case LearnScope::Context:
        return config_.stepCtx;
    case LearnScope::App:
        return config_.stepApp;
    case LearnScope::Global:
        return config_.stepGlobal;
    }
    return config_.stepGlobal;
}

double GlobalLearner::layerK(LearnScope scope) const {
    switch (scope) {
    case LearnScope::Context:
        return config_.kCtx;
    case LearnScope::App:
        return config_.kApp;
    case LearnScope::Global:
        return config_.kGlobal;
    }
    return config_.kGlobal;
}

double GlobalLearner::layerWeight(LearnScope scope) const {
    switch (scope) {
    case LearnScope::Context:
        return config_.wCtx;
    case LearnScope::App:
        return config_.wApp;
    case LearnScope::Global:
        return config_.wGlobal;
    }
    return config_.wGlobal;
}

double GlobalLearner::layerWMax(LearnScope scope) const {
    switch (scope) {
    case LearnScope::Context:
        return config_.wMaxCtx;
    case LearnScope::App:
        return config_.wMaxApp;
    case LearnScope::Global:
        return config_.wMaxGlobal;
    }
    return config_.wMaxGlobal;
}

std::size_t GlobalLearner::suppressCount() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return suppress_.size();
}

int GlobalLearner::promotionLevel(const std::string &pattern,
                                  const std::string &target) const {
    std::lock_guard<std::mutex> lock(mutex_);
    const auto iter = entries_.find(entryKey(pattern, target));
    if (iter == entries_.end() || iter->second.w <= 0.0) {
        return 0;
    }
    const Entry &entry = iter->second;
    // 整串拼装是用户亲手分几次选出来的最终结果，一次就提位。
    if (entry.source == "assemble") {
        return 2;
    }
    // 只有跨会话攒下来的选择才提位。迁移数据走原有打分，
    // 免得一次导入就把候选序整个翻掉。
    // 重打 / 撤回是用户当场纠正：同一串再打就该回到前面。
    // 纠正在 noteCorrection 里当场按强信号入表，一次就够进前 2。
    if (entry.source == "retype" || entry.source == "retract") {
        return entry.sessions >= 2 ? 2 : 1;
    }
    // 全拼转记到简拼的授权：一次就够进前 2，不置顶。
    if (entry.source == "sibling") {
        return entry.sessions >= 2 ? 2 : 1;
    }
    if (entry.source != kSelectSource && entry.source != "fuzzy" &&
        entry.source != "typo") {
        return 0;
    }
    // 一次干净选择就进前 2，不用等跨会话攒够 3 次；
    // 跨 5 个会话继续确认后置顶。下一条仍是排序挪位，不写 retop。
    if (entry.sessions >= 5) {
        return 2;
    }
    return 1;
}

std::optional<LearnedRecord>
GlobalLearner::find(const std::string &pattern,
                    const std::string &target) const {
    std::lock_guard<std::mutex> lock(mutex_);
    const auto iter = entries_.find(entryKey(pattern, target));
    if (iter == entries_.end() || iter->second.w <= 0.0) {
        return std::nullopt;
    }
    const Entry &entry = iter->second;
    LearnedRecord record;
    record.pattern = entry.pattern;
    record.target = entry.target;
    record.w = entry.w;
    record.nEff = entry.nEff;
    record.sessions = entry.sessions;
    record.picks = entry.picks;
    record.first = formatIso(entry.first);
    record.last = formatIso(entry.last);
    record.source = entry.source;
    return record;
}

std::vector<LearnedRecord> GlobalLearner::listEntries() const {
    std::lock_guard<std::mutex> lock(mutex_);
    std::vector<LearnedRecord> out;
    out.reserve(entries_.size());
    for (const auto &[key, entry] : entries_) {
        if (entry.w <= 0.0) {
            continue;
        }
        LearnedRecord record;
        record.pattern = entry.pattern;
        record.target = entry.target;
        record.w = entry.w;
        record.nEff = entry.nEff;
        record.sessions = entry.sessions;
        record.picks = entry.picks;
        record.first = formatIso(entry.first);
        record.last = formatIso(entry.last);
        record.source = entry.source;
        out.push_back(std::move(record));
    }
    std::sort(out.begin(), out.end(),
              [](const LearnedRecord &a, const LearnedRecord &b) {
                  if (a.w != b.w) {
                      return a.w > b.w;
                  }
                  if (a.pattern != b.pattern) {
                      return a.pattern < b.pattern;
                  }
                  return a.target < b.target;
              });
    return out;
}

std::vector<LearnedRecord> GlobalLearner::listSuppressions() const {
    std::lock_guard<std::mutex> lock(mutex_);
    std::vector<LearnedRecord> out;
    out.reserve(suppress_.size());
    for (const auto &[key, entry] : suppress_) {
        if (entry.w <= 0.0) {
            continue;
        }
        LearnedRecord record;
        record.pattern = entry.pattern;
        record.target = entry.target;
        record.w = entry.w;
        record.nEff = entry.nEff;
        record.sessions = entry.sessions;
        record.picks = entry.picks;
        record.first = formatIso(entry.first);
        record.last = formatIso(entry.last);
        record.source = entry.source;
        out.push_back(std::move(record));
    }
    std::sort(out.begin(), out.end(),
              [](const LearnedRecord &a, const LearnedRecord &b) {
                  if (a.w != b.w) {
                      return a.w > b.w;
                  }
                  if (a.pattern != b.pattern) {
                      return a.pattern < b.pattern;
                  }
                  return a.target < b.target;
              });
    return out;
}

std::optional<LearnedRecord>
GlobalLearner::findApp(const std::string &app, const std::string &pattern,
                       const std::string &target) const {
    if (app.empty()) {
        return std::nullopt;
    }
    std::lock_guard<std::mutex> lock(mutex_);
    const std::string key = app + "\t" + entryKey(pattern, target);
    const auto iter = appEntries_.find(key);
    if (iter == appEntries_.end() || iter->second.w <= 0.0) {
        return std::nullopt;
    }
    const Entry &entry = iter->second;
    LearnedRecord record;
    record.pattern = entry.pattern;
    record.target = entry.target;
    record.w = entry.w;
    record.nEff = entry.nEff;
    record.sessions = entry.sessions;
    record.picks = entry.picks;
    record.first = formatIso(entry.first);
    record.last = formatIso(entry.last);
    record.source = entry.source;
    record.scope = "app";
    record.app = entry.app;
    return record;
}

std::vector<std::string>
GlobalLearner::targetsForApp(const std::string &app,
                             std::string_view pattern) const {
    std::lock_guard<std::mutex> lock(mutex_);
    std::vector<std::string> out;
    const auto iter =
        appByPattern_.find(app + "\t" + stripKeySeparators(pattern));
    if (iter == appByPattern_.end()) {
        return out;
    }
    for (const auto &key : iter->second) {
        const auto entry = appEntries_.find(key);
        if (entry == appEntries_.end() || entry->second.w <= 0.0) {
            continue;
        }
        out.push_back(entry->second.target);
    }
    return out;
}

int GlobalLearner::promotionLevelApp(const std::string &app,
                                     const std::string &pattern,
                                     const std::string &target) const {
    if (app.empty()) {
        return 0;
    }
    std::lock_guard<std::mutex> lock(mutex_);
    const std::string key = app + "\t" + entryKey(pattern, target);
    const auto iter = appEntries_.find(key);
    if (iter == appEntries_.end() || iter->second.w <= 0.0) {
        return 0;
    }
    const Entry &entry = iter->second;
    if (entry.source == "assemble") {
        return 2;
    }
    if (entry.source == "retype" || entry.source == "retract") {
        return entry.sessions >= 2 ? 2 : 1;
    }
    if (entry.source == "sibling") {
        return entry.sessions >= 2 ? 2 : 1;
    }
    if (entry.source != kSelectSource && entry.source != "fuzzy" &&
        entry.source != "typo") {
        return 0;
    }
    // 应用层比全局更快：一次干净选择进前 2，跨 3 个会话置顶。
    if (entry.sessions >= 3) {
        return 2;
    }
    return 1;
}

std::vector<LearnedRecord>
GlobalLearner::listAppEntries(const std::string &app) const {
    std::lock_guard<std::mutex> lock(mutex_);
    std::vector<LearnedRecord> out;
    for (const auto &[key, entry] : appEntries_) {
        (void)key;
        if (entry.w <= 0.0 || (!app.empty() && entry.app != app)) {
            continue;
        }
        LearnedRecord record;
        record.pattern = entry.pattern;
        record.target = entry.target;
        record.w = entry.w;
        record.nEff = entry.nEff;
        record.sessions = entry.sessions;
        record.picks = entry.picks;
        record.first = formatIso(entry.first);
        record.last = formatIso(entry.last);
        record.source = entry.source;
        record.scope = "app";
        record.app = entry.app;
        out.push_back(std::move(record));
    }
    std::sort(out.begin(), out.end(),
              [](const LearnedRecord &a, const LearnedRecord &b) {
                  if (a.w != b.w) {
                      return a.w > b.w;
                  }
                  if (a.app != b.app) {
                      return a.app < b.app;
                  }
                  if (a.pattern != b.pattern) {
                      return a.pattern < b.pattern;
                  }
                  return a.target < b.target;
              });
    return out;
}

std::string GlobalLearner::dumpApp() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return appSnapshotLocked();
}

std::vector<LearnedRecord> GlobalLearner::belowFloor(double floor) const {
    const auto now = currentTime();
    std::lock_guard<std::mutex> lock(mutex_);
    std::vector<LearnedRecord> out;
    out.reserve(entries_.size());
    for (const auto &[key, entry] : entries_) {
        if (entry.w <= 0.0) {
            continue;
        }
        // 只算到此刻的衰减值，不回写内存。
        const double days =
            std::chrono::duration<double>(now - entry.decayedAt).count() /
            86400.0;
        const double w = days > 0.0
                             ? entry.w * std::pow(0.5, days / config_.halfLifeDays)
                             : entry.w;
        if (w >= floor) {
            continue;
        }
        LearnedRecord record;
        record.pattern = entry.pattern;
        record.target = entry.target;
        record.w = w;
        record.nEff = entry.nEff;
        record.sessions = entry.sessions;
        record.picks = entry.picks;
        record.first = formatIso(entry.first);
        record.last = formatIso(entry.last);
        record.source = entry.source;
        out.push_back(std::move(record));
    }
    std::sort(out.begin(), out.end(),
              [](const LearnedRecord &a, const LearnedRecord &b) {
                  if (a.w != b.w) {
                      return a.w < b.w;
                  }
                  if (a.pattern != b.pattern) {
                      return a.pattern < b.pattern;
                  }
                  return a.target < b.target;
              });
    return out;
}

std::size_t GlobalLearner::pruneBelow(double floor) {
    if (!enabled_) {
        return 0;
    }
    const auto now = currentTime();
    std::unique_lock<std::mutex> lock(mutex_);
    std::vector<std::string> doomed;
    for (const auto &[key, entry] : entries_) {
        if (entry.w <= 0.0) {
            continue;
        }
        const double days =
            std::chrono::duration<double>(now - entry.decayedAt).count() /
            86400.0;
        const double w = days > 0.0
                             ? entry.w * std::pow(0.5, days / config_.halfLifeDays)
                             : entry.w;
        if (w < floor) {
            doomed.push_back(key);
        }
    }
    if (doomed.empty()) {
        // 一条都不删就不碰盘。
        return 0;
    }
    // 只删这些键；保留条目的 w / first / last / source 原样不动，
    // 也不走 applyCapLocked，免得顺带淘汰别的条目。
    for (const auto &key : doomed) {
        entries_.erase(key);
    }
    rebuildIndexLocked();
    if (!running_) {
        dirty_ = false;
        lock.unlock();
        writeNow();
        return doomed.size();
    }
    dirty_ = true;
    cv_.notify_one();
    // 与 undo 一样，等这次写完再返回，调用方随后读到的一定是新盘。
    cv_.wait(lock, [this] { return !dirty_ && !writing_; });
    return doomed.size();
}

std::size_t GlobalLearner::badLineCount() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return badLines_;
}

const char *GlobalLearner::loadSource() const {
    std::lock_guard<std::mutex> lock(mutex_);
    switch (loadSource_) {
        case 'm':
            return "main";
        case 'b':
            return "bak";
        default:
            return "none";
    }
}

bool GlobalLearner::reload() {
    if (path_.empty()) {
        return true;
    }
    // 一份权重文件的解析结果。opened=false 表示打不开，readError 表示读到一半出错。
    struct ParsedWeights {
        bool opened = false;
        bool readError = false;
        std::size_t bad = 0;
        std::vector<std::string> badLines;
        std::unordered_map<std::string, Entry> entries;
        std::unordered_map<std::string, Entry> suppress;
    };
    const auto parse = [this](const std::filesystem::path &file) {
        ParsedWeights out;
        std::ifstream input(file);
        if (!input) {
            return out;
        }
        out.opened = true;
        std::string line;
        while (std::getline(input, line)) {
            if (!line.empty() && line.back() == '\r') {
                line.pop_back();
            }
            if (line.empty() || line.front() == '#') {
                continue;
            }
            Entry entry;
            if (!parseRowLocked(line, entry)) {
                ++out.bad;
                out.badLines.push_back(line);
                continue;
            }
            const std::string key = entryKey(entry.pattern, entry.target);
            // 旧文件里同一条可能有两种写法（`ji'an` 与 `jian`）。归一后
            // 撞到同一个键就并成一条：次数取大，首末时间保留最宽的范围。
            auto merge = [&key](std::unordered_map<std::string, Entry> &table,
                                Entry incoming) {
                auto [iter, fresh] =
                    table.try_emplace(key, std::move(incoming));
                if (fresh) {
                    return;
                }
                Entry &kept = iter->second;
                if (incoming.nEff > kept.nEff) {
                    kept.nEff = incoming.nEff;
                    kept.picks = incoming.picks;
                }
                kept.sessions = std::max(kept.sessions, incoming.sessions);
                kept.w = std::max(kept.w, incoming.w);
                // 强来源优先：拼装与重打比选择更能代表用户意图，
                // 合并后不该因为撞键顺序丢掉提位资格。
                if (isWeakSource(kept.source) &&
                    !isWeakSource(incoming.source)) {
                    kept.source = incoming.source;
                }
                if (incoming.first < kept.first) {
                    kept.first = incoming.first;
                }
                if (incoming.last > kept.last) {
                    kept.last = incoming.last;
                    kept.decayedAt = incoming.last;
                }
            };
            if (isSuppressSource(entry.source)) {
                if (entry.w >= kSuppressFloor) {
                    merge(out.suppress, std::move(entry));
                }
            } else {
                merge(out.entries, std::move(entry));
            }
        }
        if (!input.eof() && input.bad()) {
            out.readError = true;
        }
        return out;
    };

    ParsedWeights main = parse(path_);
    if (main.readError) {
        return false;
    }
    // 只有「主文件打不开」或「主文件非空却一条合法行都没有」才回退。
    // 主文件有 ≥1 条合法行时一律用主文件，坏行只计数，不拿旧备份盖新数据。
    const bool mainEmpty = main.entries.empty() && main.suppress.empty();
    const bool useBak = !main.opened || (mainEmpty && main.bad > 0);
    char source = main.opened && !useBak ? 'm' : '\0';
    if (useBak) {
        ParsedWeights bak = parse(path_.string() + ".bak");
        // 备份也得真能交出数据：一条合法行都没有的 .bak 与「没有备份」等价，
        // 这时报 "bak" 会让 doctor 说「当前用的是 .bak（0 条）」并把人往坏文件上引。
        const bool bakUsable =
            bak.opened && !bak.readError && !(bak.entries.empty() && bak.suppress.empty());
        if (bakUsable) {
            main = std::move(bak);
            source = 'b';
        } else {
            // 备份也没有、或者也一条合法行都没有：这次算没读到数据，主文件里的坏行照记。
            source = '\0';
        }
    }
    // 应用层桶独立文件 learning/app-weights.tsv；不存在当空表。
    std::unordered_map<std::string, Entry> appEntries;
    std::size_t appBad = 0;
    if (!appPath_.empty()) {
        std::ifstream appInput(appPath_);
        std::string line;
        while (std::getline(appInput, line)) {
            if (!line.empty() && line.back() == '\r') {
                line.pop_back();
            }
            if (line.empty() || line.front() == '#') {
                continue;
            }
            Entry entry;
            if (!parseAppRowLocked(line, entry)) {
                ++appBad;
                continue;
            }
            const std::string key =
                entry.app + "\t" + entryKey(entry.pattern, entry.target);
            auto [iter, fresh] = appEntries.try_emplace(key, Entry{});
            if (fresh) {
                iter->second = std::move(entry);
                continue;
            }
            Entry &kept = iter->second;
            if (entry.nEff > kept.nEff) {
                kept.nEff = entry.nEff;
                kept.picks = entry.picks;
            }
            kept.sessions = std::max(kept.sessions, entry.sessions);
            kept.w = std::max(kept.w, entry.w);
            if (isWeakSource(kept.source) && !isWeakSource(entry.source)) {
                kept.source = entry.source;
            }
            if (entry.first < kept.first) {
                kept.first = entry.first;
            }
            if (entry.last > kept.last) {
                kept.last = entry.last;
                kept.decayedAt = entry.last;
            }
        }
    }
    std::deque<Snapshot> journal = loadJournal();
    std::string fallbackDisk;
    if (source == 'b') {
        // 回退时主文件的原始字节，写盘前拿来判它有没有被外部换掉。
        bool readOk = false;
        const std::string raw = readWholeFile(path_, readOk);
        if (readOk) {
            fallbackDisk = raw;
        }
    }
    {
        std::lock_guard<std::mutex> lock(mutex_);
        entries_ = std::move(main.entries);
        suppress_ = std::move(main.suppress);
        appEntries_ = std::move(appEntries);
        appDeleteStreak_.clear();
        // 撤销栈跟着权重一起换：读回盘上最新的快照，旧快照没有意义了。
        history_ = std::move(journal);
        badLines_ = main.bad + appBad;
        loadSource_ = source;
        fellBack_ = source == 'b';
        fallbackDisk_ = std::move(fallbackDisk);
        commits_ = 0;
        corrected_.clear();
        lastCorrection_ = CorrectionBackup{};
        rebuildIndexLocked();
        rebuildAppIndexLocked();
        // 读盘成功：以这次读到的规范正文为同步基线。读不出的坏行也记下，
        // 它们是本机已知的行，合并时不再当作外部新增。
        syncedDisk_ = snapshotLocked();
        syncedAppDisk_ = appSnapshotLocked();
        syncedBad_ = std::move(main.badLines);
    }
    return true;
}

std::vector<std::string>
GlobalLearner::targets(std::string_view pattern) const {
    std::lock_guard<std::mutex> lock(mutex_);
    std::vector<std::string> out;
    const auto iter = byPattern_.find(stripKeySeparators(pattern));
    if (iter == byPattern_.end()) {
        return out;
    }
    out.reserve(iter->second.size());
    for (const auto &key : iter->second) {
        const auto entry = entries_.find(key);
        if (entry == entries_.end() || entry->second.w <= 0.0) {
            continue;
        }
        out.push_back(entry->second.target);
    }
    return out;
}

/// 按 pattern 归组，组内按 w 降序；w 相同的按 target 排，保证结果稳定。
void GlobalLearner::rebuildIndexLocked() {
    byPattern_.clear();
    for (const auto &[key, entry] : entries_) {
        if (entry.w <= 0.0) {
            continue;
        }
        byPattern_[entry.pattern].push_back(key);
    }
    for (auto &[pattern, keys] : byPattern_) {
        std::sort(keys.begin(), keys.end(), [this](const std::string &a,
                                                   const std::string &b) {
            const Entry &ea = entries_.at(a);
            const Entry &eb = entries_.at(b);
            if (ea.w != eb.w) {
                return ea.w > eb.w;
            }
            return ea.target < eb.target;
        });
    }
}

void GlobalLearner::rebuildAppIndexLocked() {
    appByPattern_.clear();
    for (const auto &[key, entry] : appEntries_) {
        if (entry.w <= 0.0) {
            continue;
        }
        appByPattern_[entry.app + "\t" + entry.pattern].push_back(key);
    }
    for (auto &[key, keys] : appByPattern_) {
        (void)key;
        std::sort(keys.begin(), keys.end(),
                  [this](const std::string &a, const std::string &b) {
                      const Entry &ea = appEntries_.at(a);
                      const Entry &eb = appEntries_.at(b);
                      if (ea.w != eb.w) {
                          return ea.w > eb.w;
                      }
                      return ea.target < eb.target;
                  });
    }
}

void GlobalLearner::applyAppCapsLocked() {
    std::unordered_map<std::string, std::vector<std::string>> groups;
    for (const auto &[key, entry] : appEntries_) {
        if (entry.w > 0.0) {
            groups[entry.app + "\t" + entry.pattern].push_back(key);
        }
    }
    const std::size_t limit = config_.maxTargetsPerPattern;
    for (auto &[group, keys] : groups) {
        (void)group;
        if (keys.size() <= limit) {
            continue;
        }
        std::sort(keys.begin(), keys.end(),
                  [this](const std::string &a, const std::string &b) {
                      const Entry &ea = appEntries_.at(a);
                      const Entry &eb = appEntries_.at(b);
                      if (ea.w != eb.w) {
                          return ea.w > eb.w;
                      }
                      return ea.last > eb.last;
                  });
        for (std::size_t i = limit; i < keys.size(); ++i) {
            appEntries_.erase(keys[i]);
        }
    }
    // 应用层总条目上限与全局一致，按 last 淘汰最旧的。
    if (appEntries_.size() > config_.maxEntries) {
        std::vector<std::pair<std::chrono::system_clock::time_point,
                              std::string>>
            live;
        for (const auto &[key, entry] : appEntries_) {
            if (entry.w > 0.0) {
                live.emplace_back(entry.last, key);
            }
        }
        if (live.size() > config_.maxEntries) {
            std::sort(live.begin(), live.end(),
                      [](const auto &a, const auto &b) {
                          return a.first < b.first;
                      });
            const std::size_t excess = live.size() - config_.maxEntries;
            for (std::size_t i = 0; i < excess; ++i) {
                appEntries_.erase(live[i].second);
            }
        }
    }
}

void GlobalLearner::run() {
    std::unique_lock<std::mutex> lock(mutex_);
    for (;;) {
        cv_.wait(lock, [this] { return stopping_ || dirty_; });
        if (!dirty_) {
            if (stopping_) {
                break;
            }
            continue;
        }
        dirty_ = false;
        writing_ = true;
        // local 是本次要写的本地正文，也作为下一次合并的基线：合并结果里
        // 从盘上补进来的行没有进内存，拿合并结果当基线会把它们当成
        // 「本地删除」，下一轮就被删掉。
        const std::string local = snapshotLocked();
        std::string text = mergeWithDiskLocked(local);
        const std::string appLocal = appSnapshotLocked();
        std::string journal = journalLocked();
        lock.unlock();
        // 先写撤销栈再写权重：两份文件各自原子，顺序固定。
        writeJournal(journal);
        const bool wrote = writeFile(text);
        const bool appWrote = writeAppFile(appLocal);
        lock.lock();
        if (wrote) {
            syncedDisk_ = local;
            fellBack_ = false;
            fallbackDisk_.clear();
        }
        if (appWrote) {
            syncedAppDisk_ = appLocal;
        }
        writing_ = false;
        cv_.notify_all();
        if (stopping_) {
            break;
        }
    }
}

std::string GlobalLearner::serializeEntry(const Entry &entry) {
    std::string out;
    char number[32];
    std::snprintf(number, sizeof(number), "%.4f", entry.w);
    out += entry.pattern;
    out += '\t';
    out += entry.target;
    out += '\t';
    out += number;
    out += '\t';
    out += std::to_string(entry.nEff);
    out += '\t';
    out += std::to_string(entry.sessions);
    out += '\t';
    out += formatIso(entry.first);
    out += '\t';
    out += formatIso(entry.last);
    out += '\t';
    out += entry.source;
    out += '\t';
    out += std::to_string(entry.picks);
    out += '\n';
    return out;
}

std::string GlobalLearner::serializeAppEntry(const Entry &entry) {
    std::string out;
    char number[32];
    std::snprintf(number, sizeof(number), "%.4f", entry.w);
    out += entry.app;
    out += '\t';
    out += entry.pattern;
    out += '\t';
    out += entry.target;
    out += '\t';
    out += number;
    out += '\t';
    out += std::to_string(entry.nEff);
    out += '\t';
    out += std::to_string(entry.sessions);
    out += '\t';
    out += formatIso(entry.first);
    out += '\t';
    out += formatIso(entry.last);
    out += '\t';
    out += entry.source;
    out += '\t';
    out += std::to_string(entry.picks);
    out += '\n';
    return out;
}

std::string GlobalLearner::serializeAppTable(
    const std::unordered_map<std::string, Entry> &table) {
    std::string out;
    std::vector<const Entry *> rows;
    rows.reserve(table.size());
    for (const auto &[key, entry] : table) {
        (void)key;
        if (entry.w > 0.0) {
            rows.push_back(&entry);
        }
    }
    std::sort(rows.begin(), rows.end(),
              [](const Entry *a, const Entry *b) {
                  if (a->app != b->app) {
                      return a->app < b->app;
                  }
                  if (a->pattern != b->pattern) {
                      return a->pattern < b->pattern;
                  }
                  return a->target < b->target;
              });
    for (const Entry *entry : rows) {
        out += serializeAppEntry(*entry);
    }
    return out;
}

bool GlobalLearner::parseAppRowLocked(const std::string &line,
                                      Entry &entry) const {
    const auto fields = splitTabs(line);
    // app pattern target w nEff sessions first last source picks
    if (fields.size() != 10) {
        return false;
    }
    entry = Entry{};
    entry.app = fields[0];
    entry.pattern = stripKeySeparators(fields[1]);
    entry.target = fields[2];
    try {
        entry.w = std::stod(fields[3]);
        entry.nEff = static_cast<std::size_t>(std::stoull(fields[4]));
        entry.sessions = static_cast<std::size_t>(std::stoull(fields[5]));
        entry.picks = static_cast<std::size_t>(std::stoull(fields[9]));
    } catch (...) {
        return false;
    }
    entry.first = parseIso(fields[6]);
    entry.last = parseIso(fields[7]);
    entry.decayedAt = entry.last;
    entry.source = fields[8];
    return !entry.app.empty() && !entry.pattern.empty() &&
           !entry.target.empty() && entry.w > 0.0;
}

std::string GlobalLearner::serializeTable(
    const std::unordered_map<std::string, Entry> &table) {
    std::string out;
    std::vector<const Entry *> rows;
    rows.reserve(table.size());
    for (const auto &[key, entry] : table) {
        if (entry.w > 0.0) {
            rows.push_back(&entry);
        }
    }
    std::sort(rows.begin(), rows.end(),
              [](const Entry *a, const Entry *b) {
                  if (a->pattern != b->pattern) {
                      return a->pattern < b->pattern;
                  }
                  return a->target < b->target;
              });
    for (const Entry *entry : rows) {
        out += serializeEntry(*entry);
    }
    return out;
}

std::string GlobalLearner::serializeTables(
    const std::unordered_map<std::string, Entry> &entries,
    const std::unordered_map<std::string, Entry> &suppress) {
    std::string out = serializeTable(entries);
    out += serializeTable(suppress);
    return out;
}

std::string GlobalLearner::snapshotLocked() const {
    return serializeTables(entries_, suppress_);
}

std::string GlobalLearner::appSnapshotLocked() const {
    return "# huixin-app-weights v1\n" + serializeAppTable(appEntries_);
}

bool GlobalLearner::parseRowLocked(const std::string &line,
                                   Entry &entry) const {
    const auto fields = splitTabs(line);
    if (fields.size() != kColumns && fields.size() != kColumnsWithPicks) {
        return false;
    }
    entry = Entry{};
    entry.pattern = stripKeySeparators(fields[0]);
    entry.target = fields[1];
    try {
        entry.w = std::stod(fields[2]);
        entry.nEff = static_cast<std::size_t>(std::stoull(fields[3]));
        entry.sessions = static_cast<std::size_t>(std::stoull(fields[4]));
        if (fields.size() == kColumnsWithPicks) {
            entry.picks = static_cast<std::size_t>(std::stoull(fields[8]));
        }
    } catch (...) {
        return false;
    }
    entry.first = parseIso(fields[5]);
    entry.last = parseIso(fields[6]);
    entry.decayedAt = entry.last;
    entry.source = fields[7];
    return !entry.pattern.empty() && !entry.target.empty() &&
           entry.w > 0.0;
}

std::string GlobalLearner::mergeWithDiskLocked(const std::string &local) const {
    if (path_.empty()) {
        return local;
    }
    if (fellBack_) {
        // 这次读盘来自 .bak，盘上的主文件整份是坏行。拿它当合并基线，
        // 回退回来的条目会被当成「本地删过」写没。主文件没被外部换掉时
        // 直接写内存这份，坏行随之清掉；换了就照常合并，别盖掉别人的改动。
        bool readOk = false;
        const std::string disk = readWholeFile(path_, readOk);
        if (readOk && disk == fallbackDisk_) {
            return local;
        }
    }
    bool readOk = false;
    const std::string disk = readWholeFile(path_, readOk);
    if (!readOk) {
        // 盘读不动（存在但打不开）：宁可写本地，也别丢这次的改动。
        return local;
    }
    if (disk == syncedDisk_) {
        // 盘没被外部改过：原样写本地，字节与以前一致。
        return local;
    }
    // 三张表：key 带表前缀，正向与抑制同键互不覆盖。
    struct RowSet {
        std::unordered_map<std::string, Entry> rows;
        std::vector<std::string> bad;
    };
    const auto collect = [this](std::string_view text) {
        RowSet set;
        std::istringstream input{std::string(text)};
        std::string line;
        while (std::getline(input, line)) {
            if (!line.empty() && line.back() == '\r') {
                line.pop_back();
            }
            if (line.empty() || line.front() == '#') {
                continue;
            }
            Entry entry;
            if (!parseRowLocked(line, entry)) {
                set.bad.push_back(line);
                continue;
            }
            const std::string key =
                (isSuppressSource(entry.source) ? std::string("S\t")
                                                : std::string("P\t")) +
                entryKey(entry.pattern, entry.target);
            set.rows.emplace(key, std::move(entry));
        }
        return set;
    };
    const RowSet base = collect(syncedDisk_);
    const RowSet mine = collect(local);
    const RowSet theirs = collect(disk);

    // 逐键三方合并：本地动过（含本地删掉）取本地，没动过取盘上。
    std::vector<std::string> keys;
    keys.reserve(base.rows.size() + mine.rows.size() + theirs.rows.size());
    for (const auto &[key, entry] : base.rows) {
        (void)entry;
        keys.push_back(key);
    }
    for (const auto &[key, entry] : mine.rows) {
        (void)entry;
        keys.push_back(key);
    }
    for (const auto &[key, entry] : theirs.rows) {
        (void)entry;
        keys.push_back(key);
    }
    std::sort(keys.begin(), keys.end());
    keys.erase(std::unique(keys.begin(), keys.end()), keys.end());
    std::unordered_map<std::string, Entry> mergedPositive;
    std::unordered_map<std::string, Entry> mergedSuppress;
    for (const auto &key : keys) {
        const auto baseIter = base.rows.find(key);
        const auto mineIter = mine.rows.find(key);
        const auto theirsIter = theirs.rows.find(key);
        // 本地与 base 相同（含两边都没有）→ 取盘上；不同 → 取本地。
        const bool localChanged =
            (mineIter == mine.rows.end()) != (baseIter == base.rows.end()) ||
            (mineIter != mine.rows.end() &&
             serializeEntry(mineIter->second) !=
                 serializeEntry(baseIter->second));
        if (localChanged) {
            // 本地动过：取本地；本地删掉了就不写回。
            if (mineIter == mine.rows.end()) {
                continue;
            }
            Entry entry = mineIter->second;
            auto &table = isSuppressSource(entry.source) ? mergedSuppress
                                                         : mergedPositive;
            table.emplace(entryKey(entry.pattern, entry.target),
                          std::move(entry));
            continue;
        }
        // 本地没动过：取盘上；盘上也删了就不写回。
        if (theirsIter == theirs.rows.end()) {
            continue;
        }
        Entry entry = theirsIter->second;
        auto &table = isSuppressSource(entry.source) ? mergedSuppress
                                                     : mergedPositive;
        table.emplace(entryKey(entry.pattern, entry.target),
                      std::move(entry));
    }
    std::string out = serializeTables(mergedPositive, mergedSuppress);
    // 盘上解析不了的行：上次读盘就有的算本机已知，随整表重写清掉；
    // 之后新出现的是外部写入，原样留在末尾，一行不丢。
    for (const auto &line : theirs.bad) {
        if (std::find(syncedBad_.begin(), syncedBad_.end(), line) !=
            syncedBad_.end()) {
            continue;
        }
        out += line;
        out += '\n';
    }
    return out;
}

std::string GlobalLearner::journalLocked() const {
    std::string out;
    char number[32];
    const auto appendEntry = [&out, &number](char marker,
                                             const Entry &entry) {
        std::snprintf(number, sizeof(number), "%.4f", entry.w);
        out += marker;
        out += '\t';
        out += entry.pattern;
        out += '\t';
        out += entry.target;
        out += '\t';
        out += number;
        out += '\t';
        out += std::to_string(entry.nEff);
        out += '\t';
        out += std::to_string(entry.sessions);
        out += '\t';
        out += formatIso(entry.first);
        out += '\t';
        out += formatIso(entry.last);
        out += '\t';
        out += entry.source;
        out += '\t';
        out += std::to_string(entry.picks);
        out += '\n';
    };
    for (const auto &snapshot : history_) {
        out += 'H';
        out += '\t';
        out += snapshot.existed ? '1' : '0';
        out += '\t';
        out += snapshot.hadSuppress ? '1' : '0';
        out += '\t';
        out += snapshot.pattern;
        out += '\t';
        out += snapshot.target;
        out += '\n';
        if (snapshot.existed) {
            appendEntry('P', snapshot.entry);
        }
        if (snapshot.hadSuppress) {
            appendEntry('S', snapshot.suppress);
        }
    }
    return out;
}

/// 解析 undo.tsv。坏行或截断的尾部整段丢弃，已读完的快照照常保留。
std::deque<GlobalLearner::Snapshot> GlobalLearner::loadJournal() const {
    std::deque<Snapshot> out;
    if (journalPath_.empty()) {
        return out;
    }
    std::ifstream input(journalPath_);
    if (!input) {
        return out;
    }
    Snapshot pending;
    bool havePending = false;
    bool stop = false;
    // 当前 H 收齐了 P/S 就入栈。
    const auto finalize = [&out, &pending, &havePending]() {
        const bool complete =
            (!pending.existed || !pending.entry.pattern.empty()) &&
            (!pending.hadSuppress || !pending.suppress.pattern.empty());
        if (complete) {
            out.push_back(std::move(pending));
        }
        pending = Snapshot{};
        havePending = false;
    };
    std::string line;
    while (!stop && std::getline(input, line)) {
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        if (line.empty()) {
            continue;
        }
        const auto fields = splitTabs(line);
        const char marker = fields.front().empty() ? '\0' : fields.front()[0];
        auto parseEntry = [](const std::vector<std::string> &row,
                             Entry &entry) {
            if (row.size() != 10) {
                return false;
            }
            entry.pattern = stripKeySeparators(row[1]);
            entry.target = row[2];
            try {
                entry.w = std::stod(row[3]);
                entry.nEff = static_cast<std::size_t>(std::stoull(row[4]));
                entry.sessions =
                    static_cast<std::size_t>(std::stoull(row[5]));
                entry.picks =
                    static_cast<std::size_t>(std::stoull(row[9]));
            } catch (...) {
                return false;
            }
            entry.first = parseIso(row[6]);
            entry.last = parseIso(row[7]);
            entry.decayedAt = entry.last;
            entry.source = row[8];
            return !entry.pattern.empty() && !entry.target.empty() &&
                   entry.w >= 0.0 && std::isfinite(entry.w) &&
                   entry.first.time_since_epoch().count() != 0 &&
                   entry.last.time_since_epoch().count() != 0;
        };
        if (marker == 'H') {
            // 上一条快照收齐了就入栈；没收齐说明它被截断，连同尾部丢掉。
            if (havePending) {
                if (pending.existed && pending.entry.pattern.empty()) {
                    stop = true;
                    break;
                }
                if (pending.hadSuppress && pending.suppress.pattern.empty()) {
                    stop = true;
                    break;
                }
                finalize();
            }
            if (fields.size() != 5 ||
                (fields[1] != "0" && fields[1] != "1") ||
                (fields[2] != "0" && fields[2] != "1") ||
                fields[3].empty() || fields[4].empty()) {
                stop = true;
                break;
            }
            pending = Snapshot{};
            pending.pattern = stripKeySeparators(fields[3]);
            pending.target = fields[4];
            pending.key = entryKey(pending.pattern, pending.target);
            pending.existed = fields[1] == "1";
            pending.hadSuppress = fields[2] == "1";
            havePending = true;
            continue;
        }
        if (!havePending) {
            stop = true;
            break;
        }
        if (marker == 'P') {
            if (!pending.existed || pending.entry.pattern.size() > 0) {
                stop = true;
                break;
            }
            Entry entry;
            if (!parseEntry(fields, entry)) {
                stop = true;
                break;
            }
            pending.entry = std::move(entry);
            continue;
        }
        if (marker == 'S') {
            if (!pending.hadSuppress || pending.suppress.pattern.size() > 0) {
                stop = true;
                break;
            }
            Entry entry;
            if (!parseEntry(fields, entry)) {
                stop = true;
                break;
            }
            pending.suppress = std::move(entry);
            continue;
        }
        stop = true;
        break;
    }
    // 读到文件尾还挂着的快照：P/S 齐了才算完整。
    if (havePending && !stop) {
        finalize();
    }
    while (out.size() > kUndoDepth) {
        out.pop_front();
    }
    return out;
}

bool GlobalLearner::writeFile(const std::string &text) {
    bool backup = true;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        // 从 .bak 回退后的第一次写：盘上主文件是坏的，照常复制会把唯一一份
        // 好备份盖成坏文件，下次再坏就真没得退了。这一次跳过备份。
        backup = !fellBack_;
    }
    return writeFileAt(path_, text, backup);
}

bool GlobalLearner::writeFileAt(const std::filesystem::path &target,
                                const std::string &text, bool backup) {
    if (target.empty()) {
        return false;
    }
    std::error_code ec;
    std::filesystem::create_directories(target.parent_path(), ec);
    if (ec) {
        return false;
    }
    // 留一代备份：写新的之前先把现有文件复制成 <target>.bak。
    // 只在真有旧文件时做；复制失败一律忽略，不让备份拖累这次写盘。
    if (backup) {
        std::error_code copyEc;
        if (std::filesystem::is_regular_file(target, copyEc) && !copyEc) {
            std::error_code ignored;
            std::filesystem::copy_file(
                target, target.string() + ".bak",
                std::filesystem::copy_options::overwrite_existing, ignored);
        }
    }
    const std::string tmp = target.string() + ".tmp";
    {
        std::ofstream out(tmp, std::ios::out | std::ios::trunc |
                                   std::ios::binary);
        if (!out) {
            return false;
        }
        out << text;
        out.flush();
        if (!out) {
            out.close();
            std::filesystem::remove(tmp, ec);
            return false;
        }
        out.close();
    }
    std::filesystem::rename(tmp, target, ec);
    if (ec) {
        std::error_code ignored;
        std::filesystem::remove(tmp, ignored);
        return false;
    }
    return true;
}

void GlobalLearner::writeNow() {
    std::string text;
    std::string appText;
    std::string journal;
    std::string local;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        local = snapshotLocked();
        text = mergeWithDiskLocked(local);
        appText = appSnapshotLocked();
        journal = journalLocked();
        dirty_ = false;
        syncedAppDisk_ = appText;
    }
    // 先写撤销栈再写权重：两份文件各自原子，顺序固定。
    writeJournal(journal);
    const bool wrote = writeFile(text);
    writeAppFile(appText);
    std::lock_guard<std::mutex> lock(mutex_);
    if (wrote) {
        // 基线取本地正文，理由同 run()。
        syncedDisk_ = local;
        fellBack_ = false;
        fallbackDisk_.clear();
    }
}

bool GlobalLearner::writeAppFile(const std::string &text) {
    if (appPath_.empty()) {
        return false;
    }
    // 正文只有头行且盘上也没有文件时不建空文件。
    const auto firstNewline = text.find('\n');
    const bool emptyBody =
        firstNewline == std::string::npos ||
        firstNewline + 1 >= text.size();
    if (emptyBody && !std::filesystem::exists(appPath_)) {
        return true;
    }
    return writeFileAt(appPath_, text, true);
}

bool GlobalLearner::writeJournal(const std::string &text) {
    if (text.empty() && !std::filesystem::exists(journalPath_)) {
        // 栈空、盘上也没有：不建文件。
        return true;
    }
    return writeFileAt(journalPath_, text, false);
}

void GlobalLearner::applyCapLocked() {
    std::vector<std::pair<std::chrono::system_clock::time_point, std::string>>
        live;
    for (const auto &[key, entry] : entries_) {
        if (entry.w > 0.0) {
            live.emplace_back(entry.last, key);
        }
    }
    if (live.size() <= config_.maxEntries) {
        return;
    }
    std::sort(live.begin(), live.end(),
              [](const auto &a, const auto &b) { return a.first < b.first; });
    const std::size_t excess = live.size() - config_.maxEntries;
    for (std::size_t i = 0; i < excess; ++i) {
        entries_.erase(live[i].second);
    }
}

void GlobalLearner::applyPatternCapLocked() {
    // 逐 pattern 收口：每个 keys 下最多留 maxTargetsPerPattern 个目标。
    std::unordered_map<std::string, std::vector<std::string>> groups;
    for (const auto &[key, entry] : entries_) {
        if (entry.w > 0.0) {
            groups[entry.pattern].push_back(key);
        }
    }
    const std::size_t limit = config_.maxTargetsPerPattern;
    for (auto &[pattern, keys] : groups) {
        if (keys.size() <= limit) {
            continue;
        }
        std::sort(keys.begin(), keys.end(),
                  [this](const std::string &a, const std::string &b) {
                      const Entry &ea = entries_.at(a);
                      const Entry &eb = entries_.at(b);
                      if (ea.w != eb.w) {
                          return ea.w > eb.w;
                      }
                      return ea.last > eb.last;
                  });
        for (std::size_t i = limit; i < keys.size(); ++i) {
            entries_.erase(keys[i]);
        }
    }
}

void GlobalLearner::requestWriteLocked() {
    dirty_ = true;
    if (!running_) {
        return;
    }
    cv_.notify_one();
}

bool GlobalLearner::hasRowsLocked() const {
    for (const auto &[key, entry] : entries_) {
        if (entry.w > 0.0) {
            return true;
        }
    }
    return false;
}

} // namespace huixin
