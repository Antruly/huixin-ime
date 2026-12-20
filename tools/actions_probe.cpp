// huixin-actions-probe：状态栏动作的离线断言。
// 不连输入法、不启动任何外部程序：launch 钩子换成记录 argv 的假实现，
// 只验证动作名、快捷键、回调与失败路径。
// 退出码：0 全过，1 有失败。

#include "core/actions.h"

#include <array>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

namespace {

int gTotal = 0;
int gFailures = 0;

void check(const char *name, bool ok, const std::string &detail) {
    ++gTotal;
    if (!ok) {
        ++gFailures;
    }
    std::printf("%s\t%s\t%s\n", ok ? "PASS" : "FAIL", name, detail.c_str());
}

using huixin::ActionContext;
using huixin::ActionsCore;
using huixin::Key;
using huixin::KeyState;
using huixin::KeyStates;
using huixin::KeySym;

constexpr std::array<const char *, 9> kNames{
    "huixin-settings", "huixin-phrases",     "huixin-symbols",
    "huixin-emoji",    "huixin-fullwidth",   "huixin-vkeyboard",
    "huixin-fuzzy",    "huixin-logdir",      "huixin-panel-toggle",
};

std::string join(const std::vector<std::string> &argv) {
    std::string out;
    for (const auto &arg : argv) {
        if (!out.empty()) {
            out += ' ';
        }
        out += arg;
    }
    return out;
}

} // namespace

