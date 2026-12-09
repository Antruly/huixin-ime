#pragma once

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

/// 状态栏「符号」动作上屏的一组常用符号。动作回调与探针共用。
inline constexpr std::string_view kSymbols = "，。？！：；（）【】「」…—";

/// 状态栏动作。动作对象由这里持有，注册到 fcitx5 的 userInterfaceManager。
/// 回调只做一次上屏或一次启动请求，失败静默；没有自己造窗口。
class Actions {
public:
    /// 引擎提供的三件事。没给的走保守默认：不上屏、不翻配置、真启动。
    struct Hooks {
        /// 常用表情；表没加载上返回空串。
        std::function<std::string()> emoji;
        /// 三组模糊音一起翻，返回翻完是否全开。
        std::function<bool()> toggleFuzzy;
        /// 启动外部程序，argv[0] 是程序名。默认 fork + exec，不等子进程。
        std::function<void(const std::vector<std::string> &)> launch;
    };

    struct Paths {
        /// 短语表。动作确认文件存在，不存在就建空文件。
        std::string phrases;
        /// 数据目录，直接交给 xdg-open。
        std::string logDir;
    };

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

    std::size_t size() const { return entries_.size(); }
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
    /// 工具条切换这类非上屏动作允许缓冲非空，见 Entry::allowComposed。
    int shortcutAction(const fcitx::Key &key, bool bufferEmpty) const;

    /// fork 后 exec，父进程立即返回，等都不等。
    static void spawnDetached(const std::vector<std::string> &argv);

private:
    struct Entry {
        std::string name;
        /// 空串表示没有快捷键。
        std::string shortcut;
        /// 快捷键的结构化形式，查表用。没有快捷键时是默认 Key。
        fcitx::Key key;
        /// 缓冲非空也认。true 只给「切工具条」这类不在当前输入框上屏的动作。
        bool allowComposed = false;
        std::unique_ptr<fcitx::SimpleAction> action;
    };

    Entry &make(const std::string &name, const std::string &shortText,
                const std::string &longText, const std::string &shortcut,
                const fcitx::Key &key, bool allowComposed = false);
    /// 统一包一层：判空、判密码框、吞异常。
    void bind(fcitx::SimpleAction *action,
              std::function<void(fcitx::InputContext *)> handler);

    void openPhrases();
    void openLogDir();

    Hooks hooks_;
    Paths paths_;
    std::vector<Entry> entries_;
};

} // namespace huixin
