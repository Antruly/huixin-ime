// huixin-smartset-probe：备用候选集的离线断言。
// 直接驱动 SmartController，用虚拟时间推进空闲与超时，不建 InputContext、
// 不睡真实时间。主候选来自真实拼音会话，词形与词频来自内存词库与语言模型；
// 学过的目标用钩子模拟，全局学习用临时目录里的学习器验证。
// preedit 标记用 huixin::smartPreedit 断言，与引擎面板走同一个函数。
// 逐行打印 `smart: ... ok=0|1` / `mark: ... ok=0|1`，
// 末行 total=<n> pass=<n> fail=<n>。
// 退出码：0 全过，1 有失败，3 词库不可用。

#include "core/global_learner.h"
#include "core/pinyin_core.h"
#include "core/smartset.h"
#include "fcitx5/panel_notify.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

namespace {

int gTotal = 0;
int gFailures = 0;

bool report(const std::string &line, bool ok) {
    ++gTotal;
    if (!ok) {
        ++gFailures;
    }
    std::printf("%s ok=%d\n", line.c_str(), ok ? 1 : 0);
    return ok;
}

std::string flag(bool value) { return value ? "1" : "0"; }

bool smartContains(const huixin::SmartController &smart,
                   const std::string &text) {
    return std::any_of(smart.words().begin(), smart.words().end(),
                       [&text](const huixin::SmartWord &word) {
                           return word.text == text;
                       });
}

/// 真实会话 × 内存学习/词形来源。学习者钩子给一条「吉安」。
huixin::SmartSources realSources(huixin::PinyinCore &core,
                                 huixin::PinyinSession &session) {
    huixin::SmartSources sources;
    sources.learned = [](std::string_view pattern) {
        return pattern == "jian" ? std::vector<std::string>{"吉安"}
                                 : std::vector<std::string>();
    };
    sources.weight = [](std::string_view pattern, std::string_view target) {
        return pattern == "jian" && target == "吉安" ? 1.0 : 0.0;
    };
    sources.retop = [](std::string_view) { return std::string(); };
    sources.forms = [&core](std::string_view keys) {
        return huixin::dictionaryForms(*core.ime(), keys);
    };
    sources.frequency = [&core](std::string_view word) {
        return huixin::languageModelFrequency(*core.ime(), word);
    };
    const huixin::PinyinOfChar *chars = &core.charPinyin();
    sources.compatible = [chars](std::string_view word,
                                 std::string_view keys) {
        return huixin::textConsumesKeys(word, keys, *chars);
    };
    (void)session;
    return sources;
}

huixin::SmartInput inputFor(huixin::PinyinSession &session) {
    huixin::SmartInput input;
    input.keys = session.keys();
    for (const auto &candidate : session.candidates()) {
        input.main.push_back(candidate.text);
    }
    input.context = session.tracker().contextText();
    input.paged = false;
    return input;
}

/// 与引擎 updateUI 同一判定：备用模式且集非空才贴标记，否则原样。
std::string markedPreedit(const huixin::SmartController &smart,
                          std::string_view base) {
    if (smart.active() && !smart.words().empty()) {
        return huixin::smartPreedit(base);
    }
    return std::string(base);
}

/// 标记必须只占一个字符：数首字节，不是 UTF-8 续字节就算一个。
bool singleChar(std::string_view mark) {
    std::size_t chars = 0;
    for (const char c : mark) {
        if ((static_cast<unsigned char>(c) & 0xC0) != 0x80) {
            ++chars;
        }
    }
    return chars == 1;
}

/// 在临时目录里监听面板 socket，接收一条消息；不碰真桌面。
int listenPanelSocket(const std::string &path) {
    std::error_code ec;
    std::filesystem::create_directories(
        std::filesystem::path(path).parent_path(), ec);
    if (ec) {
        return -1;
    }
    const int fd = ::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (fd < 0) {
        return -1;
    }
    sockaddr_un addr{};
    addr.sun_family = AF_UNIX;
    if (path.size() >= sizeof(addr.sun_path)) {
        ::close(fd);
        return -1;
    }
    std::memcpy(addr.sun_path, path.c_str(), path.size() + 1);
    ::unlink(path.c_str());
    if (::bind(fd, reinterpret_cast<sockaddr *>(&addr), sizeof(addr)) != 0 ||
        ::listen(fd, 4) != 0) {
        ::close(fd);
        return -1;
    }
    return fd;
}

std::string readPanelLine(int listenerFd) {
    const int client = ::accept(listenerFd, nullptr, nullptr);
    if (client < 0) {
        return {};
    }
    std::string line;
    char buffer[256];
    for (;;) {
        const ssize_t n = ::read(client, buffer, sizeof(buffer));
        if (n <= 0) {
            break;
        }
        line.append(buffer, static_cast<std::size_t>(n));
        if (line.find('\n') != std::string::npos) {
            break;
        }
    }
    ::close(client);
    return line;
}

std::size_t countTextItems(const std::string &message) {
    static const std::string needle = "\"text\":";
    std::size_t count = 0;
    std::size_t pos = 0;
    while ((pos = message.find(needle, pos)) != std::string::npos) {
        ++count;
        pos += needle.size();
    }
    return count;
}

} // namespace

