#include "huixin.h"

#include "punctuation.h"

#include <fcitx/addonfactory.h>
#include <fcitx/addonmanager.h>
#include <fcitx/candidatelist.h>
#include <fcitx/inputcontext.h>
#include <fcitx/inputpanel.h>
#include <fcitx/text.h>
#include <fcitx-utils/event.h>
#include <fcitx-utils/key.h>
#include <fcitx-utils/keysym.h>
#include <fcitx-utils/log.h>

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace huixin {

namespace {

/// 状态栏「日志」动作打开的数据目录：$XDG_DATA_HOME/huixin，
/// 没设就用 ~/.local/share/huixin。与学习器、日志同根。
std::string defaultDataDir() {
    if (const char *xdg = std::getenv("XDG_DATA_HOME"); xdg && *xdg) {
        return (std::filesystem::path(xdg) / "huixin").string();
    }
    if (const char *home = std::getenv("HOME"); home && *home) {
        return (std::filesystem::path(home) / ".local" / "share" / "huixin")
            .string();
    }
    return {};
}

/// 双轨开关只认 HUIXIN_DUAL=1，默认单轨。配置打开后仍生效。
bool envDualTrack() {
    const char *value = std::getenv("HUIXIN_DUAL");
    return value && std::strcmp(value, "1") == 0;
}

/// 退格后多久内再上屏算「重打」。
constexpr auto kRetypeWindow = std::chrono::seconds(3);

/// 上屏后多久内退格算「可能撤回」。
constexpr auto kRetractWindow = std::chrono::seconds(5);

/// 与会话层同一个空闲上限；超了就算换会话。
constexpr auto kLearnIdle = std::chrono::minutes(5);

/// 密码框一个字段都不记；其他客户端照常。
bool loggable(const fcitx::InputContext *inputContext) {
    return !inputContext->capabilityFlags().test(
        fcitx::CapabilityFlag::Password);
}

/// cap 字段：能不能读 surroundingText，决定能不能判撤回。
std::string capabilityLabel(const fcitx::InputContext *inputContext) {
    if (inputContext->capabilityFlags().test(
            fcitx::CapabilityFlag::SurroundingText)) {
        return "surrounding";
    }
    return "none";
}

const fcitx::KeyList &selectionKeys() {
    static const fcitx::KeyList keys = {
        fcitx::Key(FcitxKey_1), fcitx::Key(FcitxKey_2),
        fcitx::Key(FcitxKey_3), fcitx::Key(FcitxKey_4),
        fcitx::Key(FcitxKey_5),
    };
    return keys;
}

/// 数字 1–5 在本页内的下标；其他键返回 -1。
int selectionIndex(const fcitx::Key &key) {
    if (!key.isSimple()) {
        return -1;
    }
    const auto sym = key.sym();
    if (sym >= FcitxKey_1 && sym <= FcitxKey_5) {
        return static_cast<int>(sym - FcitxKey_1);
    }
    return -1;
}

/// 只认 a–z，别把数字、符号喂进拼音缓冲。
char letterOf(const fcitx::Key &key) {
    if (key.isLAZ()) {
        return static_cast<char>(key.sym());
    }
    if (key.isUAZ()) {
        return static_cast<char>(key.sym() - FcitxKey_A + FcitxKey_a);
    }
    return 0;
}

class HuixinCandidateWord final : public fcitx::CandidateWord {
public:
    HuixinCandidateWord(Engine *engine, State *state, std::size_t index,
                        fcitx::Text text, bool correction,
                        const std::string &badge)
        : fcitx::CandidateWord(std::move(text)), engine_(engine),
          state_(state), index_(index), correction_(correction) {
        // 标记显示在候选序号位置。空串保持默认，不设。
        if (!badge.empty()) {
            setCustomLabel(fcitx::Text(badge));
        }
    }

    void select(fcitx::InputContext *inputContext) const override {
        engine_->commitCandidate(inputContext, state_, index_);
    }

    /// 走了纠错解码的候选。M3 的排序会用。
    bool correction() const { return correction_; }

private:
    Engine *engine_;
    State *state_;
    std::size_t index_;
    bool correction_;
};

} // namespace

State::State(PinyinCore *core, bool dualTrack, int pageSize)
    : session_(std::make_unique<PinyinSession>(core->ime(),
                                               &core->corrector())) {
    session_->setDualTrack(dualTrack);
    session_->setPageSize(pageSize);
    // 表情/符号表全进程一份，只在启动时读盘。
    session_->setEmoji(core->emoji());
    if (const BigramModel *bigram = core->bigram()) {
        session_->setContextLookup(
            [bigram](std::string_view previous, std::string_view candidate) {
                return bigram->score(previous, candidate);
            });
    }
}

void State::resetLogState() {
    composing = false;
    hasLastCommit = false;
    retractPending = false;
    lastCommitText.clear();
    retractText.clear();
}

Engine::Engine(fcitx::Instance *instance)
    : configPath_(defaultConfigPath()), envDualTrack_(envDualTrack()),
      envLearning_(GlobalLearner::enabledFromEnv()),
      envLogging_(EventLog::enabledFromEnv()),
      phrases_(defaultPhrasesPath()), instance_(instance),
      factory_([this](fcitx::InputContext &) {
          return new State(&core_, dualTrack(), config_.PageSize.value());
      }),
      eventLog_(false) {
    // 敲错表、纠错档在启动时准备一次。
    core_.setupCorrection();
    instance->inputContextManager().registerProperty("huixinState",
                                                     &factory_);
    // 配置缺文件就用默认值：单轨、学习关、日志关、每页 5。
    loadConfig(config_, configPath_);
    applyConfig();
    FCITX_INFO() << "huixin " << HUIXIN_VERSION << " loaded";
    if (phrases_.enabled()) {
        FCITX_INFO() << "huixin: 用户短语 " << phrases_.size() << " 条，坏行 "
                     << phrases_.badLines();
    }
    if (eventLog_.enabled()) {
        FCITX_INFO() << "huixin: 事件日志已开启";
    }
    if (learner_ && learner_->enabled()) {
        FCITX_INFO() << "huixin: 全局学习已开启 " << learner_->path();
    }
    registerActions();
}

Engine::~Engine() {
    if (actions_) {
        actions_->unregisterAll(instance_->userInterfaceManager());
    }
}

void Engine::registerActions() {
    Actions::Hooks hooks;
    // 常用表情取自表情表；表缺失或那一行坏了就静默不上屏。
    hooks.emoji = [this] {
        const EmojiTable *table = core_.emoji();
        if (!table || !table->enabled()) {
            return std::string();
        }
        auto hits = table->lookup("vweixiao", false);
        return hits.empty() ? std::string() : hits.front().text;
    };
    hooks.toggleFuzzy = [this] { return toggleFuzzy(); };

    Actions::Paths paths;
    paths.phrases = defaultPhrasesPath();
    paths.logDir = defaultDataDir();

    actions_ = std::make_unique<Actions>(std::move(hooks), std::move(paths));
    actions_->registerAll(instance_->userInterfaceManager());
}

bool Engine::toggleFuzzy() {
    const bool turnOn = !(config_.FuzzyZhiChiShi.value() &&
                          config_.FuzzyNL.value() && config_.FuzzyNasal.value());
    config_.FuzzyZhiChiShi.setValue(turnOn);
    config_.FuzzyNL.setValue(turnOn);
    config_.FuzzyNasal.setValue(turnOn);
    applyConfig();
    saveConfig(config_, configPath_);
    FCITX_INFO() << "huixin: 模糊音 " << (turnOn ? "全开" : "全关");
    return turnOn;
}

const fcitx::Configuration *Engine::getConfig() const { return &config_; }

void Engine::reloadConfig() {
    loadConfig(config_, configPath_);
    applyConfig();
}

void Engine::save() {
    if (config_.ClearLearning.value()) {
        // 退出前才按下的清空也要执行，并把开关写回 false 落盘。
        applyConfig();
    }
}

void Engine::setConfig(const fcitx::RawConfig &raw) {
    fcitx::RawConfig sanitized = raw;
    sanitizeConfigRaw(sanitized);
    // partial=true：raw 里没带的项保持当前值。
    config_.load(sanitized, true);
    applyConfig();
    // 设置页的分组可能只改一项，落盘时写全量。
    saveConfig(config_, configPath_);
}

bool Engine::dualTrack() const {
    return envDualTrack_ || config_.DualTrack.value();
}

bool Engine::learning() const {
    return envLearning_ || config_.Learning.value();
}

bool Engine::logging() const {
    return envLogging_ || config_.EventLog.value();
}

void Engine::applyConfig() {
    // 页大小与双轨在 keyEvent 里落到会话，下一键生效。
    if (learning()) {
        if (!learner_) {
            LearnConfig learn = GlobalLearner::configFromEnv();
            learn.enabled = true;
            learner_ = std::make_unique<GlobalLearner>(learn);
        } else {
            learner_->setEnabled(true);
        }
    } else if (learner_) {
        // 先 flush 再停写，已学数据保留。
        learner_->setEnabled(false);
    }

    eventLog_.setEnabled(logging());

    // 清空在开关落定之后做：正开着的话，清完继续从空表学。
    if (config_.ClearLearning.value()) {
        // 学习关着也可能有上次留下的 weights.tsv，照样要删。
        std::unique_ptr<GlobalLearner> temp;
        GlobalLearner *target = learner_.get();
        if (!target) {
            LearnConfig off = GlobalLearner::configFromEnv();
            off.enabled = false;
            temp = std::make_unique<GlobalLearner>(off);
            target = temp.get();
        }
        const std::size_t removed = clearLearningData(config_, *target);
        saveConfig(config_, configPath_);
        FCITX_INFO() << "huixin: 已清空学习数据 " << removed << " 条";
    }
    // 已在用的会话在下一键时按新值切轨、改页大小，见 keyEvent。
}

void Engine::settleLearning(State *state) {
    if (!learner_) {
        return;
    }
    auto signals = state->session()->tracker().takeStrongSignals();
    if (signals.empty()) {
        return;
    }
    std::vector<LearnedEdge> edges;
    edges.reserve(signals.size());
    for (const auto &signal : signals) {
        LearnedEdge edge;
        edge.pattern = signal.pattern;
        edge.target = signal.target;
        edge.source = signal.source;
        edges.push_back(std::move(edge));
    }
    learner_->endSession(edges);
}

void Engine::activate(const fcitx::InputMethodEntry &,
                      fcitx::InputContextEvent &event) {
    // 切到会心时把 8 个动作挂到这个输入框的状态栏。
    if (actions_) {
        actions_->attachTo(event.inputContext());
    }
}

void Engine::deactivate(const fcitx::InputMethodEntry &entry,
                        fcitx::InputContextEvent &event) {
    // 切走时把动作从状态栏摘掉，再照旧走 reset。
    if (actions_) {
        actions_->detachFrom(event.inputContext());
    }
    reset(entry, event);
}

void Engine::reset(const fcitx::InputMethodEntry &,
                   fcitx::InputContextEvent &event) {
    auto *inputContext = event.inputContext();
    auto *state = inputContext->propertyFor(&factory_);
    // 失焦、切换输入法都算会话结束：信号先交给学习，再清证据。
    if (loggable(inputContext)) {
        settleLearning(state);
    } else {
        state->session()->tracker().takeStrongSignals();
    }
    state->learnSeen = false;
    state->session()->clear();
    state->session()->resetSession();
    state->resetLogState();
    inputContext->inputPanel().reset();
    inputContext->updatePreedit();
    inputContext->updateUserInterface(fcitx::UserInterfaceComponent::InputPanel);
}

bool Engine::attachPhrases(State *state, bool allowed) {
    auto *session = state->session();
    const PhraseTable *previous = session->phrases();
    const std::uint64_t previousGeneration = session->phraseGeneration();
    if (!allowed || !phrases_.enabled()) {
        session->setPhrases(nullptr);
        return previous != nullptr;
    }
    const std::uint64_t generation = phrases_.generation();
    session->setPhrases(&phrases_, generation);
    // 表指针或 generation 变了，setPhrases 刚让候选缓存失效。
    return previous != &phrases_ || previousGeneration != generation;
}

void Engine::commitCandidate(fcitx::InputContext *inputContext, State *state,
                             std::size_t index) {
    // 数字键、候选点击都走这里。回车原样上屏在 keyEvent 里单独处理。
    auto *session = state->session();

    // select 之后候选缓存会失效，日志要的字段先取下来。
    const std::string keys = session->keys();
    const std::string pinyin = session->preedit();
    const bool logging = eventLog_.enabled() && loggable(inputContext);
    std::vector<std::string> top;
    bool corrected = false;
    bool sentence = false;
    bool phrase = false;
    bool emoji = false;
    if (logging) {
        const auto &candidates = session->candidates();
        for (std::size_t i = 0; i < candidates.size() && i < 9; ++i) {
            top.push_back(candidates[i].text);
        }
        if (index < candidates.size()) {
            corrected = candidates[index].correction;
            sentence = candidates[index].sentence;
            phrase = candidates[index].phrase;
            emoji = candidates[index].emoji;
        }
    }

    std::string text;
    bool complete = false;
    if (!session->select(index, text, &complete)) {
        session->clear();
        state->composing = false;
        updateUI(inputContext);
        return;
    }
    if (!text.empty()) {
        inputContext->commitString(text);
    }
    if (!complete) {
        // 只上屏了前缀，剩余拼音留在缓冲里接着选。
        // 不写 commit 日志：这次组句还没结束，等整段上屏时一起记。
        updateUI(inputContext);
        return;
    }
    session->clear();

    if (logging && !text.empty()) {
        // 表情/符号走另一套候选通道，日志记 emoji，回放按 other 单列。
        std::string_view origin;
        if (phrase) {
            origin = "phrase";
        } else if (emoji) {
            origin = "emoji";
        }
        logCommit(inputContext, state, index, text, keys, pinyin, top,
                  corrected, sentence, origin);
    }
    if (learner_ && loggable(inputContext)) {
        learner_->noteCommit();
    }
    state->composing = false;
    updateUI(inputContext);
}

void Engine::logCommit(fcitx::InputContext *inputContext, State *state,
                       std::int64_t index, const std::string &text,
                       const std::string &keys, const std::string &pinyin,
                       const std::vector<std::string> &top, bool corrected,
                       bool sentence, std::string_view source) {
    const auto now = std::chrono::steady_clock::now();
    const std::string app = inputContext->program();

    std::int64_t ms = 0;
    if (state->composing) {
        ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                 now - state->composeStart)
                 .count();
    }

    LogEvent commit;
    commit.kind = LogEvent::Kind::Commit;
    commit.id = nextCommitId_++;
    commit.app = app;
    commit.keys = keys;
    commit.pinyin = pinyin;
    commit.text = text;
    commit.index = index;
    commit.top = top;
    // 回车原样上屏传 source=raw；其余按候选类型分。
    commit.source = source.empty()
                        ? (sentence ? "sentence" : "word")
                        : std::string(source);
    commit.corrected = corrected;
    commit.ms = ms;
    commit.cap = capabilityLabel(inputContext);
    const std::uint64_t id = commit.id;
    eventLog_.push(std::move(commit));

    // 上次上屏后被退格删掉，这一次又上屏了。
    if (state->retractPending && now - state->retractAt <= kRetractWindow) {
        if (text != state->retractText &&
            inputContext->capabilityFlags().test(
                fcitx::CapabilityFlag::SurroundingText)) {
            LogEvent retract;
            retract.kind = LogEvent::Kind::Retract;
            retract.app = app;
            retract.text = state->retractText;
            retract.chosen = text;
            eventLog_.push(std::move(retract));
        }
        if (now - state->retractAt <= kRetypeWindow) {
            LogEvent retype;
            retype.kind = LogEvent::Kind::Retype;
            retype.app = app;
            retype.before = state->retractText;
            retype.after = text;
            retype.of = state->retractOf;
            eventLog_.push(std::move(retype));
        }
    }
    state->retractPending = false;

    state->hasLastCommit = true;
    state->lastCommitText = text;
    state->lastCommitId = id;
    state->lastCommitAt = now;
}

