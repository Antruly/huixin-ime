#include "actions.h"

#include "core/platform.h"

#include <fcitx/statusarea.h>
#include <fcitx/userinterfacemanager.h>

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace huixin {

namespace {

Key toCoreKey(const fcitx::Key &key) {
    return Key(static_cast<KeySym>(key.sym()),
               KeyStates::fromInteger(
                   static_cast<std::uint32_t>(key.states().toInteger())));
}

bool passwordField(const fcitx::InputContext *ic) {
    return ic->capabilityFlags().test(fcitx::CapabilityFlag::Password);
}

} // namespace

void Actions::spawnDetached(const std::vector<std::string> &argv) {
    ActionsCore::spawnDetached(argv);
}

Actions::Actions(Hooks hooks, Paths paths)
    : core_(std::move(hooks), std::move(paths)) {
    actions_.reserve(core_.size());
    for (std::size_t i = 0; i < core_.size(); ++i) {
        auto action = std::make_unique<fcitx::SimpleAction>();
        action->setShortText(core_.labelOf(i));
        action->setLongText(core_.descriptionOf(i));
        const std::size_t index = i;
        action->connect<fcitx::SimpleAction::Activated>(
            [this, index](fcitx::InputContext *ic) {
                ActionContext context;
                context.valid = ic != nullptr;
                if (ic == nullptr) {
                    core_.activate(index, context);
                    return;
                }
                context.password = passwordField(ic);
                context.commit = [ic](std::string_view text) {
                    ic->commitString(std::string(text));
                };
                core_.activate(index, context);
            });
        actions_.push_back(std::move(action));
    }
}

Actions::~Actions() = default;

void Actions::registerAll(fcitx::UserInterfaceManager &manager) {
    for (std::size_t i = 0; i < core_.size(); ++i) {
        if (!manager.registerAction(core_.nameOf(i), actions_[i].get())) {
            platform::appendLog("huixin: 注册动作失败 " + core_.nameOf(i),
                                platform::LogLevel::Warn);
        }
    }
}

void Actions::unregisterAll(fcitx::UserInterfaceManager &manager) {
    for (auto &action : actions_) {
        manager.unregisterAction(action.get());
    }
}

void Actions::attachTo(fcitx::InputContext *ic) const {
    if (!ic) {
        return;
    }
    auto &area = ic->statusArea();
    // 已经挂过就不再挂，避免同一动作在状态栏出现两次。
    const auto present = area.actions(fcitx::StatusGroup::InputMethod);
    for (const auto &action : actions_) {
        auto *raw = action.get();
        bool found = false;
        for (const auto *have : present) {
            found = found || have == raw;
        }
        if (!found) {
            area.addAction(fcitx::StatusGroup::InputMethod, raw);
        }
    }
}

void Actions::detachFrom(fcitx::InputContext *ic) const {
    if (!ic) {
        return;
    }
    auto &area = ic->statusArea();
    for (const auto &action : actions_) {
        area.removeAction(action.get());
    }
}

fcitx::SimpleAction *Actions::at(std::size_t index) {
    return index < actions_.size() ? actions_[index].get() : nullptr;
}

const fcitx::SimpleAction *Actions::at(std::size_t index) const {
    return index < actions_.size() ? actions_[index].get() : nullptr;
}

const std::string &Actions::nameOf(std::size_t index) const {
    return core_.nameOf(index);
}

const std::string &Actions::shortcutOf(std::size_t index) const {
    return core_.shortcutOf(index);
}

int Actions::findByShortcut(const fcitx::Key &key) const {
    return core_.findByShortcut(toCoreKey(key));
}

int Actions::shortcutAction(const fcitx::Key &key, bool bufferEmpty) const {
    return core_.shortcutAction(toCoreKey(key), bufferEmpty);
}

} // namespace huixin
