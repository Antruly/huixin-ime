#pragma once

// 只依赖 huixin_core + huixin_platform 的探针引擎。
// 把 fcitx5 Engine 里与宿主无关的按键链路（金额通道、标点、翻页、选词、
// 撤销、联想开关与全局学习钩子）在 core 上重放一份，供探针在无 fcitx5 的
// 环境里走同一套断言。本文件只在 tools/ 内使用，不进入产物。

#include "core/backtrack.h"
#include "core/config.h"
#include "core/event_log.h"
#include "core/expr_eval.h"
#include "core/feedback.h"
#include "core/fullwidth.h"
#include "core/global_learner.h"
#include "core/key.h"
#include "core/money.h"
#include "core/pinyin_core.h"
#include "core/platform.h"
#include "core/punctuation.h"
#include "core/session_rank.h"
#include "core/shuangpin.h"
#include "core/traditional.h"

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <map>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

#ifndef HUIXIN_VERSION
#define HUIXIN_VERSION "0.0.0"
#endif

namespace probe {

using huixin::KeySym;

struct HelpMenuState {
    bool active = false;

    void reset() { active = false; }
};

inline constexpr KeySym kKeyBackSpace = 0xff08;
inline constexpr KeySym kKeyTab = 0xff09;
inline constexpr KeySym kKeyReturn = 0xff0d;
inline constexpr KeySym kKeyEscape = 0xff1b;
inline constexpr KeySym kKeyDelete = 0xffff;
inline constexpr KeySym kKeyHome = 0xff50;
inline constexpr KeySym kKeyLeft = 0xff51;
inline constexpr KeySym kKeyUp = 0xff52;
inline constexpr KeySym kKeyRight = 0xff53;
inline constexpr KeySym kKeyDown = 0xff54;
inline constexpr KeySym kKeyPrior = 0xff55;
inline constexpr KeySym kKeyNext = 0xff56;
inline constexpr KeySym kKeyKPEnter = 0xff8d;
inline constexpr KeySym kKeyKPDecimal = 0xffae;
inline constexpr KeySym kKeyApostrophe = 0x27;
inline constexpr KeySym kKeyComma = 0x2c;
inline constexpr KeySym kKeyMinus = 0x2d;
inline constexpr KeySym kKeySlash = 0x2f;
inline constexpr KeySym kKeyPeriod = 0x2e;
inline constexpr KeySym kKeyColon = 0x3a;
inline constexpr KeySym kKeySemicolon = 0x3b;
inline constexpr KeySym kKeyEqual = 0x3d;
inline constexpr KeySym kKeyBracketLeft = 0x5b;
inline constexpr KeySym kKeyBracketRight = 0x5d;

/// 与宿主 RawConfig 同形的部分更新容器：RAW["Key"] = "Value"。
class RawConfig {
public:
    std::string &operator[](const std::string &key) { return values_[key]; }

    const std::map<std::string, std::string> &values() const {
        return values_;
    }

private:
    std::map<std::string, std::string> values_;
};

/// 候选窗里的一条。
struct ProbeCandidate {
    std::string text;
    std::string label;
    std::size_t globalIndex = 0;
};

/// 候选窗模型：页内下标、光标、翻页与 fcitx5 CommonCandidateList 同口径。
class ProbePanel {
public:
    void reset() {
        items_.clear();
        hasList_ = false;
        pageSize_ = 5;
        page_ = 0;
        cursor_ = -1;
        preedit_.clear();
    }

    void setCandidates(std::vector<ProbeCandidate> items, int pageSize) {
        items_ = std::move(items);
        hasList_ = true;
        pageSize_ = pageSize > 0 ? pageSize : 1;
        page_ = 0;
        cursor_ = -1;
        // 空列表不设光标：与 fcitx5 CommonCandidateList 一致，0 条会抛异常。
        if (!items_.empty()) {
            setGlobalCursorIndex(0);
        }
    }

    bool hasList() const { return hasList_; }
    bool empty() const { return !hasList_ || size() == 0; }
    int size() const {
        const int start = page_ * pageSize_;
        const int total = static_cast<int>(items_.size());
        if (start >= total) {
            return 0;
        }
        const int remain = total - start;
        return remain < pageSize_ ? remain : pageSize_;
    }
    const ProbeCandidate *candidate(int index) const {
        if (index < 0 || index >= size()) {
            return nullptr;
        }
        return &items_[static_cast<std::size_t>(page_ * pageSize_ + index)];
    }
    std::string textAt(int index) const {
        const auto *item = candidate(index);
        return item ? item->text : std::string();
    }
    std::string labelAt(int index) const {
        const auto *item = candidate(index);
        return item ? item->label : std::string();
    }
    bool hasPrev() const { return page_ > 0; }
    bool hasNext() const {
        return hasList_ &&
               (page_ + 1) * pageSize_ < static_cast<int>(items_.size());
    }
    void next() {
        if (!hasNext()) {
            return;
        }
        ++page_;
        cursor_ = -1;
    }
    void prev() {
        if (!hasPrev()) {
            return;
        }
        --page_;
        cursor_ = -1;
    }
    int currentPage() const { return page_; }
    int cursorIndex() const { return cursor_; }
    void setGlobalCursorIndex(int globalIndex) {
        if (globalIndex < 0 ||
            globalIndex >= static_cast<int>(items_.size())) {
            throw std::invalid_argument(
                "CommonCandidateList: invalid global index");
        }
        const int start = page_ * pageSize_;
        const int local = globalIndex - start;
        cursor_ = (local >= 0 && local < size()) ? local : -1;
    }
    const std::string &preedit() const { return preedit_; }
    void setPreedit(std::string text) { preedit_ = std::move(text); }

private:
    std::vector<ProbeCandidate> items_;
    bool hasList_ = false;
    int pageSize_ = 5;
    int page_ = 0;
    int cursor_ = -1;
    std::string preedit_;
};

struct ProbeState {
    std::unique_ptr<huixin::PinyinSession> pinyin;

    huixin::PinyinSession *session() { return pinyin.get(); }

