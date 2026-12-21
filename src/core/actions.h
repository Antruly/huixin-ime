#pragma once

#include "key.h"

#include <cstddef>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace huixin {

/// 状态栏「符号」动作上屏的一组常用符号。动作回调与探针共用。
inline constexpr std::string_view kSymbols =
    "，。？！：；（）【】「」…—";

/// 一次动作要作用的输入框。宿主把输入框能力折成这三个字段。
struct ActionContext {
    /// 输入框是否有效；空上下文不执行任何动作。
    bool valid = true;
    /// 密码框什么都不做：不上屏、不启动程序、不改配置。
    bool password = false;
    /// 上屏文本；空函数表示宿主不支持。
    std::function<void(std::string_view)> commit;
};

/// 状态栏动作的宿主无关部分：名字、快捷键、回调与平台动作。
/// fcitx5 / Windows / macOS / Android 的适配层只负责把动作挂到界面上。
class ActionsCore {
public:
    /// 引擎提供的三件事。没给的走保守默认：不上屏、不翻配置、真启动。
    struct Hooks {
        /// 常用表情；表没加载上返回空串。
        std::function<std::string()> emoji;
        /// 三组模糊音一起翻，返回翻完是否全开。
        std::function<bool()> toggleFuzzy;
        /// 切换全角/半角，返回切完是否全角。没接时动作只显示提示。
        std::function<bool()> toggleFullwidth;
        /// 启动外部程序，argv[0] 是程序名。默认走平台层拉起进程。
        std::function<void(const std::vector<std::string> &)> launch;
    };

    struct Paths {
        /// 短语表。动作确认文件存在，不存在就建空文件。
        std::string phrases;
        /// 数据目录，直接交给 xdg-open。
        std::string logDir;
    };

    ActionsCore(Hooks hooks, Paths paths);
    ~ActionsCore();

    ActionsCore(const ActionsCore &) = delete;
    ActionsCore &operator=(const ActionsCore &) = delete;

    std::size_t size() const { return entries_.size(); }
    const std::string &nameOf(std::size_t index) const;
    const std::string &labelOf(std::size_t index) const;
    const std::string &descriptionOf(std::size_t index) const;
    const std::string &shortcutOf(std::size_t index) const;
    const Key &keyOf(std::size_t index) const;
    bool allowComposed(std::size_t index) const;

    /// 按注册名找下标，没有返回 -1。
    int findByName(std::string_view name) const;

    /// 按快捷键查动作下标，没有返回 -1。
    /// Ctrl+; 只命中有这个快捷键的动作；Ctrl+Shift+; 不命中。
    int findByShortcut(const Key &key) const;

    /// keyEvent 的口径：一般快捷键只在拼音缓冲为空、且没按 Shift 时认。
    /// 工具条切换这类非上屏动作允许缓冲非空。
    int shortcutAction(const Key &key, bool bufferEmpty) const;

    /// 执行一个动作。空上下文、密码框、越界下标都静默返回。
    void activate(std::size_t index, ActionContext context) const;

    /// fork 后 exec，父进程立即返回，等都不等。
    static void spawnDetached(const std::vector<std::string> &argv);

private:
    struct Entry {
        std::string name;
        std::string label;
        std::string description;
        /// 空串表示没有快捷键。
        std::string shortcut;
        /// 快捷键的结构化形式，查表用。没有快捷键时是默认 Key。
        Key key;
        /// 缓冲非空也认。true 只给「切工具条」这类不在当前输入框上屏的动作。
        bool allowComposed = false;
    };

    void handle(std::size_t index, const ActionContext &context) const;
    void openPhrases() const;
    void openLogDir() const;

    Hooks hooks_;
    Paths paths_;
    std::vector<Entry> entries_;
};

} // namespace huixin
