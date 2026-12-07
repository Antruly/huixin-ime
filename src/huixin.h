#pragma once

#include "global_learner.h"
#include "log.h"
#include "pinyin_core.h"

#include <fcitx/inputcontextproperty.h>
#include <fcitx/inputmethodengine.h>
#include <fcitx/instance.h>

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace huixin {

class Engine;

/// 每个输入框独立的会话状态。M1 只保存拼音缓冲；
/// M4 起在这里挂会话证据与排序权重。
class State : public fcitx::InputContextProperty {
public:
    explicit State(PinyinCore *core, bool dualTrack = false);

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

    void keyEvent(const fcitx::InputMethodEntry &entry,
                  fcitx::KeyEvent &keyEvent) override;
    void reset(const fcitx::InputMethodEntry &entry,
               fcitx::InputContextEvent &event) override;

    /// 候选被点选或数字键选中时统一从这里上屏。
    void commitCandidate(fcitx::InputContext *inputContext, State *state,
                         std::size_t index);

private:
    void updateUI(fcitx::InputContext *inputContext);

    /// 把本会话攒下的强信号交给全局学习，然后清空。
    void settleLearning(State *state);

    /// 上屏记录，以及顺带判定的 retype / retract。
    void logCommit(fcitx::InputContext *inputContext, State *state,
                   std::size_t index, const std::string &text,
                   const std::string &keys, const std::string &pinyin,
                   const std::vector<std::string> &top, bool corrected,
                   bool sentence);

    PinyinCore core_;
    /// 构造时读一次 HUIXIN_DUAL，新建会话时传下去。
    bool dualTrack_ = false;
    fcitx::FactoryFor<State> factory_;
    EventLog eventLog_;
    std::unique_ptr<GlobalLearner> learner_;
    std::uint64_t nextCommitId_ = 1;
};

} // namespace huixin
