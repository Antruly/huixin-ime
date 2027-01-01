#pragma once

#include "actions.h"
#include "config.h"
#include "core/config.h"
#include "core/feedback.h"
#include "core/global_learner.h"
#include "core/event_log.h"
#include "core/phrase_table.h"
#include "core/pinyin_core.h"
#include "core/punctuation.h"
#include "core/smartset.h"
#include "core/vmenu.h"

#include <fcitx-utils/event.h>
#include <fcitx-utils/signals.h>
#include <fcitx/inputcontextproperty.h>
#include <fcitx/inputmethodengine.h>
#include <fcitx/instance.h>

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace huixin {

class Engine;

struct HelpMenuState {
    bool active = false;

    void reset() { active = false; }
};

/// 每个输入框独立的会话状态。M1 只保存拼音缓冲；
/// M4 起在这里挂会话证据与排序权重。
class State : public fcitx::InputContextProperty {
public:
    State(PinyinCore *core, bool dualTrack, int pageSize);

    PinyinSession *session() { return session_.get(); }

    /// 丢掉日志相关的状态。切换输入框、失焦时用。
    void resetLogState();

    // ---- 事件日志用，不参与排序 ----
    /// 本次输入的起点，上屏时算 ms。
    std::chrono::steady_clock::time_point composeStart;
    bool composing = false;

    /// 上一次上屏，用来判断退格重打 / 撤回重选。
    std::string lastCommitText;
    std::uint64_t lastCommitId = 0;
    std::chrono::steady_clock::time_point lastCommitAt;
    bool hasLastCommit = false;

    /// 退格删掉上次上屏之后挂起，等下一次上屏再定性。
    bool retractPending = false;
    std::string retractText;
    std::uint64_t retractOf = 0;
    std::chrono::steady_clock::time_point retractAt;

    // ---- 情境标点：按已上屏文本的尾巴判半角 / 全角 ----
    /// 本输入框已上屏文本的尾巴，够判 URL、数字、英文就行。
    std::string contextTail;
    /// 刚上屏的是标点：接下来的退格若删它，就按场景记一次还原。
    bool punctPending = false;
    std::string punctScenario;
    bool punctHalfwidth = false;
    std::chrono::steady_clock::time_point punctAt;
    /// 本会话各场景的退格还原档位，会话结束整体丢弃，不落盘。
    std::unordered_map<std::string, RestoreMark> restoreMarks;

    // ---- 联想：上屏后给下一词 ----
    /// 面板里现在放的是联想候选。
    bool assocActive = false;
    /// 本次联想用的上下文，词级查询只看它的结尾。
    std::string assocCtx;
    /// 当前联想候选，按顺序；数字键与点击都从这里取。
    std::vector<std::string> assocWords;
    /// 本会话前后词对，进会话历史，不落盘。
    std::vector<SessionBigram> assocHistory;
    /// 上一次上屏的文本，用来攒会话词对。
    std::string assocPrev;
    std::uint64_t assocSeq = 0;
    /// 本次上屏已经链式联想了几跳。
    std::size_t assocHops = 0;

    // ---- 备用候选集：`↑` 切到「你可能要打的词」 ----
    /// 备用模式状态机，模式、缓存与时间戳都在这。时间由引擎传入。
    SmartController smart;
    /// 主候选翻到的页。面板每键重建，翻页位置只能自己记。
    int smartMainPage = 0;
    /// 记页位置对应的按键串；换串就回到第一页。
    std::string smartMainKeys;
    /// 来源钩子是否已按本输入框接过；密码框关掉后不再重接。
    bool smartConfigured = false;
    /// 10 s 超时的定时器，备用模式时挂着，退回时放开。
    std::unique_ptr<fcitx::EventSourceTime> smartTimer;
    /// 延迟候选共用定时器：模糊 1 s、常错提示 0.5 s，一次触发即作废。
    std::unique_ptr<fcitx::EventSourceTime> fuzzyTimer;
    /// 最近一次发给面板的 alt 消息是不是显示状态。
    bool altPanelShown = false;

    // ---- j/ 金额大写候选 ----
    /// 候选窗开着：preedit 固定显示 j/，候选来自光标前数字。
    bool moneyJActive = false;
    /// 触发时从 surroundingText 尾部读到的数字串。
    std::string moneyJDigits;
    /// 三条候选：大写 / 两位小数 / 人民币前缀大写。
    std::vector<std::string> moneyJResults;

    // ---- 算式计算候选 ----
    /// 触发候选的算式文本（来自 surroundingText 尾部），preedit 显示它。
    std::string calcKeys;
    /// 候选窗里挂着「保留算式带结果 / 只留结果」两条。
    bool calcActive = false;
    /// 两条候选文本：`=<结果>` 与 `<结果>`。上屏直接取它。
    std::vector<std::string> calcResults;

    // ---- v/ 快捷菜单 ----
    /// 分类层 / 条目层 + 当前分类；独立于拼音缓冲，preedit 固定显示 v/。
    VMenuState vmenu;

    // ---- h/ 帮助菜单 ----
    /// 只有一层「1 标记上下文」，独立于拼音缓冲，preedit 固定显示 h/。
    HelpMenuState helpMenu;

    // ---- 光标回溯纠正：退格删已上屏文本后重打 ----
    BacktrackState backtrack;

    // ---- 全局学习用的会话边界 ----
    std::string learnApp;
    std::chrono::steady_clock::time_point learnLastKey;
    bool learnSeen = false;

private:
    std::unique_ptr<PinyinSession> session_;
};

class Engine final : public fcitx::InputMethodEngineV2 {
public:
    explicit Engine(fcitx::Instance *instance);
    ~Engine() override;

    void keyEvent(const fcitx::InputMethodEntry &entry,
                  fcitx::KeyEvent &keyEvent) override;
    void activate(const fcitx::InputMethodEntry &entry,
                  fcitx::InputContextEvent &event) override;
    void deactivate(const fcitx::InputMethodEntry &entry,
                    fcitx::InputContextEvent &event) override;
    void reset(const fcitx::InputMethodEntry &entry,
               fcitx::InputContextEvent &event) override;

    /// 设置页用：五项配置的读写入口。
    const fcitx::Configuration *getConfig() const override;
    void setConfig(const fcitx::RawConfig &raw) override;
    void reloadConfig() override;
    void save() override;

    /// 候选被点选或数字键选中时统一从这里上屏。
    void commitCandidate(fcitx::InputContext *inputContext, State *state,
                         std::size_t index);

    /// j/ 金额候选被选中：上屏对应文本，清空候选状态。
    void commitMoney(fcitx::InputContext *inputContext, State *state,
                     std::size_t index);

    /// 算式计算候选被选中：1 号追加 `=结果`，2 号删掉算式再写结果。
    void commitCalc(fcitx::InputContext *inputContext, State *state,
                    std::size_t index);

    /// v/ 快捷菜单：分类层选类进入条目层，条目层选词直接上屏。
    /// 不走拼音会话，不写学习权重，也不记事件日志。
    void commitVMenuItem(fcitx::InputContext *inputContext, State *state,
                         std::size_t index);

    /// h/ 帮助菜单选「标记上下文」：抓现场并开始收集后续 10 个汉字。
    /// 不上屏、不写学习权重、不写事件日志、不动上下文尾巴。
    void commitHelpMenuItem(fcitx::InputContext *inputContext, State *state);

    /// 点选联想候选：追加到刚才上屏的文本后面，继续链式联想。
    void commitAssoc(fcitx::InputContext *inputContext, State *state,
                     std::size_t index);

    /// 备用集里的候选被选中：文本取备用集那一条。
    /// 主候选里已有的词仍走会话分次选择，其余整段上屏。
    void commitSmartCandidate(fcitx::InputContext *inputContext, State *state,
                              std::size_t index);

    /// 把排队的面板消息立刻发出去。事件循环的 defer 与探针共用。
    void flushPanelNotify();
    /// 读一次 alt_pick 回传。事件循环的 IO 回调与探针共用。
    void pollPanelPick();

private:
    void updateUI(fcitx::InputContext *inputContext);

    /// 备用集浮层消息：visible=false 或集为空都发隐藏。
    /// 消息先排队，由事件循环里的 defer 发出去，keyEvent 里不做 socket IO。
    void notifyAltPanel(fcitx::InputContext *inputContext, State *state,
                        bool visible);
    /// 只保留最新一条待发的面板消息，已有 defer 时不重复挂。
    void queuePanelLine(std::string line);
    /// 插件侧的 alt_pick / commit / key 回传监听，走事件循环，不进 keyEvent。
    void startPanelPickListener();
    void handlePanelPickLine(std::string_view line);
    /// panel-pick.sock 上的 decay 请求；非 decay 行返回空 optional。
    std::optional<std::string> handleDecayRequest(std::string_view line);
    /// 面板上屏文本：直接 commitString 并记进上下文尾巴；密码框不接。
    void handlePanelCommit(const std::string &text);
    /// 面板软键盘按键：构造 fcitx::Key 后走现有 keyEvent 路径。
    void handlePanelKey(const std::string &sym);
    /// 面板消息的目标输入框：最近焦点优先，其次最近按键的输入框。
    fcitx::InputContext *panelTargetContext();

    /// 启动时对齐 fcitx5 fullwidth addon 的状态，并订阅它的切换。
    void initFullwidth();
    /// 把 initFullwidth 排到本轮 addon 加载结束之后；构造函数里不能直接拉
    /// OnDemand addon，否则 AddonManager 会判重入。
    void scheduleFullwidthInit();
    /// 切换全角/半角：有 fullwidth addon 时以它的 action 为准，两边同步。
    void toggleFullwidth(fcitx::InputContext *inputContext);
    /// 把当前全角状态排队推给面板。
    void queueFullwidthState();
    /// fullwidth addon 注册的 action；没装 addon 时返回空。
    fcitx::Action *fullwidthAction() const;

    /// 唯一的汉字上屏出口。关闭繁体时原字节透传；
    /// 打开时按单字简转繁。ASCII、数字、标点、emoji 不变。
    std::string commitText(std::string_view text) const;

    /// 收掉算式候选：把没拦下的 `=` 按字面交给应用，候选窗收起。
    void flushCalcRaw(fcitx::InputContext *inputContext, State *state);

    /// 备用集的只读数据源。按键路径只查内存，空钩子表示来源关闭。
    void configureSmart(State *state, bool allowed);

    /// 备用模式挂 10 s 退出的定时器；已挂或不在备用模式时不动。
    void scheduleSmartTimer(State *state, fcitx::InputContext *inputContext);
    /// 取消模糊延迟停顿定时器。
    void cancelFuzzyTimer(State *state);
    /// 按当前缓冲状态挂 / 重置 / 取消 1 s 模糊延迟定时器。
    void syncFuzzyTimer(fcitx::InputContext *inputContext, State *state);

    /// 上屏完成后查联想，有候选就把它设成当前面板并返回 true。
    /// 配置关、密码框、表里没有候选都返回 false。
    /// previous 是再上一次的上屏文本，与 text 一起从候选里剔除。
    bool startAssoc(fcitx::InputContext *inputContext, State *state,
                    const std::string &text,
                    const std::string &previous = std::string());

    /// 把短语表按当前配置接到会话上；密码框传 allowed=false 关掉。
    /// 返回会话的短语表是否刚换过（候选缓存因此失效）。
    bool attachPhrases(State *state, bool allowed);

    /// 把 config_ 落到会话、学习器、日志上。运行中调用立即生效。
    void applyConfig();
    /// 三组模糊音一起翻，落盘后立即生效。
    bool toggleFuzzy();
    /// 注册状态栏动作；注册失败只记一条警告，不影响打字。
    void registerActions();
    /// 生效的双轨：配置开或环境变量强制开。
    bool dualTrack() const;
    /// 生效的学习：配置开或环境变量强制开。
    bool learning() const;
    /// 生效的日志：配置开或环境变量强制开。
    bool logging() const;

    /// 把本会话攒下的强信号交给全局学习，然后清空。
    void settleLearning(State *state);

    /// 首启提示：迁移开关关着且还没有学习数据时，日志里给一条入口。
    /// 只在 activate 里调，进程内最多一次。
    void maybeHintMigration();

    /// 外部程序启动排到事件循环。keyEvent 里只入队，不 fork。
    void launchLater(std::vector<std::string> argv);

    /// 上屏记录，以及顺带判定的 retype / retract。
    /// index 为 -1 表示不是候选选中（回车原样上屏）；source 为空时
    /// 按 sentence / word 自动分。
    void logCommit(fcitx::InputContext *inputContext, State *state,
                   std::int64_t index, const std::string &text,
                   const std::string &keys, const std::string &pinyin,
                   const std::vector<std::string> &top, bool corrected,
                   bool sentence,
                   std::string_view source = std::string_view());

    /// 喂给反馈记录器的一条上屏事件。密码框直接忽略。
    void recordFeedback(fcitx::InputContext *inputContext,
                        const std::string &text,
                        const std::string &source,
                        const std::string &keys = std::string(),
                        const std::string &pinyin = std::string(),
                        std::int64_t index = -1, bool corrected = false,
                        std::int64_t ms = 0,
                        const std::vector<std::string> &top = {});

    PinyinCore core_;
    /// 配置文件路径，fcitx5 标准位置。
    std::string configPath_;
    HuixinConfig config_;
    /// HUIXIN_DUAL / HUIXIN_LEARN / HUIXIN_LOG，只能开不能关。
    bool envDualTrack_ = false;
    bool envLearning_ = false;
    bool envLogging_ = false;
    /// 用户短语表，全进程一份；密码框不查也不刷新。
    PhraseTable phrases_;
    /// 待处理的「重读短语表」事件源。事件源靠 unique_ptr 存活，
    /// 丢掉它回调就不会跑，所以必须自己拿着；回调里自毁。
    std::unique_ptr<fcitx::EventSource> phraseReloadEvent_;
    /// 事件循环，短语表重读用。
    fcitx::Instance *instance_;
    /// 每个输入框的面板状态工厂。必须在实例与短语表之后构造。
    fcitx::FactoryFor<State> factory_;
    EventLog eventLog_;
    /// 反馈标记：最近事件缓存与后续 10 字收集，独立于 EventLog 开关。
    FeedbackRecorder feedback_;
    std::unique_ptr<GlobalLearner> learner_;
    std::uint64_t nextCommitId_ = 1;
    /// 状态栏动作。析构前要从 userInterfaceManager 注销，所以自己拿着。
    std::unique_ptr<Actions> actions_;
    /// 首启迁移提示是否已经写过，保证一次。
    bool migrationHintShown_ = false;
    /// 待启动的外部程序。事件源靠 unique_ptr 存活，回调里自毁。
    std::unique_ptr<fcitx::EventSource> launchEvent_;
    std::vector<std::vector<std::string>> pendingLaunches_;
    /// 备用集浮层的待发消息与 defer 事件源。
    std::string pendingPanelLine_;
    std::unique_ptr<fcitx::EventSource> panelNotifyEvent_;
    /// 备用集浮层当前绑定给哪个输入框；点击回传时兜底用。
    fcitx::TrackableObjectReference<fcitx::InputContext> altContext_;
    /// 最近一次按键所在的输入框；面板 commit / key 回传时兜底用。
    fcitx::TrackableObjectReference<fcitx::InputContext> panelContext_;
    /// 面板回传 alt_pick 用的本地监听。
    int panelPickFd_ = -1;
    std::unique_ptr<fcitx::EventSourceIO> panelPickEvent_;
    std::string panelPickPath_;
    /// fullwidth 初始化的 defer 事件源；事件源靠 unique_ptr 存活，回调里自毁。
    std::unique_ptr<fcitx::EventSource> fullwidthInitEvent_;
    /// 全角/半角状态；与 fcitx5 fullwidth addon 的 action 同向。
    bool fullwidthActive_ = false;
    /// initFullwidth 是否已经拿到 action 并订阅过 Update。
    bool fullwidthReady_ = false;
    fcitx::ScopedConnection fullwidthConnection_;
};

} // namespace huixin
