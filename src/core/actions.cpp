#include "actions.h"

#include "platform.h"

#include <string>
#include <utility>
#include <vector>

namespace huixin {

namespace {

bool sameKey(const Key &key, const Key &want) {
    if (key.sym() != want.sym()) {
        return false;
    }
    // 只看 Ctrl / Alt / Shift / Super，CapsLock 这类锁键不影响快捷键。
    constexpr std::uint32_t kMask =
        static_cast<std::uint32_t>(KeyState::Shift) |
        static_cast<std::uint32_t>(KeyState::Ctrl) |
        static_cast<std::uint32_t>(KeyState::Alt) |
        static_cast<std::uint32_t>(KeyState::Super);
    return (key.states().toInteger() & kMask) ==
           (want.states().toInteger() & kMask);
}

} // namespace

ActionsCore::ActionsCore(Hooks hooks, Paths paths)
    : hooks_(std::move(hooks)), paths_(std::move(paths)) {
    if (!hooks_.launch) {
        hooks_.launch = [](const std::vector<std::string> &argv) {
            platform::spawnDetached(argv);
        };
    }

    const auto add = [this](const char *name, const char *label,
                            const char *description, const char *shortcut,
                            const Key &key, bool allowComposed = false) {
        Entry entry;
        entry.name = name;
        entry.label = label;
        entry.description = description;
        entry.shortcut = shortcut;
        entry.key = key;
        entry.allowComposed = allowComposed;
        entries_.push_back(std::move(entry));
    };

    // 顺序就是状态栏里的顺序，名字固定。
    add("huixin-settings", "设置", "打开 fcitx5 配置工具", "", Key{});
    add("huixin-phrases", "短语", "编辑用户短语表", "", Key{});
    add("huixin-symbols", "符号", "插入常用符号", "Ctrl+;",
        Key(kSymSemicolon, KeyStates(KeyState::Ctrl)));
    add("huixin-emoji", "表情", "插入常用表情", "Ctrl+.",
        Key(kSymPeriod, KeyStates(KeyState::Ctrl)));
    add("huixin-fullwidth", "全角",
        "切换全角/半角（☀ 全角 / ☾ 半角），默认 Shift+Space", "", Key{});
    add("huixin-vkeyboard", "键盘",
        "软键盘切换交给 virtualkeyboard 自带快捷键，本动作只作提示", "",
        Key{});
    add("huixin-fuzzy", "模糊音", "三组模糊音一起开关", "", Key{});
    add("huixin-logdir", "日志", "打开会心数据目录", "", Key{});
    add("huixin-panel-toggle", "工具条", "显示或隐藏会心工具条", "Ctrl+Alt+H",
        Key('h', KeyStates({KeyState::Ctrl, KeyState::Alt})), true);
}

ActionsCore::~ActionsCore() = default;

const std::string &ActionsCore::nameOf(std::size_t index) const {
    static const std::string empty;
    return index < entries_.size() ? entries_[index].name : empty;
}

const std::string &ActionsCore::labelOf(std::size_t index) const {
    static const std::string empty;
    return index < entries_.size() ? entries_[index].label : empty;
}

const std::string &ActionsCore::descriptionOf(std::size_t index) const {
    static const std::string empty;
    return index < entries_.size() ? entries_[index].description : empty;
}

const std::string &ActionsCore::shortcutOf(std::size_t index) const {
    static const std::string empty;
    return index < entries_.size() ? entries_[index].shortcut : empty;
}

const Key &ActionsCore::keyOf(std::size_t index) const {
    static const Key empty;
    return index < entries_.size() ? entries_[index].key : empty;
}

bool ActionsCore::allowComposed(std::size_t index) const {
    return index < entries_.size() ? entries_[index].allowComposed : false;
}

int ActionsCore::findByName(std::string_view name) const {
    for (std::size_t i = 0; i < entries_.size(); ++i) {
        if (entries_[i].name == name) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

int ActionsCore::findByShortcut(const Key &key) const {
    for (std::size_t i = 0; i < entries_.size(); ++i) {
        if (!entries_[i].shortcut.empty() && sameKey(key, entries_[i].key)) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

int ActionsCore::shortcutAction(const Key &key, bool bufferEmpty) const {
    if (key.states().testAny(KeyState::Shift)) {
        return -1;
    }
    for (std::size_t i = 0; i < entries_.size(); ++i) {
        if (entries_[i].shortcut.empty() ||
            !sameKey(key, entries_[i].key)) {
            continue;
        }
        // 输入框里正在组句时，只放过不往上屏的动作（切工具条）。
        if (!bufferEmpty && !entries_[i].allowComposed) {
            continue;
        }
        return static_cast<int>(i);
    }
    return -1;
}

void ActionsCore::activate(std::size_t index, ActionContext context) const {
    if (!context.valid || context.password || index >= entries_.size()) {
        return;
    }
    try {
        handle(index, context);
    } catch (...) {
        // 异常不许跑进宿主主循环。
    }
}

void ActionsCore::handle(std::size_t index,
                         const ActionContext &context) const {
    const std::string &name = entries_[index].name;
    const auto commit = [&context](std::string_view text) {
        if (context.commit && !text.empty()) {
            context.commit(text);
        }
    };
    if (name == "huixin-settings") {
        hooks_.launch({"fcitx5-configtool"});
    } else if (name == "huixin-phrases") {
        openPhrases();
    } else if (name == "huixin-symbols") {
        commit(kSymbols);
    } else if (name == "huixin-emoji") {
        if (hooks_.emoji) {
            commit(hooks_.emoji());
        }
    } else if (name == "huixin-fullwidth") {
        if (hooks_.toggleFullwidth) {
            hooks_.toggleFullwidth();
        }
    } else if (name == "huixin-fuzzy") {
        if (hooks_.toggleFuzzy) {
            hooks_.toggleFuzzy();
        }
    } else if (name == "huixin-logdir") {
        openLogDir();
    } else if (name == "huixin-panel-toggle") {
        hooks_.launch({"huixin-panel", "--toggle"});
    }
}

void ActionsCore::openPhrases() const {
    if (paths_.phrases.empty()) {
        return;
    }
    if (!platform::pathExists(paths_.phrases)) {
        // 没有就先建空文件，编辑器打开就是空表。
        platform::writeTextFile(paths_.phrases, "", false);
    }
    hooks_.launch({"xdg-open", paths_.phrases});
}

void ActionsCore::openLogDir() const {
    if (paths_.logDir.empty()) {
        return;
    }
    // 目录还没建出来时 xdg-open 会直接失败，先建目录。
    platform::createDirectories(paths_.logDir);
    hooks_.launch({"xdg-open", paths_.logDir});
}

void ActionsCore::spawnDetached(const std::vector<std::string> &argv) {
    platform::spawnDetached(argv);
}

} // namespace huixin
