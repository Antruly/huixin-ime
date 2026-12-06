#pragma once

#include "pinyin_core.h"

#include <fcitx/inputcontextproperty.h>
#include <fcitx/inputmethodengine.h>
#include <fcitx/instance.h>

#include <cstddef>
#include <memory>

namespace huixin {

class Engine;

/// 每个输入框独立的会话状态。M1 只保存拼音缓冲；
/// M4 起在这里挂会话证据与排序权重。
class State : public fcitx::InputContextProperty {
public:
    explicit State(PinyinCore *core);

    PinyinSession *session() { return session_.get(); }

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

    PinyinCore core_;
    fcitx::FactoryFor<State> factory_;
};

} // namespace huixin
