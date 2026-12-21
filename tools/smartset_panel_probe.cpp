// huixin-smartset-panel-probe：备用集浮层的插件侧端到端断言。
// 起真实 Engine 与假 inputContext，不碰桌面：
//   1. 备用集激活时插件发出的 socket 消息含 alt，项数与备用集一致；
//   2. 离开备用集后发出 visible:false；
//   3. 往插件回传 socket 发 alt_pick 2，假 inputContext 收到并上屏，
//      与备用集第 2 条一致；
//   4. 发 commit 消息：假 inputContext 收到 commitString，上下文尾巴更新；
//      密码框不接；JSON 转义还原；
//   5. 发 key 消息：BackSpace / Return / space / 字母走 keyEvent 路径，
//      字母能组句；未知按键名静默忽略；
//   6. 发 toggle_fullwidth / fullwidth_query：插件推 fullwidth_state，
//      全角时 abc/123 直接上屏 ａｂｃ１２３。
// 逐行打印 `alt_overlay: ... ok=0|1`，末行 total=<n> pass=<n> fail=<n>。
// 退出码：0 全过，1 有失败，3 词库不可用。

#include "fcitx5/huixin.h"

#include <fcitx-config/rawconfig.h>
#include <fcitx-utils/event.h>
#include <fcitx-utils/key.h>
#include <fcitx-utils/keysym.h>
#include <fcitx-utils/rect.h>
#include <fcitx/candidatelist.h>
#include <fcitx/inputcontext.h>
#include <fcitx/inputcontextmanager.h>
#include <fcitx/inputmethodentry.h>
#include <fcitx/inputpanel.h>
#include <fcitx/instance.h>

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <string>
#include <vector>

#include <sys/socket.h>
#include <sys/time.h>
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
    std::printf("%s\n", line.c_str());
    return ok;
}

/// 假面板：监听 panel.sock，接住插件发出的每一行消息。
class MockPanel {
public:
    bool start(const std::string &path) {
        const int fd =
            ::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0);
        if (fd < 0) {
            return false;
        }
        sockaddr_un addr{};
        addr.sun_family = AF_UNIX;
        if (path.size() >= sizeof(addr.sun_path)) {
            ::close(fd);
            return false;
        }
        std::memcpy(addr.sun_path, path.c_str(), path.size() + 1);
        ::unlink(path.c_str());
        if (::bind(fd, reinterpret_cast<sockaddr *>(&addr), sizeof(addr)) != 0 ||
            ::listen(fd, 8) != 0) {
            ::close(fd);
            return false;
        }
        fd_ = fd;
        return true;
    }

    ~MockPanel() {
        if (fd_ >= 0) {
            ::close(fd_);
        }
    }

    void drain() {
        for (;;) {
            const int client = ::accept(fd_, nullptr, nullptr);
            if (client < 0) {
                break;
            }
            timeval timeout{};
            timeout.tv_sec = 0;
            timeout.tv_usec = 100 * 1000;
            ::setsockopt(client, SOL_SOCKET, SO_RCVTIMEO, &timeout,
                         sizeof(timeout));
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
            while (!line.empty() &&
                   (line.back() == '\n' || line.back() == '\r')) {
                line.pop_back();
            }
            if (!line.empty()) {
                lines.push_back(line);
            }
        }
    }

    std::string takeLast() {
        if (lines.empty()) {
            return {};
        }
        std::string line = std::move(lines.back());
        lines.pop_back();
        return line;
    }

    std::vector<std::string> lines;

private:
    int fd_ = -1;
};

bool sendSocketLine(const std::string &path, const std::string &line) {
    const int fd = ::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (fd < 0) {
        return false;
    }
    sockaddr_un addr{};
    addr.sun_family = AF_UNIX;
    if (path.size() >= sizeof(addr.sun_path)) {
        ::close(fd);
        return false;
    }
    std::memcpy(addr.sun_path, path.c_str(), path.size() + 1);
    if (::connect(fd, reinterpret_cast<sockaddr *>(&addr), sizeof(addr)) !=
        0) {
        ::close(fd);
        return false;
    }
    std::string data = line;
    data.push_back('\n');
    const ssize_t written =
        ::write(fd, data.data(), data.size());
    ::close(fd);
    return written == static_cast<ssize_t>(data.size());
}