    void resetLogState() {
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

    std::chrono::steady_clock::time_point composeStart;
    bool composing = false;
    std::string lastCommitText;
    std::uint64_t lastCommitId = 0;
    std::chrono::steady_clock::time_point lastCommitAt;
    bool hasLastCommit = false;
    bool retractPending = false;
    std::string retractText;
    std::uint64_t retractOf = 0;
    std::chrono::steady_clock::time_point retractAt;

    std::string contextTail;
    bool punctPending = false;
    std::string punctScenario;
    bool punctHalfwidth = false;
    std::chrono::steady_clock::time_point punctAt;
    std::unordered_map<std::string, huixin::RestoreMark> restoreMarks;

    bool moneyJActive = false;
    std::string moneyJDigits;
    std::vector<std::string> moneyJResults;

    std::string calcKeys;
    bool calcActive = false;
    std::vector<std::string> calcResults;

    huixin::VMenuState vmenu;

    HelpMenuState helpMenu;

    huixin::BacktrackState backtrack;

    std::string learnApp;
    std::chrono::steady_clock::time_point learnLastKey;
    bool learnSeen = false;
};

class ProbeInputContext {
public:
    void commitString(std::string_view text) {
        committed += text;
        clientOrder += text;
        insertSurrounding(text);
    }

    /// 模拟 fcitx5 把未吞掉的键转给客户端。
    void forwardKey(KeySym sym) {
        if (sym >= 0x20 && sym <= 0x7e) {
            const char ch = static_cast<char>(sym);
            forwarded.push_back(ch);
            clientOrder.push_back(ch);
            insertSurrounding(std::string_view(&ch, 1));
        }
    }

    /// 模拟客户端删除光标前 / 后的 surroundingText，并记下请求。
    void deleteSurroundingText(int offset, unsigned int size) {
        deletes.push_back({offset, size});
        if (!surroundingText) {
            return;
        }
        const std::size_t cursorBytes =
            std::min(surroundingCursor, surrounding.size());
        const std::size_t cursorChars =
            charCount(std::string_view(surrounding).substr(0, cursorBytes));
        const long startChar =
            static_cast<long>(cursorChars) + offset;
        const long endChar = startChar + static_cast<long>(size);
        const std::size_t totalChars = charCount(surrounding);
        if (startChar >= 0 &&
            endChar <= static_cast<long>(totalChars)) {
            const std::size_t startByte =
                byteOffset(surrounding, static_cast<std::size_t>(startChar));
            const std::size_t endByte =
                byteOffset(surrounding, static_cast<std::size_t>(endChar));
            surrounding.erase(startByte, endByte - startByte);
            surroundingCursor = startByte;
        } else {
            surrounding.clear();
            surroundingCursor = 0;
        }
    }

    /// 光标前文本；surroundingText 为 false 时不可用。
    std::string_view beforeCursor() const {
        return std::string_view(surrounding)
            .substr(0, std::min(surroundingCursor, surrounding.size()));
    }

    /// 探针直接摆好 surroundingText 的初始内容与光标位置（字节偏移）。
    void setSurroundingText(std::string text,
                            std::size_t cursor = std::string::npos) {
        surroundingText = true;
        surrounding = std::move(text);
        surroundingCursor =
            cursor == std::string::npos ? surrounding.size() : cursor;
    }

    std::string surrounding;
    std::size_t surroundingCursor = 0;
    struct DeleteCall {
        int offset = 0;
        unsigned int size = 0;
    };
    std::vector<DeleteCall> deletes;

    const std::string &committedText() const { return committed; }

    std::string take() {
        std::string out = std::move(committed);
        committed.clear();
        return out;
    }
    std::string takeForwarded() {
        std::string out = std::move(forwarded);
        forwarded.clear();
        return out;
    }
    std::string takeClient() { return take() + takeForwarded(); }
    std::string takeClientOrder() {
        std::string out = std::move(clientOrder);
        clientOrder.clear();
        return out;
    }

    bool password = false;
    bool surroundingText = false;
    std::string program = "probe";
    ProbePanel panel;
    ProbeState state;

private:
    static std::size_t charCount(std::string_view text) {
        std::size_t count = 0;
        for (const char ch : text) {
            if ((static_cast<unsigned char>(ch) & 0xC0) != 0x80) {
                ++count;
            }
        }
        return count;
    }

    static std::size_t byteOffset(const std::string &text,
                                  std::size_t chars) {
        std::size_t offset = 0;
        while (chars > 0 && offset < text.size()) {
            ++offset;
            while (offset < text.size() &&
                   (static_cast<unsigned char>(text[offset]) & 0xC0) == 0x80) {
                ++offset;
            }
            --chars;
        }
        return offset;
    }

    void insertSurrounding(std::string_view text) {
        if (!surroundingText) {
            return;
        }
        if (surroundingCursor > surrounding.size()) {
            surroundingCursor = surrounding.size();
        }
        surrounding.insert(surroundingCursor, text);
        surroundingCursor += text.size();
    }

    std::string committed;
    std::string forwarded;
    std::string clientOrder;
};

/// 构造顺序上先于 core：PinyinCore 构造时就会写启动日志。
struct ProbeLogGuard {
    ProbeLogGuard() {
        huixin::platform::setLogLevel(huixin::platform::LogLevel::Error);
    }
};

class ProbeEngine {
public:
    ProbeEngine() : phrases_(huixin::defaultPhrasesPath()), eventLog_(false) {
        core_.setupCorrection();
        const std::string dir = huixin::platform::configDir();
        if (!dir.empty()) {
            configPath_ = (std::filesystem::path(dir).parent_path() /
                           "fcitx5" / "conf" / "huixin.conf").string();
            huixin::loadConfig(config_, configPath_);
        }
        envLearning_ = huixin::GlobalLearner::enabledFromEnv();
        envLogging_ = huixin::EventLog::enabledFromEnv();
        applyConfig();
    }

    ~ProbeEngine() = default;

    void setConfig(const RawConfig &raw) {
        std::vector<huixin::ConfigEntry> entries;
        for (const auto &[key, value] : raw.values()) {
            entries.push_back({key, value});
        }
        huixin::sanitizeConfigEntries(entries);
        huixin::applyConfigEntries(config_, entries);
        applyConfig();
        if (!configPath_.empty()) {
            huixin::saveConfig(config_, configPath_);
        }
    }

    bool keyEvent(ProbeInputContext &context, KeySym sym);

    /// 全角/半角切换，等价于面板发 `toggle_fullwidth`。
    void toggleFullwidth() { fullwidth_ = !fullwidth_; }
    void setFullwidth(bool enabled) { fullwidth_ = enabled; }
    bool fullwidth() const { return fullwidth_; }

    /// 短语表文件变化后手动重读，探针用来跑「不存在 / 空文件 / 有内容」三态。
    void refreshPhrases() { phrases_.refreshIfChanged(); }

    huixin::PinyinCore &core() { return core_; }
    const huixin::CoreConfig &config() const { return config_; }
    huixin::GlobalLearner *learner() { return learner_.get(); }
    const huixin::GlobalLearner *learner() const { return learner_.get(); }

private:
    using Clock = std::chrono::steady_clock;

