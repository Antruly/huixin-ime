#pragma once

#include <fcitx/inputcontextproperty.h>
#include <fcitx/inputmethodengine.h>
#include <fcitx/instance.h>

#include <string>

namespace huixin {

/// 每个输入框独立的会话状态。M0 只保存正在敲的原始串；
/// M1 起在这里挂拼音缓冲、证据计数与会话权重。
class State : public fcitx::InputContextProperty {
public:
    std::string buffer;
};

class Engine final : public fcitx::InputMethodEngineV2 {
public:
    explicit Engine(fcitx::Instance *instance);

    void keyEvent(const fcitx::InputMethodEntry &entry,
                  fcitx::KeyEvent &keyEvent) override;
    void reset(const fcitx::InputMethodEntry &entry,
               fcitx::InputContextEvent &event) override;

private:
    fcitx::Instance *instance_;
    fcitx::FactoryFor<State> factory_;
};

} // namespace huixin