int main() {
    huixin::PinyinCore core;
    if (!core.available()) {
        std::fprintf(stderr, "词库或语言模型不可用\n");
        return 3;
    }
    huixin::PinyinSession session(core.ime(), &core.corrector());
    session.setLearningEnabled(true);
    const bool typed = session.type("jian");
    const std::string keys =
        typed ? session.keys() : std::string("jian");

    // 虚拟时间：起点固定，各断言自己推进。
    using Clock = std::chrono::steady_clock;
    const Clock::time_point t0 = Clock::time_point{};

    huixin::SmartController smart;
    smart.setLearningEnabled(true);
    smart.setSources(realSources(core, session));
    smart.noteAction(t0);

    const huixin::SmartInput input = inputFor(session);
    const std::string basePreedit = session.preedit();

    // 标记只在备用模式且集非空时贴上去；未激活时原样。
    const auto markPreedit = [&smart, &basePreedit]() {
        return markedPreedit(smart, basePreedit);
    };

    // 1. 空闲 3.5 s 且备用集非空：进备用模式。
    const bool upIdle = smart.handleUp(input, t0 + std::chrono::milliseconds(3500));
    report("smart: keys=" + keys + " idle=3500 set=" + flag(smart.active()) +
               " size=" + std::to_string(smart.words().size()),
           upIdle && smart.active() && !smart.words().empty());

    // 1b. 激活时 preedit 贴符标，直接跟着原串，不加空格。
    const std::string activePreedit = markPreedit();
    report("mark: idle=3500 preedit=" + activePreedit,
           activePreedit == basePreedit + std::string(huixin::kSmartPreeditMark) &&
               singleChar(huixin::kSmartPreeditMark) &&
               activePreedit.find(' ') == std::string::npos);

    // 2. 备用集里有学过但主候选没有的「吉安」。
    report("smart: keys=" + keys +
               " set=" + flag(smart.active()) +
               " contains=吉安",
           smart.active() && smartContains(smart, "吉安"));

    // 3. 已在备用时再按 ↑ 无操作；按 ↓ 回主候选（back 是退回后的模式位）。
    const bool upAgain = smart.handleUp(input, t0 + std::chrono::milliseconds(3600));
    const bool stillSmart = smart.active();
    const bool downOk = smart.handleDown();
    const bool backMain = !smart.active();
    report("smart: keys=" + keys + " up=" + flag(upAgain && stillSmart) +
               " back=" + flag(!backMain),
           upAgain && stillSmart && downOk && backMain);

    // 4. 重新空闲 3.5 s 进入后，再空闲 10.5 s：自动退回。
    smart.noteAction(t0 + std::chrono::milliseconds(4000));
    smart.handleUp(input, t0 + std::chrono::milliseconds(7500));
    const bool entered = smart.active();
    smart.tick(t0 + std::chrono::milliseconds(18000));
    report("smart: keys=" + keys + " timeout=10500 set=" +
               flag(smart.active()),
           entered && !smart.active());

    // 4b. 退出后标记必须清干净：preedit 与原串逐字节相同；
    // `↓` 退回也要一样干净。
    const std::string exitPreedit = markPreedit();
    smart.noteAction(t0 + std::chrono::milliseconds(19000));
    smart.handleUp(input, t0 + std::chrono::milliseconds(22500));
    const bool reentered = smart.active();
    smart.handleDown();
    const std::string downPreedit = markPreedit();
    report("mark: exit timeout=10500 preedit=" + exitPreedit,
           exitPreedit == basePreedit && !smart.active());
    report("mark: exit down preedit=" + downPreedit,
           reentered && downPreedit == basePreedit);

    // 4c. 未激活（主候选路径）：不出现任何标记。
    report("mark: none normal preedit=" + basePreedit,
           basePreedit == keys &&
               basePreedit.find(huixin::kSmartPreeditMark) ==
                   std::string::npos && !smart.active());

    // 5. 备用集为空：不硬凑，不进备用模式。
    huixin::SmartController empty;
    empty.noteAction(t0);
    (void)empty.handleUp(input, t0 + std::chrono::milliseconds(3500));
    const std::size_t emptySize = empty.words().size();
    report("smart: keys=" + keys + " set_empty=" + flag(emptySize == 0) +
               " mode=" + flag(empty.active()),
           emptySize == 0 && !empty.active());

    // 6. 选中备用集第 1 条后，经学习器入表；同串再查得到。
    const std::filesystem::path work =
        std::filesystem::temp_directory_path() / "huixin-smartset-probe";
    std::filesystem::remove_all(work);
    std::string picked;
    {
        huixin::SmartController picker;
        picker.setLearningEnabled(true);
        picker.setSources(realSources(core, session));
        picker.noteAction(t0);
        picker.handleUp(input, t0 + std::chrono::milliseconds(3500));
        if (!picker.words().empty()) {
            picked = picker.words().front().text;
        }
        picker.leave();
    }
    bool learned = false;
    if (!picked.empty()) {
        huixin::LearnConfig config;
        config.enabled = true;
        config.dir = work.string();
        huixin::GlobalLearner learner(config);
        huixin::WeakSelection selection;
        selection.pattern = keys;
        selection.target = picked;
        selection.session = 1;
        learner.noteSelection(selection);
        learner.flush();
        learned = learner.find(keys, picked).has_value();
    }
    report("smart: pick=" + flag(!picked.empty()) + " learned=" +
               flag(learned),
           !picked.empty() && learned);

    // 7. 条数自适应：不补齐到页大小，只放真实来源的词。
    // 每条备用词都必须主候选里没有，才算没硬凑。
    const std::size_t sizeMain = input.main.size();
    const auto built = smart.buildSet(input);
    const std::size_t sizeSmart = built.size();
    bool allNew = true;
    for (const auto &word : built) {
        if (std::find(input.main.begin(), input.main.end(), word.text) !=
            input.main.end()) {
            allNew = false;
            break;
        }
    }
    const std::size_t pageSize = static_cast<std::size_t>(session.pageSize());
    const bool forced = sizeSmart > huixin::kSmartMaxWords ||
                        (sizeSmart == pageSize && !allNew);
    report("smart: adaptive size_main=" + std::to_string(sizeMain) +
               " size_smart=" + std::to_string(sizeSmart) +
               " forced=" + flag(forced),
           sizeMain > 0 && sizeSmart > 0 && allNew && !forced);

    // 8. 触发时长可配：1000 ms 时空闲 1.2 s 就切进，3000 ms 时同一点不切。
    {
        huixin::SmartController shortIdle;
        shortIdle.setLearningEnabled(true);
        shortIdle.setSources(realSources(core, session));
        shortIdle.setIdleTrigger(std::chrono::milliseconds(1000));
        shortIdle.noteAction(t0);
        (void)shortIdle.handleUp(input, t0 + std::chrono::milliseconds(1200));
        report("smart: idle_trigger=1000 idle=1200 set=" +
                   flag(shortIdle.active()),
               shortIdle.active());

        huixin::SmartController longIdle;
        longIdle.setLearningEnabled(true);
        longIdle.setSources(realSources(core, session));
        longIdle.setIdleTrigger(std::chrono::milliseconds(3000));
        longIdle.noteAction(t0);
        (void)longIdle.handleUp(input, t0 + std::chrono::milliseconds(1200));
        report("smart: idle_trigger=3000 idle=1200 set=" +
                   flag(longIdle.active()),
               !longIdle.active());
    }

    // 9. 备用集激活时发出的 socket 消息含 alt，项数与备用集一致。
    {
        huixin::SmartController altSmart;
        altSmart.setLearningEnabled(true);
        altSmart.setSources(realSources(core, session));
        altSmart.noteAction(t0);
        altSmart.handleUp(input, t0 + std::chrono::milliseconds(3500));
        const std::string altPreedit = markedPreedit(altSmart, basePreedit);
        const std::string message = huixin::smartAltMessage(
            keys, altPreedit, altSmart.words(), 120, 240, 2, 20, true);
        const std::filesystem::path cache = work / "cache";
        const std::filesystem::path socketPath =
            cache / "huixin" / "panel.sock";
        ::setenv("XDG_CACHE_HOME", cache.c_str(), 1);
        const int listener = listenPanelSocket(socketPath.string());
        std::string received;
        if (listener >= 0) {
            huixin::notifyPanel(message);
            received = readPanelLine(listener);
            ::close(listener);
            ::unlink(socketPath.c_str());
        }
        const std::size_t altItems = countTextItems(received);
        const bool altOk =
            listener >= 0 && received.rfind("alt ", 0) == 0 &&
            received.find("alt") != std::string::npos &&
            altItems == altSmart.words().size() && altItems > 0 &&
            received.find("\"visible\":true") != std::string::npos &&
            received.find("\"x\":120") != std::string::npos &&
            received.find("\"y\":240") != std::string::npos;
        std::printf("alt: msg=%s\n", received.c_str());
        report("alt: socket=1 items=" + std::to_string(altItems) +
                   " set=" + std::to_string(altSmart.words().size()) +
                   " has_alt=1",
               altOk);
        const std::string hidden = huixin::smartAltMessage(
            keys, "", {}, 0, 0, 0, 0, false);
        report("alt: hidden visible=0 items=0",
               hidden.rfind("alt ", 0) == 0 &&
                   hidden.find("\"visible\":false") != std::string::npos &&
                   hidden.find("\"items\":[]") != std::string::npos);
        const auto pick = huixin::parseAltPickCommand("alt_pick 2");
        report("alt: pick parse k=" +
                   (pick ? std::to_string(*pick) : std::string("<none>")),
               pick.has_value() && *pick == 2 &&
                   !huixin::parseAltPickCommand("alt_pick 0").has_value() &&
                   !huixin::parseAltPickCommand("alt_pick x").has_value() &&
                   !huixin::parseAltPickCommand("bad").has_value());

        const auto commit = huixin::parsePanelCommitCommand(
            "commit {\"text\":\"(´・ω・`)\"}");
        const auto escaped = huixin::parsePanelCommitCommand(
            "commit {\"text\":\"a\\\"b\\\\c\\n\\u4f60\"}");
        const bool commitOk =
            commit.has_value() && *commit == "(´・ω・`)" &&
            escaped.has_value() && *escaped == "a\"b\\c\n你" &&
            !huixin::parsePanelCommitCommand("commit bad").has_value() &&
            !huixin::parsePanelCommitCommand("commit {\"text\":1}")
                 .has_value() &&
            !huixin::parsePanelCommitCommand("alt_pick 1").has_value();
        report("panel: commit parse text=" +
                   (commit ? *commit : std::string("<none>")) +
                   " escaped_len=" +
                   (escaped ? std::to_string(escaped->size())
                            : std::string("<none>")),
               commitOk);

        const auto keySym =
            huixin::parsePanelKeyCommand("key {\"sym\":\"BackSpace\"}");
        const auto keySpace =
            huixin::parsePanelKeyCommand("key {\"sym\":\"space\"}");
        const bool keyOk =
            keySym.has_value() && *keySym == "BackSpace" &&
            keySpace.has_value() && *keySpace == "space" &&
            !huixin::parsePanelKeyCommand("key {\"sym\":\"\"}").has_value() &&
            !huixin::parsePanelKeyCommand("key notjson").has_value() &&
            !huixin::parsePanelKeyCommand("commit {\"sym\":\"BackSpace\"}")
                 .has_value();
        report("panel: key parse sym=" +
                   (keySym ? *keySym : std::string("<none>")),
               keyOk);
    }

    std::filesystem::remove_all(work);
    const int passed = gTotal - gFailures;
    std::printf("total=%d pass=%d fail=%d\n", gTotal, passed, gFailures);
    return gFailures == 0 ? 0 : 1;
}
