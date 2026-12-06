#include "huixin.h"

#include <fcitx/addonfactory.h>
#include <fcitx/addonmanager.h>
#include <fcitx/inputcontext.h>
#include <fcitx/inputpanel.h>
#include <fcitx/text.h>
#include <fcitx-utils/key.h>
#include <fcitx-utils/keysym.h>
#include <fcitx-utils/log.h>

#include <cctype>

namespace huixin {

Engine::Engine(fcitx::Instance *instance)
    : instance_(instance),
      factory_([](fcitx::InputContext &) { return new State(); }) {
    instance_->inputContextManager().registerProperty("huixinState", &factory_);
    FCITX_INFO() << "huixin " << HUIXIN_VERSION << " loaded";
}

void Engine::reset(const fcitx::InputMethodEntry &,
                   fcitx::InputContextEvent &event) {
    auto *state = event.inputContext()->propertyFor(&factory_);
    state->buffer.clear();
}

void Engine::keyEvent(const fcitx::InputMethodEntry &,
                      fcitx::KeyEvent &keyEvent) {
    auto *ic = keyEvent.inputContext();
    auto *state = ic->propertyFor(&factory_);
    const auto key = keyEvent.key();

    if (key.check(FcitxKey_Escape)) {
        if (state->buffer.empty()) {
            return; // 没有正在输入的串，Esc 交还给应用
        }
        state->buffer.clear();
    } else if (key.check(FcitxKey_BackSpace)) {
        if (state->buffer.empty()) {
            return;
        }
        state->buffer.pop_back();
    } else if (key.check(FcitxKey_space) || key.check(FcitxKey_Return)) {
        if (state->buffer.empty()) {
            return;
        }
        // M0：原样上屏（gate 测试），用来验证「按键 → 缓冲 → 提交」这条链路。
        // M1 起换成 libime 的候选与上屏。
        ic->commitString(state->buffer);
        state->buffer.clear();
        ic->inputPanel().setClientPreedit(fcitx::Text());
        ic->updatePreedit();
        ic->updateUserInterface(fcitx::UserInterfaceComponent::InputPanel);
        keyEvent.filterAndAccept();
        return;
    } else if (key.isSimple()) {
        const auto sym = key.sym();
        if (sym < 0x80 && std::isprint(static_cast<unsigned char>(sym))) {
            state->buffer.push_back(static_cast<char>(sym));
        } else {
            return; // 非可打印键交给应用
        }
    } else {
        return;
    }

    FCITX_DEBUG() << "buffer: " << state->buffer;
    ic->inputPanel().setClientPreedit(fcitx::Text(state->buffer));
    ic->updatePreedit();
    ic->updateUserInterface(fcitx::UserInterfaceComponent::InputPanel);
    keyEvent.filterAndAccept();
}

} // namespace huixin

class HuixinEngineFactory final : public fcitx::AddonFactory {
public:
    fcitx::AddonInstance *create(fcitx::AddonManager *manager) override {
        return new huixin::Engine(manager->instance());
    }
};

FCITX_ADDON_FACTORY(HuixinEngineFactory);