    bool learning() const { return envLearning_ || config_.Learning.value(); }
    bool logging() const { return envLogging_ || config_.EventLog.value(); }
    bool loggable(const ProbeInputContext &context) const {
        return !context.password;
    }

    void applyConfig();
    std::string commitText(std::string_view text) const;
    void commitMoney(ProbeInputContext &context, ProbeState &state,
                     std::size_t index);
    void commitCalc(ProbeInputContext &context, ProbeState &state,
                    std::size_t index);
    void commitVMenuItem(ProbeInputContext &context, ProbeState &state,
                         std::size_t index);
    void commitHelpMenuItem(ProbeInputContext &context, ProbeState &state);
    void flushCalcRaw(ProbeInputContext &context, ProbeState &state);
    void commitCandidate(ProbeInputContext &context, ProbeState &state,
                         std::size_t index);
    void updateUI(ProbeInputContext &context, ProbeState &state);
    void logCommit(ProbeInputContext &context, ProbeState &state,
                   std::int64_t index, const std::string &text,
                   const std::string &keys, const std::string &pinyin,
                   const std::vector<std::string> &top, bool corrected,
                   bool sentence, std::string_view source);
    void pushPassthrough(const ProbeInputContext &context, KeySym sym);
    void recordFeedback(const ProbeInputContext &context,
                        const std::string &text, const std::string &source,
                        const std::string &keys = std::string(),
                        const std::string &pinyin = std::string(),
                        std::int64_t index = -1, bool corrected = false,
                        std::int64_t ms = 0,
                        const std::vector<std::string> &top = {});

