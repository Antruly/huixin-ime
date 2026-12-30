#pragma once

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <filesystem>
#include <functional>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace huixin {

/// 学习作用域：上下文（会话贪心/重打）> 应用（按程序分桶）> 全局。
enum class LearnScope { Context, App, Global };

/// 全局学习参数，默认值与 docs/PLAN.md §4.3 一致；
/// 三层权重、边际递减与 Delete 分层降权的口径见 docs/learning.md。
struct LearnConfig {
    bool enabled = false;
    /// 数据根目录；权重落在 <dir>/learning/weights.tsv。
    std::string dir;
    std::size_t maxEntries = 2000;
    double wMax = 1.0;
    double etaStrong = 0.30;
    double etaWeak = 0.08;
    std::size_t strongN = 3;
    std::size_t strongSessions = 2;
    std::size_t weakN = 8;
    std::size_t weakSessions = 3;
    double minConfidence = 0.6;
    double halfLifeDays = 30.0;
    /// 一次普通选择的起始增量；第 n 次按 1/sqrt(n) 收缩。
    double etaSelect = 0.004;
    /// 每个 keys 下最多保留几个选择目标。
    std::size_t maxTargetsPerPattern = 8;

    // ---- 三层学习系数（docs/learning.md 有完整公式）----
    /// 三层单次增量起点：step_ctx > step_app > step_global。
    double stepCtx = 0.30;
    double stepApp = 0.06;
    double stepGlobal = 0.012;
    /// 边际递减常数：第 n+1 次增量 = step / (1 + n / K)。
    /// K_ctx > K_app > K_global。
    double kCtx = 1.0;
    double kApp = 0.75;
    double kGlobal = 0.5;
    /// 三层在最终得分里的权重：w_ctx > w_app > w_global。
    double wCtx = 1.70;
    double wApp = 0.75;
    double wGlobal = 0.50;
    /// 各层权重封顶。
    double wMaxCtx = 1.0;
    double wMaxApp = 1.0;
    double wMaxGlobal = 1.0;
    /// 短窗口内连续选择放大：k 次乘 min(k,3)/3。
    double consecutiveWindowSeconds = 300.0;
    /// Delete 分层降权：应用首次扣 stepDelApp，连击按 /1、/2、/3 递减；
    /// 全局每次固定扣 delGlobal，不受连击影响。
    double stepDelApp = 0.01;
    double delGlobal = 0.0005;
    /// 降权地板：一击不清零。
    double delFloorApp = 0.001;
    double delFloorGlobal = 0.0005;
};

/// 一条会话信号。pattern 是当次解码用的键串。
struct LearnedEdge {
    std::string pattern;
    std::string target;
    std::string source; // retract / split / retype
    /// 应用名（inputContext->program()）；空表示只记全局层。
    std::string app;
};

/// 一次干净的选择。弱信号，按次数累计，同一会话同一对只计一次。
struct WeakSelection {
    std::string pattern;
    std::string target;
    /// 会话序号，用来判断是不是同一会话里的重复选择。
    std::uint64_t session = 0;
    /// 选择前候选第 1 名的文本；简拼键下选了后面的条目时，
    /// 用它给原来的第 1 名记一条抑制。空表示选的就是第 1 条。
    std::string leading;
    /// 全拼键的首字母串（`yigu` → `yg`）；非空时同一次选择也记到这个键。
    /// 不是全拼键（单音节、切不开）时为空。
    std::string sibling;
    /// 信号来源：空表示普通选择（select），模糊候选选择记 fuzzy。
    std::string source;
    /// false 表示只转记 sibling，pattern 本身不进正向表。全拼键第 1 条的
    /// 选择走这一档：本键「默认选择不学」不变，简拼键照样拿到权重。
    bool primary = true;
    /// 应用名（inputContext->program()）；非空时同时写入应用层。
    std::string app;
};

    /// 一条已学到的权重，probe 断言用。
struct LearnedRecord {
    std::string pattern;
    std::string target;
    double w = 0.0;
    std::size_t nEff = 0;
    std::size_t sessions = 0;
    /// 选择信号的累计次数，1/sqrt(n) 用它。强信号不计。
    std::size_t picks = 0;
    std::string first;
    std::string last;
    std::string source;
    /// 条目所在作用域："global" 或 "app"；全局默认列表留空保持旧输出。
    std::string scope;
    /// 应用层条目的应用名；全局条目为空。
    std::string app;
};