void Engine::updateUI(fcitx::InputContext *inputContext) {
    auto *state = inputContext->propertyFor(&factory_);
    auto *session = state->session();
    auto &panel = inputContext->inputPanel();
    panel.reset();

    if (!session->empty()) {
        const auto preedit = session->preedit();
        if (!preedit.empty()) {
            const fcitx::Text text(preedit);
            panel.setPreedit(text);
            panel.setClientPreedit(text);
        }

        const auto &candidates = session->candidates();
        if (!candidates.empty()) {
            auto list = std::make_unique<fcitx::CommonCandidateList>();
            list->setPageSize(session->pageSize());
            list->setSelectionKey(selectionKeys());
            for (std::size_t i = 0; i < candidates.size(); ++i) {
                list->append<HuixinCandidateWord>(
                    this, state, i, fcitx::Text(candidates[i].text),
                    candidates[i].correction, candidates[i].badge);
            }
            list->setGlobalCursorIndex(0);
            panel.setCandidateList(std::move(list));
        }
    }

    inputContext->updatePreedit();
    inputContext->updateUserInterface(fcitx::UserInterfaceComponent::InputPanel);
}

void Engine::keyEvent(const fcitx::InputMethodEntry &,
                      fcitx::KeyEvent &keyEvent) {
    if (keyEvent.isRelease()) {
        return;
    }
    auto *inputContext = keyEvent.inputContext();
    auto *state = inputContext->propertyFor(&factory_);
    auto *session = state->session();

    // 词库没加载上：不做任何拦截，按键照常交给应用。
    if (!session->available()) {
        return;
    }

    // 会话键 = (app, InputContext, 空闲 < 5 min)。换应用、空闲超时都重开。
    // 重开之前把上一段会话的强信号交给学习。
    const auto now = std::chrono::steady_clock::now();
    const std::string program = inputContext->program();
    if (learner_ && loggable(inputContext) && state->learnSeen &&
        (program != state->learnApp || now - state->learnLastKey >= kLearnIdle)) {
        settleLearning(state);
    }
    state->learnApp = program;
    state->learnLastKey = now;
    state->learnSeen = true;
    session->noteApp(program);
    session->expireSession();
    // 配置可能刚改过，下一键按新值展示。
    session->setDualTrack(dualTrack());
    session->setPageSize(config_.PageSize.value());
    session->setFuzzy(fuzzyOptionsOf(config_));
    // 密码框什么都不记，学习也关掉。
    const bool canLog = loggable(inputContext);
    session->setLearningEnabled(canLog);
    // 短语：按键路径上只 stat 一次，不读盘。文件真变了就把读盘
    // 放到事件循环里做一个 defer，按键这一趟不碰文件。
    // 密码框不刷新、不匹配，连 stat 都不做。
    if (canLog) {
        if (attachPhrases(state, true) && !session->empty()) {
            // 候选缓存刚失效：面板里还是旧的页，数字键会错位，重建。
            updateUI(inputContext);
        }
        if (phrases_.changed() && !phraseReloadEvent_) {
            // 事件源要靠这个 unique_ptr 活着，回调跑完自己销毁。
            phraseReloadEvent_ =
                instance_->eventLoop().addDeferEvent(
                    [this](fcitx::EventSource *) {
                        phrases_.refreshIfChanged();
                        phraseReloadEvent_.reset();
                        return false;
                    });
        }
    } else {
        attachPhrases(state, false);
    }
    // 全局权重只查内存表；学习器没开时直接返回 0，不做任何 IO。
    session->setGlobalLookup([this](std::string_view pattern,
                                    std::string_view target) {
        if (!learner_ || !learner_->enabled()) {
            return 0.0;
        }
        const auto record = learner_->find(std::string(pattern),
                                           std::string(target));
        if (!record) {
            return 0.0;
        }
        // w 是 log10 量级，wMax 默认 1.0。
        return std::min(1.0, record->w);
    });
    // 候选补齐：只查内存索引，不读盘、不复制整张表。
    session->setGlobalTargets([this](std::string_view pattern) {
        if (!learner_ || !learner_->enabled()) {
            return std::vector<std::string>();
        }
        return learner_->targets(pattern);
    });

    const auto &key = keyEvent.key();
    if (key.isModifier()) {
        return;
    }

    const bool logging = eventLog_.enabled() && loggable(inputContext);

    if (key.check(FcitxKey_Escape)) {
        if (session->empty()) {
            return;
        }
        // 放弃缓冲：退格到空的串记为拆字证据，run 也断开。
        session->cancelCompose();
        session->clear();
        state->composing = false;
        updateUI(inputContext);
        keyEvent.filterAndAccept();
        return;
    }

    if (key.check(FcitxKey_BackSpace)) {
        if (session->empty()) {
            // 缓冲是空的，这一下删的是上次上屏的字。先挂起，等下次上屏定性。
            if (logging && state->hasLastCommit &&
                now - state->lastCommitAt <= kRetractWindow) {
                state->retractPending = true;
                state->retractText = state->lastCommitText;
                state->retractOf = state->lastCommitId;
                state->retractAt = now;
                state->hasLastCommit = false;
            }
            // 会话层单独记一次删除：连续删超过 8 字就整段作废。
            session->deleteCommitted(1);
            return;
        }
        session->backspace();
        updateUI(inputContext);
        keyEvent.filterAndAccept();
        return;
    }

    // 中文标点：缓冲非空先把首选上屏，再输全角。
    // [ ] 从这里起归标点，翻页只剩 - / = 与 PageUp / PageDown。
    if (config_.Punctuation.value()) {
        if (auto hit = punctuationForKey(key, !session->empty())) {
            if (hit->commitFirst) {
                // 复用候选上屏，日志与学习信号照常记。
                commitCandidate(inputContext, state, 0);
            }
            inputContext->commitString(hit->text);
            keyEvent.filterAndAccept();
            return;
        }
    }

    // 状态栏动作的快捷键：只在缓冲为空、没按 Shift 时生效，不抢正常输入。
    if (actions_) {
        const int index = actions_->shortcutAction(key, session->empty());
        if (index >= 0) {
            if (auto *action =
                    actions_->at(static_cast<std::size_t>(index))) {
                action->activate(inputContext);
                keyEvent.filterAndAccept();
                return;
            }
        }
    }

    // 翻页：候选页由列表对象自己管，不重建。只在真能翻时吞键，
    // 否则 - / = 照常交给应用。[ ] 只在标点开关关着时走到这里。
    {
        auto candidateList = inputContext->inputPanel().candidateList();
        if (candidateList && !candidateList->empty() && !session->empty()) {
            auto *pageable = candidateList->toPageable();
            if (pageable) {
                const bool prevKey = key.check(FcitxKey_minus) ||
                                     key.check(FcitxKey_bracketleft) ||
                                     key.check(FcitxKey_Prior);
                const bool nextKey = key.check(FcitxKey_equal) ||
                                     key.check(FcitxKey_bracketright) ||
                                     key.check(FcitxKey_Next);
                if (prevKey && pageable->hasPrev()) {
                    pageable->prev();
                    inputContext->updateUserInterface(
                        fcitx::UserInterfaceComponent::InputPanel);
                    keyEvent.filterAndAccept();
                    return;
                }
                if (nextKey && pageable->hasNext()) {
                    pageable->next();
                    inputContext->updateUserInterface(
                        fcitx::UserInterfaceComponent::InputPanel);
                    keyEvent.filterAndAccept();
                    return;
                }
            }
        }
    }

    const int index = selectionIndex(key);
    if (index >= 0) {
        auto candidateList = inputContext->inputPanel().candidateList();
        if (!candidateList || candidateList->empty() || session->empty()) {
            return; // 没候选就别吞数字键
        }
        // candidate() 的 i 是页内下标，翻页后自然就选当前页。
        if (index >= candidateList->size()) {
            return; // 越界放行
        }
        candidateList->candidate(index).select(inputContext);
        keyEvent.filterAndAccept();
        return;
    }

    if (key.check(FcitxKey_space)) {
        if (session->empty()) {
            return;
        }
        auto candidateList = inputContext->inputPanel().candidateList();
        if (!candidateList || candidateList->empty()) {
            return;
        }
        int cursor = candidateList->cursorIndex();
        if (cursor < 0 || cursor >= candidateList->size()) {
            cursor = 0; // 页首没有光标，落回第一条
        }
        candidateList->candidate(cursor).select(inputContext);
        keyEvent.filterAndAccept();
        return;
    }

    if (key.check(FcitxKey_Return) || key.check(FcitxKey_KP_Enter)) {
        if (session->empty()) {
            return; // 空缓冲不吞回车
        }
        // 回车原样上屏：把原始按键串交给应用，不走候选。
        const std::string raw = session->keys();
        const std::string pinyin = session->preedit();
        inputContext->commitString(raw);
        session->clear();
        updateUI(inputContext);
        // 先记日志再结束组句，ms 才按这次输入的起点算。
        if (logging && !raw.empty()) {
            logCommit(inputContext, state, -1, raw, raw, pinyin, {}, false,
                      false, "raw");
        }
        state->composing = false;
        keyEvent.filterAndAccept();
        return;
    }

    const char letter = letterOf(key);
    if (letter != 0) {
        if (session->empty()) {
            state->composeStart = std::chrono::steady_clock::now();
            state->composing = true;
        }
        if (!session->type(std::string(1, letter))) {
            return;
        }
        updateUI(inputContext);
        keyEvent.filterAndAccept();
        return;
    }

    // 没接住的键原样交给客户端。只在上屏缓冲非空时记，免得把日常按键记满。
    if (logging && !session->empty()) {
        LogEvent passthrough;
        passthrough.kind = LogEvent::Kind::Passthrough;
        passthrough.app = inputContext->program();
        passthrough.key = key.toString();
        eventLog_.push(std::move(passthrough));
    }
}

} // namespace huixin

class HuixinEngineFactory final : public fcitx::AddonFactory {
public:
    fcitx::AddonInstance *create(fcitx::AddonManager *manager) override {
        return new huixin::Engine(manager->instance());
    }
};

FCITX_ADDON_FACTORY(HuixinEngineFactory);
