#include "huixin.h"

#include <fcitx/addonfactory.h>
#include <fcitx/addonmanager.h>
#include <fcitx/candidatelist.h>
#include <fcitx/inputcontext.h>
#include <fcitx/inputpanel.h>
#include <fcitx/text.h>
#include <fcitx-utils/key.h>
#include <fcitx-utils/keysym.h>
#include <fcitx-utils/log.h>

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace huixin {

namespace {

/// 每页 5 个，配置项留到 M6。
constexpr int kPageSize = 5;

/// 退格后多久内再上屏算「重打」。
constexpr auto kRetypeWindow = std::chrono::seconds(3);

/// 上屏后多久内退格算「可能撤回」。
constexpr auto kRetractWindow = std::chrono::seconds(5);

/// 与会话层同一个空闲上限；超了就算换会话。
constexpr auto kLearnIdle = std::chrono::minutes(5);

/// 双轨只认 HUIXIN_DUAL=1，未设或其他值一律单轨。
bool dualTrackFromEnv() {
    const char *value = std::getenv("HUIXIN_DUAL");
    return value && std::strcmp(value, "1") == 0;
}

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
        // 标记由 PinyinSession 产出，这里只负责显示。
        if (!badge.empty()) {
            setComment(fcitx::Text(badge));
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

State::State(PinyinCore *core, bool dualTrack)
    : session_(std::make_unique<PinyinSession>(core->ime(),
                                               &core->corrector())) {
    session_->setDualTrack(dualTrack);
}

void State::resetLogState() {
    composing = false;
    hasLastCommit = false;
    retractPending = false;
    lastCommitText.clear();
    retractText.clear();
}

Engine::Engine(fcitx::Instance *instance)
    : dualTrack_(dualTrackFromEnv()),
      factory_([this](fcitx::InputContext &) {
          return new State(&core_, dualTrack_);
      }),
      eventLog_(EventLog::enabledFromEnv()) {
    // 敲错表、纠错档在启动时准备一次。
    core_.setupCorrection();
    // 开关与事件日志同一套：只认 HUIXIN_LEARN=1，默认关。
    // 关闭时不建目录、不起线程。
    if (GlobalLearner::enabledFromEnv()) {
        learner_ = std::make_unique<GlobalLearner>(
            GlobalLearner::configFromEnv());
    }
    instance->inputContextManager().registerProperty("huixinState",
                                                     &factory_);
    FCITX_INFO() << "huixin " << HUIXIN_VERSION << " loaded";
    if (eventLog_.enabled()) {
        FCITX_INFO() << "huixin: 事件日志已开启";
    }
    if (learner_) {
        FCITX_INFO() << "huixin: 全局学习已开启 " << learner_->path();
    }
    if (dualTrack_) {
        FCITX_INFO() << "huixin: 双轨已开启";
    }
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

void Engine::commitCandidate(fcitx::InputContext *inputContext, State *state,
                             std::size_t index) {
    auto *session = state->session();

    // select 之后候选缓存会失效，日志要的字段先取下来。
    const std::string keys = session->keys();
    const std::string pinyin = session->preedit();
    const bool logging = eventLog_.enabled() && loggable(inputContext);
    std::vector<std::string> top;
    bool corrected = false;
    bool sentence = false;
    if (logging) {
        const auto &candidates = session->candidates();
        for (std::size_t i = 0; i < candidates.size() && i < 9; ++i) {
            top.push_back(candidates[i].text);
        }
        if (index < candidates.size()) {
            corrected = candidates[index].correction;
            sentence = candidates[index].sentence;
        }
    }

    std::string text;
    if (!session->select(index, text)) {
        session->clear();
        state->composing = false;
        updateUI(inputContext);
        return;
    }
    if (!text.empty()) {
        inputContext->commitString(text);
    }
    session->clear();

    if (logging && !text.empty()) {
        logCommit(inputContext, state, index, text, keys, pinyin, top,
                  corrected, sentence);
    }
    if (learner_ && loggable(inputContext)) {
        learner_->noteCommit();
    }
    state->composing = false;
    updateUI(inputContext);
}

void Engine::logCommit(fcitx::InputContext *inputContext, State *state,
                       std::size_t index, const std::string &text,
                       const std::string &keys, const std::string &pinyin,
                       const std::vector<std::string> &top, bool corrected,
                       bool sentence) {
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
    commit.source = sentence ? "sentence" : "word";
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
            list->setPageSize(kPageSize);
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
    // 密码框什么都不记，学习也关掉。
    session->setLearningEnabled(loggable(inputContext));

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

    const int index = selectionIndex(key);
    if (index >= 0) {
        auto candidateList = inputContext->inputPanel().candidateList();
        if (!candidateList || candidateList->empty() ||
            index >= candidateList->size()) {
            return; // 没候选就别吞数字键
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
        const int cursor = std::max(candidateList->cursorIndex(), 0);
        candidateList->candidate(cursor).select(inputContext);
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