/// 候选上按 Delete 的撤销结果。probe 断言与展示层反馈都用它。
struct UnlearnResult {
    /// 原本是否有学习权重（应用层或全局层任一为正）。
    bool hadWeight = false;
    /// 是否写了一条抑制权重。
    bool suppressed = false;
    /// 应用层降权前后与本次扣减；app 为空或没有应用条目时 applied=false。
    bool hadApp = false;
    bool appApplied = false;
    double appBefore = 0.0;
    double appAfter = 0.0;
    double appDelta = 0.0;
    /// 全局层降权前后与本次扣减；没有正向条目时 applied=false。
    bool hadGlobal = false;
    bool globalApplied = false;
    double globalBefore = 0.0;
    double globalAfter = 0.0;
    double globalDelta = 0.0;
    /// 这是该 (app, pattern, target) 连续第几次 Delete（应用层用 1/n 递减）。
    std::size_t appHit = 0;
};

/// 回滚最近一条学习的结果。栈空时 found=false，内存与盘都不动。
struct UndoResult {
    bool found = false;
    std::string pattern;
    std::string target;
    /// 回滚前这条本不存在，恢复时把条目整个删掉。
    bool removed = false;
    /// 恢复后的权重；条目被删时为 0。
    double w = 0.0;
};

/// 撤销栈里的一条，只读快照；字段与 undo.tsv 的 H/P/S 对应。
struct UndoPreview {
    std::string pattern;
    std::string target;
    bool existed = false;
    double w = 0.0;
    bool hadSuppress = false;
    double suppressW = 0.0;
};

/// 可注入时钟；probe 用虚拟时间。
using SystemClock = std::function<std::chrono::system_clock::time_point()>;

/// 跨会话权重表：熵门控、半衰期、上限、撤销、原子落盘。
/// pattern 一律按去掉音节分隔符的写法存：`ji'an → 吉安` 与 `jian → 吉安`
/// 是同一条，读回时两种写法都能命中。切分本身不受影响。
/// 关闭时构造不建目录、不起线程，所有方法都是空操作。
class GlobalLearner {
public:
    explicit GlobalLearner(LearnConfig config, SystemClock now = {});
    ~GlobalLearner();

    GlobalLearner(const GlobalLearner &) = delete;
    GlobalLearner &operator=(const GlobalLearner &) = delete;

    /// 开关只认 HUIXIN_LEARN=1。
    static bool enabledFromEnv();
    /// 从环境拼一份配置；数据目录沿用 correction.cpp 的算法。
    static LearnConfig configFromEnv();

    bool enabled() const { return enabled_.load(); }

    /// 运行中开关。打开时建目录、读盘、起线程；关闭时先 flush 再停线程，
    /// 内存与盘上的已学数据都保留。
    bool setEnabled(bool enabled);

    /// 停线程、删 weights.tsv 与它的 .bak、清内存，返回被删条数。
    /// 备份一并删掉，否则下次读盘又会从备份回退回来。
    /// 只动权重文件，learning/ 目录与 typos.tsv 都不碰。
    /// 原本开着学习的话，清完重新拉起线程，从零继续。
    std::size_t clear();