/// 假输入框：只记上屏文本，并带一个固定光标矩形。
class FakeInputContext final : public fcitx::InputContext {
public:
    explicit FakeInputContext(fcitx::InputContextManager &manager)
        : fcitx::InputContext(manager, "huixin-smartset-panel-probe") {
        created();
    }
    ~FakeInputContext() override { destroy(); }

    const char *frontend() const override { return "probe"; }
    void commitStringImpl(const std::string &text) override {
        committed_ += text;
    }
    void deleteSurroundingTextImpl(int, unsigned int) override {}
    void forwardKeyImpl(const fcitx::ForwardKeyEvent &event) override {
        forwarded_ = event.key().toString();
    }
    void updatePreeditImpl() override {}

    std::string takeCommitted() {
        std::string out = std::move(committed_);
        committed_.clear();
        return out;
    }
    std::string takeForwarded() {
        std::string out = std::move(forwarded_);
        forwarded_.clear();
        return out;
    }

private:
    std::string committed_;
    std::string forwarded_;
};

void press(huixin::Engine &engine, const fcitx::InputMethodEntry &entry,
           FakeInputContext &context, FcitxKeySym sym) {
    fcitx::KeyEvent event(&context, fcitx::Key(sym));
    engine.keyEvent(entry, event);
}