    ProbeLogGuard logGuard_;
    huixin::PinyinCore core_;
    huixin::CoreConfig config_;
    std::string configPath_;
    huixin::PhraseTable phrases_;
    huixin::EventLog eventLog_;
    huixin::FeedbackRecorder feedback_;
    std::unique_ptr<huixin::GlobalLearner> learner_;
    bool envLearning_ = false;
    bool envLogging_ = false;
    bool fullwidth_ = false;
    std::uint64_t nextCommitId_ = 1;
};

namespace detail {

inline void appendContextTail(ProbeState &state,
                              std::string_view text) {
    huixin::appendTail(state.contextTail, text);
}

inline void popContextTail(ProbeState &state) {
    std::string &tail = state.contextTail;
    while (!tail.empty() &&
           (static_cast<unsigned char>(tail.back()) & 0xC0) == 0x80) {
        tail.pop_back();
    }
    if (!tail.empty()) {
        tail.pop_back();
    }
}

inline std::string tailSuffixChars(const std::string &tail,
                                   std::size_t count) {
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

inline char digitOf(KeySym sym) {
    if (sym >= 0x30 && sym <= 0x39) {
        return static_cast<char>(sym);
    }
    if (sym >= 0xffb0 && sym <= 0xffb9) {
        return static_cast<char>('0' + (sym - 0xffb0));
    }
    return 0;
}

inline int selectionIndex(KeySym sym) {
    if (sym >= '1' && sym <= '9') {
        return static_cast<int>(sym - '1');
    }
    return -1;
}

inline char letterOf(KeySym sym) {
    if (sym >= 'a' && sym <= 'z') {
        return static_cast<char>(sym);
    }
    if (sym >= 'A' && sym <= 'Z') {
        return static_cast<char>(sym - 'A' + 'a');
    }
    return 0;
}

inline bool isUpper(KeySym sym) { return sym >= 'A' && sym <= 'Z'; }

inline std::string keyName(KeySym sym) {
    if (sym >= 0x20 && sym <= 0x7e) {
        return std::string(1, static_cast<char>(sym));
    }
    return "0x" + std::to_string(sym);
}

inline huixin::FuzzyOptions fuzzyOptionsOf(const huixin::CoreConfig &config) {
    huixin::FuzzyOptions options;
    options.zhiChiShi = config.FuzzyZhiChiShi.value();
    options.nl = config.FuzzyNL.value();
    options.nasal = config.FuzzyNasal.value();
    return options;
}

inline huixin::Scheme schemeOf(huixin::ShuangpinScheme scheme) {
    switch (scheme) {
    case huixin::ShuangpinScheme::flypy:
        return huixin::Scheme::Flypy;
    case huixin::ShuangpinScheme::ms:
        return huixin::Scheme::Ms;
    case huixin::ShuangpinScheme::abc:
        return huixin::Scheme::Abc;
    case huixin::ShuangpinScheme::none:
        break;
    }
    return huixin::Scheme::None;
}

} // namespace detail

inline void ProbeEngine::applyConfig() {
    if (learning()) {
        if (!learner_) {
            huixin::LearnConfig learn = huixin::GlobalLearner::configFromEnv();
            learn.enabled = true;
            learner_ = std::make_unique<huixin::GlobalLearner>(learn);
        } else {
            learner_->setEnabled(true);
        }
    } else if (learner_) {
        learner_->setEnabled(false);
    }
    eventLog_.setEnabled(logging());
    if (config_.ClearLearning.value()) {
        std::unique_ptr<huixin::GlobalLearner> temp;
        huixin::GlobalLearner *target = learner_.get();
        if (!target) {
            huixin::LearnConfig off = huixin::GlobalLearner::configFromEnv();
            off.enabled = false;
            temp = std::make_unique<huixin::GlobalLearner>(off);
            target = temp.get();
        }
        huixin::clearLearningData(config_, *target);
        if (!configPath_.empty()) {
            huixin::saveConfig(config_, configPath_);
        }
    }
}

inline std::string ProbeEngine::commitText(std::string_view text) const {
    if (!config_.Traditional.value()) {
        return std::string(text);
    }
    return huixin::toTraditional(text);
}

inline void ProbeEngine::updateUI(ProbeInputContext &context,
                                  ProbeState &state) {
    auto *session = state.session();
    context.panel.reset();

    if (state.helpMenu.active) {
        context.panel.setPreedit("h/");
        std::vector<ProbeCandidate> items;
        items.push_back({"标记上下文", huixin::candidateLabel(0, ""), 0});
        context.panel.setCandidates(std::move(items), 1);
        return;
    }

    if (state.vmenu.active) {
        context.panel.setPreedit("v/");
        std::vector<ProbeCandidate> items;
        std::size_t pageSize = 5;
        if (state.vmenu.entries) {
            pageSize = static_cast<std::size_t>(session->pageSize());
            for (std::size_t i = 0; i < state.vmenu.items.size(); ++i) {
                const std::size_t position = pageSize > 0 ? i % pageSize : i;
                items.push_back({state.vmenu.items[i],
                                 huixin::candidateLabel(position, ""), i});
            }
        } else {
            const auto &labels = huixin::vmenuCategoryLabels();
            pageSize = labels.size();
            for (std::size_t i = 0; i < labels.size(); ++i) {
                const std::size_t position = pageSize > 0 ? i % pageSize : i;
                items.push_back({labels[i],
                                 huixin::candidateLabel(position, ""), i});
            }
        }
        context.panel.setCandidates(std::move(items),
                                    static_cast<int>(pageSize));
        return;
    }

    if (state.calcActive && !state.calcKeys.empty() && session->empty()) {
        context.panel.setPreedit(state.calcKeys);
        std::vector<ProbeCandidate> items;
        items.reserve(state.calcResults.size());
        for (std::size_t i = 0; i < state.calcResults.size(); ++i) {
            items.push_back({state.calcResults[i],
                             huixin::candidateLabel(i, "") + ":", i});
        }
        context.panel.setCandidates(
            std::move(items),
            static_cast<int>(state.calcResults.size()));
        return;
    }

    if (state.moneyJActive && !state.moneyJResults.empty() &&
        session->empty()) {
        context.panel.setPreedit("j/");
        std::vector<ProbeCandidate> items;
        items.reserve(state.moneyJResults.size());
        for (std::size_t i = 0; i < state.moneyJResults.size(); ++i) {
            items.push_back({state.moneyJResults[i],
                             huixin::candidateLabel(i, ""), i});
        }
        context.panel.setCandidates(
            std::move(items),
            static_cast<int>(state.moneyJResults.size()));
        return;
    }

    if (!session->empty()) {
        const auto preedit = session->preedit();
        if (!preedit.empty()) {
            context.panel.setPreedit(preedit);
        }
        const auto &candidates = session->candidates();
        if (candidates.empty()) {
            return;
        }
        const std::size_t pageSize =
            static_cast<std::size_t>(session->pageSize());
        std::vector<ProbeCandidate> items;
        items.reserve(candidates.size());
        for (std::size_t i = 0; i < candidates.size(); ++i) {
            const std::size_t position =
                pageSize > 0 ? i % pageSize : i;
            items.push_back({candidates[i].text,
                             huixin::candidateLabel(position,
                                                    candidates[i].badge),
                             i});
        }
        context.panel.setCandidates(std::move(items),
                                    static_cast<int>(pageSize));
    }
}

inline void ProbeEngine::commitMoney(ProbeInputContext &context,
                                     ProbeState &state, std::size_t index) {
    if (!state.moneyJActive || index >= state.moneyJResults.size()) {
        return;
    }
    state.backtrack.clear();
    const std::string text = state.moneyJResults[index];
    if (!text.empty()) {
        context.commitString(commitText(text));
        detail::appendContextTail(state, text);
        recordFeedback(context, text, "money", std::string(),
                       state.moneyJDigits,
                       static_cast<std::int64_t>(index));
    }
    state.moneyJActive = false;
    state.moneyJDigits.clear();
    state.moneyJResults.clear();
    state.composing = false;
    state.hasLastCommit = false;
    state.retractPending = false;
    updateUI(context, state);
}

inline void ProbeEngine::commitCalc(ProbeInputContext &context,
                                    ProbeState &state, std::size_t index) {
    if (!state.calcActive || index >= state.calcResults.size() ||
        state.calcKeys.empty()) {
        return;
    }
    state.backtrack.clear();
    const std::string result = state.calcResults[index];
    const std::string expr = state.calcKeys;
    const bool replace = index != 0;
    state.calcKeys.clear();
    state.calcActive = false;
    state.calcResults.clear();
    state.composing = false;
    state.hasLastCommit = false;
    state.retractPending = false;
    updateUI(context, state);
    if (!replace) {
        context.commitString(commitText(result));
        detail::appendContextTail(state, result);
    } else {
        context.deleteSurroundingText(-static_cast<int>(expr.size()),
                                      static_cast<unsigned int>(expr.size()));
        const std::string suffix =
            detail::tailSuffixChars(state.contextTail, expr.size());
        const auto normalized = huixin::normalizeArith(suffix);
        if (normalized && *normalized == expr) {
            state.contextTail.erase(
                state.contextTail.size() - suffix.size());
        }
        context.commitString(commitText(result));
        detail::appendContextTail(state, result);
    }
    recordFeedback(context, result, "calc", std::string(), expr,
                   static_cast<std::int64_t>(index));
    updateUI(context, state);
}

inline void ProbeEngine::commitVMenuItem(ProbeInputContext &context,
                                         ProbeState &state,
                                         std::size_t index) {
    if (!state.vmenu.active) {
        return;
    }
    state.backtrack.clear();
    if (!state.vmenu.entries) {
        if (index >= static_cast<std::size_t>(huixin::kVMenuCategoryCount)) {
            return;
        }
        state.vmenu.entries = true;
        state.vmenu.category = static_cast<int>(index);
        const huixin::PhraseTable *phrases =
            phrases_.enabled() ? &phrases_ : nullptr;
        state.vmenu.items = huixin::vmenuItems(
            state.vmenu.category, *core_.kaomoji(), core_.emoji(), phrases,
            huixin::platform::systemNow());
        updateUI(context, state);
        return;
    }
    if (index >= state.vmenu.items.size()) {
        return;
    }
    const std::string text = state.vmenu.items[index];
    if (!text.empty()) {
        context.commitString(commitText(text));
        detail::appendContextTail(state, text);
        recordFeedback(context, text, "vmenu", std::string(),
                       std::string(), static_cast<std::int64_t>(index));
    }
    state.vmenu.reset();
    state.composing = false;
    state.hasLastCommit = false;
    state.retractPending = false;
    updateUI(context, state);
}

inline void ProbeEngine::commitHelpMenuItem(ProbeInputContext &context,
                                            ProbeState &state) {
    state.helpMenu.reset();
    state.session()->clear();
    state.composing = false;
    state.hasLastCommit = false;
    state.retractPending = false;
    if (loggable(context)) {
        std::string before;
        std::string after;
        bool haveSurrounding = false;
        if (context.surroundingText) {
            const std::size_t cursor =
                std::min(context.surroundingCursor,
                         context.surrounding.size());
            const std::string_view text(context.surrounding);
            before = huixin::utf8Tail(text.substr(0, cursor), 40);
            after = huixin::utf8Head(text.substr(cursor), 20);
            haveSurrounding = true;
        }
        if (!haveSurrounding) {
            before = huixin::utf8Tail(state.contextTail, 40);
            after.clear();
        }
        feedback_.startMark(context.program, HUIXIN_VERSION, before, after,
                            huixin::platform::systemNow());
    }
    updateUI(context, state);
}

inline void ProbeEngine::flushCalcRaw(ProbeInputContext &context,
                                      ProbeState &state) {
    if (!state.calcActive) {
        return;
    }
    context.commitString("=");
    detail::appendContextTail(state, "=");
    recordFeedback(context, "=", "calc", std::string(), state.calcKeys);
    state.calcKeys.clear();
    state.calcActive = false;
    state.calcResults.clear();
    updateUI(context, state);
}

inline void ProbeEngine::logCommit(ProbeInputContext &context,
                                   ProbeState &state, std::int64_t index,
                                   const std::string &text,
                                   const std::string &keys,
                                   const std::string &pinyin,
                                   const std::vector<std::string> &top,
                                   bool corrected, bool sentence,
                                   std::string_view source) {
    if (!eventLog_.enabled()) {
        state.hasLastCommit = true;
        return;
    }
    const auto now = Clock::now();
    std::int64_t ms = 0;
    if (state.composing) {
        ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                 now - state.composeStart)
                 .count();
    }
    huixin::LogEvent commit;
    commit.kind = huixin::LogEvent::Kind::Commit;
    commit.id = nextCommitId_++;
    commit.app = context.program;
    commit.keys = keys;
    commit.pinyin = pinyin;
    commit.text = text;
    commit.index = index;
    commit.top = top;
    commit.source = source.empty()
                        ? (sentence ? "sentence" : "word")
                        : std::string(source);
    commit.corrected = corrected;
    commit.ms = ms;
    commit.cap = context.surroundingText ? "surrounding" : "none";
    const std::uint64_t id = commit.id;
    eventLog_.push(std::move(commit));
    state.hasLastCommit = true;
    state.lastCommitText = text;
    state.lastCommitId = id;
    state.lastCommitAt = now;
}

inline void ProbeEngine::pushPassthrough(const ProbeInputContext &context,
                                         KeySym sym) {
    if (!eventLog_.enabled() || !loggable(context)) {
        return;
    }
    huixin::LogEvent event;
    event.kind = huixin::LogEvent::Kind::Passthrough;
    event.app = context.program;
    event.key = detail::keyName(sym);
    eventLog_.push(std::move(event));
}

inline void ProbeEngine::recordFeedback(const ProbeInputContext &context,
                                        const std::string &text,
                                        const std::string &source,
                                        const std::string &keys,
                                        const std::string &pinyin,
                                        std::int64_t index, bool corrected,
                                        std::int64_t ms,
                                        const std::vector<std::string> &top) {
    if (!loggable(context) || text.empty()) {
        return;
    }
    huixin::FeedbackEvent event;
    event.ts = huixin::platform::formatLocalIso(huixin::platform::systemNow());
    event.kind = "commit";
    event.app = context.program;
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

inline void ProbeEngine::commitCandidate(ProbeInputContext &context,
                                         ProbeState &state,
                                         std::size_t index) {
    auto *session = state.session();
    const std::string keys = session->keys();
    const std::string pinyin = session->preedit();
    const auto commitNow = Clock::now();
    const bool canTrack = loggable(context) && learning();
    state.backtrack.expire(commitNow);
    if (canTrack && state.backtrack.pendingAlive(commitNow)) {
        session->suppressNextRetract();
    }
    const bool loggingNow = eventLog_.enabled() && loggable(context);
    const bool canLog = loggable(context);
    std::vector<std::string> top;
    bool corrected = false;
    bool sentence = false;
    bool phrase = false;
    bool emoji = false;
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
        state.composing = false;
        updateUI(context, state);
        return;
    }
    if (!text.empty()) {
        context.commitString(commitText(text));
        detail::appendContextTail(state, text);
    }
    if (!complete) {
        session->clearSuppressNextRetract();
        updateUI(context, state);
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
        std::int64_t ms = 0;
        if (state.composing) {
            ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                     Clock::now() - state.composeStart)
                     .count();
        }
        const std::string source =
            origin.empty()
                ? std::string(sentence ? "sentence" : "word")
                : std::string(origin);
        recordFeedback(context, text, source, keys, pinyin,
                       static_cast<std::int64_t>(index), corrected, ms, top);
    }
    if (loggingNow && !text.empty()) {
        logCommit(context, state, static_cast<std::int64_t>(index), text,
                  keys, pinyin, top, corrected, sentence, origin);
    }
    if (learner_ && loggable(context)) {
        state.session()->tracker().settlePendingTypoFixes(true);
        for (const auto &assembly :
             state.session()->tracker().takeAssemblies()) {
            learner_->noteAssembly(assembly.pattern, assembly.target,
                                   context.program, assembly.jianpin);
        }
        for (const auto &selection :
             state.session()->tracker().takeCleanSelections()) {
            huixin::WeakSelection weak;
            weak.pattern = selection.pattern;
            weak.target = selection.target;
            weak.session = selection.session;
            weak.leading = selection.leading;
            weak.sibling = selection.sibling;
            weak.primary = selection.primary;
            weak.source = selection.source;
            weak.app = context.program;
            learner_->noteSelection(weak);
        }
        learner_->noteCommit();
    }
    if (canTrack && !text.empty() && !keys.empty()) {
        session->finishBacktrackCommit(state.backtrack, learner_.get(),
                                       context.program, keys, text,
                                       Clock::now(), true);
    }
    state.composing = false;
    updateUI(context, state);
}

inline bool ProbeEngine::keyEvent(ProbeInputContext &context, KeySym sym) {
    auto &state = context.state;
    if (!state.pinyin) {
        auto session = std::make_unique<huixin::PinyinSession>(
            core_.ime(), &core_.corrector());
        session->setEmoji(core_.emoji());
        if (const huixin::BigramModel *bigram = core_.bigram()) {
            session->setContextLookup(
                [bigram](std::string_view previous,
                         std::string_view candidate) {
                    return bigram->score(previous, candidate);
                });
            session->setContextPredict(
                [bigram](std::string_view previous) {
                    return bigram->successors(previous);
                });
        }
        session->setCharPinyin(&core_.charPinyin());
        session->setWordIndex(&core_.wordIndex());
        session->setAbbrevIndex(&core_.abbrevIndex());
        session->setUserDict(&core_.userDict());
        session->setProfDict(&core_.profDict(), huixin::ProfMask{});
        session->setTypoFixStore(&core_.typoFix());
        state.pinyin = std::move(session);
    }
    auto *session = state.session();
    if (!session->available()) {
        return false;
    }
    feedback_.tick(huixin::platform::systemNow());

    session->setPageSize(config_.PageSize.value());
    session->setRetopSeconds(config_.RetopSeconds.value());
    session->setContextWeight(config_.ContextWeight.value());
    session->setGreedyDecayMode(config_.GreedyDecayMode.value());
    session->setGreedyDecayTime(config_.GreedyDecayTime.value());
    session->setGreedyDecayChars(config_.GreedyDecayChars.value());
    session->setFuzzy(detail::fuzzyOptionsOf(config_));
    session->setFuzzyDelay(config_.FuzzyDelay.value());
    session->setTypoFixEnabled(config_.TypoFix.value());
    session->setShuangpin(detail::schemeOf(config_.Shuangpin.value()));
    session->setShowFullPinyin(config_.ShowFullPinyin.value());
    huixin::ProfMask profMask;
    profMask.code = config_.ProfCode.value();
    profMask.med = config_.ProfMed.value();
    profMask.law = config_.ProfLaw.value();
    session->setProfDict(&core_.profDict(), profMask);
    const bool canLog = loggable(context);
    session->setLearningEnabled(canLog);
    if (canLog) {
        session->noteOperation();
    }

    const std::string program = context.program;
    session->noteApp(program);
    session->expireSession();

    const auto backtrackNow = Clock::now();
    const bool canTrack = canLog && learning();
    if (!canTrack) {
        state.backtrack.clear();
    } else {
        state.backtrack.expire(backtrackNow);
        if (session->empty() && state.backtrack.hasRecentCommit &&
            context.surroundingText) {
            const std::size_t cursorBytes =
                std::min(context.surroundingCursor,
                         context.surrounding.size());
            const std::size_t cursorChars = huixin::backtrackUtf8Chars(
                std::string_view(context.surrounding).substr(0, cursorBytes));
            if (huixin::backtrackCursorInside(context.surrounding,
                                              cursorChars,
                                              state.backtrack.recentText)) {
                state.backtrack.startPending(
                    state.backtrack.recentText, state.backtrack.recentKeys,
                    state.backtrack.recentJianpin, state.backtrack.recentApp,
                    true, backtrackNow);
            }
        }
        if (state.backtrack.pending) {
            state.backtrack.touchPending(backtrackNow);
        }
    }

    if (learner_) {
        learner_->setEnabled(learning());
    }
    if (learner_) {
        session->setGlobalLookup([this](std::string_view pattern,
                                        std::string_view target) {
            if (!learner_ || !learner_->enabled()) {
                return 0.0;
            }
            const auto record = learner_->find(std::string(pattern),
                                               std::string(target));
            return record ? std::min(1.0, record->w) : 0.0;
        });
        session->setGlobalTargets([this](std::string_view pattern) {
            if (!learner_ || !learner_->enabled()) {
                return std::vector<std::string>();
            }
            return learner_->targets(pattern);
        });
        session->setGlobalPromotion(
            [this](std::string_view pattern, std::string_view target) {
                if (!learner_ || !learner_->enabled()) {
                    return 0;
                }
                return learner_->promotionLevel(std::string(pattern),
                                                std::string(target));
            });
        session->setGlobalSuppress(
            [this](std::string_view pattern, std::string_view target) {
                if (!learner_ || !learner_->enabled()) {
                    return 0.0;
                }
                return learner_->suppression(std::string(pattern),
                                             std::string(target));
            });
        session->setUnlearnHook([this, &state](std::string_view pattern,
                                               std::string_view target) {
            if (!learner_ || !learner_->enabled()) {
                return;
            }
            learner_->unlearn(std::string(pattern), std::string(target),
                              state.learnApp);
        });
        session->setCorrectionHook(
            [this, &state](std::string_view pattern,
                           std::string_view target,
                           std::string_view rejected) {
                if (!learner_ || !learner_->enabled()) {
                    return;
                }
                learner_->noteCorrection(std::string(pattern),
                                         std::string(target),
                                         std::string(rejected),
                                         state.learnApp);
            });
        session->setLearningInvalidateHook([this]() {
            if (learner_ && learner_->enabled()) {
                learner_->cancelLastCorrection();
            }
        });
    }

    const huixin::Key coreKey(sym, huixin::KeyStates());

    // 刚上屏的标点：只认下一次按键；别的键一来就作废。
    if (sym != kKeyBackSpace) {
        state.punctPending = false;
    }
    const bool loggingNow = eventLog_.enabled() && loggable(context);

    // ---- h/ 帮助菜单 ----
    if (state.helpMenu.active) {
        if (sym == kKeyEscape) {
            state.helpMenu.reset();
            session->clear();
            state.composing = false;
            updateUI(context, state);
            return true;
        }
        if (sym == kKeyBackSpace) {
            state.helpMenu.reset();
            session->clear();
            state.composing = false;
            session->type("h");
            updateUI(context, state);
            return true;
        }
        if (detail::selectionIndex(sym) == 0) {
            commitHelpMenuItem(context, state);
        }
        return true;
    }
    if (!session->empty() && session->keys() == "h" &&
        (sym == kKeySlash || sym == 0xffaf)) {
        state.helpMenu.reset();
        state.helpMenu.active = true;
        session->clear();
        state.composing = false;
        updateUI(context, state);
        return true;
    }

    // ---- v/ 快捷菜单 ----
    if (state.vmenu.active) {
        if (sym == kKeyEscape) {
            if (state.vmenu.entries) {
                state.vmenu.entries = false;
                state.vmenu.category = -1;
                state.vmenu.items.clear();
                updateUI(context, state);
            } else {
                state.vmenu.reset();
                session->clear();
                state.composing = false;
                updateUI(context, state);
            }
            return true;
        }
        if (sym == kKeyBackSpace) {
            state.vmenu.reset();
            session->clear();
            state.composing = false;
            session->type("v");
            updateUI(context, state);
            return true;
        }
        const bool prevKey = sym == kKeyMinus || sym == kKeyPrior;
        const bool nextKey = sym == kKeyEqual || sym == kKeyNext;
        if (prevKey || nextKey) {
            if (prevKey && context.panel.hasPrev()) {
                context.panel.prev();
            } else if (nextKey && context.panel.hasNext()) {
                context.panel.next();
            }
            return true;
        }
        const int vmenuIndex = detail::selectionIndex(sym);
        if (vmenuIndex >= 0) {
            if (vmenuIndex < context.panel.size()) {
                const auto *candidate = context.panel.candidate(vmenuIndex);
                if (candidate) {
                    commitVMenuItem(context, state, candidate->globalIndex);
                }
            }
            return true;
        }
        return true;
    }
    if (!session->empty() && session->keys() == "v" && sym == kKeySlash) {
        state.vmenu.reset();
        state.vmenu.active = true;
        state.vmenu.entries = false;
        state.vmenu.category = -1;
        session->clear();
        state.composing = false;
        updateUI(context, state);
        return true;
    }

    // ---- j/ 金额候选 ----
    if (state.moneyJActive) {
        if (sym == kKeyEscape) {
            state.moneyJActive = false;
            state.moneyJDigits.clear();
            state.moneyJResults.clear();
            session->clear();
            state.composing = false;
            updateUI(context, state);
            return true;
        }
        if (sym == kKeyBackSpace) {
            state.moneyJActive = false;
            state.moneyJDigits.clear();
            state.moneyJResults.clear();
            session->clear();
            state.composing = false;
            session->type("j");
            updateUI(context, state);
            return true;
        }
        const int moneyIndex = detail::selectionIndex(sym);
        if (moneyIndex >= 0) {
            if (static_cast<std::size_t>(moneyIndex) <
                state.moneyJResults.size()) {
                commitMoney(context, state,
                            static_cast<std::size_t>(moneyIndex));
            }
            return true;
        }
        return true;
    }
    if (sym == kKeySlash && !session->empty() && session->keys() == "j" &&
        !state.calcActive && loggable(context)) {
        if (context.surroundingText) {
            const auto tail =
                huixin::moneyTailBefore(context.beforeCursor());
            if (tail) {
                if (const auto upper = huixin::moneyUpper(*tail)) {
                    state.moneyJDigits = std::string(*tail);
                    state.moneyJResults.clear();
                    state.moneyJResults.push_back(*upper);
                    if (const auto decimal =
                            huixin::moneyDecimal(*tail)) {
                        state.moneyJResults.push_back(*decimal);
                    }
                    if (const auto rmb = huixin::moneyRmbUpper(*tail)) {
                        state.moneyJResults.push_back(*rmb);
                    }
                    state.moneyJActive = true;
                    session->clear();
                    state.composing = false;
                    updateUI(context, state);
                    return true;
                }
            }
        }
    }

    // ---- 算式计算通道 ----
    const bool calcKey = sym == kKeyEqual || sym == 0xffbd;
    bool calcFlushed = false;
    if (state.calcActive) {
        const int calcIndex = detail::selectionIndex(sym);
        if (calcIndex == 0 || calcIndex == 1) {
            commitCalc(context, state, static_cast<std::size_t>(calcIndex));
            return true;
        }
        if (sym == 0x20) {
            commitCalc(context, state, 0);
            return true;
        }
        flushCalcRaw(context, state);
        calcFlushed = true;
    }
    if (!calcFlushed && calcKey && session->empty() &&
        !state.vmenu.active && !state.moneyJActive &&
        loggable(context)) {
        if (context.surroundingText) {
            const auto tail =
                huixin::arithTailBefore(context.beforeCursor());
            if (tail) {
                const auto expr = huixin::normalizeArith(*tail);
                if (expr) {
                    if (const auto value = huixin::evalArith(*expr)) {
                        state.calcKeys = *expr;
                        state.calcResults.clear();
                        state.calcResults.push_back("=" + *value);
                        state.calcResults.push_back(*value);
                        state.calcActive = true;
                        updateUI(context, state);
                        return true;
                    }
                }
            }
        }
    }

    // 全角模式：ASCII 直接转全角上屏，不进拼音组句，也不被标点/选词拦截。
    if (fullwidth_) {
        if (const std::string fw = huixin::fullwidthForKeySym(sym);
            !fw.empty()) {
            // 组句中的拼音先上屏，别把旧缓冲留在 preedit 里。
            if (!session->empty()) {
                commitCandidate(context, state, 0);
            }
            context.commitString(commitText(fw));
            detail::appendContextTail(state, fw);
            state.backtrack.clear();
            state.session()->tracker().noteContext(fw);
            recordFeedback(context, fw, "fullwidth");
            return true;
        }
    }

    if (sym == kKeyEscape) {
        if (session->empty()) {
            return false;
        }
        session->cancelCompose();
        session->clear();
        state.composing = false;
        updateUI(context, state);
        return true;
    }

    if (sym == kKeyBackSpace) {
        if (session->empty()) {
            const auto backNow = Clock::now();
            state.backtrack.expire(backNow);
            bool cancelCorrection = false;
            if (canTrack && state.backtrack.correctionActive &&
                backNow - state.backtrack.correctionAt <=
                    huixin::kBacktrackWindow &&
                state.backtrack.hasRecentCommit &&
                state.backtrack.recentText ==
                    state.backtrack.correction.newText) {
                bool touches = true;
                if (context.surroundingText) {
                    const std::size_t cursorBytes =
                        std::min(context.surroundingCursor,
                                 context.surrounding.size());
                    const std::size_t cursorChars =
                        huixin::backtrackUtf8Chars(
                            std::string_view(context.surrounding)
                                .substr(0, cursorBytes));
                    touches = huixin::backtrackDeleteTouches(
                        context.surrounding, cursorChars,
                        state.backtrack.recentText);
                }
                cancelCorrection = touches;
            }
            if (loggingNow && state.hasLastCommit &&
                std::chrono::steady_clock::now() - state.lastCommitAt <=
                    std::chrono::seconds(5)) {
                state.retractPending = true;
                state.retractText = state.lastCommitText;
                state.retractOf = state.lastCommitId;
                state.retractAt = std::chrono::steady_clock::now();
                state.hasLastCommit = false;
            }
            session->deleteCommitted(1);
            if (cancelCorrection) {
                session->cancelBacktrackCorrection(
                    state.backtrack, learner_.get(), backNow);
            }
            if (canTrack && state.backtrack.hasRecentCommit) {
                if (!state.backtrack.pendingAlive(backNow)) {
                    state.backtrack.startPending(
                        state.backtrack.recentText,
                        state.backtrack.recentKeys,
                        state.backtrack.recentJianpin,
                        state.backtrack.recentApp, false, backNow);
                }
                state.backtrack.pendingLastAt = backNow;
                ++state.backtrack.deletedChars;
            }
            if (state.punctPending) {
                huixin::notePunctuationDelete(
                    state.restoreMarks, state.punctScenario,
                    !state.punctHalfwidth, std::chrono::steady_clock::now());
            }
            state.punctPending = false;
            detail::popContextTail(state);
            return false;
        }
        session->backspace();
        state.punctPending = false;
        updateUI(context, state);
        return true;
    }

    if (sym == kKeyDelete) {
        const bool hasCandidates =
            !context.panel.empty() && !session->empty();
        if (hasCandidates) {
            int cursor = context.panel.cursorIndex();
            if (cursor < 0 || cursor >= context.panel.size()) {
                cursor = 0;
            }
            const auto *candidate = context.panel.candidate(cursor);
            const std::string text = candidate ? candidate->text : "";
            const std::string keys = session->keys();
            if (!text.empty()) {
                if (session->unlearnAllowed()) {
                    session->unlearn(keys, text);
                    state.punctPending = false;
                    updateUI(context, state);
                }
                return true;
            }
        }
    }

    if (sym == kKeySemicolon && session->shuangpin() == huixin::Scheme::Ms &&
        !session->empty()) {
        if (session->type(";")) {
            updateUI(context, state);
            return true;
        }
    }

    if (sym == kKeyApostrophe &&
        session->shuangpin() == huixin::Scheme::None &&
        !session->empty()) {
        session->type(std::string(1, huixin::kKeySeparator));
        updateUI(context, state);
        return true;
    }

    // 中文标点。
    if (config_.Punctuation.value()) {
        if (huixin::mapPunctuation(coreKey)) {
            const bool wasComposing = !session->empty();
            if (wasComposing) {
                commitCandidate(context, state, 0);
            }
            huixin::PunctuationContext punctuationContext;
            punctuationContext.previous = state.contextTail;
            punctuationContext.smart = config_.SmartPunctuation.value();
            const std::string scenario =
                punctuationContext.smart
                    ? huixin::punctuationScenario(coreKey,
                                                  punctuationContext.previous)
                    : std::string();
            const huixin::RestoreLevel level =
                huixin::takeRestoreLevel(state.restoreMarks, scenario);
            punctuationContext.preferFullWidth =
                level != huixin::RestoreLevel::None;
            auto hit =
                huixin::punctuationForKey(coreKey, false, punctuationContext);
            if (hit) {
                context.commitString(commitText(hit->text));
                detail::appendContextTail(state, hit->text);
                recordFeedback(context, hit->text, "punct");
                state.backtrack.clear();
                state.session()->tracker().noteContext(hit->text);
                const bool halfwidth =
                    hit->text.size() == 1 &&
                    static_cast<unsigned char>(hit->text[0]) < 0x80;
                state.punctPending = !scenario.empty();
                state.punctScenario = scenario;
                state.punctHalfwidth = halfwidth;
                state.punctAt = std::chrono::steady_clock::now();
                return true;
            }
            return false;
        }
    }

    // 翻页。
    {
        const bool pageableList =
            !context.panel.empty() && !session->empty();
        if (pageableList) {
            const bool prevKey = sym == kKeyMinus ||
                                 sym == kKeyBracketLeft ||
                                 sym == kKeyPrior;
            const bool nextKey = sym == kKeyEqual ||
                                 sym == kKeyBracketRight ||
                                 sym == kKeyNext;
            if (prevKey || nextKey) {
                if (session->noteFuzzyPageTurn()) {
                    // 翻页信号刚触发模糊候选：重建后停在新首页。
                    session->noteOperation();
                    updateUI(context, state);
                    return true;
                }
                if (prevKey && context.panel.hasPrev()) {
                    context.panel.prev();
                } else if (nextKey && context.panel.hasNext()) {
                    context.panel.next();
                }
                session->noteOperation();
                return true;
            }
        }
    }

    const int index = detail::selectionIndex(sym);
    if (index >= 0) {
        const bool selectable =
            !context.panel.empty() && !session->empty();
        if (!selectable) {
            if (const char digit = detail::digitOf(sym); digit != 0) {
                detail::appendContextTail(state,
                                          std::string_view(&digit, 1));
                recordFeedback(context, std::string(1, digit),
                               "passthrough");
            }
            return false;
        }
        if (index < context.panel.size()) {
            const auto *candidate = context.panel.candidate(index);
            if (candidate) {
                commitCandidate(context, state, candidate->globalIndex);
            }
            return true;
        }
    }

    if (sym == 0x20) {
        if (session->empty()) {
            session->noteBoundary();
            detail::appendContextTail(state, " ");
            state.backtrack.clear();
            recordFeedback(context, " ", "space");
            return false;
        }
        if (context.panel.empty()) {
            recordFeedback(context, " ", "space");
            return false;
        }
        int cursor = context.panel.cursorIndex();
        if (cursor < 0 || cursor >= context.panel.size()) {
            cursor = 0;
        }
        const auto *candidate = context.panel.candidate(cursor);
        if (candidate) {
            commitCandidate(context, state, candidate->globalIndex);
        }
        return true;
    }

    if (sym == kKeyReturn || sym == kKeyKPEnter) {
        if (session->empty()) {
            session->noteBoundary();
            detail::appendContextTail(state, "\n");
            state.backtrack.clear();
            recordFeedback(context, "\n", "enter");
            return false;
        }
        if (session->keys().find(huixin::kKeySeparator) !=
                std::string::npos &&
            !session->candidates().empty()) {
            commitCandidate(context, state, 0);
            return true;
        }
        const std::string raw = session->keys();
        const std::string text = huixin::stripKeySeparators(raw);
        const std::string pinyin = session->preedit();
        context.commitString(commitText(text));
        detail::appendContextTail(state, text);
        state.backtrack.clear();
        if (loggable(context)) {
            state.session()->tracker().noteContext(text);
        }
        session->clear();
        updateUI(context, state);
        if (!text.empty()) {
            std::int64_t ms = 0;
            if (state.composing) {
                ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                         Clock::now() - state.composeStart)
                         .count();
            }
            recordFeedback(context, text, "raw", raw, pinyin, -1, false, ms);
        }
        if (loggingNow && !text.empty()) {
            logCommit(context, state, -1, text, raw, pinyin, {}, false,
                      false, "raw");
        }
        state.composing = false;
        return true;
    }

    if (detail::isUpper(sym)) {
        if (!session->empty()) {
            commitCandidate(context, state, 0);
        }
        const char upper = static_cast<char>(sym);
        detail::appendContextTail(state, std::string_view(&upper, 1));
        recordFeedback(context, std::string(1, upper), "passthrough");
        return false;
    }

    const char letter = detail::letterOf(sym);
    if (letter != 0) {
        if (session->empty()) {
            state.composeStart = std::chrono::steady_clock::now();
            state.composing = true;
        }
        if (!session->type(std::string(1, letter))) {
            return false;
        }
        updateUI(context, state);
        return true;
    }

    if (const char digit = detail::digitOf(sym); digit != 0) {
        detail::appendContextTail(state, std::string_view(&digit, 1));
        recordFeedback(context, std::string(1, digit), "passthrough");
    } else {
        huixin::appendTailKey(state.contextTail, coreKey);
        if (sym >= 0x20 && sym <= 0x7e) {
            recordFeedback(context, std::string(1, static_cast<char>(sym)),
                           "passthrough");
        }
    }
    if (loggingNow && !session->empty()) {
        pushPassthrough(context, sym);
    }
    return false;
}

} // namespace probe