    /// 结算本会话：每 (pattern,target) 每会话只计 1，过阈值才写。
    void endSession(const std::vector<LearnedEdge> &edges);
    /// 一条干净的选择。弱信号立即入表，增量按 1/sqrt(n) 收缩；
    /// 同一会话同一 (pattern,target) 不再加增量。
    /// 简拼键下选了第 2 条起、且 leading 非空时，同一简拼键下给
    /// leading 记一条 kAbbrevDemoteWeight 的抑制，不动它的正向权重。
    /// sibling 非空时（全拼键的首字母串），同一次选择也记到那个键，
    /// 增量乘 kSiblingRatio。
    void noteSelection(const WeakSelection &selection);
    /// 同一次输入分多次选词、或连续分段单选拼出的整串。
    /// 权重按强信号记，下次同 keys 直接提位；立即落盘，重开应用也还在。
    /// jianpin 非空时同一次把「简拼 → 整串」也写成强信号。
    void noteAssembly(const std::string &pattern, const std::string &target,
                      const std::string &app = {},
                      const std::string &jianpin = {});
    /// 用户当场纠正（退格重打 / 撤回改选）的目标。按强信号记，
    /// 立即入表并请求落盘：一次纠正重开应用后也要还在，不等会话结算。
    /// rejected 非空且不同于 target 时，给旧目标记一条抑制（source=suppress）：
    /// 撤回改选明确否掉了它，只降位、不删除，下次同串它仍在候选里。
    /// jianpin 非空时同时把「简拼 → target」按同一强信号写入两层。
    void noteCorrection(const std::string &pattern, const std::string &target,
                        const std::string &rejected = {},
                        const std::string &app = {},
                        const std::string &jianpin = {});
    /// 回溯纠正的新词在 1 秒内又被退格：撤掉刚落盘的新词学习，
    /// 旧词的 Delete 降权保持不动。返回是否确实回滚了。
    bool cancelLastCorrection();
    /// 上屏计数，50 次置脏由后台线程刷盘。
    void noteCommit();
    /// 等后台线程把脏数据写完。
    void flush();
    /// 丢掉内存、重新读盘，模拟重启。文件缺失当空表。
    /// 主文件打不开或整份没有合法行时改读 weights.tsv.bak，
    /// 来源见 loadSource()。
    bool reload();
    /// 删掉单条并立即刷盘；不存在返回 false。
    bool undo(const std::string &pattern, const std::string &target);
    /// 只删指定表里的一条并立即刷盘：suppressRow=false 删正向表，
    /// true 删抑制表；另一张表里的同键条目不动。不存在返回 false。
    bool dropEntry(const std::string &pattern, const std::string &target,
                   bool suppressRow);
    /// 回滚最近一条学习（选择 / 拼装 / 会话结算 / 撤销抑制），一步一层。
    /// 栈深上限 kUndoDepth，超出丢最旧的。栈空返回 found=false，不写盘。
    UndoResult undoLast();
    /// 半衰期衰减：w *= 0.5 ^ (Δdays / halfLife)。
    void decay(std::chrono::system_clock::time_point now);
    /// 条目数（w > 0 的条数）。
    std::size_t size() const;
    /// 三层系数（docs/learning.md）：步长、边际递减常数、打分权重、封顶。
    double layerStep(LearnScope scope) const;
    double layerK(LearnScope scope) const;
    double layerWeight(LearnScope scope) const;
    double layerWMax(LearnScope scope) const;
    /// 应用层权重文件的绝对路径。
    std::string appPath() const;
    /// 查应用层一条，probe 与引擎打分用。
    std::optional<LearnedRecord> findApp(const std::string &app,
                                         const std::string &pattern,
                                         const std::string &target) const;
    /// 按 app + pattern 列应用层目标，按 w 降序。
    std::vector<std::string> targetsForApp(const std::string &app,
                                           std::string_view pattern) const;
    /// 应用层提位等级：一次干净选择进前 2，跨 3 个会话置顶。
    int promotionLevelApp(const std::string &app,
                          const std::string &pattern,
                          const std::string &target) const;
    /// 列出全部应用层正向条目，按 w 降序；app 非空时只留该应用。
    /// 记录里的 scope 记 "app"，app 记应用名。
    std::vector<LearnedRecord> listAppEntries(const std::string &app = {}) const;
    /// 应用层正文（不含头行），dump 与测试用。
    std::string dumpApp() const;
    /// 撤销栈当前深度，probe 断言用；只读内存。
    std::size_t historySize() const;
    /// 撤销栈前 limit 条，按回滚顺序：第 1 条是下一次 undo 的对象。
    /// limit==0 或栈空返回空；只读内存，不置脏、不写盘。
    std::vector<UndoPreview> undoHistory(std::size_t limit) const;
    /// weights.tsv 的绝对路径。
    std::string path() const;
    /// 查一条，probe 断言用。
    std::optional<LearnedRecord> find(const std::string &pattern,
                                      const std::string &target) const;
    /// 列出全部正向条目，按 w 降序；同 w 按 pattern、target 字典序。
    /// 只读内存，不加锁以外的副作用，不改 entries_，不刷盘。
    std::vector<LearnedRecord> listEntries() const;
    /// 列出全部抑制条目，按 w 降序；排序规则同 listEntries。
    /// 同样只读内存，不改表、不刷盘。
    std::vector<LearnedRecord> listSuppressions() const;
    /// 只读：把每条正向权重按半衰期衰减到此刻，返回 w < floor 的条目，
    /// 按 w 升序。不改内存、不刷盘；记录里的 w 是衰减后的值。
    std::vector<LearnedRecord> belowFloor(double floor) const;
    /// 删掉衰减后 w < floor 的正向条目，走 undo 同一条原子写路径落盘，
    /// 返回删除条数。抑制表与保留条目的 first/last/source 都不动；
    /// 一条都没删时不碰盘。
    std::size_t pruneBelow(double floor);
    /// 上次读盘时跳过的坏行数；没读过盘为 0。
    std::size_t badLineCount() const;
    /// 上次读盘的数据来自哪里："main" 主文件，"bak" 上一代备份，
    /// "none" 没读过盘或主/备都不可用。只读，返回静态字面量，调用方不用释放。
    const char *loadSource() const;
    /// 权重文件的正文：正向表在前、抑制表在后，与 weights.tsv 逐字节一致，
    /// 不含 `# huixin-weights v1` 头行。导出直接用它，别另写一套序列化。
    std::string dump() const;