void typeWord(huixin::Engine &engine,
              const fcitx::InputMethodEntry &entry,
              FakeInputContext &context, const std::string &letters) {
    for (const char letter : letters) {
        press(engine, entry, context, static_cast<FcitxKeySym>(letter));
    }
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
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    const std::filesystem::path work =
        std::filesystem::temp_directory_path() /
        "huixin-smartset-panel-probe";
    std::filesystem::remove_all(work);
    const std::filesystem::path configHome = work / "config";
    const std::filesystem::path dataHome = work / "data";
    const std::filesystem::path cacheHome = work / "cache";
    std::filesystem::create_directories(configHome);
    std::filesystem::create_directories(dataHome);
    std::filesystem::create_directories(cacheHome / "huixin");
    ::setenv("XDG_CONFIG_HOME", configHome.c_str(), 1);
    ::setenv("XDG_DATA_HOME", dataHome.c_str(), 1);
    ::setenv("XDG_CACHE_HOME", cacheHome.c_str(), 1);
    ::unsetenv("HUIXIN_LEARN");
    ::unsetenv("HUIXIN_DUAL");
    ::unsetenv("HUIXIN_LOG");

    char arg0[] = "huixin-smartset-panel-probe";
    char *argv[] = {arg0, nullptr};
    fcitx::Instance instance(1, argv);
    huixin::Engine engine(&instance);
    const fcitx::InputMethodEntry entry("huixin", "会心", "zh_CN", "huixin");

    MockPanel panelSocket;
    const std::string panelPath =
        (cacheHome / "huixin" / "panel.sock").string();
    const std::string pickPath =
        (cacheHome / "huixin" / "panel-pick.sock").string();
    if (!panelSocket.start(panelPath)) {
        report("alt_overlay: mock panel socket start=0", false);
        return 1;
    }

    FakeInputContext inputContext(instance.inputContextManager());
    inputContext.setCursorRect(fcitx::Rect(100, 200, 102, 220));
    auto *state = static_cast<huixin::State *>(
        inputContext.property("huixinState"));
    if (!state) {
        report("alt_overlay: state missing", false);
        return 1;
    }

    typeWord(engine, entry, inputContext, "jian");
    // 虚拟空闲：把上次动作时间推回 5 秒前，↑ 就能切进备用集。
    state->smart.noteAction(std::chrono::steady_clock::now() -
                            std::chrono::seconds(5));
    press(engine, entry, inputContext, FcitxKey_Up);
    engine.flushPanelNotify();
    panelSocket.drain();
    const std::string visibleMessage = panelSocket.takeLast();
    const std::size_t expectedItems = state->smart.words().size();
    const bool visibleOk =
        state->smart.active() && expectedItems > 0 &&
        visibleMessage.rfind("alt ", 0) == 0 &&
        visibleMessage.find("\"visible\":true") != std::string::npos &&
        countTextItems(visibleMessage) == expectedItems &&
        visibleMessage.find("\"x\":100") != std::string::npos &&
        visibleMessage.find("\"y\":200") != std::string::npos &&
        visibleMessage.find("\"w\":2") != std::string::npos &&
        visibleMessage.find("\"h\":20") != std::string::npos;
    std::printf("alt_overlay: visible_msg=%s\n", visibleMessage.c_str());
    report("alt_overlay: visible=1 items=" +
               std::to_string(countTextItems(visibleMessage)) +
               " set=" + std::to_string(expectedItems) + " ok=" +
               (visibleOk ? "1" : "0"),
           visibleOk);

    // 离开备用集（↓）：插件发 visible:false。
    press(engine, entry, inputContext, FcitxKey_Down);
    engine.flushPanelNotify();
    panelSocket.drain();
    const std::string hiddenMessage = panelSocket.takeLast();
    const bool hiddenOk =
        hiddenMessage.rfind("alt ", 0) == 0 &&
        hiddenMessage.find("\"visible\":false") != std::string::npos &&
        hiddenMessage.find("\"items\":[]") != std::string::npos;
    std::printf("alt_overlay: hidden_msg=%s\n", hiddenMessage.c_str());
    report(std::string("alt_overlay: visible=0 items=0 ok=") +
               (hiddenOk ? "1" : "0"),
           hiddenOk);

    // 再进备用集，然后往回传 socket 发 alt_pick 2。
    state->smart.noteAction(std::chrono::steady_clock::now() -
                            std::chrono::seconds(5));
    press(engine, entry, inputContext, FcitxKey_Up);
    engine.flushPanelNotify();
    panelSocket.drain();
    panelSocket.takeLast();
    const std::string expectedPick =
        state->smart.words().size() >= 2 ? state->smart.words()[1].text
                                         : std::string();
    const bool pickSent = sendSocketLine(pickPath, "alt_pick 2");
    // 走事件循环 IO 回调的同一入口收包并上屏。
    engine.pollPanelPick();
    engine.flushPanelNotify();
    panelSocket.drain();
    const std::string committed = inputContext.takeCommitted();
    const bool pickOk = pickSent && !expectedPick.empty() &&
                        committed == expectedPick &&
                        !state->smart.active() &&
                        state->smart.words().empty();
    std::printf("alt_overlay: pick k=2 text=%s committed=%s set=%d ok=%d\n",
                expectedPick.c_str(), committed.c_str(),
                state->smart.active() ? 1 : 0, pickOk ? 1 : 0);
    report("alt_overlay: alt_pick=2 committed=" + committed +
               " expect=" + expectedPick + " ok=" + (pickOk ? "1" : "0"),
           pickOk);

    // ---- 面板 commit / key 消息 ----
    auto resetSession = [&] {
        state->resetLogState();
        state->session()->clear();
        state->session()->resetSession();
        state->smart.reset();
        inputContext.takeCommitted();
        inputContext.takeForwarded();
    };

    resetSession();
    const bool commitSent =
        sendSocketLine(pickPath, "commit {\"text\":\"😊\"}");
    engine.pollPanelPick();
    const std::string committedText = inputContext.takeCommitted();
    const bool commitOk = commitSent && committedText == "😊" &&
                          state->contextTail == "😊";
    report("panel_msg: commit text=" + committedText +
               " tail=" + state->contextTail + " ok=" +
               (commitOk ? "1" : "0"),
           commitOk);

    resetSession();
    const std::string expectedEscaped = "a\"b\\c\n";
    const bool escapedSent =
        sendSocketLine(pickPath, "commit {\"text\":\"a\\\"b\\\\c\\n\"}");
    engine.pollPanelPick();
    const std::string escapedGot = inputContext.takeCommitted();
    const bool escapedOk = escapedSent && escapedGot == expectedEscaped;
    report("panel_msg: commit escape got_len=" +
               std::to_string(escapedGot.size()) + " expect_len=" +
               std::to_string(expectedEscaped.size()) + " ok=" +
               (escapedOk ? "1" : "0"),
           escapedOk);

    // 密码框不接面板上屏。
    resetSession();
    inputContext.setCapabilityFlags(fcitx::CapabilityFlag::Password);
    sendSocketLine(pickPath, "commit {\"text\":\"secret\"}");
    engine.pollPanelPick();
    const bool passwordOk = inputContext.takeCommitted().empty() &&
                            state->contextTail.empty();
    inputContext.setCapabilityFlags(fcitx::CapabilityFlags{});
    report(std::string("panel_msg: commit password_skipped=") +
               (passwordOk ? "1" : "0") + " ok=" +
               (passwordOk ? "1" : "0"),
           passwordOk);

    resetSession();
    const bool spaceSent =
        sendSocketLine(pickPath, "key {\"sym\":\"space\"}");
    engine.pollPanelPick();
    const bool spaceOk = spaceSent && state->contextTail == " ";
    report("panel_msg: key space tail_offset=" +
               std::to_string(state->contextTail == " " ? 1 : 0) + " ok=" +
               (spaceOk ? "1" : "0"),
           spaceOk);

    resetSession();
    const bool returnSent =
        sendSocketLine(pickPath, "key {\"sym\":\"Return\"}");
    engine.pollPanelPick();
    const bool returnOk = returnSent && state->contextTail == "\n";
    report("panel_msg: key Return tail_len=" +
               std::to_string(state->contextTail.size()) + " ok=" +
               (returnOk ? "1" : "0"),
           returnOk);

    resetSession();
    sendSocketLine(pickPath, "commit {\"text\":\"ab\"}");
    engine.pollPanelPick();
    inputContext.takeCommitted();
    const bool backspaceSent =
        sendSocketLine(pickPath, "key {\"sym\":\"BackSpace\"}");
    engine.pollPanelPick();
    const bool backspaceOk = backspaceSent && state->contextTail == "a";
    report("panel_msg: key BackSpace tail=" + state->contextTail + " ok=" +
               (backspaceOk ? "1" : "0"),
           backspaceOk);

    // 字母键走 keyEvent 进拼音组句，空格再走 keyEvent 选词上屏。
    resetSession();
    bool lettersSent = true;
    for (const char *sym : {"j", "i", "a", "n"}) {
        lettersSent = lettersSent &&
                      sendSocketLine(pickPath, std::string("key {\"sym\":\"") +
                                                   sym + "\"}");
        engine.pollPanelPick();
    }
    const std::string composeKeys = state->session()->keys();
    sendSocketLine(pickPath, "key {\"sym\":\"space\"}");
    engine.pollPanelPick();
    const std::string composedWord = inputContext.takeCommitted();
    const bool composeOk = lettersSent && composeKeys == "jian" &&
                           !composedWord.empty() &&
                           state->session()->empty();
    std::printf("panel_msg: key compose keys=%s committed=%s\n",
                composeKeys.c_str(), composedWord.c_str());
    report("panel_msg: key compose keys=" + composeKeys +
               " committed=" + composedWord + " ok=" +
               (composeOk ? "1" : "0"),
           composeOk);

    // B313 软键盘走线：数字 commit、标点 key、Shift 大写 commit、退格 / 回车 key。
    resetSession();
    const std::string digitSocket = "commit {\"text\":\"7\"}";
    const bool digitSent = sendSocketLine(pickPath, digitSocket);
    engine.pollPanelPick();
    const std::string digitCommitted = inputContext.takeCommitted();
    const bool digitOk = digitSent && digitCommitted == "7" &&
                         state->contextTail == "7";
    std::printf("panel_msg: vkey 7 socket=%s committed=%s tail=%s ok=%d\n",
                digitSocket.c_str(), digitCommitted.c_str(),
                state->contextTail.c_str(), digitOk ? 1 : 0);
    report("panel_msg: vkey 7 committed=" + digitCommitted + " ok=" +
               (digitOk ? "1" : "0"),
           digitOk);

    resetSession();
    const std::string commaSocket = "key {\"sym\":\"comma\"}";
    const bool commaSent = sendSocketLine(pickPath, commaSocket);
    engine.pollPanelPick();
    const std::string commaCommitted = inputContext.takeCommitted();
    const bool commaOk = commaSent && commaCommitted == "，" &&
                         state->contextTail == "，" &&
                         inputContext.takeForwarded().empty();
    std::printf("panel_msg: vkey ， socket=%s committed=%s tail=%s ok=%d\n",
                commaSocket.c_str(), commaCommitted.c_str(),
                state->contextTail.c_str(), commaOk ? 1 : 0);
    report("panel_msg: vkey comma committed=" + commaCommitted + " ok=" +
               (commaOk ? "1" : "0"),
           commaOk);

    resetSession();
    const std::string shiftSocket = "commit {\"text\":\"A\"}";
    const bool shiftSent = sendSocketLine(pickPath, shiftSocket);
    engine.pollPanelPick();
    const std::string shiftCommitted = inputContext.takeCommitted();
    const bool shiftOk = shiftSent && shiftCommitted == "A" &&
                         state->contextTail == "A";
    std::printf("panel_msg: vkey shift+a socket=%s committed=%s tail=%s ok=%d\n",
                shiftSocket.c_str(), shiftCommitted.c_str(),
                state->contextTail.c_str(), shiftOk ? 1 : 0);
    report("panel_msg: vkey shift+a committed=" + shiftCommitted + " ok=" +
               (shiftOk ? "1" : "0"),
           shiftOk);

    resetSession();
    sendSocketLine(pickPath, "commit {\"text\":\"ab\"}");
    engine.pollPanelPick();
    inputContext.takeCommitted();
    const std::string backspaceSocket = "key {\"sym\":\"BackSpace\"}";
    const bool vkeyBackspaceSent = sendSocketLine(pickPath, backspaceSocket);
    engine.pollPanelPick();
    const std::string backspaceForwarded = inputContext.takeForwarded();
    const bool vkeyBackspaceOk =
        vkeyBackspaceSent && state->contextTail == "a" &&
        backspaceForwarded == "BackSpace";
    std::printf("panel_msg: vkey backspace socket=%s tail=%s forwarded=%s "
                "ok=%d\n",
                backspaceSocket.c_str(), state->contextTail.c_str(),
                backspaceForwarded.c_str(), vkeyBackspaceOk ? 1 : 0);
    report("panel_msg: vkey backspace tail=" + state->contextTail +
               " forwarded=" + backspaceForwarded + " ok=" +
               (vkeyBackspaceOk ? "1" : "0"),
           vkeyBackspaceOk);

    resetSession();
    const std::string returnSocket = "key {\"sym\":\"Return\"}";
    const bool returnKeySent = sendSocketLine(pickPath, returnSocket);
    engine.pollPanelPick();
    const std::string returnForwarded = inputContext.takeForwarded();
    const bool returnKeyOk =
        returnKeySent && state->contextTail == "\n" &&
        returnForwarded == "Return";
    std::printf("panel_msg: vkey return socket=%s tail_len=%zu forwarded=%s "
                "ok=%d\n",
                returnSocket.c_str(), state->contextTail.size(),
                returnForwarded.c_str(), returnKeyOk ? 1 : 0);
    report("panel_msg: vkey return tail_len=" +
               std::to_string(state->contextTail.size()) +
               " forwarded=" + returnForwarded + " ok=" +
               (returnKeyOk ? "1" : "0"),
           returnKeyOk);

    resetSession();
    const bool badSent =
        sendSocketLine(pickPath, "key {\"sym\":\"NotAKey\"}");
    engine.pollPanelPick();
    const bool badOk = badSent && state->contextTail.empty() &&
                       state->session()->empty();
    report(std::string("panel_msg: key unknown ignored ok=") +
               (badOk ? "1" : "0"),
           badOk);

    // B315 v/ 快捷菜单：空短语表（phrases.txt 不存在）与常用日期全路径不崩。
    resetSession();
    state->vmenu.reset();
    typeWord(engine, entry, inputContext, "v");
    press(engine, entry, inputContext, FcitxKey_slash);
    const auto categoryList = inputContext.inputPanel().candidateList();
    const bool vmenuCategoriesOk =
        state->vmenu.active && !state->vmenu.entries &&
        inputContext.inputPanel().preedit().toString() == "v/" &&
        categoryList && categoryList->size() == 5;
    press(engine, entry, inputContext,
          static_cast<FcitxKeySym>('4'));
    const auto phraseList = inputContext.inputPanel().candidateList();
    const bool phraseLayerOk =
        state->vmenu.active && state->vmenu.entries &&
        state->vmenu.category == 3 &&
        inputContext.inputPanel().preedit().toString() == "v/" &&
        (!phraseList || phraseList->size() == 0);
    press(engine, entry, inputContext, FcitxKey_equal);
    press(engine, entry, inputContext, FcitxKey_minus);
    press(engine, entry, inputContext,
          static_cast<FcitxKeySym>('1'));
    const bool phraseNoCommit = inputContext.takeCommitted().empty();
    press(engine, entry, inputContext, FcitxKey_Escape);
    const auto backList = inputContext.inputPanel().candidateList();
    const bool phraseBackOk =
        state->vmenu.active && !state->vmenu.entries && backList &&
        backList->size() == 5;
    press(engine, entry, inputContext, FcitxKey_Escape);
    const bool phraseExitOk = !state->vmenu.active;
    const bool phrasesOk = vmenuCategoriesOk && phraseLayerOk &&
                           phraseNoCommit && phraseBackOk && phraseExitOk;
    report("vmenu: phrases empty layer categories=" +
               std::to_string(vmenuCategoriesOk ? 1 : 0) +
               " layer=" + std::to_string(phraseLayerOk ? 1 : 0) +
               " no_commit=" + std::to_string(phraseNoCommit ? 1 : 0) +
               " back=" + std::to_string(phraseBackOk ? 1 : 0) +
               " exit=" + std::to_string(phraseExitOk ? 1 : 0) +
               " ok=" + std::to_string(phrasesOk ? 1 : 0),
           phrasesOk);

    resetSession();
    state->vmenu.reset();
    typeWord(engine, entry, inputContext, "v");
    press(engine, entry, inputContext, FcitxKey_slash);
    press(engine, entry, inputContext,
          static_cast<FcitxKeySym>('5'));
    const auto dateList = inputContext.inputPanel().candidateList();
    const std::string firstDate =
        dateList && dateList->size() > 0
            ? dateList->candidate(0).text().toString()
            : std::string();
    const bool dateLayerOk =
        state->vmenu.active && state->vmenu.entries &&
        state->vmenu.category == 4 &&
        inputContext.inputPanel().preedit().toString() == "v/" &&
        dateList && dateList->size() == 4 && !firstDate.empty();
    press(engine, entry, inputContext, FcitxKey_equal);
    press(engine, entry, inputContext, FcitxKey_minus);
    press(engine, entry, inputContext,
          static_cast<FcitxKeySym>('1'));
    const std::string dateCommitted = inputContext.takeCommitted();
    const bool datesOk = dateLayerOk && dateCommitted == firstDate &&
                         !state->vmenu.active &&
                         state->contextTail == firstDate;
    report("vmenu: dates layer size=" +
               std::to_string(dateList ? dateList->size() : -1) +
               " first=" + firstDate + " committed=" + dateCommitted +
               " ok=" + std::to_string(datesOk ? 1 : 0),
           datesOk);

    // B318 全角：toggle_fullwidth / fullwidth_query 与全角上屏。
    resetSession();
    panelSocket.lines.clear();
    sendSocketLine(pickPath, "fullwidth_query");
    engine.pollPanelPick();
    engine.flushPanelNotify();
    panelSocket.drain();
    const std::string queryState = panelSocket.takeLast();
    const bool queryOk = queryState == "fullwidth_state 0";

    const bool toggleOnSent =
        sendSocketLine(pickPath, "toggle_fullwidth");
    engine.pollPanelPick();
    engine.flushPanelNotify();
    panelSocket.drain();
    const std::string onState = panelSocket.takeLast();
    const bool onStateOk = onState == "fullwidth_state 1";

    typeWord(engine, entry, inputContext, "abc");
    typeWord(engine, entry, inputContext, "123");
    const std::string fwCommitted = inputContext.takeCommitted();
    const bool fwTypingOk =
        fwCommitted == "ａｂｃ１２３" && state->session()->empty() &&
        state->contextTail.find("ａｂｃ１２３") != std::string::npos;

    const bool toggleOffSent =
        sendSocketLine(pickPath, "toggle_fullwidth");
    engine.pollPanelPick();
    engine.flushPanelNotify();
    panelSocket.drain();
    const std::string offState = panelSocket.takeLast();
    const bool offStateOk = offState == "fullwidth_state 0";

    resetSession();
    typeWord(engine, entry, inputContext, "ni");
    const bool offTypingOk = state->session()->keys() == "ni";
    press(engine, entry, inputContext, FcitxKey_Escape);

    const bool fullwidthOk = queryOk && toggleOnSent && onStateOk &&
                             fwTypingOk && toggleOffSent && offStateOk &&
                             offTypingOk;
    report("b318: fullwidth query=" + queryState + " on=" + onState +
               " committed=" + fwCommitted + " off=" + offState +
               " pinyin=" + state->session()->keys() +
               " ok=" + std::to_string(fullwidthOk ? 1 : 0),
           fullwidthOk);

    std::filesystem::remove_all(work);
    const int passed = gTotal - gFailures;
    std::printf("total=%d pass=%d fail=%d\n", gTotal, passed, gFailures);
    return gFailures == 0 ? 0 : 1;
}
