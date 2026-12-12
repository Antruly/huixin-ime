#include "actions.h"

#include "core/platform.h"

#include <fcitx-utils/log.h>
#include <fcitx-utils/keysym.h>
#include <fcitx/statusarea.h>
#include <fcitx/userinterfacemanager.h>

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>
#include <system_error>
#include <unistd.h>
#include <utility>
#include <vector>

namespace huixin {

namespace {

/// 密码框什么都不做：不上屏、不启动程序、不改配置。
bool passwordField(const fcitx::InputContext *ic) {
    return ic->capabilityFlags().test(fcitx::CapabilityFlag::Password);
}

} // namespace

void Actions::spawnDetached(const std::vector<std::string> &argv) {
    if (argv.empty() || argv.front().empty()) {
        return;
    }
    std::vector<char *> raw;
    raw.reserve(argv.size() + 1);
    for (const auto &arg : argv) {
        raw.push_back(const_cast<char *>(arg.c_str()));
    }
    raw.push_back(nullptr);

    const pid_t pid = fork();
    if (pid != 0) {
        // 父进程立即返回，不 wait，回调里不能阻塞。
        return;
    }
    setsid();
    execvp(raw[0], raw.data());
    // exec 失败只影响子进程，fcitx 主循环不受影响。
    _exit(127);
}

Actions::Actions(Hooks hooks, Paths paths)
    : hooks_(std::move(hooks)), paths_(std::move(paths)) {
    if (!hooks_.launch) {
        hooks_.launch = [](const std::vector<std::string> &argv) {
            spawnDetached(argv);
        };
    }

    // 顺序就是状态栏里的顺序，名字固定。
    make("huixin-settings", "设置", "打开 fcitx5 配置工具", "",
         fcitx::Key());
    make("huixin-phrases", "短语", "编辑用户短语表", "", fcitx::Key());
    make("huixin-symbols", "符号", "插入常用符号", "Ctrl+;",
         fcitx::Key(FcitxKey_semicolon,
                    fcitx::KeyStates(fcitx::KeyState::Ctrl)));
    make("huixin-emoji", "表情", "插入常用表情", "Ctrl+.",
         fcitx::Key(FcitxKey_period,
                    fcitx::KeyStates(fcitx::KeyState::Ctrl)));
    make("huixin-fullwidth", "全角",
         "全角/半角沿用系统 Shift+Space，本动作只作提示", "",
         fcitx::Key());
    make("huixin-vkeyboard", "键盘",
         "软键盘切换交给 virtualkeyboard 自带快捷键，本动作只作提示", "",
         fcitx::Key());
    make("huixin-fuzzy", "模糊音", "三组模糊音一起开关", "", fcitx::Key());
    make("huixin-logdir", "日志", "打开会心数据目录", "", fcitx::Key());
    // 切工具条不在当前输入框上屏，缓冲非空也生效；密码框仍然拦在 bind 里。
    make("huixin-panel-toggle", "工具条", "显示或隐藏会心工具条", "Ctrl+Alt+H",
         fcitx::Key(FcitxKey_h, fcitx::KeyStates({fcitx::KeyState::Ctrl,
                                                 fcitx::KeyState::Alt})),
         true);

    auto bindByName = [this](const char *name,
                             std::function<void(fcitx::InputContext *)> fn) {
        for (auto &entry : entries_) {
            if (entry.name == name) {
                bind(entry.action.get(), std::move(fn));
                return;
            }
        }
    };

    bindByName("huixin-settings", [this](fcitx::InputContext *) {
        hooks_.launch({"fcitx5-configtool"});
    });
    bindByName("huixin-phrases",
               [this](fcitx::InputContext *) { openPhrases(); });
    bindByName("huixin-symbols", [](fcitx::InputContext *ic) {
        ic->commitString(std::string(kSymbols));
    });
    bindByName("huixin-emoji", [this](fcitx::InputContext *ic) {
        if (!hooks_.emoji) {
            return;
        }
        const std::string emoji = hooks_.emoji();
        if (!emoji.empty()) {
            ic->commitString(emoji);
        }
    });
    // 全角/软键盘没有公开的切换接口，只登记动作。
    bindByName("huixin-fullwidth", [](fcitx::InputContext *) {});
    bindByName("huixin-vkeyboard", [](fcitx::InputContext *) {});
    bindByName("huixin-fuzzy", [this](fcitx::InputContext *) {
        if (hooks_.toggleFuzzy) {
            hooks_.toggleFuzzy();
        }
    });
    bindByName("huixin-logdir",
               [this](fcitx::InputContext *) { openLogDir(); });
    bindByName("huixin-panel-toggle", [this](fcitx::InputContext *) {
        hooks_.launch({"huixin-panel", "--toggle"});
    });
}

Actions::~Actions() = default;

Actions::Entry &Actions::make(const std::string &name,
                              const std::string &shortText,
                              const std::string &longText,
                              const std::string &shortcut,
                              const fcitx::Key &key, bool allowComposed) {
    Entry entry;
    entry.name = name;
    entry.shortcut = shortcut;
    entry.key = key;
    entry.allowComposed = allowComposed;
    entry.action = std::make_unique<fcitx::SimpleAction>();
    entry.action->setShortText(shortText);
    entry.action->setLongText(longText);
    entries_.push_back(std::move(entry));
    return entries_.back();
}

void Actions::bind(fcitx::SimpleAction *action,
                   std::function<void(fcitx::InputContext *)> handler) {
    action->connect<fcitx::SimpleAction::Activated>(
        [handler = std::move(handler)](fcitx::InputContext *ic) {
            if (!ic || passwordField(ic)) {
                return;
            }
            try {
                handler(ic);
            } catch (...) {
                // 异常不许跑到 fcitx 主循环。
            }
        });
}

void Actions::registerAll(fcitx::UserInterfaceManager &manager) {
    for (auto &entry : entries_) {
        if (!manager.registerAction(entry.name, entry.action.get())) {
            FCITX_WARN() << "huixin: 注册动作失败 " << entry.name;
        }
    }
}

void Actions::unregisterAll(fcitx::UserInterfaceManager &manager) {
    for (auto &entry : entries_) {
        manager.unregisterAction(entry.action.get());
    }
}

void Actions::attachTo(fcitx::InputContext *ic) const {
    if (!ic) {
        return;
    }
    auto &area = ic->statusArea();
    // 已经挂过就不再挂，避免同一动作在状态栏出现两次。
    const auto present = area.actions(fcitx::StatusGroup::InputMethod);
    for (auto &entry : entries_) {
        auto *action = entry.action.get();
        bool found = false;
        for (const auto *have : present) {
            found = found || have == action;
        }
        if (!found) {
            area.addAction(fcitx::StatusGroup::InputMethod, action);
        }
    }
}

void Actions::detachFrom(fcitx::InputContext *ic) const {
    if (!ic) {
        return;
    }
    auto &area = ic->statusArea();
    for (const auto &entry : entries_) {
        area.removeAction(entry.action.get());
    }
}

fcitx::SimpleAction *Actions::at(std::size_t index) {
    return index < entries_.size() ? entries_[index].action.get() : nullptr;
}

const fcitx::SimpleAction *Actions::at(std::size_t index) const {
    return index < entries_.size() ? entries_[index].action.get() : nullptr;
}

const std::string &Actions::nameOf(std::size_t index) const {
    static const std::string empty;
    return index < entries_.size() ? entries_[index].name : empty;
}

const std::string &Actions::shortcutOf(std::size_t index) const {
    static const std::string empty;
    return index < entries_.size() ? entries_[index].shortcut : empty;
}

int Actions::findByShortcut(const fcitx::Key &key) const {
    for (std::size_t i = 0; i < entries_.size(); ++i) {
        if (!entries_[i].shortcut.empty() && key.check(entries_[i].key)) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

int Actions::shortcutAction(const fcitx::Key &key, bool bufferEmpty) const {
    if (key.states().testAny(fcitx::KeyState::Shift)) {
        return -1;
    }
    for (std::size_t i = 0; i < entries_.size(); ++i) {
        if (entries_[i].shortcut.empty() || !key.check(entries_[i].key)) {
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

void Actions::openPhrases() {
    if (paths_.phrases.empty()) {
        return;
    }
    const std::filesystem::path path(paths_.phrases);
    std::error_code ec;
    if (!std::filesystem::exists(path, ec)) {
        // 没有就先建空文件，编辑器打开就是空表。
        if (!path.parent_path().empty()) {
            std::filesystem::create_directories(path.parent_path(), ec);
        }
        std::ofstream out(path, std::ios::app);
        if (!out) {
            return;
        }
    }
    hooks_.launch({"xdg-open", paths_.phrases});
}

void Actions::openLogDir() {
    if (paths_.logDir.empty()) {
        return;
    }
    // 目录还没建出来时 xdg-open 会直接失败，先建目录。
    std::error_code ec;
    std::filesystem::create_directories(paths_.logDir, ec);
    hooks_.launch({"xdg-open", paths_.logDir});
}

} // namespace huixin