    /// learn import 的合并结果。bad 是列数不对 / w 非正 / 数字解析失败的行数。
    struct ImportStats {
        std::size_t added = 0;
        std::size_t merged = 0;
        std::size_t bad = 0;
    };

    /// 把一段权重正文（注释行跳过）按 (pattern, target) 并进当前表：
    /// 新键插入；同键 w / nEff / sessions / picks 取大，first 取更早、
    /// last 取更晚，source 保留本机条目。有改动就原子落盘。
    /// 没有改动不碰盘。enabled 关闭时返回空统计。
    ImportStats load(std::string_view text);

    /// 候选上按 Delete：撤销 (pattern, target) 的学习权重。
    /// 有正向权重就清零；没有就写一条抑制权重（source=suppress），
    /// 抑制也走同一套半衰期衰减，不是永久拉黑。写盘走原有节流。
    UnlearnResult unlearn(const std::string &pattern,
                          const std::string &target,
                          const std::string &app = {});
    /// 该 (pattern, target) 当前的抑制强度 [0,1]；没有返回 0。
    /// 抑制同样先按半衰期衰减到此刻再返回。
    double suppression(const std::string &pattern,
                       const std::string &target) const;
    /// 抑制权重衰减到低于这个值就当没有：显示为 0，查询直接跳过。
    static constexpr double kSuppressFloor = 0.01;
    /// 抑制条目的权重不再往上累加，重复撤销只刷新时间。
    static constexpr double kSuppressWeight = 0.30;
    /// 全拼 → 简拼转记的系数。首字母串的基线分布比全拼窄，
    /// 同强度记会把简拼键抬得过快，取 0.8 略压一档。
    static constexpr double kSiblingRatio = 0.8;
    /// 简拼下选了后面的条目，原第 1 名在同一简拼键下的抑制权重。
    /// 沿用抑制表与半衰期，幅度取正常抑制的一半：让它下次不轻易占第一，
    /// 但不是清零，正向权重与全拼键都不动。
    static constexpr double kAbbrevDemoteWeight = kSuppressWeight * 0.5;
    /// 抑制条目的 source 标记，落盘后靠它把两类条目分开。
    static constexpr std::string_view kSuppressSource = "suppress";
    /// 抑制条数。只算抑制表，不影响正向表的 size()。
    std::size_t suppressCount() const;
    /// 选择的提位等级：0 不动，1 进前 2，2 置顶。
    /// 普通选择首次干净选择即给 1，跨 5 个会话给 2；
    /// 强信号与迁移数据不受影响。
    int promotionLevel(const std::string &pattern,
                       const std::string &target) const;
    /// 按 pattern 列目标，按 w 从大到小；只读内存索引，不读盘。
    /// 候选组装时用来补 libime 没给出的已学词。无记录返回空。
    std::vector<std::string> targets(std::string_view pattern) const;

private:
    struct Entry {
        std::string pattern;
        std::string target;
        std::string source;
        double w = 0.0;
        std::size_t nEff = 0;
        std::size_t sessions = 0;
        std::chrono::system_clock::time_point first{};
        std::chrono::system_clock::time_point last{};
        /// 上次衰减到的时刻；不落盘，读盘时等于 last。
        std::chrono::system_clock::time_point decayedAt{};
        /// 选择信号的累计次数，1/sqrt(n) 用它。强信号不计。
        std::size_t picks = 0;
        /// 上次计入的会话序号；同一会话重复选择不再加增量。
        std::uint64_t lastSession = 0;
        bool hasSession = false;
        /// 应用层条目的应用名；全局条目为空。
        std::string app;
        /// 短窗口连续选择：上次选择时刻与当前连击次数。
        std::chrono::system_clock::time_point lastPick{};
        std::size_t streak = 0;
    };

