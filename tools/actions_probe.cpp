// huixin-actions-probe：状态栏动作的离线断言。
// 不连输入法、不启动任何外部程序：launch 钩子换成记录 argv 的假实现，
// 只验证动作名、快捷键、回调与失败路径。
// 退出码：0 全过，1 有失败。

#include "../src/actions.h"

#include <fcitx-utils/key.h>
#include <fcitx-utils/keysym.h>
#include <fcitx/addonmanager.h>
#include <fcitx/inputcontext.h>
#include <fcitx/inputcontextmanager.h>
#include <fcitx/statusarea.h>
#include <fcitx/userinterfacemanager.h>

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

/// 探针自己的输入框，只记上屏。
class FakeInputContext final : public fcitx::InputContext {
public:
    explicit FakeInputContext(fcitx::InputContextManager &manager)
        : fcitx::InputContext(manager, "huixin-actions-probe") {
        created();
    }
    ~FakeInputContext() override { destroy(); }

    const char *frontend() const override { return "probe"; }
    void commitStringImpl(const std::string &text) override { committed += text; }
    void deleteSurroundingTextImpl(int, unsigned int) override {}
    void forwardKeyImpl(const fcitx::ForwardKeyEvent &) override {}
    void updatePreeditImpl() override {}

    std::string take() {
        std::string out = std::move(committed);
        committed.clear();
        return out;
    }

private:
    std::string committed;
};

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
    huixin::Actions::Hooks hooks;
    hooks.emoji = [] { return std::string("😊😄"); };
    hooks.toggleFuzzy = [&fuzzyToggles] {
        ++fuzzyToggles;
        return true;
    };
    hooks.launch = [&launched](const std::vector<std::string> &argv) {
        launched.push_back(argv);
    };
    huixin::Actions::Paths paths;
    paths.phrases = phrasesPath;
    paths.logDir = logDir;

    huixin::Actions actions(std::move(hooks), paths);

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
        const auto *action = actions.at(i);
        const std::string label =
            action ? action->shortText(nullptr) : std::string();
        const std::string key = actions.shortcutOf(i);
        std::printf("action: name=%s label=%s key=%s\n",
                    actions.nameOf(i).c_str(), label.c_str(),
                    key.empty() ? "-" : key.c_str());
    }

    // 3. 注册到真实的 userInterfaceManager，名字要查得回来。
    fcitx::AddonManager addonManager;
    fcitx::UserInterfaceManager uiManager(&addonManager);
    actions.registerAll(uiManager);
    bool registered = true;
    for (const auto &name : names) {
        registered = registered && uiManager.lookupAction(name) != nullptr;
    }
    check("register all", registered,
          "registered=" + std::to_string(names.size()));

    // 4. 状态栏：挂到真实 InputContext 的 StatusArea，重复挂不加倍。
    fcitx::InputContextManager statusManager;
    FakeInputContext bar(statusManager);
    actions.attachTo(&bar);
    actions.attachTo(&bar);
    const auto attached =
        bar.statusArea().actions(fcitx::StatusGroup::InputMethod);
    bool allAttached = attached.size() == actions.size();
    for (std::size_t i = 0; i < actions.size() && allAttached; ++i) {
        bool found = false;
        for (const auto *have : attached) {
            found = found || have == actions.at(i);
        }
        allAttached = allAttached && found;
    }
    check("status area attach", allAttached,
          "attached=" + std::to_string(attached.size()));
    actions.detachFrom(&bar);
    check("status area detach",
          bar.statusArea().actions(fcitx::StatusGroup::InputMethod).empty(),
          "after=" + std::to_string(bar.statusArea()
                                         .actions(fcitx::StatusGroup::InputMethod)
                                         .size()));

    // 快捷键三条：Ctrl+;、Ctrl+.、Ctrl+Alt+H。
    const int symbols = actions.findByShortcut(
        fcitx::Key(FcitxKey_semicolon, fcitx::KeyStates(fcitx::KeyState::Ctrl)));
    const int emoji = actions.findByShortcut(
        fcitx::Key(FcitxKey_period, fcitx::KeyStates(fcitx::KeyState::Ctrl)));
    const int shiftColon = actions.findByShortcut(
        fcitx::Key(FcitxKey_semicolon,
                   fcitx::KeyStates(fcitx::KeyState::Ctrl) |
                       fcitx::KeyStates(fcitx::KeyState::Shift)));
    const int plain = actions.findByShortcut(fcitx::Key(FcitxKey_semicolon));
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
    const fcitx::Key ctrlAltH(
        FcitxKey_h, fcitx::KeyStates({fcitx::KeyState::Ctrl,
                                      fcitx::KeyState::Alt}));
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
    const fcitx::Key ctrlSemi(
        FcitxKey_semicolon, fcitx::KeyStates(fcitx::KeyState::Ctrl));
    check("shortcut needs empty buffer",
          actions.shortcutAction(ctrlSemi, false) < 0 &&
              actions.shortcutAction(ctrlSemi, true) == symbols,
          "empty=" +
              std::to_string(actions.shortcutAction(ctrlSemi, true)) +
              " composed=" +
              std::to_string(actions.shortcutAction(ctrlSemi, false)));
    check("shortcut ignores shift",
          actions.shortcutAction(
              fcitx::Key(FcitxKey_semicolon,
                         fcitx::KeyStates(fcitx::KeyState::Ctrl) |
                             fcitx::KeyStates(fcitx::KeyState::Shift)),
              true) < 0,
          "index=" + std::to_string(actions.shortcutAction(
                        fcitx::Key(
                            FcitxKey_semicolon,
                            fcitx::KeyStates(fcitx::KeyState::Ctrl) |
                                fcitx::KeyStates(fcitx::KeyState::Shift)),
                        true)));

    // 5. 回调：无 GUI、真 InputContext，每个动作单独点一次。
    fcitx::InputContextManager icManager;
    FakeInputContext ic(icManager);

    const int symbolsIndex = symbols;
    const int emojiIndex = emoji;
    check("symbols index", symbolsIndex >= 0 &&
                               actions.nameOf(symbolsIndex) ==
                                   "huixin-symbols",
          "index=" + std::to_string(symbolsIndex));
    check("emoji index",
          emojiIndex >= 0 && actions.nameOf(emojiIndex) == "huixin-emoji",
          "index=" + std::to_string(emojiIndex));

    if (symbolsIndex >= 0) {
        actions.at(symbolsIndex)->activate(&ic);
    }
    const std::string symbolsOut = ic.take();
    check("symbols commit", symbolsOut == std::string(huixin::kSymbols),
          "out=" + symbolsOut);

    if (emojiIndex >= 0) {
        actions.at(emojiIndex)->activate(&ic);
    }
    const std::string emojiOut = ic.take();
    check("emoji commit", emojiOut == "😊😄", "out=" + emojiOut);

    // 其余动作逐个点一次，全部不许崩；配对的上屏/启动在下面分别断言。
    bool noCrash = true;
    for (std::size_t i = 0; i < actions.size(); ++i) {
        if (static_cast<int>(i) == symbolsIndex ||
            static_cast<int>(i) == emojiIndex) {
            continue;
        }
        if (actions.at(i)) {
            actions.at(i)->activate(&ic);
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
    FakeInputContext secret(icManager);
    secret.setCapabilityFlags(fcitx::CapabilityFlag::Password);
    const std::size_t launchedBefore = launched.size();
    for (std::size_t i = 0; i < actions.size(); ++i) {
        if (actions.at(i)) {
            actions.at(i)->activate(&secret);
        }
    }
    const std::string secretOut = secret.take();
    check("password ic silent",
          secretOut.empty() && launched.size() == launchedBefore &&
              fuzzyToggles == 1,
          "committed=" + secretOut +
              " launched=" + std::to_string(launched.size()));

    // 8. 空上下文：直接调用不崩。
    bool nullOk = true;
    try {
        for (std::size_t i = 0; i < actions.size(); ++i) {
            if (actions.at(i)) {
                actions.at(i)->activate(nullptr);
            }
        }
    } catch (...) {
        nullOk = false;
    }
    check("activate null ic", nullOk, "actions=" + std::to_string(actions.size()));

    // 9. 注销后名字查不回来。
    actions.unregisterAll(uiManager);
    bool unregistered = true;
    for (const auto &name : names) {
        unregistered = unregistered && uiManager.lookupAction(name) == nullptr;
    }
    check("unregister all", unregistered,
          "checked=" + std::to_string(names.size()));

    // 10. fork + exec 真跑一次：/bin/true 立即退出，不等、不崩。
    if (std::filesystem::exists("/bin/true")) {
        huixin::Actions::spawnDetached({"/bin/true"});
        check("spawn detached", true, "cmd=/bin/true");
    }

    // 10. 表情表缺失：钩子返回空串，只上屏前面的字，静默。
    {
        huixin::Actions::Hooks noEmojiHooks;
        noEmojiHooks.emoji = [] { return std::string(); };
        noEmojiHooks.toggleFuzzy = [] { return false; };
        noEmojiHooks.launch = [&launched](
                                  const std::vector<std::string> &argv) {
            launched.push_back(argv);
        };
        huixin::Actions empty(noEmojiHooks, paths);
        FakeInputContext ic2(icManager);
        for (std::size_t i = 0; i < empty.size(); ++i) {
            if (empty.nameOf(i) == "huixin-emoji") {
                empty.at(i)->activate(&ic2);
            }
        }
        check("emoji missing silent", ic2.take().empty(), "out=");
    }

    // 11. 短语文件已存在：不重写内容，照常打开。
    {
        {
            std::ofstream seed(phrasesPath, std::ios::trunc);
            seed << "gw\t工号 12345\n";
        }
        const std::size_t before = launched.size();
        huixin::Actions::Hooks quiet;
        quiet.launch = [&launched](const std::vector<std::string> &argv) {
            launched.push_back(argv);
        };
        huixin::Actions second(std::move(quiet), paths);
        FakeInputContext ic3(icManager);
        for (std::size_t i = 0; i < second.size(); ++i) {
            if (second.nameOf(i) == "huixin-phrases") {
                second.at(i)->activate(&ic3);
            }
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
