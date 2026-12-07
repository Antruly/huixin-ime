#pragma once

#include "config.h"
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
#include <string_view>
#include <vector>

namespace huixin {

class Engine;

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

    /// 设置页用：五项配置的读写入口。
    const fcitx::Configuration *getConfig() const override;
    void setConfig(const fcitx::RawConfig &raw) override;
    void reloadConfig() override;
    void save() override;

    /// 候选被点选或数字键选中时统一从这里上屏。
    void commitCandidate(fcitx::InputContext *inputContext, State *state,
                         std::size_t index);

private:
    void updateUI(fcitx::InputContext *inputContext);

    /// 把 config_ 落到会话、学习器、日志上。运行中调用立即生效。
    void applyConfig();
    /// 生效的双轨：配置开或环境变量强制开。
    bool dualTrack() const;
    /// 生效的学习：配置开或环境变量强制开。
    bool learning() const;
    /// 生效的日志：配置开或环境变量强制开。
    bool logging() const;

    /// 把本会话攒下的强信号交给全局学习，然后清空。
    void settleLearning(State *state);

    /// 上屏记录，以及顺带判定的 retype / retract。
    /// index 为 -1 表示不是候选选中（回车原样上屏）；source 为空时
    /// 按 sentence / word 自动分。
    void logCommit(fcitx::InputContext *inputContext, State *state,
                   std::int64_t index, const std::string &text,
                   const std::string &keys, const std::string &pinyin,
                   const std::vector<std::string> &top, bool corrected,
                   bool sentence,
                   std::string_view source = std::string_view());

    PinyinCore core_;
    /// 配置文件路径，fcitx5 标准位置。
    std::string configPath_;
    HuixinConfig config_;
    /// HUIXIN_DUAL / HUIXIN_LEARN / HUIXIN_LOG，只能开不能关。
    bool envDualTrack_ = false;
    bool envLearning_ = false;
    bool envLogging_ = false;
    fcitx::FactoryFor<State> factory_;
    EventLog eventLog_;
    std::unique_ptr<GlobalLearner> learner_;
    std::uint64_t nextCommitId_ = 1;
};

} // namespace huixin
