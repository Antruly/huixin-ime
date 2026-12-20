#pragma once

#include "core/actions.h"

#include <fcitx-utils/key.h>
#include <fcitx/action.h>
#include <fcitx/inputcontext.h>

#include <cstddef>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace fcitx {
class UserInterfaceManager;
}

namespace huixin {

/// 状态栏动作的 fcitx5 适配层：动作表与回调逻辑在 core/actions.h，
/// 这里只负责注册到 userInterfaceManager、挂到输入框状态栏。
class Actions {
public:
    using Hooks = ActionsCore::Hooks;
    using Paths = ActionsCore::Paths;

    Actions(Hooks hooks, Paths paths);
    ~Actions();

    Actions(const Actions &) = delete;
    Actions &operator=(const Actions &) = delete;

    void registerAll(fcitx::UserInterfaceManager &manager);
    void unregisterAll(fcitx::UserInterfaceManager &manager);

    /// 把动作挂到某个输入框的状态栏。重复调用不会重复挂。
    void attachTo(fcitx::InputContext *ic) const;
    /// 从某个输入框的状态栏摘下。动作对象本身不删。
    void detachFrom(fcitx::InputContext *ic) const;

    std::size_t size() const { return core_.size(); }
    fcitx::SimpleAction *at(std::size_t index);
    const fcitx::SimpleAction *at(std::size_t index) const;
    /// 注册名。不依赖注册，探针先看名字再看注册结果。
    const std::string &nameOf(std::size_t index) const;
    /// 快捷键的显示文本，没有快捷键是空串。
    const std::string &shortcutOf(std::size_t index) const;

    /// 按快捷键查动作下标，没有返回 -1。
    /// Ctrl+; 只命中有这个快捷键的动作；Ctrl+Shift+; 不命中。
    int findByShortcut(const fcitx::Key &key) const;

    /// keyEvent 的口径：一般快捷键只在拼音缓冲为空、且没按 Shift 时认。
    /// 工具条切换这类非上屏动作允许缓冲非空，见 core ActionsCore。
    int shortcutAction(const fcitx::Key &key, bool bufferEmpty) const;

    /// fork 后 exec，父进程立即返回，等都不等。
    static void spawnDetached(const std::vector<std::string> &argv);

private:
    ActionsCore core_;
    std::vector<std::unique_ptr<fcitx::SimpleAction>> actions_;
};

} // namespace huixin