    /// 一次修改前该 key 的旧状态。正向表与抑制表各存一份原值。
    /// 落盘到 learning/undo.tsv，跨实例可接着回滚。
    struct Snapshot {
        std::string key;
        std::string pattern;
        std::string target;
        bool existed = false;
        Entry entry;
        bool hadSuppress = false;
        Entry suppress;
    };

    /// 一次 noteCorrection 改表前的新词侧快照：每个被碰到的 key 存
    /// 正向 / 抑制 / 应用层的原值，1 秒内退格新词时整段恢复。
    struct CorrectionBackup {
        struct Slot {
            std::string key;
            bool hadEntry = false;
            Entry entry;
            bool hadSuppress = false;
            Entry suppress;
            bool hadApp = false;
            Entry appEntry;
            bool hadAppStreak = false;
            std::size_t appStreak = 0;
        };
        struct CorrectedFlag {
            std::string key;
            bool had = false;
        };
        bool valid = false;
        std::string app;
        std::chrono::system_clock::time_point at{};
        std::size_t historyBefore = 0;
        std::size_t historyAfter = 0;
        std::vector<Slot> slots;
        std::vector<CorrectedFlag> corrected;
    };

    std::chrono::system_clock::time_point currentTime() const;
    /// noteCorrection 的加锁内实现：单个 pattern 的强信号写入。
    void applyCorrectionLocked(const std::string &pattern,
                               const std::string &target,
                               const std::string &rejected,
                               const std::string &app,
                               std::chrono::system_clock::time_point now);
    /// 重新选中 / 纠正某个目标时，清掉所有 pattern 下同一目标的抑制，
    /// 避免旧简拼键（sjk）下的抑制残留继续把它压后。
    void clearSuppressForTargetLocked(std::string_view target);
    void startThread();
    void stopThread();
    void run();
    /// 一行 → Entry。列数不对、数字解析失败、pattern/target 为空或 w<=0
    /// 都返回 false，由调用方记坏行。
    bool parseRowLocked(const std::string &line, Entry &entry) const;
    /// 一条写成一行，字段与 %.4f 写法与盘上一致，含行尾换行。
    static std::string serializeEntry(const Entry &entry);
    /// 一张表按 snapshotLocked 的写法序列化：pattern、target 升序。
    /// 坏行不在这里，调用方另接。
    static std::string
    serializeTable(const std::unordered_map<std::string, Entry> &table);
    /// 两张表拼成正文：正向在前、抑制在后。
    static std::string
    serializeTables(const std::unordered_map<std::string, Entry> &entries,
                    const std::unordered_map<std::string, Entry> &suppress);
    std::string snapshotLocked() const;
    /// 写盘前与盘上正文做三方合并，返回真正要写的正文。
    /// base 是 syncedDisk_；盘上没变时原样返回 local，不做任何解析。
    std::string mergeWithDiskLocked(const std::string &local) const;
    /// 撤销栈的正文，格式见学习目录下 undo.tsv：每条快照一行 H，
    /// 再按需跟一行 P / S。
    std::string journalLocked() const;
    std::deque<Snapshot> loadJournal() const;
    /// 写撤销栈；正文为空且盘上本来没有文件时不建文件。
    bool writeJournal(const std::string &text);
    bool writeFile(const std::string &text);
    /// backup=false 时不复制上一代（撤销栈用，别让它也留一份）。
    bool writeFileAt(const std::filesystem::path &target,
                     const std::string &text, bool backup = true);
    void writeNow();
    std::string appSnapshotLocked() const;
    bool parseAppRowLocked(const std::string &line, Entry &entry) const;
    static std::string serializeAppEntry(const Entry &entry);
    static std::string
    serializeAppTable(const std::unordered_map<std::string, Entry> &table);
    void rebuildAppIndexLocked();
    void applyAppCapsLocked();
    bool writeAppFile(const std::string &text);
    void applyCapLocked();
    /// 每个 keys 下最多留 maxTargetsPerPattern 个目标，按权重淘汰。
    void applyPatternCapLocked();
    void rebuildIndexLocked();
    void requestWriteLocked();
    bool hasRowsLocked() const;
    /// 改表之前调用：把该 key 的旧正向条目与旧抑制条目压栈。
    void pushSnapshotLocked(const std::string &key,
                            const std::string &pattern,
                            const std::string &target);
    /// 一次选择落表：正向累计 + 简拼降权的公共实现。
    /// ratio 乘在 etaSelect 上，简拼转记用 kSiblingRatio。
    /// source 记来源列：全拼转记的简拼键记 sibling，本键选择记 select。
    void recordSelectionLocked(std::string_view pattern,
                               std::string_view target,
                               std::uint64_t session,
                               std::string_view leading,
                               double ratio = 1.0,
                               std::string_view source = "select",
                               const std::string &app = {});
    /// 一次选择的增量：step / (1 + n / K) * min(k,3)/3。
    /// n 是本次之前的累计次数 picks，k 是短窗口内连续次数。
    static double selectionDelta(double step, double K, std::size_t n,
                                 double windowSeconds,
                                 std::chrono::system_clock::time_point now,
                                 std::chrono::system_clock::time_point last,
                                 std::size_t &streak);
    /// 强信号（拼装/纠正/会话结算）写进给定表；app 非空时 chain 也会写应用层。
    void applyStrongLocked(Entry &entry, double eta, double wMax,
                           std::chrono::system_clock::time_point now);
    static constexpr std::size_t kUndoDepth = 32;

