#include "huixin.h"

#include "panel_notify.h"

#include "core/expr_eval.h"
#include "core/fullwidth.h"
#include "core/money.h"
#include "core/platform.h"
#include "core/punctuation.h"
#include "core/traditional.h"
#include "key_convert.h"

#include <fcitx/action.h>
#include <fcitx/addonfactory.h>
#include <fcitx/addonmanager.h>
#include <fcitx/candidatelist.h>
#include <fcitx/inputcontext.h>
#include <fcitx/inputmethodentry.h>
#include <fcitx/inputmethodmanager.h>
#include <fcitx/inputpanel.h>
#include <fcitx/text.h>
#include <fcitx/userinterfacemanager.h>
#include <fcitx-utils/cutf8.h>
#include <fcitx-utils/event.h>
#include <fcitx-utils/key.h>
#include <fcitx-utils/keysym.h>
#include <fcitx-utils/log.h>
#include <fcitx-utils/textformatflags.h>

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <unistd.h>

namespace huixin {

namespace {

/// 状态栏「日志」动作打开的数据目录：$XDG_DATA_HOME/huixin，
/// 没设就用 ~/.local/share/huixin。与学习器、日志同根。
std::string defaultDataDir() {
    return platform::dataDir();
}

/// 环境变量 HUIXIN_DUAL=1 可强制打开双轨；配置默认双轨，显式 False 仍可被覆盖。
bool envDualTrack() {
    return platform::envFlag("HUIXIN_DUAL");
}

/// 退格后多久内再上屏算「重打」。
constexpr auto kRetypeWindow = std::chrono::seconds(3);

/// 上屏后多久内退格算「可能撤回」。
constexpr auto kRetractWindow = std::chrono::seconds(5);

/// 本次组句已用时（毫秒），不在组句时为 0。
std::int64_t composeMs(const State *state) {
    if (state == nullptr || !state->composing) {
        return 0;
    }
    return std::chrono::duration_cast<std::chrono::milliseconds>(
               std::chrono::steady_clock::now() - state->composeStart)
        .count();
}

/// 与会话层同一个空闲上限；超了就算换会话。
constexpr auto kLearnIdle = std::chrono::minutes(5);

/// 一次上屏后最多链式联想两跳。
constexpr std::size_t kAssocMaxHops = 2;

/// 会话内词对最多留这么多条，长会话不无限涨。
constexpr std::size_t kAssocHistoryMax = 256;

/// 记下已上屏的文本尾巴。上限与追加逻辑在 punctuation 里，探针直接调
/// 同一份 `appendTail()`。
void appendContextTail(State *state, std::string_view text) {
    appendTail(state->contextTail, text);
}

/// fcitx5 fullwidth addon 注册的动作名与「全角中」图标名。
constexpr const char *kFullwidthAction = "fullwidth";
constexpr const char *kFullwidthActiveIcon = "fcitx-fullwidth-active";

bool addonFullwidthActive(const fcitx::Action *action) {
    return action && action->icon(nullptr) == kFullwidthActiveIcon;
}

/// 退格删掉尾巴上的一个 UTF-8 字符。
void popContextTail(State *state) {
    std::string &tail = state->contextTail;
    while (!tail.empty() &&
           (static_cast<unsigned char>(tail.back()) & 0xC0) == 0x80) {
        tail.pop_back();
    }
    if (!tail.empty()) {
        tail.pop_back();
    }
}

/// 读客户端 surroundingText：光标回移到了最近一次上屏文本内部就挂起回溯。
/// 只在客户端支持且配置有效时读；不复制整段文本。
void observeBacktrackCursor(State *state,
                            const fcitx::InputContext *inputContext,
                            std::chrono::steady_clock::time_point now) {
    if (!state->backtrack.hasRecentCommit) {
        return;
    }
    if (!inputContext->capabilityFlags().test(
            fcitx::CapabilityFlag::SurroundingText)) {
        return;
    }
    const fcitx::SurroundingText &surrounding =
        inputContext->surroundingText();
    if (!surrounding.isValid()) {
        return;
    }
    const std::string &text = surrounding.text();
    const unsigned int cursor = surrounding.cursor();
    if (cursor > fcitx_utf8_strnlen(text.c_str(), text.size())) {
        return;
    }
    if (backtrackCursorInside(text, cursor, state->backtrack.recentText)) {
        state->backtrack.startPending(
            state->backtrack.recentText, state->backtrack.recentKeys,
            state->backtrack.recentJianpin, state->backtrack.recentApp,
            true, now);
    }
}

/// 取尾巴最后 count 个字符；不够 count 个返回空串。
std::string tailSuffixChars(const std::string &tail, std::size_t count) {
    std::size_t start = tail.size();
    while (count > 0 && start > 0) {
        --start;
        while (start > 0 &&
               (static_cast<unsigned char>(tail[start]) & 0xC0) == 0x80) {
            --start;
        }
        --count;
    }
    return count == 0 ? tail.substr(start) : std::string();
}

/// 光标前这一行，用于判「在写代码」。只在客户端支持 surroundingText 时取。
/// 只借用客户端缓存里的字节，不复制整行，keyEvent 里可以调。
std::optional<std::string_view>
lineBeforeCursor(const fcitx::InputContext *inputContext) {
    if (!inputContext->capabilityFlags().test(
            fcitx::CapabilityFlag::SurroundingText)) {
        return std::nullopt;
    }
    const fcitx::SurroundingText &surrounding = inputContext->surroundingText();
    if (!surrounding.isValid()) {
        return std::nullopt;
    }
    const std::string &text = surrounding.text();
    const unsigned int cursor = surrounding.cursor();
    const char *begin = text.c_str();
    // cursor 以字符计；越界就退化为尾巴，别让 nth_char 走出字符串。
    if (cursor > fcitx_utf8_strnlen(begin, text.size())) {
        return std::nullopt;
    }
    const char *end = fcitx_utf8_get_nth_char(begin, cursor);
    const std::string_view before(begin, static_cast<std::size_t>(end - begin));
    const auto newline = before.find_last_of('\n');
    return newline == std::string_view::npos ? before
                                             : before.substr(newline + 1);
}

/// 记一条会话词对，超上限从最旧的开始丢。
void pushAssocPair(State *state, const std::string &next) {
    if (!state->assocPrev.empty()) {
        state->assocHistory.push_back(
            SessionBigram{state->assocPrev, next, ++state->assocSeq});
        if (state->assocHistory.size() > kAssocHistoryMax) {
            state->assocHistory.erase(state->assocHistory.begin());
        }
    }
    state->assocPrev = next;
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
        fcitx::Key(FcitxKey_5), fcitx::Key(FcitxKey_6),
        fcitx::Key(FcitxKey_7), fcitx::Key(FcitxKey_8),
        fcitx::Key(FcitxKey_9),
    };
    return keys;
}

/// 数字 1–9 在本页内的下标；其他键返回 -1。
int selectionIndex(const fcitx::Key &key) {
    if (!key.isSimple()) {
        return -1;
    }
    const auto sym = key.sym();
    if (sym >= FcitxKey_1 && sym <= FcitxKey_9) {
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

/// 数字键的字符值；主键盘与数字小键盘都认，别的返回 0。
char digitOf(const fcitx::Key &key) {
    const fcitx::KeySym sym = key.sym();
    if (sym >= FcitxKey_0 && sym <= FcitxKey_9) {
        return static_cast<char>('0' + (sym - FcitxKey_0));
    }
    if (sym >= FcitxKey_KP_0 && sym <= FcitxKey_KP_9) {
        return static_cast<char>('0' + (sym - FcitxKey_KP_0));
    }
    return 0;
}

class HuixinCandidateWord final : public fcitx::CandidateWord {
public:
    HuixinCandidateWord(Engine *engine, State *state, std::size_t index,
                        fcitx::Text text, bool correction,
                        const std::string &badge, std::size_t pageSize,
                        bool assoc = false, bool smart = false,
                        bool money = false, bool vmenu = false,
                        bool calc = false, bool helpMenu = false)
        : fcitx::CandidateWord(std::move(text)), engine_(engine),
          state_(state), index_(index), correction_(correction),
          assoc_(assoc), smart_(smart), money_(money), vmenu_(vmenu),
          calc_(calc), helpMenu_(helpMenu) {
        // 标记只拼在序号后（`1↳`），不替换序号，也不并入候选文本。
        // 前 9 个位置统一设标签，没有标记时就是 `1`、`2`，与 fcitx5 默认的
        // `1. ` 不一致，但和带标记的候选同一套样式；数字键到 9，
        // 再靠后的位置不编序号。序号按页内位置算，与选词键一致。
        // 标签加粗：主题里序号与正文同色，靠字重区分（`CandidateLabelColor`）。
        const std::size_t position =
            pageSize > 0 ? index % pageSize : index;
        std::string label = candidateLabel(position, badge);
        if (calc_ && !label.empty()) {
            // 算式候选序号后带冒号（`1: =24`），与数字后的小数点区分开。
            label += ":";
        }
        if (!label.empty()) {
            setCustomLabel(
                fcitx::Text(label, fcitx::TextFormatFlag::Bold));
        }
    }

    void select(fcitx::InputContext *inputContext) const override {
        if (helpMenu_) {
            engine_->commitHelpMenuItem(inputContext, state_);
            return;
        }
        if (vmenu_) {
            engine_->commitVMenuItem(inputContext, state_, index_);
            return;
        }
        if (money_) {
            engine_->commitMoney(inputContext, state_, index_);
            return;
        }
        if (calc_) {
            engine_->commitCalc(inputContext, state_, index_);
            return;
        }
        if (assoc_) {
            engine_->commitAssoc(inputContext, state_, index_);
            return;
        }
        if (smart_) {
            engine_->commitSmartCandidate(inputContext, state_, index_);
            return;
        }
        engine_->commitCandidate(inputContext, state_, index_);
    }

    /// 走了纠错解码的候选。M3 的排序会用。
    bool correction() const { return correction_; }

private:
    Engine *engine_;
    State *state_;
    std::size_t index_;
    bool correction_;
    bool assoc_;
    bool smart_;
    bool money_;
    bool vmenu_;
    bool calc_;
    bool helpMenu_;
};

} // namespace

State::State(PinyinCore *core, bool dualTrack, int pageSize)
    : session_(std::make_unique<PinyinSession>(core->ime(),
                                               &core->corrector())) {
    session_->setDualTrack(dualTrack);
    session_->setPageSize(pageSize);
    session_->setTypoFixStore(&core->typoFix());
    // 表情/符号表全进程一份，只在启动时读盘。
    session_->setEmoji(core->emoji());
    if (const BigramModel *bigram = core->bigram()) {
        session_->setContextLookup(
            [bigram](std::string_view previous, std::string_view candidate) {
                return bigram->score(previous, candidate);
            });
        session_->setContextPredict([bigram](std::string_view previous) {
            return bigram->successors(previous);
        });
    }
    // 上下文补词要判定读音，单字表与词形表在 PinyinCore 构造时已建好。
    session_->setCharPinyin(&core->charPinyin());
    session_->setWordIndex(&core->wordIndex());
    session_->setAbbrevIndex(&core->abbrevIndex());
    session_->setUserDict(&core->userDict());
    session_->setProfDict(&core->profDict(), ProfMask{});
    // 空闲计时从构造这一刻起算，首个 `↑` 不必等满 3 s。
    smart.noteAction(std::chrono::steady_clock::now());
}

void State::resetLogState() {
    backtrack.clear();
    composing = false;
    hasLastCommit = false;
    retractPending = false;
    lastCommitText.clear();
    retractText.clear();
    contextTail.clear();
    punctPending = false;
    punctScenario.clear();
    restoreMarks.clear();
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
    for (const auto pack : {ProfPack::code, ProfPack::med, ProfPack::law}) {
        if (!core_.profDict().enabled(pack)) {
            continue;
        }
        FCITX_INFO() << "huixin: 专业词库 "
                     << (pack == ProfPack::code
                             ? "编程"
                             : (pack == ProfPack::med ? "医学" : "法律"))
                     << " " << core_.profDict().size(pack) << " 条";
    }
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
    startPanelPickListener();
    scheduleFullwidthInit();
}

Engine::~Engine() {
    fullwidthConnection_.disconnect();
    if (fullwidthInitEvent_) {
        fullwidthInitEvent_->setEnabled(false);
        fullwidthInitEvent_.reset();
    }
    flushPanelNotify();
    if (panelPickEvent_) {
        panelPickEvent_->setEnabled(false);
        panelPickEvent_.reset();
    }
    if (panelPickFd_ >= 0) {
        ::close(panelPickFd_);
        panelPickFd_ = -1;
    }
    if (!panelPickPath_.empty()) {
        ::unlink(panelPickPath_.c_str());
        panelPickPath_.clear();
    }
    if (actions_ && instance_) {
        actions_->unregisterAll(instance_->userInterfaceManager());
    }
}

void Engine::startPanelPickListener() {
    const std::string path = panelPickSocketPath();
    if (path.empty() || !instance_) {
        return;
    }
    const int fd = openPanelPickListener(path);
    if (fd < 0) {
        return;
    }
    panelPickFd_ = fd;
    panelPickPath_ = path;
    panelPickEvent_ = instance_->eventLoop().addIOEvent(
        fd, fcitx::IOEventFlag::In,
        [this](fcitx::EventSourceIO *, int, fcitx::IOEventFlags) {
            pollPanelPick();
            return true;
        });
}

void Engine::pollPanelPick() {
    if (panelPickFd_ < 0) {
        return;
    }
    for (;;) {
        const std::string line = acceptPanelPickLine(
            panelPickFd_, [this](std::string_view request) {
                return handleDecayRequest(request);
            });
        if (line.empty()) {
            break;
        }
        handlePanelPickLine(line);
    }
}

fcitx::InputContext *Engine::panelTargetContext() {
    if (!instance_) {
        return nullptr;
    }
    fcitx::InputContext *inputContext =
        instance_->inputContextManager().lastFocusedInputContext();
    if (!inputContext) {
        inputContext = panelContext_.get();
    }
    if (!inputContext) {
        inputContext = altContext_.get();
    }
    return inputContext;
}

/// 面板软键盘的按键名到 fcitx KeySym 的白名单映射。
/// 字母、数字、可见 ASCII 标点都认；多字符名只收标点键名。
FcitxKeySym panelKeySym(std::string_view name) {
    if (name == "BackSpace") {
        return FcitxKey_BackSpace;
    }
    if (name == "Return" || name == "Enter") {
        return FcitxKey_Return;
    }
    if (name == "Tab") {
        return FcitxKey_Tab;
    }
    if (name == "space") {
        return FcitxKey_space;
    }
    if (name.size() == 1) {
        const unsigned char ch = static_cast<unsigned char>(name[0]);
        if (ch < 0x21 || ch > 0x7e) {
            return FcitxKey_None;
        }
        if (ch >= 'a' && ch <= 'z') {
            return static_cast<FcitxKeySym>(FcitxKey_a + (ch - 'a'));
        }
        if (ch >= 'A' && ch <= 'Z') {
            return static_cast<FcitxKeySym>(FcitxKey_A + (ch - 'A'));
        }
        return static_cast<FcitxKeySym>(ch);
    }
    struct NamedSym {
        std::string_view name;
        FcitxKeySym sym;
    };
    static constexpr NamedSym kNamed[] = {
        {"comma", FcitxKey_comma},
        {"period", FcitxKey_period},
        {"question", FcitxKey_question},
        {"exclam", FcitxKey_exclam},
        {"semicolon", FcitxKey_semicolon},
        {"colon", FcitxKey_colon},
        {"parenleft", FcitxKey_parenleft},
        {"parenright", FcitxKey_parenright},
        {"bracketleft", FcitxKey_bracketleft},
        {"bracketright", FcitxKey_bracketright},
        {"minus", FcitxKey_minus},
        {"underscore", FcitxKey_underscore},
        {"equal", FcitxKey_equal},
        {"plus", FcitxKey_plus},
        {"slash", FcitxKey_slash},
        {"backslash", FcitxKey_backslash},
        {"apostrophe", FcitxKey_apostrophe},
        {"quotedbl", FcitxKey_quotedbl},
        {"at", FcitxKey_at},
        {"numbersign", FcitxKey_numbersign},
        {"dollar", FcitxKey_dollar},
        {"percent", FcitxKey_percent},
        {"asciicircum", FcitxKey_asciicircum},
        {"ampersand", FcitxKey_ampersand},
        {"asterisk", FcitxKey_asterisk},
        {"bar", FcitxKey_bar},
        {"yen", FcitxKey_yen},
    };
    for (const auto &entry : kNamed) {
        if (name == entry.name) {
            return entry.sym;
        }
    }
    return FcitxKey_None;
}

std::optional<std::string> Engine::handleDecayRequest(
    std::string_view line) {
    if (line != "decay" && line.rfind("decay ", 0) != 0) {
        return std::nullopt;
    }
    fcitx::InputContext *inputContext = panelTargetContext();
    State *state =
        inputContext ? inputContext->propertyFor(&factory_) : nullptr;
    if (!state || !state->session()) {
        return std::string("err no-context\n");
    }
    SessionRanker &ranker = state->session()->ranker();
    if (line == "decay list") {
        std::string out;
        for (const GreedyDecayInfo &info : ranker.greedyDecayEntries()) {
            out += info.word;
            out.push_back('\t');
            out += info.pattern;
            char buffer[192];
            std::snprintf(buffer, sizeof(buffer),
                          "\t%.6f\t%.6f\t%.6f\t%d\t%.3f\t%zu\n",
                          info.weight, info.factor, info.effective,
                          info.pinned ? 1 : 0, info.elapsedSeconds,
                          info.chars);
            out += buffer;
        }
        out += "end\n";
        return out;
    }
    const std::string_view clearPrefix = "decay clear ";
    const std::string_view resetPrefix = "decay reset ";
    if (line.rfind(clearPrefix, 0) == 0) {
        const std::string word(line.substr(clearPrefix.size()));
        if (word.empty()) {
            return std::string("err empty-word\n");
        }
        return ranker.removeGreedyDecay(word)
                   ? std::string("ok\n")
                   : std::string("err not-found\n");
    }
    if (line.rfind(resetPrefix, 0) == 0) {
        const std::string word(line.substr(resetPrefix.size()));
        if (word.empty()) {
            return std::string("err empty-word\n");
        }
        return ranker.resetGreedyDecayFactor(word)
                   ? std::string("ok\n")
                   : std::string("err not-found\n");
    }
    return std::string("err usage: decay list|clear <word>|reset <word>\n");
}

void Engine::handlePanelPickLine(std::string_view line) {
    if (!instance_) {
        return;
    }
    if (line == "toggle_fullwidth") {
        toggleFullwidth(panelTargetContext());
        return;
    }
    if (line == "fullwidth_query") {
        queueFullwidthState();
        return;
    }
    if (auto text = parsePanelCommitCommand(line)) {
        handlePanelCommit(*text);
        return;
    }
    if (auto sym = parsePanelKeyCommand(line)) {
        handlePanelKey(*sym);
        return;
    }
    const auto picked = parseAltPickCommand(line);
    if (!picked) {
        return;
    }
    fcitx::InputContext *inputContext =
        instance_->inputContextManager().lastFocusedInputContext();
    State *state =
        inputContext ? inputContext->propertyFor(&factory_) : nullptr;
    if (!state || !state->smart.active()) {
        // 面板点击不抢焦点时，兜底用最近一次发出浮层消息的输入框。
        inputContext = altContext_.get();
        if (!inputContext) {
            return;
        }
        state = inputContext->propertyFor(&factory_);
    }
    if (!state->smart.active()) {
        return;
    }
    const std::size_t index = static_cast<std::size_t>(*picked - 1);
    if (index >= state->smart.words().size()) {
        return;
    }
    if (state->smartTimer) {
        state->smartTimer.reset();
    }
    // 与 ↑ 后按数字选词同一条路径：文本、日志 index 与学习信号都一致。
    commitSmartCandidate(inputContext, state, index);
}

void Engine::handlePanelCommit(const std::string &text) {
    if (text.empty()) {
        return;
    }
    fcitx::InputContext *inputContext = panelTargetContext();
    if (!inputContext || !loggable(inputContext)) {
        // 密码框不接面板上屏。
        return;
    }
    inputContext->commitString(commitText(text));
    State *state = inputContext->propertyFor(&factory_);
    if (state) {
        appendContextTail(state, text);
        state->session()->tracker().noteContext(text);
    }
    recordFeedback(inputContext, text, "panel");
}

void Engine::handlePanelKey(const std::string &sym) {
    const FcitxKeySym keySym = panelKeySym(sym);
    if (keySym == FcitxKey_None) {
        return;
    }
    fcitx::InputContext *inputContext = panelTargetContext();
    if (!inputContext) {
        return;
    }
    const fcitx::InputMethodEntry *entry =
        instance_->inputMethodManager().entry("huixin");
    std::optional<fcitx::InputMethodEntry> fallback;
    if (!entry) {
        // 探针或尚未注册条目时也能走同一套 keyEvent。
        fallback.emplace("huixin", "会心", "zh_CN", "huixin");
        entry = &*fallback;
    }
    fcitx::KeyEvent event(inputContext, fcitx::Key(keySym));
    keyEvent(*entry, event);
    if (!event.accepted()) {
        // 面板直调 keyEvent，不经过 fcitx 的转发；没被插件接住的键在这里补发。
        inputContext->forwardKey(fcitx::Key(keySym));
    }
}

void Engine::queuePanelLine(std::string line) {
    if (line.empty()) {
        return;
    }
    pendingPanelLine_ = std::move(line);
    if (panelNotifyEvent_) {
        return;
    }
    if (!instance_) {
        notifyPanel(pendingPanelLine_);
        pendingPanelLine_.clear();
        return;
    }
    panelNotifyEvent_ = instance_->eventLoop().addDeferEvent(
        [this](fcitx::EventSource *) {
            flushPanelNotify();
            return false;
        });
}

void Engine::flushPanelNotify() {
    if (panelNotifyEvent_) {
        panelNotifyEvent_->setEnabled(false);
        panelNotifyEvent_.reset();
    }
    std::string line = std::move(pendingPanelLine_);
    pendingPanelLine_.clear();
    if (!line.empty()) {
        notifyPanel(line);
    }
}

void Engine::notifyAltPanel(fcitx::InputContext *inputContext, State *state,
                            bool visible) {
    const bool show = visible && state->smart.active() &&
                      !state->smart.words().empty();
    if (!show) {
        // 已经是隐藏状态就不再重复发，免得每次按键都写一条隐藏消息。
        if (!state->altPanelShown) {
            return;
        }
        state->altPanelShown = false;
        queuePanelLine(smartAltMessage("", "", {}, 0, 0, 0, 0, false));
        return;
    }
    state->altPanelShown = true;
    altContext_ = inputContext->watch();
    auto *session = state->session();
    const std::string base = session->preedit();
    const std::string preedit =
        base.empty() ? std::string() : smartPreedit(base);
    const fcitx::Rect &rect = inputContext->cursorRect();
    int x = rect.left();
    int y = rect.top();
    int w = rect.width();
    int h = rect.height();
    if (rect.isEmpty()) {
        x = 0;
        y = 0;
        w = 0;
        h = 0;
    }
    queuePanelLine(smartAltMessage(session->keys(), preedit,
                                   state->smart.words(), x, y, w, h, true));
}

void Engine::registerActions() {
    Actions::Hooks hooks;
    // 常用表情取自表情表；表缺失或那行坏了就静默不上屏。
    hooks.emoji = [this] {
        const EmojiTable *table = core_.emoji();
        if (!table || !table->enabled()) {
            return std::string();
        }
        auto hits = table->lookup("vweixiao", false);
        return hits.empty() ? std::string() : hits.front().text;
    };
    hooks.toggleFuzzy = [this] { return toggleFuzzy(); };
    hooks.toggleFullwidth = [this] {
        toggleFullwidth(panelTargetContext());
        return fullwidthActive_;
    };
    // 动作回调只入队，真正 fork 放到事件循环，keyEvent 里不启动进程。
    hooks.launch = [this](const std::vector<std::string> &argv) {
        launchLater(argv);
    };

    Actions::Paths paths;
    paths.phrases = defaultPhrasesPath();
    paths.logDir = defaultDataDir();

    actions_ = std::make_unique<Actions>(std::move(hooks), std::move(paths));
    actions_->registerAll(instance_->userInterfaceManager());
}

bool Engine::toggleFuzzy() {
    // 只有三组全开才翻成关，只要缺一组就一并打开。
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

std::string Engine::commitText(std::string_view text) const {
    // 关着时一个字节都不动；开着才查表。
    if (!config_.Traditional.value()) {
        return std::string(text);
    }
    return toTraditional(text);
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
        state->session()->tracker().settlePendingAssemblies(true);
        state->session()->tracker().takeAssemblies();
        state->session()->tracker().settlePendingTypoFixes(true);
        return;
    }
    // 会话收尾：还在 1 秒窗口里的整串按干净处理，发布出来再入表。
    state->session()->tracker().settlePendingAssemblies(true);
    state->session()->tracker().settlePendingTypoFixes(true);
    // 整串（含简拼同传）：正常路径在上屏时已经入表，这里兜底。
    for (const auto &assembly : state->session()->tracker().takeAssemblies()) {
        learner_->noteAssembly(assembly.pattern, assembly.target,
                               state->learnApp, assembly.jianpin);
    }
    auto signals = state->session()->tracker().takeStrongSignals();
    if (!signals.empty()) {
        std::vector<LearnedEdge> edges;
        edges.reserve(signals.size());
        for (const auto &signal : signals) {
            LearnedEdge edge;
            edge.pattern = signal.pattern;
            edge.target = signal.target;
            edge.source = signal.source;
            edge.app = state->learnApp;
            edges.push_back(std::move(edge));
        }
        learner_->endSession(edges);
    }
    // 会话收尾：没被退格打断的待定选择先定案，再取走。
    state->session()->tracker().settlePendingSelections(true);
    // 干净的选择走弱信号：立即入表，增量按 1/sqrt(n) 收缩。
    for (const auto &selection :
         state->session()->tracker().takeCleanSelections()) {
        WeakSelection weak;
        weak.pattern = selection.pattern;
        weak.target = selection.target;
        weak.session = selection.session;
        weak.leading = selection.leading;
        weak.sibling = selection.sibling;
        weak.primary = selection.primary;
        weak.source = selection.source;
        weak.app = state->learnApp;
        learner_->noteSelection(weak);
    }
}

void Engine::activate(const fcitx::InputMethodEntry &,
                      fcitx::InputContextEvent &event) {
    // 切到会心时把 9 个动作挂到这个输入框的状态栏。
    if (actions_) {
        actions_->attachTo(event.inputContext());
    }
    if (event.inputContext()) {
        panelContext_ = event.inputContext()->watch();
    }
    // 面板的自动显隐走本地 socket：fcitx5 5.1.22 没有输入法变更信号。
    notifyPanel("auto-show");
    notifyPanel(std::string("fullwidth_state ") +
                (fullwidthActive_ ? "1" : "0"));
    maybeHintMigration();
}

void Engine::scheduleFullwidthInit() {
    if (!instance_) {
        return;
    }
    // 构造函数还在 fcitx5 loadAddons 的调用栈里，此时 addon(..., true) 会被
    // AddonManager 当成重入直接抛异常，整个插件加载失败。fullwidth addon
    // 是 OnDemand，等本轮加载收尾后从事件循环里拉起。
    fullwidthInitEvent_ = instance_->eventLoop().addDeferEvent(
        [this](fcitx::EventSource *) {
            fullwidthInitEvent_.reset();
            initFullwidth();
            return false;
        });
}

void Engine::initFullwidth() {
    if (fullwidthReady_ || !instance_) {
        return;
    }
    // fullwidth addon 是 OnDemand：先拉起，才有 action 可对齐状态。
    instance_->addonManager().addon(kFullwidthAction, true);
    fcitx::Action *action = fullwidthAction();
    if (!action) {
        return;
    }
    fullwidthReady_ = true;
    fullwidthActive_ = addonFullwidthActive(action);
    fullwidthConnection_ = action->connect<fcitx::Action::Update>(
        [this](fcitx::InputContext *) {
            fcitx::Action *current = fullwidthAction();
            if (!current) {
                return;
            }
            const bool on = addonFullwidthActive(current);
            if (on != fullwidthActive_) {
                fullwidthActive_ = on;
                queueFullwidthState();
            }
        });
}

fcitx::Action *Engine::fullwidthAction() const {
    if (!instance_) {
        return nullptr;
    }
    return instance_->userInterfaceManager().lookupAction(kFullwidthAction);
}

void Engine::queueFullwidthState() {
    queuePanelLine(std::string("fullwidth_state ") +
                   (fullwidthActive_ ? "1" : "0"));
}

void Engine::toggleFullwidth(fcitx::InputContext *inputContext) {
    const bool want = !fullwidthActive_;
    fcitx::Action *action = fullwidthAction();
    if (!action || !inputContext) {
        // 没有 fullwidth addon 或没有输入框可 activate 时只改自己的状态。
        fullwidthActive_ = want;
    } else {
        if (addonFullwidthActive(action) != want) {
            // action->activate 就是 addon 的开关，切完读回状态为准。
            action->activate(inputContext);
        }
        fullwidthActive_ = addonFullwidthActive(action);
    }
    queueFullwidthState();
}

void Engine::launchLater(std::vector<std::string> argv) {
    pendingLaunches_.push_back(std::move(argv));
    if (launchEvent_) {
        return;
    }
    launchEvent_ = instance_->eventLoop().addDeferEvent(
        [this](fcitx::EventSource *) {
            auto pending = std::move(pendingLaunches_);
            pendingLaunches_.clear();
            launchEvent_.reset();
            for (const auto &launch : pending) {
                Actions::spawnDetached(launch);
            }
            return false;
        });
}

void Engine::maybeHintMigration() {
    if (migrationHintShown_) {
        return;
    }
    migrationHintShown_ = true;
    if (config_.Migration.value()) {
        return;
    }
    const std::string dir = defaultDataDir();
    if (dir.empty()) {
        return;
    }
    std::error_code ec;
    const std::filesystem::path weights =
        std::filesystem::path(dir) / "learning" / "weights.tsv";
    if (std::filesystem::exists(weights, ec) && !ec) {
        return;
    }
    FCITX_INFO() << "可从现用输入法迁移学习数据：huixin-settings migrate "
                    "--from <目录>";
}

void Engine::deactivate(const fcitx::InputMethodEntry &entry,
                        fcitx::InputContextEvent &event) {
    // 切走时把动作从状态栏摘掉，再照旧走 reset。
    if (actions_) {
        actions_->detachFrom(event.inputContext());
    }
    notifyPanel("auto-hide");
    reset(entry, event);
}

void Engine::reset(const fcitx::InputMethodEntry &,
                   fcitx::InputContextEvent &event) {
    auto *inputContext = event.inputContext();
    auto *state = inputContext->propertyFor(&factory_);
    // 失焦、切换输入法都算会话结束：进行中的分段草稿直接丢弃，不学。
    state->session()->tracker().discardDraft();
    // 信号先交给学习，再清证据。
    if (loggable(inputContext)) {
        settleLearning(state);
    } else {
        state->session()->tracker().takeStrongSignals();
        state->session()->tracker().takeAssemblies();
        // 密码框永远不留待定选择。
        state->session()->tracker().discardSelections();
    }
    state->learnSeen = false;
    // j/ 金额候选随失焦收起。
    state->moneyJActive = false;
    state->moneyJDigits.clear();
    state->moneyJResults.clear();
    state->calcKeys.clear();
    state->calcActive = false;
    state->calcResults.clear();
    state->vmenu.reset();
    state->helpMenu.reset();
    state->session()->clear();
    state->session()->resetSession();
    state->resetLogState();
    // 联想随失焦收起，会话内词对也一并清掉。
    state->assocActive = false;
    state->assocCtx.clear();
    state->assocWords.clear();
    state->assocHistory.clear();
    state->assocPrev.clear();
    state->assocSeq = 0;
    state->assocHops = 0;
    // 备用模式随失焦退回，定时器一并放开。
    state->smart.reset();
    state->smartMainPage = 0;
    state->smartMainKeys.clear();
    if (state->smartTimer) {
        state->smartTimer.reset();
    }
    cancelFuzzyTimer(state);
    inputContext->inputPanel().reset();
    // 失焦 / 切换输入法时备用集浮层跟着收起。
    notifyAltPanel(inputContext, state, false);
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

void Engine::commitMoney(fcitx::InputContext *inputContext, State *state,
                         std::size_t index) {
    if (!state->moneyJActive || index >= state->moneyJResults.size()) {
        return;
    }
    state->backtrack.clear();
    const std::string text = state->moneyJResults[index];
    if (!text.empty()) {
        inputContext->commitString(commitText(text));
        appendContextTail(state, text);
        recordFeedback(inputContext, text, "money",
                       std::string(), state->moneyJDigits,
                       static_cast<std::int64_t>(index));
    }
    // j/ 金额候选不写学习权重，也不挂撤回 / 联想。
    state->moneyJActive = false;
    state->moneyJDigits.clear();
    state->moneyJResults.clear();
    state->composing = false;
    state->hasLastCommit = false;
    state->retractPending = false;
    updateUI(inputContext);
}

void Engine::commitCalc(fcitx::InputContext *inputContext, State *state,
                        std::size_t index) {
    if (!state->calcActive || index >= state->calcResults.size() ||
        state->calcKeys.empty()) {
        return;
    }
    state->backtrack.clear();
    const std::string result = state->calcResults[index];
    const std::string expr = state->calcKeys;
    const bool replace = index != 0;
    // 先收起候选/预编辑，再改客户端文本：否则真实客户端里还挂着
    // calcKeys 的 clientPreedit，deleteSurroundingText 可能删不到算式。
    state->calcKeys.clear();
    state->calcActive = false;
    state->calcResults.clear();
    state->composing = false;
    state->hasLastCommit = false;
    state->retractPending = false;
    updateUI(inputContext);
    if (!replace) {
        // 1 号：在已上屏算式后面追加 `=结果`，不删原有文本。
        inputContext->commitString(commitText(result));
        appendContextTail(state, result);
    } else {
        // 2 号：删掉已上屏的算式，再写结果。
        inputContext->deleteSurroundingText(
            -static_cast<int>(expr.size()),
            static_cast<unsigned int>(expr.size()));
        const std::string suffix =
            tailSuffixChars(state->contextTail, expr.size());
        const auto normalized = normalizeArith(suffix);
        if (normalized && *normalized == expr) {
            state->contextTail.erase(
                state->contextTail.size() - suffix.size());
        }
        inputContext->commitString(commitText(result));
        appendContextTail(state, result);
    }
    recordFeedback(inputContext, result, "calc", std::string(), expr,
                   static_cast<std::int64_t>(index));
    updateUI(inputContext);
}

void Engine::commitVMenuItem(fcitx::InputContext *inputContext, State *state,
                             std::size_t index) {
    if (!state->vmenu.active) {
        return;
    }
    state->backtrack.clear();
    if (!state->vmenu.entries) {
        if (index >= static_cast<std::size_t>(kVMenuCategoryCount)) {
            return;
        }
        state->vmenu.entries = true;
        state->vmenu.category = static_cast<int>(index);
        const PhraseTable *phrases = phrases_.enabled() ? &phrases_ : nullptr;
        state->vmenu.items = vmenuItems(state->vmenu.category,
                                        *core_.kaomoji(), core_.emoji(),
                                        phrases, platform::systemNow());
        updateUI(inputContext);
        return;
    }
    if (index >= state->vmenu.items.size()) {
        return;
    }
    const std::string text = state->vmenu.items[index];
    if (!text.empty()) {
        inputContext->commitString(commitText(text));
        appendContextTail(state, text);
        recordFeedback(inputContext, text, "vmenu", std::string(),
                       std::string(), static_cast<std::int64_t>(index));
    }
    // 快捷菜单上屏不是选词学习信号：不记权重、不写日志、不挂撤回。
    state->vmenu.reset();
    state->composing = false;
    state->hasLastCommit = false;
    state->retractPending = false;
    updateUI(inputContext);
}

void Engine::commitHelpMenuItem(fcitx::InputContext *inputContext,
                                State *state) {
    state->helpMenu.reset();
    state->session()->clear();
    state->composing = false;
    state->hasLastCommit = false;
    state->retractPending = false;
    if (loggable(inputContext)) {
        std::string before;
        std::string after;
        bool haveSurrounding = false;
        if (inputContext->capabilityFlags().test(
                fcitx::CapabilityFlag::SurroundingText)) {
            const fcitx::SurroundingText &surrounding =
                inputContext->surroundingText();
            if (surrounding.isValid()) {
                const std::string &text = surrounding.text();
                const unsigned int cursor = surrounding.cursor();
                const char *begin = text.c_str();
                if (cursor <= fcitx_utf8_strnlen(begin, text.size())) {
                    const char *mid = fcitx_utf8_get_nth_char(begin, cursor);
                    const std::string_view all(text);
                    const std::size_t split =
                        static_cast<std::size_t>(mid - begin);
                    before = utf8Tail(all.substr(0, split), 40);
                    after = utf8Head(all.substr(split), 20);
                    haveSurrounding = true;
                }
            }
        }
        if (!haveSurrounding) {
            // 客户端不给 surroundingText 时用本会话最近上屏的尾巴兜底。
            before = utf8Tail(state->contextTail, 40);
            after.clear();
        }
        feedback_.startMark(inputContext->program(), HUIXIN_VERSION, before,
                            after, platform::systemNow());
    }
    updateUI(inputContext);
}

void Engine::flushCalcRaw(fcitx::InputContext *inputContext, State *state) {
    if (!state->calcActive) {
        return;
    }
    // 候选收起时 `=` 按字面交给应用。
    inputContext->commitString("=");
    appendContextTail(state, "=");
    recordFeedback(inputContext, "=", "calc", std::string(), state->calcKeys);
    state->calcKeys.clear();
    state->calcActive = false;
    state->calcResults.clear();
    updateUI(inputContext);
}

void Engine::commitCandidate(fcitx::InputContext *inputContext, State *state,
                             std::size_t index) {
    // 数字键、候选点击都走这里。回车原样上屏在 keyEvent 里单独处理。
    auto *session = state->session();
    state->assocActive = false;

    // select 之后候选缓存会失效，日志要的字段先取下来。
    const std::string keys = session->keys();
    const std::string pinyin = session->preedit();
    const auto commitNow = std::chrono::steady_clock::now();
    const bool canTrack = loggable(inputContext) && learning();
    state->backtrack.expire(commitNow);
    if (canTrack && state->backtrack.pendingAlive(commitNow)) {
        session->suppressNextRetract();
    }
    const bool logging = eventLog_.enabled() && loggable(inputContext);
    const bool canLog = loggable(inputContext);
    std::vector<std::string> top;
    bool corrected = false;
    bool sentence = false;
    bool phrase = false;
    bool emoji = false;
    // 反馈记录独立于 EventLog 开关：候选信息始终在清空前取下来。
    if (canLog) {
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
        session->clearSuppressNextRetract();
        session->clear();
        state->composing = false;
        updateUI(inputContext);
        return;
    }
    if (!text.empty()) {
        inputContext->commitString(commitText(text));
        appendContextTail(state, text);
    }
    if (!complete) {
        // 只上屏了前缀，剩余拼音留在缓冲里接着选。
        // 不写 commit 日志：这次组句还没结束，等整段上屏时一起记。
        session->clearSuppressNextRetract();
        updateUI(inputContext);
        return;
    }
    session->clear();

    std::string_view origin;
    if (phrase) {
        origin = "phrase";
    } else if (emoji) {
        origin = "emoji";
    }
    if (canLog && !text.empty()) {
        const std::string source =
            origin.empty()
                ? std::string(sentence ? "sentence" : "word")
                : std::string(origin);
        recordFeedback(inputContext, text, source, keys, pinyin,
                       static_cast<std::int64_t>(index), corrected,
                       composeMs(state), top);
    }
    if (logging && !text.empty()) {
        // 表情/符号走另一套候选通道，日志记 emoji，回放按 other 单列。
        logCommit(inputContext, state, index, text, keys, pinyin, top,
                  corrected, sentence, origin);
    }
    if (learner_ && loggable(inputContext)) {
        // 分次选词拼出的整串立即入表：同串下次输入第一条就是它。
        for (const auto &assembly :
             state->session()->tracker().takeAssemblies()) {
            learner_->noteAssembly(assembly.pattern, assembly.target,
                                   inputContext->program(),
                                   assembly.jianpin);
        }
        // 上一次上屏的待定选择在这次上屏时已转正：取走记入权重。
        // 强信号仍等到会话结束再结算，这里只动弱信号。
        for (const auto &selection :
             state->session()->tracker().takeCleanSelections()) {
            WeakSelection weak;
            weak.pattern = selection.pattern;
            weak.target = selection.target;
            weak.session = selection.session;
            weak.leading = selection.leading;
            weak.sibling = selection.sibling;
            weak.primary = selection.primary;
            weak.source = selection.source;
            weak.app = inputContext->program();
            learner_->noteSelection(weak);
        }
        learner_->noteCommit();
    }
    if (canTrack && !text.empty() && !keys.empty()) {
        session->finishBacktrackCommit(state->backtrack, learner_.get(),
                                       inputContext->program(), keys, text,
                                       std::chrono::steady_clock::now(), true);
    }
    state->composing = false;
    // 会话词对：上一次上屏按词级追加，供会话内联想用。
    // 去重要用到上一次上屏，先在入队前取下来。
    const std::string previous = state->assocPrev;
    if (!text.empty()) {
        pushAssocPair(state, text);
    }
    state->assocHops = 0;
    if (startAssoc(inputContext, state, text, previous)) {
        return;
    }
    updateUI(inputContext);
}

void Engine::commitAssoc(fcitx::InputContext *inputContext, State *state,
                         std::size_t index) {
    // 数字键、候选点击走同一条路；越界当没点。
    if (!state->assocActive || index >= state->assocWords.size()) {
        return;
    }
    const std::string word = state->assocWords[index];
    const std::string ctx = state->assocCtx;
    const bool logging = eventLog_.enabled() && loggable(inputContext);
    state->backtrack.clear();
    if (!word.empty()) {
        inputContext->commitString(commitText(word));
        appendContextTail(state, word);
        if (loggable(inputContext)) {
            state->session()->tracker().noteContext(word);
        }
        recordFeedback(inputContext, word, "assoc", std::string(), ctx,
                       static_cast<std::int64_t>(index));
    }
    if (logging && !word.empty()) {
        // 联想选择只记日志，不产学习信号。
        LogEvent commit;
        commit.kind = LogEvent::Kind::Commit;
        commit.id = nextCommitId_++;
        commit.app = inputContext->program();
        commit.pinyin = ctx;
        commit.text = word;
        commit.index = static_cast<std::int64_t>(index);
        commit.source = "assoc";
        commit.cap = capabilityLabel(inputContext);
        eventLog_.push(std::move(commit));
    }
    state->assocActive = false;
    if (word.empty()) {
        updateUI(inputContext);
        return;
    }
    // 联想上屏不算一次选词：不让后面的退格误判成撤回。
    state->hasLastCommit = false;
    state->retractPending = false;
    // 词对进会话历史，链式联想从这里查。
    // 去重要用到上一条上屏，先在入队前取下来。
    const std::string previous = state->assocPrev;
    pushAssocPair(state, word);
    ++state->assocHops;
    if (state->assocHops < kAssocMaxHops &&
        startAssoc(inputContext, state, word, previous)) {
        return;
    }
    updateUI(inputContext);
}

void Engine::commitSmartCandidate(fcitx::InputContext *inputContext,
                                  State *state, std::size_t index) {
    // 备用集与主候选同一行：选中路径照 commitCandidate，只换文本来源。
    auto *session = state->session();
    const auto &words = state->smart.words();
    if (index >= words.size()) {
        return;
    }
    const std::string text = words[index].text;
    // 选完就回主候选，下一次输入仍是默认视图。
    state->smart.leave();
    state->assocActive = false;

    const std::string keys = session->keys();
    const std::string pinyin = session->preedit();
    const bool logging = eventLog_.enabled() && loggable(inputContext);
    const bool canLog = loggable(inputContext);
    std::vector<std::string> top;
    if (canLog) {
        for (const auto &candidate : session->candidates()) {
            if (top.size() >= 9) {
                break;
            }
            top.push_back(candidate.text);
        }
    }

    // 主候选里已有的词仍走会话选择，保留分次选择语义。
    const auto &main = session->candidates();
    for (std::size_t i = 0; i < main.size(); ++i) {
        if (main[i].text == text) {
            // 备用集里选中的是主候选的同一条：直接复用原路径，
            // 日志、学习、置顶与联想一并照常。
            commitCandidate(inputContext, state, i);
            return;
        }
    }

    // 主候选没有这条：整段上屏。缓冲随之清空，日志 origin 记 smart。
    const auto smartNow = std::chrono::steady_clock::now();
    const bool canTrack = loggable(inputContext) && learning();
    state->backtrack.expire(smartNow);
    if (canTrack && state->backtrack.pendingAlive(smartNow)) {
        session->suppressNextRetract();
    }
    session->clear();
    inputContext->commitString(commitText(text));
    appendContextTail(state, text);
    if (loggable(inputContext)) {
        // 备用集里选中就是一次选择：条数按「备用集位置 + 1」记，
        // 位置不是第 1 时才挂待定选择，与主候选的数字键同一口径。
        SelectionInfo info;
        info.count = main.size() + index + 1;
        info.index = index + 1;
        session->tracker().noteCommit(text, keys, SourceKind::Full, &info);
    }
    if (canLog && !text.empty()) {
        recordFeedback(inputContext, text, "smart", keys, pinyin,
                       static_cast<std::int64_t>(index), false,
                       composeMs(state), top);
    }
    if (logging && !text.empty()) {
        // 多词候选的整串也按一次上屏记：index 用备用集里的位置。
        logCommit(inputContext, state, static_cast<std::int64_t>(index), text,
                  keys, pinyin, top, false, false, "smart");
    }
    if (learner_ && loggable(inputContext)) {
        // 待定选择当场结算：备用集里的选择不该等到下一次上屏。
        state->session()->tracker().settlePendingSelections(true);
        for (const auto &selection :
             state->session()->tracker().takeCleanSelections()) {
            WeakSelection weak;
            weak.pattern = selection.pattern;
            weak.target = selection.target;
            weak.session = selection.session;
            weak.leading = selection.leading;
            weak.sibling = selection.sibling;
            weak.primary = selection.primary;
            weak.source = selection.source;
            weak.app = inputContext->program();
            learner_->noteSelection(weak);
        }
        learner_->noteCommit();
    }
    if (canTrack && !text.empty() && !keys.empty()) {
        session->finishBacktrackCommit(state->backtrack, learner_.get(),
                                       inputContext->program(), keys, text,
                                       std::chrono::steady_clock::now(), true);
    }
    state->composing = false;
    const std::string previous = state->assocPrev;
    if (!text.empty()) {
        pushAssocPair(state, text);
    }
    state->assocHops = 0;
    if (startAssoc(inputContext, state, text, previous)) {
        return;
    }
    updateUI(inputContext);
}

bool Engine::startAssoc(fcitx::InputContext *inputContext, State *state,                        const std::string &text,
                        const std::string &previous) {
    // 联想只在明文框、缓冲为空、开关打开时出现。
    if (!config_.Assoc.value() || !loggable(inputContext) || text.empty()) {
        return false;
    }
    // 刚上屏的词、上一次上屏的词、上下文本身都不再推；suggestAssoc
    // 另外把 context 自身也挡掉，这里把两次上屏都交进去。
    std::vector<std::string> exclude;
    exclude.push_back(text);
    if (!previous.empty() && previous != text) {
        exclude.push_back(previous);
    }
    const auto words = suggestAssoc(core_.bigram(), state->assocHistory,
                                    text, kAssocLimit, exclude);
    if (words.empty()) {
        return false;
    }
    state->assocWords = words;
    state->assocCtx = text;
    state->assocActive = true;
    updateUI(inputContext);
    return true;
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
            FeedbackEvent fb;
            fb.kind = "retract";
            fb.app = app;
            fb.text = state->retractText;
            fb.chosen = text;
            feedback_.recordRecent(fb);
        }
        if (now - state->retractAt <= kRetypeWindow) {
            LogEvent retype;
            retype.kind = LogEvent::Kind::Retype;
            retype.app = app;
            retype.before = state->retractText;
            retype.after = text;
            retype.of = state->retractOf;
            eventLog_.push(std::move(retype));
            FeedbackEvent fb;
            fb.kind = "retype";
            fb.app = app;
            fb.before = state->retractText;
            fb.after = text;
            feedback_.recordRecent(fb);
        }
    }
    state->retractPending = false;

    state->hasLastCommit = true;
    state->lastCommitText = text;
    state->lastCommitId = id;
    state->lastCommitAt = now;
}

void Engine::recordFeedback(fcitx::InputContext *inputContext,
                            const std::string &text,
                            const std::string &source,
                            const std::string &keys,
                            const std::string &pinyin, std::int64_t index,
                            bool corrected, std::int64_t ms,
                            const std::vector<std::string> &top) {
    if (!inputContext || !loggable(inputContext) || text.empty()) {
        return;
    }
    FeedbackEvent event;
    event.ts = platform::formatLocalIso(platform::systemNow());
    event.kind = "commit";
    event.app = inputContext->program();
    event.keys = keys;
    event.pinyin = pinyin;
    event.text = text;
    event.index = index;
    event.corrected = corrected;
    event.source = source;
    event.ms = ms;
    event.top = top;
    feedback_.recordOutput(std::move(event));
}

void Engine::updateUI(fcitx::InputContext *inputContext) {
    auto *state = inputContext->propertyFor(&factory_);
    auto *session = state->session();
    auto &panel = inputContext->inputPanel();
    panel.reset();
    syncFuzzyTimer(inputContext, state);

    // h/ 帮助菜单：只有一层，preedit 固定 h/，一条「标记上下文」。
    if (state->helpMenu.active) {
        const fcitx::Text preedit("h/");
        panel.setPreedit(preedit);
        panel.setClientPreedit(preedit);
        auto list = std::make_unique<fcitx::CommonCandidateList>();
        list->setPageSize(1);
        list->setSelectionKey(selectionKeys());
        list->append<HuixinCandidateWord>(
            this, state, 0, fcitx::Text("标记上下文"), false,
            std::string(), 1, false, false, false, false, false, true);
        list->setGlobalCursorIndex(0);
        panel.setCandidateList(std::move(list));
        notifyAltPanel(inputContext, state, false);
        inputContext->updatePreedit();
        inputContext->updateUserInterface(
            fcitx::UserInterfaceComponent::InputPanel);
        return;
    }

    // v/ 快捷菜单：preedit 固定显示 v/，分类层 5 项常驻一页，
    // 条目层按 PageSize 分页；两份都走同一套候选组件。
    if (state->vmenu.active) {
        const fcitx::Text preedit("v/");
        panel.setPreedit(preedit);
        panel.setClientPreedit(preedit);
        auto list = std::make_unique<fcitx::CommonCandidateList>();
        const std::vector<std::string> *texts = nullptr;
        std::size_t pageSize = 5;
        if (state->vmenu.entries) {
            pageSize = static_cast<std::size_t>(session->pageSize());
            texts = &state->vmenu.items;
        } else {
            texts = &vmenuCategoryLabels();
            pageSize = texts->size();
        }
        // 空分类（短语表未启用或为空、日期生成失败）也要能展示 v/，
        // 但 CommonCandidateList 空表上设光标会抛异常，0 条时不设。
        if (pageSize == 0) {
            pageSize = 1;
        }
        list->setPageSize(static_cast<int>(pageSize));
        list->setSelectionKey(selectionKeys());
        for (std::size_t i = 0; i < texts->size(); ++i) {
            list->append<HuixinCandidateWord>(
                this, state, i, fcitx::Text((*texts)[i]), false,
                std::string(), pageSize, false, false, false, true);
        }
        if (!texts->empty()) {
            list->setGlobalCursorIndex(0);
        }
        panel.setCandidateList(std::move(list));
        notifyAltPanel(inputContext, state, false);
        inputContext->updatePreedit();
        inputContext->updateUserInterface(
            fcitx::UserInterfaceComponent::InputPanel);
        return;
    }

    // 算式计算：preedit 只显示触发的算式，候选两条（追加结果 / 替换结果）。
    if (state->calcActive && !state->calcKeys.empty() && session->empty()) {
        const fcitx::Text preedit(state->calcKeys);
        panel.setPreedit(preedit);
        panel.setClientPreedit(preedit);
        auto list = std::make_unique<fcitx::CommonCandidateList>();
        const std::size_t pageSize =
            state->calcResults.empty() ? 1 : state->calcResults.size();
        list->setPageSize(static_cast<int>(pageSize));
        list->setSelectionKey(selectionKeys());
        for (std::size_t i = 0; i < state->calcResults.size(); ++i) {
            list->append<HuixinCandidateWord>(
                this, state, i, fcitx::Text(state->calcResults[i]), false,
                std::string(), pageSize, false, false, false, false, true);
        }
        list->setGlobalCursorIndex(0);
        panel.setCandidateList(std::move(list));
        notifyAltPanel(inputContext, state, false);
        inputContext->updatePreedit();
        inputContext->updateUserInterface(
            fcitx::UserInterfaceComponent::InputPanel);
        return;
    }

    // 联想：缓冲为空，只放候选，不设 preedit。选择走 commitAssoc。
    if (state->assocActive && session->empty() && !state->assocWords.empty()) {
        auto list = std::make_unique<fcitx::CommonCandidateList>();
        // 联想一行一条，不按设置页的页大小拆页。
        list->setPageSize(static_cast<int>(state->assocWords.size()));
        list->setSelectionKey(selectionKeys());
        for (std::size_t i = 0; i < state->assocWords.size(); ++i) {
            list->append<HuixinCandidateWord>(
                this, state, i, fcitx::Text(state->assocWords[i]), false,
                std::string(kAssocBadge), state->assocWords.size(), true);
        }
        list->setGlobalCursorIndex(0);
        panel.setCandidateList(std::move(list));
        notifyAltPanel(inputContext, state, false);
        inputContext->updatePreedit();
        inputContext->updateUserInterface(
            fcitx::UserInterfaceComponent::InputPanel);
        return;
    }

    // j/ 金额候选：preedit 固定显示 j/，三条候选同页。
    if (state->moneyJActive && !state->moneyJResults.empty() &&
        session->empty()) {
        const fcitx::Text preedit("j/");
        panel.setPreedit(preedit);
        panel.setClientPreedit(preedit);
        auto list = std::make_unique<fcitx::CommonCandidateList>();
        const std::size_t pageSize = state->moneyJResults.size();
        list->setPageSize(static_cast<int>(pageSize));
        list->setSelectionKey(selectionKeys());
        for (std::size_t i = 0; i < state->moneyJResults.size(); ++i) {
            list->append<HuixinCandidateWord>(
                this, state, i, fcitx::Text(state->moneyJResults[i]), false,
                std::string(), pageSize, false, false, true);
        }
        list->setGlobalCursorIndex(0);
        panel.setCandidateList(std::move(list));
        notifyAltPanel(inputContext, state, false);
        inputContext->updatePreedit();
        inputContext->updateUserInterface(
            fcitx::UserInterfaceComponent::InputPanel);
        return;
    }

    if (!session->empty()) {
        // 备用模式：同一份候选行换成备用集，preedit 末尾贴符号标记。
        // 备用集不拆页，数字键与点击都按这份列表取。
        if (state->smart.active() && !state->smart.words().empty()) {
            const auto preedit = session->preedit();
            if (!preedit.empty()) {
                const fcitx::Text text(smartPreedit(preedit));
                panel.setPreedit(text);
                panel.setClientPreedit(text);
            }
            const auto &words = state->smart.words();
            const std::size_t size = words.size();
            auto list = std::make_unique<fcitx::CommonCandidateList>();
            list->setPageSize(static_cast<int>(size));
            list->setSelectionKey(selectionKeys());
            for (std::size_t i = 0; i < size; ++i) {
                list->append<HuixinCandidateWord>(
                    this, state, i, fcitx::Text(words[i].text), false,
                    std::string(kSmartBadge), size, false, true);
            }
            list->setGlobalCursorIndex(0);
            panel.setCandidateList(std::move(list));
            notifyAltPanel(inputContext, state, true);
            inputContext->updatePreedit();
            inputContext->updateUserInterface(
                fcitx::UserInterfaceComponent::InputPanel);
            return;
        }
        // 主候选重建后回到第一页，备用模式的翻页判定跟着复位。
        state->smartMainPage = 0;
        const auto preedit = session->preedit();
        if (!preedit.empty()) {
            const fcitx::Text text(preedit);
            panel.setPreedit(text);
            panel.setClientPreedit(text);
        }

        const auto &candidates = session->candidates();
        if (!candidates.empty()) {
            auto list = std::make_unique<fcitx::CommonCandidateList>();
            const std::size_t pageSize =
                static_cast<std::size_t>(session->pageSize());
            list->setPageSize(static_cast<int>(pageSize));
            list->setSelectionKey(selectionKeys());
            for (std::size_t i = 0; i < candidates.size(); ++i) {
                list->append<HuixinCandidateWord>(
                    this, state, i, fcitx::Text(candidates[i].text),
                    candidates[i].correction, candidates[i].badge, pageSize);
            }
            list->setGlobalCursorIndex(0);
            panel.setCandidateList(std::move(list));
        }
    }

    notifyAltPanel(inputContext, state, false);
    inputContext->updatePreedit();
    inputContext->updateUserInterface(fcitx::UserInterfaceComponent::InputPanel);
}

void Engine::configureSmart(State *state, bool allowed) {
    // 密码框等场景整组关掉，设置里关掉也一样：没有学习来源，
    // 备用集只剩同键词形，那也够不上「你可能要打的词」。
    if (!allowed || !config_.SmartSet.value()) {
        state->smart.setLearningEnabled(false);
        state->smart.setSources(SmartSources{});
        state->smart.leave();
        return;
    }
    SmartSources sources;
    // 学过的目标与权重：只查内存表，与候选补齐、提位同一套接口。
    sources.learned = [this](std::string_view pattern) {
        if (!learner_ || !learner_->enabled()) {
            return std::vector<std::string>();
        }
        return learner_->targets(pattern);
    };
    sources.weight = [this](std::string_view pattern,
                            std::string_view target) {
        if (!learner_ || !learner_->enabled()) {
            return 0.0;
        }
        const auto record = learner_->find(std::string(pattern),
                                           std::string(target));
        return record ? std::min(1.0, record->w) : 0.0;
    };
    // 会话说置顶：重打置顶仍在有效期内，备用集里第 1 条给它。
    sources.retop = [state](std::string_view pattern) {
        return state->session()->ranker().retopTarget(std::string(pattern));
    };
    // 上文后词：来自本进程的 ngram 模型，只读内存。
    const BigramModel *bigram = core_.bigram();
    if (bigram != nullptr) {
        sources.predict = [bigram](std::string_view previous) {
            std::vector<NextWord> rows;
            for (const auto &[word, count] : bigram->next(previous, 12)) {
                rows.push_back(NextWord{word, count});
            }
            return rows;
        };
    }
    sources.forms = [this](std::string_view keys) {
        return dictionaryForms(*core_.ime(), keys);
    };
    sources.frequency = [this](std::string_view word) {
        return languageModelFrequency(*core_.ime(), word);
    };
    // 上下文词只收打得出来的：与候选组装同一口径，逐字查读音表。
    // 简拼串在这里过不了（`zg` 不是合法拼音），交给同键词形那一路。
    const PinyinOfChar *charPinyin = &core_.charPinyin();
    sources.compatible = [charPinyin](std::string_view word,
                                      std::string_view keys) {
        return textConsumesKeys(word, keys, *charPinyin);
    };
    state->smart.setIdleTrigger(std::chrono::milliseconds(
        config_.SmartSetSeconds.value() * 1000));
    state->smart.setLearningEnabled(true);
    state->smart.setSources(std::move(sources));
}

void Engine::scheduleSmartTimer(State *state,
                                fcitx::InputContext *inputContext) {
    if (!state->smart.active() || state->smartTimer || !instance_) {
        return;
    }
    // 10 s 到期退回主候选：只改界面，键不经手。事件源自己拿着，
    // 回调里自毁；输入框跟着 watch 引用走，失焦后不再碰它。
    auto ref = inputContext->watch();
    state->smartTimer = instance_->eventLoop().addTimeEvent(
        CLOCK_MONOTONIC, fcitx::now(CLOCK_MONOTONIC) + 10000000, 1000000,
        [this, state, ref](fcitx::EventSourceTime *, std::uint64_t) {
            state->smartTimer.reset();
            fcitx::InputContext *inputContext = ref.get();
            if (inputContext == nullptr) {
                return true;
            }
            if (state->smart.tick(std::chrono::steady_clock::now())) {
                updateUI(inputContext);
            }
            return true;
        });
}

void Engine::cancelFuzzyTimer(State *state) {
    if (state && state->fuzzyTimer) {
        state->fuzzyTimer->setEnabled(false);
        state->fuzzyTimer.reset();
    }
}

void Engine::syncFuzzyTimer(fcitx::InputContext *inputContext, State *state) {
    if (!instance_ || !inputContext || !state) {
        return;
    }
    auto *session = state->session();
    const bool pending =
        !session->empty() && session->delayPending() &&
        !state->helpMenu.active && !state->vmenu.active &&
        !state->calcActive && !state->moneyJActive &&
        !state->assocActive && !state->smart.active();
    if (!pending) {
        cancelFuzzyTimer(state);
        return;
    }
    const auto waitMs = session->delayPendingWait().count();
    const std::uint64_t deadline =
        fcitx::now(CLOCK_MONOTONIC) +
        static_cast<std::uint64_t>(waitMs > 0 ? waitMs : 1) * 1000ULL;
    if (state->fuzzyTimer) {
        state->fuzzyTimer->setTime(deadline);
        state->fuzzyTimer->setEnabled(true);
        return;
    }
    // 模糊 1 s、常错 0.5 s，共用这一只停顿定时器，按最早到期的排。
    // 按键会重置时间，清空 / 失焦直接取消；到点只重建一次。
    auto ref = inputContext->watch();
    state->fuzzyTimer = instance_->eventLoop().addTimeEvent(
        CLOCK_MONOTONIC, deadline, 100000,
        [this, state, ref](fcitx::EventSourceTime *, std::uint64_t) {
            state->fuzzyTimer.reset();
            fcitx::InputContext *current = ref.get();
            if (current == nullptr) {
                return true;
            }
            State *st = current->propertyFor(&factory_);
            if (st != state) {
                return true;
            }
            if (st->session()->revealDelayedDue()) {
                updateUI(current);
            } else {
                syncFuzzyTimer(current, st);
            }
            return true;
        });
}

void Engine::keyEvent(const fcitx::InputMethodEntry &,
                      fcitx::KeyEvent &keyEvent) {
    if (keyEvent.isRelease()) {
        return;
    }
    auto *inputContext = keyEvent.inputContext();
    if (inputContext) {
        panelContext_ = inputContext->watch();
    }
    auto *state = inputContext->propertyFor(&factory_);
    auto *session = state->session();

    // 词库没加载上：不做任何拦截，按键照常交给应用。
    if (!session->available()) {
        return;
    }
    // 标记收集的超时保护：到点或块数满就收尾，不阻塞按键。
    feedback_.tick(platform::systemNow());

    // 会话键 = (app, InputContext, 空闲 < 5 min)。换应用、空闲超时都重开。
    // 重开之前把上一段会话的强信号交给学习。
    const auto now = std::chrono::steady_clock::now();
    const std::string program = inputContext->program();
    const bool appChanged =
        state->learnSeen && program != state->learnApp;
    const bool newSession =
        state->learnSeen &&
        (appChanged || now - state->learnLastKey >= kLearnIdle);
    if (appChanged) {
        // 切应用是上下文中断：分段草稿清空，不学。
        state->session()->tracker().discardDraft();
    }
    if (learner_ && loggable(inputContext) && newSession) {
        settleLearning(state);
    }
    if (newSession) {
        // 联想词对按会话攒：换应用或空闲超时也一并清掉。
        state->assocHistory.clear();
        state->assocPrev.clear();
        state->assocSeq = 0;
        state->assocActive = false;
        state->assocWords.clear();
        // j/ 金额候选跟着会话走：换应用、空闲超时都不残留。
        state->moneyJActive = false;
        state->moneyJDigits.clear();
        state->moneyJResults.clear();
        state->calcKeys.clear();
        state->calcActive = false;
        state->calcResults.clear();
        // 快捷菜单同理，不跨会话残留。
        state->vmenu.reset();
        state->helpMenu.reset();
        state->backtrack.clear();
        // 面板若还挂着上一会话的联想，立刻收掉。
        updateUI(inputContext);
    }
    state->learnApp = program;
    state->learnLastKey = now;
    state->learnSeen = true;
    session->noteApp(program);
    session->expireSession();
    // 配置可能刚改过，下一键按新值展示。
    session->setDualTrack(dualTrack());
    session->setPageSize(config_.PageSize.value());
    session->setRetopSeconds(config_.RetopSeconds.value());
    session->setContextWeight(config_.ContextWeight.value());
    session->setGreedyDecayMode(config_.GreedyDecayMode.value());
    session->setGreedyDecayTime(config_.GreedyDecayTime.value());
    session->setGreedyDecayChars(config_.GreedyDecayChars.value());
    session->setFuzzy(fuzzyOptionsOf(config_));
    session->setFuzzyDelay(config_.FuzzyDelay.value());
    session->setTypoFixEnabled(config_.TypoFix.value());
    session->setShuangpin(schemeOf(config_.Shuangpin.value()));
    session->setShowFullPinyin(config_.ShowFullPinyin.value());
    // 三个专业词库开关每键同步：改了设置，下一键就按新值出词。
    ProfMask profMask;
    profMask.code = config_.ProfCode.value();
    profMask.med = config_.ProfMed.value();
    profMask.law = config_.ProfLaw.value();
    session->setProfDict(&core_.profDict(), profMask);
    // 密码框什么都不记，学习也关掉。
    const bool canLog = loggable(inputContext);
    session->setLearningEnabled(canLog);
    // 备用集的来源：一律只查内存，密码框整组关掉。
    // 开关或时长改过，下一键就按新值走；来源钩子只在开关打开时接一次。
    if (!canLog) {
        configureSmart(state, false);
    } else if (!config_.SmartSet.value()) {
        // 设置里关掉：立刻清来源，下次打开时重接。
        configureSmart(state, false);
        state->smartConfigured = false;
    } else {
        if (!state->smartConfigured) {
            configureSmart(state, true);
            state->smartConfigured = true;
        }
        // 时长改过就改成员，不重建来源钩子。
        state->smart.setIdleTrigger(std::chrono::milliseconds(
            config_.SmartSetSeconds.value() * 1000));
    }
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
    // 应用层权重：按当前应用查桶，只查内存；应用为空时恒为 0。
    session->setAppLookup([this, state](std::string_view pattern,
                                        std::string_view target) {
        if (!learner_ || !learner_->enabled() || state->learnApp.empty()) {
            return 0.0;
        }
        const auto record = learner_->findApp(state->learnApp,
                                              std::string(pattern),
                                              std::string(target));
        if (!record) {
            return 0.0;
        }
        return std::min(1.0, record->w);
    });
    session->setAppPromotion([this, state](std::string_view pattern,
                                           std::string_view target) {
        if (!learner_ || !learner_->enabled() || state->learnApp.empty()) {
            return 0;
        }
        return learner_->promotionLevelApp(state->learnApp,
                                           std::string(pattern),
                                           std::string(target));
    });
    // 候选补齐：只查内存索引，不读盘、不复制整张表。
    session->setGlobalTargets([this](std::string_view pattern) {
        if (!learner_ || !learner_->enabled()) {
            return std::vector<std::string>();
        }
        return learner_->targets(pattern);
    });
    // 选择提位：跨会话攒够次数的目标进前 2 / 置顶，同样只查内存。
    session->setGlobalPromotion([this](std::string_view pattern,
                                       std::string_view target) {
        if (!learner_ || !learner_->enabled()) {
            return 0;
        }
        return learner_->promotionLevel(std::string(pattern),
                                        std::string(target));
    });
    // 撤销抑制：候选上按过 Delete 的词按现有半衰期衰减，只查内存。
    session->setGlobalSuppress([this](std::string_view pattern,
                                      std::string_view target) {
        if (!learner_ || !learner_->enabled()) {
            return 0.0;
        }
        return learner_->suppression(std::string(pattern),
                                     std::string(target));
    });
    // 撤销入口：只写内存与待写队列，落盘走学习器自己的节流。
    session->setUnlearnHook([this, state](std::string_view pattern,
                                          std::string_view target) {
        if (!learner_ || !learner_->enabled()) {
            return;
        }
        learner_->unlearn(std::string(pattern), std::string(target),
                          state->learnApp);
    });
    // 当场纠正：重打 / 撤回改选按强信号入表，重开应用后仍生效。
    // 撤回改选带被否掉的旧词：给它记一条抑制，只降位不删除。
    // 与撤销一样只写内存，落盘走节流。
    session->setCorrectionHook([this, state](std::string_view pattern,
                                             std::string_view target,
                                             std::string_view rejected) {
        if (!learner_ || !learner_->enabled()) {
            return;
        }
        learner_->noteCorrection(std::string(pattern), std::string(target),
                                 std::string(rejected), state->learnApp);
    });
    session->setLearningInvalidateHook([this]() {
        if (learner_ && learner_->enabled()) {
            learner_->cancelLastCorrection();
        }
    });

    const auto &key = keyEvent.key();
    if (key.isModifier()) {
        return;
    }
    // 每个有效按键都算一次操作：连续操作期从这里往前推。
    if (loggable(inputContext)) {
        session->noteOperation();
    }
    // 光标移动也是上下文边界：分段组装草稿立即清空，不学。
    if (session->empty() &&
        (key.check(FcitxKey_Left) || key.check(FcitxKey_Right) ||
         key.check(FcitxKey_Home) || key.check(FcitxKey_End) ||
         key.check(FcitxKey_Up) || key.check(FcitxKey_Down) ||
         key.check(FcitxKey_Tab))) {
        session->noteBoundary();
    }

    // 光标回溯：光标回移到刚上屏文本内部，或退格后的 1 秒连续操作期，
    // 都在这条状态机里推进；学习关闭 / 密码框整组清掉。
    state->backtrack.expire(now);
    const bool canTrackBacktrack = loggable(inputContext) && learning();
    if (!canTrackBacktrack) {
        state->backtrack.clear();
    } else {
        if (session->empty()) {
            observeBacktrackCursor(state, inputContext, now);
        }
        if (state->backtrack.pending) {
            state->backtrack.touchPending(now);
        }
    }

    // Ctrl+Shift+Z：回滚最近一条学习。缓冲非空一律不拦，组句中的撤销
    // 组合仍归应用。只在真弹出一层时吞键，栈空就照常交给应用。
    const auto keyStates = key.states();
    if (session->empty() && loggable(inputContext) && learner_ &&
        learner_->enabled() &&
        keyStates.testAny(fcitx::KeyState::Ctrl) &&
        keyStates.testAny(fcitx::KeyState::Shift) &&
        !keyStates.testAny(fcitx::KeyState::Alt) &&
        !keyStates.testAny(fcitx::KeyState::Super) &&
        (key.sym() == FcitxKey_Z || key.sym() == FcitxKey_z)) {
        const auto undone = learner_->undoLast();
        if (undone.found) {
            FCITX_DEBUG() << "huixin: 撤销学习 " << undone.pattern << " → "
                          << undone.target
                          << (undone.removed ? "（条目移除）" : "（权重回滚）");
            keyEvent.filterAndAccept();
            return;
        }
    }

    // 备用模式：数字键与空格直接选备用集里那一条（候选对象带 smart 标记，
    // select 走 commitSmartCandidate）；其余键先退回主候选，再走原逻辑。
    // ↑ / ↓ 由下面的分支单独接管。
    const bool upKey = key.check(FcitxKey_Up);
    const bool downKey = key.check(FcitxKey_Down);
    if (state->smart.active() && !upKey && !downKey) {
        auto smartList = inputContext->inputPanel().candidateList();
        const int smartIndex = selectionIndex(key);
        if (smartIndex >= 0 && smartList && !smartList->empty() &&
            smartIndex < smartList->size()) {
            smartList->candidate(smartIndex).select(inputContext);
            keyEvent.filterAndAccept();
            return;
        }
        if (key.check(FcitxKey_space) && smartList && !smartList->empty()) {
            int cursor = smartList->cursorIndex();
            if (cursor < 0 || cursor >= smartList->size()) {
                cursor = 0;
            }
            smartList->candidate(cursor).select(inputContext);
            keyEvent.filterAndAccept();
            return;
        }
        state->smart.leave();
        if (state->smartTimer) {
            state->smartTimer.reset();
        }
        updateUI(inputContext);
    }
    // 10 s 到期退回：下次按键时补一次判定，定时器不在也能兜住。
    if (state->smart.tick(now)) {
        if (state->smartTimer) {
            state->smartTimer.reset();
        }
        updateUI(inputContext);
    }
    // 翻页位置：列表每键重建，这里只记自己的键串与页码。
    if (!session->empty() && session->keys() != state->smartMainKeys) {
        state->smartMainKeys = session->keys();
        state->smartMainPage = 0;
    }
    // 键在动就算一次动作，3 s 空闲从最后一次按键起算。
    if (!upKey && !downKey) {
        state->smart.noteAction(now);
    }
    // `↑` / `↓`：只在组句分支里接管；非组句照常交给应用。
    // 空闲判定要用「这一键之前」的上次动作时间，所以先判键再记动作。
    // 备用集关着时这两个键也不接管，照常交给应用。
    if (config_.SmartSet.value() && !session->empty() && (upKey || downKey)) {
        if (upKey) {
            SmartInput input;
            input.keys = session->keys();
            for (const auto &candidate : session->candidates()) {
                input.main.push_back(candidate.text);
            }
            input.context = session->tracker().contextText();
            input.paged = state->smartMainPage > 0;
            state->smart.handleUp(input, now);
            scheduleSmartTimer(state, inputContext);
        } else {
            state->smart.handleDown();
            if (state->smartTimer) {
                state->smartTimer.reset();
            }
        }
        state->smart.noteAction(now);
        session->noteOperation();
        updateUI(inputContext);
        keyEvent.filterAndAccept();
        return;
    }

    // 刚上屏的是半角标点：只认下一次按键；别的键一来就作废。
    if (!key.check(FcitxKey_BackSpace)) {
        state->punctPending = false;
    }

    const bool logging = eventLog_.enabled() && loggable(inputContext);

    // ---- h/ 帮助菜单 ----
    // 单打 h 照常走拼音；缓冲恰好是 h 时再按 / 才进菜单。
    // 菜单独立于拼音缓冲，不写日志、不写学习权重、不动上下文尾巴。
    if (state->helpMenu.active) {
        if (key.check(FcitxKey_Escape)) {
            state->helpMenu.reset();
            session->clear();
            state->composing = false;
            updateUI(inputContext);
            keyEvent.filterAndAccept();
            return;
        }
        if (key.check(FcitxKey_BackSpace)) {
            state->helpMenu.reset();
            session->clear();
            state->composing = false;
            session->type("h");
            updateUI(inputContext);
            keyEvent.filterAndAccept();
            return;
        }
        const int helpIndex = selectionIndex(key);
        if (helpIndex == 0) {
            auto candidateList =
                inputContext->inputPanel().candidateList();
            if (candidateList && !candidateList->empty()) {
                candidateList->candidate(0).select(inputContext);
            } else {
                commitHelpMenuItem(inputContext, state);
            }
        }
        // 其余键一律吞掉，不落进应用，也不污染拼音缓冲。
        keyEvent.filterAndAccept();
        return;
    }
    const bool helpPlain =
        !keyStates.testAny(fcitx::KeyState::Ctrl) &&
        !keyStates.testAny(fcitx::KeyState::Alt) &&
        !keyStates.testAny(fcitx::KeyState::Super);
    if (helpPlain && !session->empty() && session->keys() == "h" &&
        (key.check(FcitxKey_slash) || key.check(FcitxKey_KP_Divide))) {
        state->helpMenu.reset();
        state->helpMenu.active = true;
        session->clear();
        state->composing = false;
        updateUI(inputContext);
        keyEvent.filterAndAccept();
        return;
    }

    // ---- v/ 快捷菜单 ----
    // 单打 v 照常走拼音；缓冲恰好是 v 时再按 / 才进菜单。
    // 菜单是独立状态，不进拼音缓冲，也不写日志与学习权重。
    if (state->vmenu.active) {
        if (key.check(FcitxKey_Escape)) {
            if (state->vmenu.entries) {
                // 条目层退一层回分类层。
                state->vmenu.entries = false;
                state->vmenu.category = -1;
                state->vmenu.items.clear();
                updateUI(inputContext);
            } else {
                state->vmenu.reset();
                session->clear();
                state->composing = false;
                updateUI(inputContext);
            }
            keyEvent.filterAndAccept();
            return;
        }
        if (key.check(FcitxKey_BackSpace)) {
            // 逐步删 v/：先删 /，剩下拼音 v；再删 v 回空。
            state->vmenu.reset();
            session->clear();
            state->composing = false;
            session->type("v");
            updateUI(inputContext);
            keyEvent.filterAndAccept();
            return;
        }
        {
            auto candidateList = inputContext->inputPanel().candidateList();
            const bool prevKey = key.check(FcitxKey_minus) ||
                                 key.check(FcitxKey_Prior);
            const bool nextKey = key.check(FcitxKey_equal) ||
                                 key.check(FcitxKey_Next);
            if (prevKey || nextKey) {
                if (candidateList && !candidateList->empty()) {
                    if (auto *pageable = candidateList->toPageable()) {
                        if (prevKey && pageable->hasPrev()) {
                            pageable->prev();
                        } else if (nextKey && pageable->hasNext()) {
                            pageable->next();
                        }
                    }
                }
                inputContext->updateUserInterface(
                    fcitx::UserInterfaceComponent::InputPanel);
                keyEvent.filterAndAccept();
                return;
            }
            const int vmenuIndex = selectionIndex(key);
            if (vmenuIndex >= 0) {
                if (candidateList && !candidateList->empty() &&
                    vmenuIndex < candidateList->size()) {
                    candidateList->candidate(vmenuIndex).select(inputContext);
                }
                keyEvent.filterAndAccept();
                return;
            }
        }
        // 菜单内其它键一律吞掉，不落进应用，也不污染拼音缓冲。
        keyEvent.filterAndAccept();
        return;
    }
    const bool vmenuPlain =
        !keyStates.testAny(fcitx::KeyState::Ctrl) &&
        !keyStates.testAny(fcitx::KeyState::Alt) &&
        !keyStates.testAny(fcitx::KeyState::Super);
    if (vmenuPlain && !session->empty() && session->keys() == "v" &&
        (key.check(FcitxKey_slash) || key.check(FcitxKey_KP_Divide))) {
        state->vmenu.reset();
        state->vmenu.active = true;
        state->vmenu.entries = false;
        state->vmenu.category = -1;
        session->clear();
        state->composing = false;
        updateUI(inputContext);
        keyEvent.filterAndAccept();
        return;
    }

    // ---- j/ 金额候选 ----
    // 单打 j 照常走拼音；缓冲恰好是 j 时再按 /，读光标前数字尾部。
    // 数字本身一律直通上屏，这里不拦数字键，也不看 Money 配置。
    if (state->moneyJActive) {
        if (key.check(FcitxKey_Escape)) {
            state->moneyJActive = false;
            state->moneyJDigits.clear();
            state->moneyJResults.clear();
            session->clear();
            state->composing = false;
            updateUI(inputContext);
            keyEvent.filterAndAccept();
            return;
        }
        if (key.check(FcitxKey_BackSpace)) {
            // 先删 /，回到拼音 j；再删 j 走普通退格。
            state->moneyJActive = false;
            state->moneyJDigits.clear();
            state->moneyJResults.clear();
            session->clear();
            state->composing = false;
            session->type("j");
            updateUI(inputContext);
            keyEvent.filterAndAccept();
            return;
        }
        const int moneyIndex = selectionIndex(key);
        if (moneyIndex >= 0) {
            if (static_cast<std::size_t>(moneyIndex) <
                state->moneyJResults.size()) {
                commitMoney(inputContext, state,
                            static_cast<std::size_t>(moneyIndex));
            }
            keyEvent.filterAndAccept();
            return;
        }
        // 候选开着时其它键一律吞掉，不污染缓冲也不落进应用。
        keyEvent.filterAndAccept();
        return;
    }
    const bool moneyJPlain =
        !keyStates.testAny(fcitx::KeyState::Ctrl) &&
        !keyStates.testAny(fcitx::KeyState::Alt) &&
        !keyStates.testAny(fcitx::KeyState::Super);
    const bool moneyJSlash =
        key.check(FcitxKey_slash) || key.check(FcitxKey_KP_Divide);
    if (moneyJPlain && moneyJSlash && !session->empty() &&
        session->keys() == "j" && !state->vmenu.active &&
        !state->calcActive && !state->assocActive &&
        !state->smart.active() && loggable(inputContext)) {
        const auto before = lineBeforeCursor(inputContext);
        if (before) {
            const auto tail = moneyTailBefore(*before);
            if (tail) {
                if (const auto upper = moneyUpper(*tail)) {
                    state->moneyJDigits = std::string(*tail);
                    state->moneyJResults.clear();
                    state->moneyJResults.push_back(*upper);
                    if (const auto decimal = moneyDecimal(*tail)) {
                        state->moneyJResults.push_back(*decimal);
                    }
                    if (const auto rmb = moneyRmbUpper(*tail)) {
                        state->moneyJResults.push_back(*rmb);
                    }
                    state->moneyJActive = true;
                    session->clear();
                    state->composing = false;
                    updateUI(inputContext);
                    keyEvent.filterAndAccept();
                    return;
                }
            }
        }
    }

    // ---- 算式计算通道 ----
    // 算式本身不拦，正常落到应用；只有按 `=` 时读 surroundingText 尾部，
    // 是合法算式才挂两条候选。密码框与其它通道进行中一律不介入。
    const bool calcPlain =
        !keyStates.testAny(fcitx::KeyState::Ctrl) &&
        !keyStates.testAny(fcitx::KeyState::Alt) &&
        !keyStates.testAny(fcitx::KeyState::Super);
    const bool calcKey =
        key.check(FcitxKey_equal) || key.check(FcitxKey_KP_Equal);
    bool calcFlushed = false;
    if (state->calcActive) {
        const int calcIndex = selectionIndex(key);
        if (calcIndex == 0 || calcIndex == 1) {
            commitCalc(inputContext, state,
                       static_cast<std::size_t>(calcIndex));
            keyEvent.filterAndAccept();
            return;
        }
        if (key.check(FcitxKey_space)) {
            commitCalc(inputContext, state, 0);
            keyEvent.filterAndAccept();
            return;
        }
        // 别的键：先收起候选，把 `=` 按字面交给应用，再照常处理这一键。
        flushCalcRaw(inputContext, state);
        calcFlushed = true;
    }
    if (!calcFlushed && calcPlain && calcKey && session->empty() &&
        !state->vmenu.active && !state->assocActive &&
        !state->moneyJActive &&
        !state->smart.active() && loggable(inputContext)) {
        const auto before = lineBeforeCursor(inputContext);
        if (before) {
            const auto tail = arithTailBefore(*before);
            if (tail) {
                const auto expr = normalizeArith(*tail);
                if (expr) {
                    if (const auto value = evalArith(*expr)) {
                        state->calcKeys = *expr;
                        state->calcResults.clear();
                        state->calcResults.push_back("=" + *value);
                        state->calcResults.push_back(*value);
                        state->calcActive = true;
                        updateUI(inputContext);
                        keyEvent.filterAndAccept();
                        return;
                    }
                }
            }
        }
    }

    // 全角/半角：Shift+Space 与 fcitx5 fullwidth addon 的默认切换键一致。
    // 全角时 ASCII 直接转全角上屏，不进拼音组句，也不被标点/选词拦截。
    const bool fullwidthPlain =
        !keyStates.testAny(fcitx::KeyState::Ctrl) &&
        !keyStates.testAny(fcitx::KeyState::Alt) &&
        !keyStates.testAny(fcitx::KeyState::Super);
    if (fullwidthPlain && session->empty() &&
        keyStates.testAny(fcitx::KeyState::Shift) &&
        key.sym() == FcitxKey_space) {
        toggleFullwidth(inputContext);
        keyEvent.filterAndAccept();
        return;
    }
    if (fullwidthActive_ && fullwidthPlain) {
        if (const std::string fw = fullwidthForKeySym(key.sym());
            !fw.empty()) {
            // 组句中的拼音先上屏，别把旧缓冲留在 preedit 里。
            if (!session->empty()) {
                commitCandidate(inputContext, state, 0);
            }
            if (state->assocActive) {
                state->assocActive = false;
                state->assocWords.clear();
            }
            inputContext->commitString(commitText(fw));
            appendContextTail(state, fw);
            state->backtrack.clear();
            state->session()->tracker().noteContext(fw);
            recordFeedback(inputContext, fw, "fullwidth");
            updateUI(inputContext);
            keyEvent.filterAndAccept();
            return;
        }
    }

    if (key.check(FcitxKey_Escape)) {
        // 联想开着时，Esc 先收起候选，键照原样交给应用。
        if (state->assocActive) {
            state->assocActive = false;
            state->assocWords.clear();
            updateUI(inputContext);
        }
        if (session->empty()) {
            session->noteBoundary();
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
            // 联想开着时，退格先收起候选；键照原样交给应用删字。
            if (state->assocActive) {
                state->assocActive = false;
                state->assocWords.clear();
                updateUI(inputContext);
            }
            // 缓冲是空的，这一下删的是上次上屏的字。先挂起，等下次上屏定性。
            const bool canTrack = loggable(inputContext) && learning();
            state->backtrack.expire(now);
            bool cancelCorrection = false;
            if (canTrack && state->backtrack.correctionActive &&
                now - state->backtrack.correctionAt <= kBacktrackWindow &&
                state->backtrack.hasRecentCommit &&
                state->backtrack.recentText ==
                    state->backtrack.correction.newText) {
                bool touches = true;
                if (inputContext->capabilityFlags().test(
                        fcitx::CapabilityFlag::SurroundingText)) {
                    const fcitx::SurroundingText &surrounding =
                        inputContext->surroundingText();
                    if (surrounding.isValid() &&
                        surrounding.cursor() <= fcitx_utf8_strnlen(
                            surrounding.text().c_str(),
                            surrounding.text().size())) {
                        touches = backtrackDeleteTouches(
                            surrounding.text(), surrounding.cursor(),
                            state->backtrack.recentText);
                    }
                }
                cancelCorrection = touches;
            }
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
            if (cancelCorrection) {
                session->cancelBacktrackCorrection(
                    state->backtrack, learner_.get(), now);
            }
            if (canTrack && state->backtrack.hasRecentCommit) {
                if (!state->backtrack.pendingAlive(now)) {
                    state->backtrack.startPending(
                        state->backtrack.recentText,
                        state->backtrack.recentKeys,
                        state->backtrack.recentJianpin,
                        state->backtrack.recentApp, false, now);
                }
                state->backtrack.pendingLastAt = now;
                ++state->backtrack.deletedChars;
            }
            // 刚上屏的标点被退格删掉：按场景记一次还原。删半角只让下
            // 一次全角；删全角才是撤销，窗口内第二次删全角才升会话级。
            if (state->punctPending &&
                now - state->punctAt <= kRetractWindow) {
                notePunctuationDelete(state->restoreMarks,
                                      state->punctScenario,
                                      !state->punctHalfwidth, now);
            }
            state->punctPending = false;
            popContextTail(state);
            return;
        }
        session->backspace();
        state->punctPending = false;
        updateUI(inputContext);
        keyEvent.filterAndAccept();
        return;
    }

    // 候选条上按 Delete：撤销光标所在候选（默认第一条）学到的东西。
    // 只在真有候选可撤时吞键；没候选就照旧交给应用删字符。
    // 本条仍留在候选里，只把 ● 换成撤销标记，重打同串才回原位。
    if (key.check(FcitxKey_Delete)) {
        auto candidateList = inputContext->inputPanel().candidateList();
        const bool hasCandidates =
            candidateList && !candidateList->empty() && !session->empty();
        if (hasCandidates) {
            int cursor = candidateList->cursorIndex();
            if (cursor < 0 || cursor >= candidateList->size()) {
                cursor = 0;
            }
            const std::string text =
                candidateList->candidate(cursor).text().toString();
            const std::string keys = session->keys();
            if (!text.empty()) {
                // 撤销本身不算一次选词：不挂撤回、不作负面样本。
                // 冷却中或本次输入已撤满：键照样吞下，但界面不动；
                // 把 Delete 放给应用会删掉输入框里已有的字。
                if (session->unlearnAllowed()) {
                    session->unlearn(keys, text);
                    state->punctPending = false;
                    updateUI(inputContext);
                }
                keyEvent.filterAndAccept();
                return;
            }
        }
    }

    // 微软双拼的 ing 在分号上。缓冲非空时这个键先试拼音缓冲，
    // 成功就归拼音；拼不进缓冲就照旧走中文标点。
    if (key.check(FcitxKey_semicolon) &&
        session->shuangpin() == Scheme::Ms && !session->empty()) {
        if (session->type(";")) {
            updateUI(inputContext);
            keyEvent.filterAndAccept();
            return;
        }
    }

    // 撇号在组句中当音节分隔符：喂进拼音缓冲，原位显示，不上屏。
    // 缓冲为空时不拦，交给应用打普通的撇号。
    if (key.check(FcitxKey_apostrophe) &&
        session->shuangpin() == Scheme::None && !session->empty()) {
        session->type(std::string(1, kKeySeparator));
        updateUI(inputContext);
        // 无论缓冲收没收下，这一键都不交给应用：撇号不进上屏文本。
        keyEvent.filterAndAccept();
        return;
    }

    // 中文标点：缓冲非空先把首选上屏，再输标点。
    // SmartPunctuation 打开时按本行 / 已上屏文本的尾巴决定半角还是全角。
    // [ ] 从这里起归标点，翻页只剩 - / = 与 PageUp / PageDown。
    if (config_.Punctuation.value()) {
        if (mapPunctuation(toCoreKey(key))) {
            // 缓冲非空时这一键会先上屏候选，surroundingText 还停在上一帧，
            // 不能拿它判代码行；让判定层用刚更新过的尾巴。
            const bool wasComposing = !session->empty();
            if (wasComposing) {
                // 复用候选上屏，日志与学习信号照常记。
                commitCandidate(inputContext, state, 0);
            }
            if (state->assocActive) {
                state->assocActive = false;
                state->assocWords.clear();
                updateUI(inputContext);
            }
            PunctuationContext context;
            context.previous = state->contextTail;
            // 行级代码判定：优先用客户端 surroundingText 的光标前行。
            // 拿不到就让判定层退化为会话尾巴里的当前行。
            const auto surroundingLine =
                !wasComposing && loggable(inputContext)
                    ? lineBeforeCursor(inputContext)
                    : std::nullopt;
            if (surroundingLine && !surroundingLine->empty()) {
                context.line = *surroundingLine;
                context.hasLine = true;
            }
            context.smart = config_.SmartPunctuation.value();
            const std::string scenario =
                context.smart
                    ? punctuationScenario(toCoreKey(key), context.previous)
                    : std::string();
            // 会话级一直全角；Once 取走即清空，这一下用完就回半角。
            const RestoreLevel level =
                takeRestoreLevel(state->restoreMarks, scenario);
            context.preferFullWidth = level != RestoreLevel::None;
            auto hit = punctuationForKey(toCoreKey(key), false, context);
            if (hit) {
                inputContext->commitString(commitText(hit->text));
                // 上屏的标点一律进尾巴：客户端确实多了这个字符，退格时
                // 按一个字符弹掉，下一键才判得准。
                appendContextTail(state, hit->text);
                recordFeedback(inputContext, hit->text, "punct");
                state->backtrack.clear();
                // 标点进上下文尾巴：后面的词只在断点之后取上文。
                state->session()->tracker().noteContext(hit->text);
                // 记下这次上屏的标点：退格删掉它就按场景记还原。
                // 半角与全角都记：删半角是「我要全角」，删全角是撤销这次
                // 例外，两种都得让还原档位知道，否则删掉一次性还原出的
                // 「。」也清不掉，小数点就永久粘住了。
                const bool halfwidth =
                    hit->text.size() == 1 &&
                    static_cast<unsigned char>(hit->text[0]) < 0x80;
                state->punctPending = !scenario.empty();
                state->punctScenario = scenario;
                state->punctHalfwidth = halfwidth;
                state->punctAt = now;
                keyEvent.filterAndAccept();
            }
            return;
        }
    }

    // 状态栏动作的快捷键：一般动作只在缓冲为空、没按 Shift、且不是密码框时
    // 生效，不抢正常输入；切工具条这类非上屏动作允许缓冲非空，见
    // Actions::Entry::allowComposed。
    if (actions_ && loggable(inputContext)) {
        const int index = actions_->shortcutAction(key, session->empty());
        if (index >= 0) {
            auto *action = actions_->at(static_cast<std::size_t>(index));
            if (action) {
                // 联想面板先收起：上屏后旧候选再被数字键选中会错位。
                if (state->assocActive) {
                    state->assocActive = false;
                    state->assocWords.clear();
                    updateUI(inputContext);
                }
                action->activate(inputContext);
                keyEvent.filterAndAccept();
                return;
            }
        }
    }

    // 翻页：候选页由列表对象自己管，不重建。是翻页键就一律吞掉：
    // 能翻就翻；到头只吞键，不动候选、不写尾巴，免得 - / = 漏进应用。
    // [ ] 只在标点开关关着时走到这里。
    {
        auto candidateList = inputContext->inputPanel().candidateList();
        const bool pageableList =
            candidateList && !candidateList->empty() &&
            (!session->empty() || state->assocActive);
        if (pageableList) {
            if (auto *pageable = candidateList->toPageable()) {
                const bool prevKey = key.check(FcitxKey_minus) ||
                                     key.check(FcitxKey_bracketleft) ||
                                     key.check(FcitxKey_Prior);
                const bool nextKey = key.check(FcitxKey_equal) ||
                                     key.check(FcitxKey_bracketright) ||
                                     key.check(FcitxKey_Next);
                if (prevKey || nextKey) {
                    if (session->noteFuzzyPageTurn()) {
                        // 翻页信号刚触发模糊候选：列表已换内容，停在新
                        // 首页展示追加的模糊候选，不把这一下再翻走。
                        state->smartMainPage = 0;
                        session->noteOperation();
                        updateUI(inputContext);
                        keyEvent.filterAndAccept();
                        return;
                    }
                    if (prevKey && pageable->hasPrev()) {
                        pageable->prev();
                        inputContext->updateUserInterface(
                            fcitx::UserInterfaceComponent::InputPanel);
                    } else if (nextKey && pageable->hasNext()) {
                        pageable->next();
                        inputContext->updateUserInterface(
                            fcitx::UserInterfaceComponent::InputPanel);
                    }
                    // 翻页位置自己记：列表对象随面板重建，下一页就没了。
                    const int page = pageable->currentPage();
                    state->smartMainPage = page > 0 ? page : 0;
                    session->noteOperation();
                    keyEvent.filterAndAccept();
                    return;
                }
            }
        }
    }

    const int index = selectionIndex(key);
    if (index >= 0) {
        auto candidateList = inputContext->inputPanel().candidateList();
        const bool selectable =
            candidateList && !candidateList->empty() &&
            (!session->empty() || state->assocActive);
        if (!selectable) {
            // 没候选可选的数字直接交给应用上屏，尾巴记下来。
            if (const char digit = digitOf(key); digit != 0) {
                appendContextTail(state, std::string_view(&digit, 1));
                recordFeedback(inputContext, std::string(1, digit),
                               "passthrough");
            }
            return; // 没候选就别吞数字键
        }
        // candidate() 的 i 是页内下标，翻页后自然就选当前页。
        if (index < candidateList->size()) {
            candidateList->candidate(index).select(inputContext);
            keyEvent.filterAndAccept();
            return;
        }
        // 越界数字没有候选可选：不吞键，接着走下面的原样交给应用，
        // 尾巴与 Passthrough 日志两条兜底都还在。
    }

    if (key.check(FcitxKey_space)) {
        // 算式候选：空格选默认第一条（追加 `=结果`），不把空格漏给应用。
        if (state->calcActive) {
            commitCalc(inputContext, state, 0);
            keyEvent.filterAndAccept();
            return;
        }
        // 空格收起联想，照常交给应用。
        if (state->assocActive) {
            state->assocActive = false;
            state->assocWords.clear();
            session->noteBoundary();
            updateUI(inputContext);
            appendContextTail(state, " ");
            recordFeedback(inputContext, " ", "space");
            return;
        }
        if (session->empty()) {
            // 空白也上屏了：URL 判定到空白为止；分段草稿到此断开。
            session->noteBoundary();
            appendContextTail(state, " ");
            state->backtrack.clear();
            recordFeedback(inputContext, " ", "space");
            return;
        }
        auto candidateList = inputContext->inputPanel().candidateList();
        if (!candidateList || candidateList->empty()) {
            recordFeedback(inputContext, " ", "space");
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
        // 回车也不选联想：收起候选，原样交给应用。
        if (state->assocActive) {
            state->assocActive = false;
            state->assocWords.clear();
            session->noteBoundary();
            updateUI(inputContext);
            appendContextTail(state, "\n");
            recordFeedback(inputContext, "\n", "enter");
            return;
        }
        if (session->empty()) {
            session->noteBoundary();
            appendContextTail(state, "\n");
            state->backtrack.clear();
            recordFeedback(inputContext, "\n", "enter");
            return; // 空缓冲不吞回车
        }
        // 带音节分隔符的串：回车按当前 1 号候选上屏，别把拼音原样写进应用。
        if (session->keys().find(kKeySeparator) != std::string::npos &&
            !session->candidates().empty()) {
            commitCandidate(inputContext, state, 0);
            keyEvent.filterAndAccept();
            return;
        }
        // 回车原样上屏：把原始按键串交给应用，不走候选。
        // 分隔符只是音节边界，不上屏；其余原样。
        const std::string raw = session->keys();
        const std::string text = stripKeySeparators(raw);
        const std::string pinyin = session->preedit();
        inputContext->commitString(commitText(text));
        appendContextTail(state, text);
        state->backtrack.clear();
        if (loggable(inputContext)) {
            state->session()->tracker().noteContext(text);
        }
        session->clear();
        updateUI(inputContext);
        // 先记日志再结束组句，ms 才按这次输入的起点算。
        if (!text.empty()) {
            recordFeedback(inputContext, text, "raw", raw, pinyin, -1, false,
                           composeMs(state));
        }
        if (logging && !text.empty()) {
            logCommit(inputContext, state, -1, text, raw, pinyin, {}, false,
                      false, "raw");
        }
        state->composing = false;
        keyEvent.filterAndAccept();
        return;
    }

    // 大写字母（Caps Lock 或 Shift）：当英文直通，不进拼音缓冲。
    // 组句没结束时先把首选上屏，再让客户端收到这个大写字母。
    if (key.isUAZ() && !key.check(FcitxKey_Control_L) &&
        !key.check(FcitxKey_Control_R)) {
        if (!session->empty()) {
            commitCandidate(inputContext, state, 0);
        }
        // 大写字母直通应用，也算已上屏文本，标点判定要看它。
        const char upper = letterOf(key);
        if (upper != 0) {
            appendContextTail(state, std::string_view(&upper, 1));
            recordFeedback(inputContext, std::string(1, upper),
                           "passthrough");
        }
        return;
    }

    const char letter = letterOf(key);
    if (letter != 0) {
        // 字母键收起联想，缓冲从空开始。
        if (state->assocActive) {
            state->assocActive = false;
            state->assocWords.clear();
            updateUI(inputContext);
        }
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

    // 没被选中的数字（0 与越界数字）原样交给应用；记进尾巴供下一键判标点。
    // 其余没接住的可见 ASCII（`/` `&` `=` 等）同样记进去，URL 才拼得全。
    if (const char digit = digitOf(key); digit != 0) {
        appendContextTail(state, std::string_view(&digit, 1));
        recordFeedback(inputContext, std::string(1, digit), "passthrough");
    } else {
        appendTailKey(state->contextTail, toCoreKey(key));
        const FcitxKeySym sym = key.sym();
        if (sym >= 0x20 && sym <= 0x7e &&
            !keyStates.testAny(fcitx::KeyState::Ctrl) &&
            !keyStates.testAny(fcitx::KeyState::Alt) &&
            !keyStates.testAny(fcitx::KeyState::Super)) {
            recordFeedback(inputContext, std::string(1, static_cast<char>(sym)),
                           "passthrough");
        }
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