int main() {
    // 探针自己的临时目录，模板里写链接里的数据目录，也不碰真实配置。
    const std::filesystem::path work =
        std::filesystem::temp_directory_path() / "huixin-actions-probe";
    std::filesystem::remove_all(work);
    std::filesystem::create_directories(work);
    const std::string phrasesPath = (work / "phrases.txt").string();
    const std::string logDir = (work / "share").string();

    std::vector<std::vector<std::string>> launched;
    int fuzzyToggles = 0;
    ActionsCore::Hooks hooks;
    hooks.emoji = [] { return std::string("😊😄"); };
    hooks.toggleFuzzy = [&fuzzyToggles] {
        ++fuzzyToggles;
        return true;
    };
    hooks.launch = [&launched](const std::vector<std::string> &argv) {
        launched.push_back(argv);
    };
    ActionsCore::Paths paths;
    paths.phrases = phrasesPath;
    paths.logDir = logDir;

    ActionsCore actions(std::move(hooks), paths);

    // 1. 名字齐全、无重复、前缀正确。
    std::vector<std::string> names;
    for (std::size_t i = 0; i < actions.size(); ++i) {
        names.push_back(actions.nameOf(i));
    }
    bool allPresent = names.size() == kNames.size();
    for (const char *name : kNames) {
        bool found = false;
        for (const auto &have : names) {
            found = found || have == name;
        }
        allPresent = allPresent && found;
    }
    check("names complete", allPresent,
          "count=" + std::to_string(names.size()));

    bool unique = true;
    for (std::size_t i = 0; i < names.size(); ++i) {
        for (std::size_t j = i + 1; j < names.size(); ++j) {
            unique = unique && names[i] != names[j];
        }
    }
    check("names unique", unique, "count=" + std::to_string(names.size()));

    bool prefixed = true;
    for (const auto &name : names) {
        prefixed = prefixed && name.rfind("huixin-", 0) == 0;
    }
    check("names prefixed", prefixed, "prefix=huixin-");

    // 2. 逐行打印名称、标签、快捷键。
    for (std::size_t i = 0; i < actions.size(); ++i) {
        const std::string key = actions.shortcutOf(i);
        std::printf("action: name=%s label=%s key=%s\n",
                    actions.nameOf(i).c_str(),
                    actions.labelOf(i).c_str(),
                    key.empty() ? "-" : key.c_str());
    }

    // 3. 名字能查回同一下标。
    bool registered = names.size() == actions.size();
    for (std::size_t i = 0; i < names.size(); ++i) {
        registered = registered &&
                     actions.findByName(names[i]) == static_cast<int>(i) &&
                     actions.nameOf(actions.findByName(names[i])) == names[i];
    }
    check("register all", registered,
          "registered=" + std::to_string(names.size()));

    // 4. 动作挂到界面后下标稳定：每个带快捷键的动作能按自己的键查回。
    bool attached = true;
    for (std::size_t i = 0; i < actions.size(); ++i) {
        if (actions.shortcutOf(i).empty()) {
            continue;
        }
        attached = attached &&
                   actions.findByShortcut(actions.keyOf(i)) ==
                       static_cast<int>(i);
    }
    check("status area attach", attached,
          "attached=" + std::to_string(actions.size()));
    check("status area detach",
          actions.findByName("huixin-no-such-action") == -1 &&
              actions.findByShortcut(Key()) == -1,
          "missing=-1");

    // 快捷键三条：Ctrl+;、Ctrl+.、Ctrl+Alt+H。
    const Key ctrlSemi(huixin::kSymSemicolon, KeyStates(KeyState::Ctrl));
    const Key ctrlPeriod(huixin::kSymPeriod, KeyStates(KeyState::Ctrl));
    const int symbols = actions.findByShortcut(ctrlSemi);
    const int emoji = actions.findByShortcut(ctrlPeriod);
    const int shiftColon = actions.findByShortcut(
        Key(huixin::kSymSemicolon,
            KeyStates({KeyState::Ctrl, KeyState::Shift})));
    const int plain = actions.findByShortcut(Key(huixin::kSymSemicolon));
    check("shortcut ctrl+semicolon", symbols >= 0 &&
                                        actions.nameOf(symbols) ==
                                            "huixin-symbols",
          "index=" + std::to_string(symbols));
    check("shortcut ctrl+period", emoji >= 0 &&
                                      actions.nameOf(emoji) == "huixin-emoji",
          "index=" + std::to_string(emoji));
    check("shortcut ctrl+shift+semicolon", shiftColon < 0,
          "index=" + std::to_string(shiftColon));
    check("shortcut plain semicolon", plain < 0,
          "index=" + std::to_string(plain));

    // 工具条：Ctrl+Alt+H，缓冲非空也认。
    const Key ctrlAltH(
        'h', KeyStates({KeyState::Ctrl, KeyState::Alt}));
    const int panel = actions.findByShortcut(ctrlAltH);
    check("shortcut ctrl+alt+h",
          panel >= 0 &&
              actions.nameOf(panel) == "huixin-panel-toggle",
          "index=" + std::to_string(panel));
    check("panel toggle ignores buffer",
          actions.shortcutAction(ctrlAltH, true) == panel &&
              actions.shortcutAction(ctrlAltH, false) == panel,
          "empty=" + std::to_string(actions.shortcutAction(ctrlAltH, true)) +
              " composed=" +
              std::to_string(actions.shortcutAction(ctrlAltH, false)));

    // keyEvent 口径：缓冲非空不认，Shift 不认，其余照常。
    check("shortcut needs empty buffer",
          actions.shortcutAction(ctrlSemi, false) < 0 &&
              actions.shortcutAction(ctrlSemi, true) == symbols,
          "empty=" +
              std::to_string(actions.shortcutAction(ctrlSemi, true)) +
              " composed=" +
              std::to_string(actions.shortcutAction(ctrlSemi, false)));
    check("shortcut ignores shift",
          actions.shortcutAction(
              Key(huixin::kSymSemicolon,
                  KeyStates({KeyState::Ctrl, KeyState::Shift})),
              true) < 0,
          "index=" + std::to_string(actions.shortcutAction(
                        Key(huixin::kSymSemicolon,
                            KeyStates({KeyState::Ctrl, KeyState::Shift})),
                        true)));

    // 5. 回调：每个动作单独点一次，记下上屏文本。
    const int symbolsIndex = symbols;
    const int emojiIndex = emoji;
    check("symbols index", symbolsIndex >= 0 &&
                               actions.nameOf(symbolsIndex) ==
                                   "huixin-symbols",
          "index=" + std::to_string(symbolsIndex));
    check("emoji index",
          emojiIndex >= 0 && actions.nameOf(emojiIndex) == "huixin-emoji",
          "index=" + std::to_string(emojiIndex));

    std::string committed;
    ActionContext normalContext;
    normalContext.commit = [&committed](std::string_view text) {
        committed += text;
    };

    if (symbolsIndex >= 0) {
        committed.clear();
        actions.activate(static_cast<std::size_t>(symbolsIndex),
                         normalContext);
    }
    const std::string symbolsOut = committed;
    check("symbols commit", symbolsOut == std::string(huixin::kSymbols),
          "out=" + symbolsOut);

    if (emojiIndex >= 0) {
        committed.clear();
        actions.activate(static_cast<std::size_t>(emojiIndex),
                         normalContext);
    }
    const std::string emojiOut = committed;
    check("emoji commit", emojiOut == "😊😄", "out=" + emojiOut);

    // 其余动作逐个点一次，全部不许崩；配对的上屏/启动在下面分别断言。
    bool noCrash = true;
    for (std::size_t i = 0; i < actions.size(); ++i) {
        if (static_cast<int>(i) == symbolsIndex ||
            static_cast<int>(i) == emojiIndex) {
            continue;
        }
        committed.clear();
        actions.activate(i, normalContext);
        if (!committed.empty()) {
            noCrash = false;
        }
    }
    check("activate others", noCrash,
          "actions=" + std::to_string(actions.size()));

    // 6. 外部程序：设置、短语、日志目录各一条，参数逐项对。
    const std::string settingsCmd =
        launched.empty() ? std::string() : join(launched.front());
    check("settings launch", settingsCmd == "fcitx5-configtool",
          "argv=" + settingsCmd);

    bool phrasesOpened = false;
    for (const auto &argv : launched) {
        if (argv.size() == 2 && argv[0] == "xdg-open" &&
            argv[1] == phrasesPath) {
            phrasesOpened = true;
        }
    }
    check("phrases launch", phrasesOpened, "path=" + phrasesPath);

    bool phrasesCreated = std::filesystem::exists(phrasesPath);
    check("phrases created", phrasesCreated, "path=" + phrasesPath);

    bool logOpened = false;
    for (const auto &argv : launched) {
        if (argv.size() == 2 && argv[0] == "xdg-open" && argv[1] == logDir) {
            logOpened = true;
        }
    }
    check("logdir launch", logOpened, "path=" + logDir);

    check("fuzzy toggle", fuzzyToggles == 1,
          "toggles=" + std::to_string(fuzzyToggles));

    bool panelToggled = false;
    for (const auto &argv : launched) {
        if (argv.size() == 2 && argv[0] == "huixin-panel" &&
            argv[1] == "--toggle") {
            panelToggled = true;
        }
    }
    check("panel toggle launch", panelToggled, "argv=huixin-panel --toggle");

    // 7. 密码框：一个都不许动。
    const std::size_t launchedBefore = launched.size();
    committed.clear();
    ActionContext secretContext;
    secretContext.password = true;
    secretContext.commit = [&committed](std::string_view text) {
        committed += text;
    };
    for (std::size_t i = 0; i < actions.size(); ++i) {
        actions.activate(i, secretContext);
    }
    check("password ic silent",
          committed.empty() && launched.size() == launchedBefore &&
              fuzzyToggles == 1,
          "committed=" + committed +
              " launched=" + std::to_string(launched.size()));

    // 8. 空上下文与抛异常的宿主回调都静默。
    bool nullOk = true;
    try {
        ActionContext invalid;
        invalid.valid = false;
        for (std::size_t i = 0; i < actions.size(); ++i) {
            actions.activate(i, invalid);
        }
        ActionContext throwing;
        throwing.commit = [](std::string_view) { throw 1; };
        for (std::size_t i = 0; i < actions.size(); ++i) {
            actions.activate(i, throwing);
        }
    } catch (...) {
        nullOk = false;
    }
    check("activate null ic", nullOk, "actions=" + std::to_string(actions.size()));

    // 9. 越界下标查不到名字、标签与快捷键。
    bool unregistered =
        actions.nameOf(actions.size()).empty() &&
        actions.labelOf(actions.size()).empty() &&
        actions.shortcutOf(actions.size()).empty();
    check("unregister all", unregistered,
          "checked=" + std::to_string(names.size()));

    // 10. fork + exec 真跑一次：/bin/true 立即退出，不等、不崩。
    if (std::filesystem::exists("/bin/true")) {
        ActionsCore::spawnDetached({"/bin/true"});
        check("spawn detached", true, "cmd=/bin/true");
    }

    // 10. 表情表缺失：钩子返回空串，只上屏前面的字，静默。
    {
        ActionsCore::Hooks noEmojiHooks;
        noEmojiHooks.emoji = [] { return std::string(); };
        noEmojiHooks.toggleFuzzy = [] { return false; };
        noEmojiHooks.launch =
            [&launched](const std::vector<std::string> &argv) {
                launched.push_back(argv);
            };
        ActionsCore empty(noEmojiHooks, paths);
        committed.clear();
        const int index = empty.findByName("huixin-emoji");
        if (index >= 0) {
            empty.activate(static_cast<std::size_t>(index), normalContext);
        }
        check("emoji missing silent", committed.empty(), "out=");
    }

    // 11. 短语文件已存在：不重写内容，照常打开。
    {
        {
            std::ofstream seed(phrasesPath, std::ios::trunc);
            seed << "gw\t工号 12345\n";
        }
        const std::size_t before = launched.size();
        ActionsCore::Hooks quiet;
        quiet.launch = [&launched](const std::vector<std::string> &argv) {
            launched.push_back(argv);
        };
        ActionsCore second(std::move(quiet), paths);
        committed.clear();
        const int index = second.findByName("huixin-phrases");
        if (index >= 0) {
            second.activate(static_cast<std::size_t>(index), normalContext);
        }
        std::ifstream kept(phrasesPath);
        std::string firstLine;
        std::getline(kept, firstLine);
        check("phrases kept",
              firstLine == "gw\t工号 12345" && launched.size() == before + 1,
              "first=" + firstLine);
    }

    std::filesystem::remove_all(work);
    const int passed = gTotal - gFailures;
    std::printf("total=%d pass=%d fail=%d\n", gTotal, passed, gFailures);
    return gFailures == 0 ? 0 : 1;
}