    LearnConfig config_;
    SystemClock now_;
    std::filesystem::path path_;
    /// 应用层权重文件：learning/app-weights.tsv。
    std::filesystem::path appPath_;
    /// 撤销栈落盘路径，与 weights.tsv 同目录。
    std::filesystem::path journalPath_;
    mutable std::mutex mutex_;
    std::condition_variable cv_;
    std::unordered_map<std::string, Entry> entries_;
    /// 候选上按 Delete 写下的抑制条目。与 entries_ 分开存，正向查询
    /// （find / targets / promotionLevel）永远看不到它们；落盘同一张表，
    /// source 列记 suppress。
    std::unordered_map<std::string, Entry> suppress_;
    /// 应用层正向条目，键为 app + '\t' + entryKey(pattern,target)。
    std::unordered_map<std::string, Entry> appEntries_;
    /// app + '\t' + pattern → 应用层条目 key，按 w 降序。
    std::unordered_map<std::string, std::vector<std::string>> appByPattern_;
    /// 上次成功读写的应用层正文，写盘判重用。
    std::string syncedAppDisk_;
    /// 应用层连续 Delete 计数：app + '\t' + entryKey → 连击次数。
    std::unordered_map<std::string, std::size_t> appDeleteStreak_;
    /// pattern → 该 pattern 下的条目 key，按 w 降序。载入与增删后重建，查询只读。
    std::unordered_map<std::string, std::vector<std::string>> byPattern_;
    /// 最近若干次改表的旧状态，undoLast 从尾部弹。
    /// 随 weights.tsv 一起写到 undo.tsv，读盘时载回。
    std::deque<Snapshot> history_;
    /// 最近一次当场纠正前的状态，退格 1 秒内作废用。
    CorrectionBackup lastCorrection_;
    std::size_t commits_ = 0;
    bool dirty_ = false;
    bool writing_ = false;
    bool stopping_ = false;
    std::atomic<bool> enabled_{false};
    bool running_ = false;
    /// 是否已经读过盘；运行中重新打开时不再 reload，免得覆盖内存。
    bool startedOnce_ = false;
    std::size_t badLines_ = 0;
    /// 上次读盘用的哪份文件：'m' 主文件、'b' 备份、'\0' 没读到。
    char loadSource_ = '\0';
    /// 这次读盘是从 .bak 回退来的：主文件整份不可用。盘上那份坏文件不能当
    /// 三方合并的基线，否则第一次写盘会把回退回来的条目当成「本地删过」写没。
    /// 记下回退时主文件的原始字节，写盘前比对：盘没被外部换掉就直接写内存这份，
    /// 换掉了就照常合并。写盘成功一次后清掉。
    bool fellBack_ = false;
    std::string fallbackDisk_;
    /// 上一次成功读或写的 weights.tsv 正文，不含头行，与 snapshotLocked()
    /// 同口径。写盘前拿它和盘上正文比对，判断有没有外部改动。
    std::string syncedDisk_;
    /// 上次读盘时认不出的坏行。合并时盘上同内容的坏行算本地已知，
    /// 随整表重写一并清掉；此后新出现的坏行是外来的，原样保留。
    std::vector<std::string> syncedBad_;
    /// 本进程里已按当场纠正入过表的键。同一会话再走会话结算时不重复算。
    std::unordered_set<std::string> corrected_;
    std::thread thread_;
};

} // namespace huixin
