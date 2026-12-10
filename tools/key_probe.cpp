// huixin-key-probe：翻页到头与标点还原的引擎级断言。
// 起一个真实 Engine 与假输入框，只从 Engine::keyEvent 走：
//   翻到末页按 =、翻回首页按 -：键必须被吞掉，不上屏、不进 contextTail；
//   没有候选时同样两个键照常交给应用；
//   标点走「一次退格 → 全角一次 → 回半角」。
// 不连输入法、不碰用户配置：XDG 目录都指向临时目录。
// 逐条打印 PASS / FAIL，末行 total=<n> pass=<n> fail=<n>。
// 退出码：0 全过，1 有失败。

#include "../src/huixin.h"

#include <fcitx-utils/key.h>
#include <fcitx-utils/keysym.h>
#include <fcitx/candidatelist.h>
#include <fcitx/event.h>
#include <fcitx/inputcontext.h>
#include <fcitx/inputcontextmanager.h>
#include <fcitx/inputmethodentry.h>
#include <fcitx/inputpanel.h>
#include <fcitx/instance.h>
#include <fcitx-config/rawconfig.h>

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <string>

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

std::string flag(bool value) { return value ? "1" : "0"; }

/// 探针自己的输入框，记上屏文本与引擎没接住、原样交给应用的键。
class FakeInputContext final : public fcitx::InputContext {
public:
    explicit FakeInputContext(fcitx::InputContextManager &manager)
        : fcitx::InputContext(manager, "huixin-key-probe") {
        created();
    }
    ~FakeInputContext() override { destroy(); }

    const char *frontend() const override { return "probe"; }
    void commitStringImpl(const std::string &text) override {
        committed += text;
    }
    void deleteSurroundingTextImpl(int, unsigned int) override {}
    void forwardKeyImpl(const fcitx::ForwardKeyEvent &event) override {
        // 客户端真正收到的是这个键的字符；数字键上屏走这里。
        const fcitx::KeySym sym = event.key().sym();
        if (sym >= 0x20 && sym <= 0x7e) {
            forwarded.push_back(static_cast<char>(sym));
        }
    }
    void updatePreeditImpl() override {}

    std::string take() {
        std::string out = std::move(committed);
        committed.clear();
        return out;
    }

    std::string takeForwarded() {
        std::string out = std::move(forwarded);
        forwarded.clear();
        return out;
    }

    /// 一把按键后客户端看到的文本：上屏的与直通的拼在一起。
    std::string takeClient() { return take() + takeForwarded(); }

private:
    std::string committed;
    std::string forwarded;
};

/// 一把按键：engine.keyEvent 之后返回事件是否被输入法吞下。
/// 没被吞的键由 fcitx 转发给客户端，探针里补上这一跳，
/// 数字、符号才会出现在 takeClient() 里。
bool press(huixin::Engine &engine, const fcitx::InputMethodEntry &entry,
           fcitx::InputContext &inputContext, FcitxKeySym sym) {
    fcitx::KeyEvent event(&inputContext, fcitx::Key(sym));
    engine.keyEvent(entry, event);
    if (!event.filtered()) {
        inputContext.forwardKey(event.key());
    }
    return event.filtered();
}

void typeWord(huixin::Engine &engine, const fcitx::InputMethodEntry &entry,
              fcitx::InputContext &inputContext, const std::string &letters) {
    for (const char letter : letters) {
        press(engine, entry, inputContext,
              static_cast<FcitxKeySym>(letter));
    }
}

/// 取消当前缓冲，保证每组从空串起。
void clearBuffer(huixin::Engine &engine,
                 const fcitx::InputMethodEntry &entry,
                 fcitx::InputContext &inputContext) {
    press(engine, entry, inputContext, FcitxKey_Escape);
}

huixin::State *stateOf(fcitx::InputContext &inputContext) {
    return static_cast<huixin::State *>(
        inputContext.property("huixinState"));
}

bool endsWith(const std::string &text, char tail) {
    return !text.empty() && text.back() == tail;
}

std::string candidateText(fcitx::InputContext &inputContext, int index) {
    const auto list = inputContext.inputPanel().candidateList();
    if (!list || index < 0 || index >= list->size()) {
        return {};
    }
    return list->candidate(index).text().toString();
}

fcitx::PageableCandidateList *pageable(fcitx::InputContext &inputContext) {
    const auto list = inputContext.inputPanel().candidateList();
    return list ? list->toPageable() : nullptr;
}

/// 换行重起：清掉拼音缓冲、会话尾巴与还原档位。
void resetLine(huixin::Engine &engine, const fcitx::InputMethodEntry &entry,
               FakeInputContext &inputContext) {
    clearBuffer(engine, entry, inputContext);
    inputContext.take();
    inputContext.takeForwarded();
    if (huixin::State *state = stateOf(inputContext)) {
        state->resetLogState();
    }
}

/// 逐键打一串按键，返回每键之后客户端看到的文本拼成的累计串。
/// trace 记下每键之后的尾巴（`1->11|.->11.`），失败时能看见尾巴到底记了什么。
std::string pressSequence(huixin::Engine &engine,
                          const fcitx::InputMethodEntry &entry,
                          FakeInputContext &inputContext,
                          std::initializer_list<FcitxKeySym> keys,
                          std::string *trace = nullptr) {
    std::string cumulative;
    for (const FcitxKeySym sym : keys) {
        press(engine, entry, inputContext, sym);
        cumulative += inputContext.takeClient();
        if (trace) {
            if (!trace->empty()) {
                trace->push_back('|');
            }
            if (sym >= 0x21 && sym <= 0x7e) {
                trace->push_back(static_cast<char>(sym));
            } else {
                trace->append(sym == FcitxKey_BackSpace ? "<BS>" : "<key>");
            }
            trace->append("->");
            huixin::State *state = stateOf(inputContext);
            trace->append(state ? state->contextTail : std::string());
        }
    }
    return cumulative;
}

/// 打一串拼音再按数字 1 选第一条，走真实的候选上屏路径。
std::string commitWord(huixin::Engine &engine,
                       const fcitx::InputMethodEntry &entry,
                       FakeInputContext &inputContext,
                       const std::string &letters) {
    typeWord(engine, entry, inputContext, letters);
    press(engine, entry, inputContext, FcitxKey_1);
    return inputContext.take();
}

} // namespace

int main() {
    // 全部 XDG 目录指向临时目录，不读也不写用户的配置、数据与缓存。
    const std::filesystem::path work =
        std::filesystem::temp_directory_path() / "huixin-key-probe";
    std::filesystem::remove_all(work);
    const std::filesystem::path configHome = work / "config";
    const std::filesystem::path dataHome = work / "data";
    const std::filesystem::path cacheHome = work / "cache";
    std::filesystem::create_directories(configHome);
    std::filesystem::create_directories(dataHome);
    std::filesystem::create_directories(cacheHome);
    ::setenv("XDG_CONFIG_HOME", configHome.c_str(), 1);
    ::setenv("XDG_DATA_HOME", dataHome.c_str(), 1);
    ::setenv("XDG_CACHE_HOME", cacheHome.c_str(), 1);

    char arg0[] = "huixin-key-probe";
    char *argv[] = {arg0, nullptr};
    fcitx::Instance instance(1, argv);
    const fcitx::InputMethodEntry entry("huixin", "会心", "zh_CN", "huixin");

    {
        huixin::Engine engine(&instance);
        FakeInputContext inputContext(instance.inputContextManager());

        fcitx::RawConfig raw;
        raw["PageSize"] = "5";
        raw["Punctuation"] = "True";
        raw["SmartPunctuation"] = "True";
        engine.setConfig(raw);

        // 1. 翻到末页，再按 =：吞键，不上屏，不写尾巴。
        clearBuffer(engine, entry, inputContext);
        typeWord(engine, entry, inputContext, "ni");
        int guard = 0;
        while (auto *list = pageable(inputContext)) {
            if (!list->hasNext() || ++guard > 40) {
                break;
            }
            press(engine, entry, inputContext, FcitxKey_equal);
        }
        huixin::State *state = stateOf(inputContext);
        auto *lastPage = pageable(inputContext);
        const bool atLast = lastPage && !lastPage->hasNext();
        const std::string before = candidateText(inputContext, 0);
        const bool filteredLast =
            press(engine, entry, inputContext, FcitxKey_equal);
        const std::string leakedLast = inputContext.take();
        const std::string tailAfter = state ? state->contextTail : "";
        check("paging at_last hasNext=0", atLast,
              "hasNext=" + flag(lastPage && lastPage->hasNext()));
        check("paging at_last equal filtered", filteredLast,
              "filtered=" + flag(filteredLast));
        check("paging at_last no leak",
              leakedLast.empty() && !endsWith(tailAfter, '='),
              "leak=" + leakedLast + " tail=" + tailAfter);
        check("paging at_last page unchanged",
              before == candidateText(inputContext, 0),
              "before=" + before + " after=" +
                  candidateText(inputContext, 0));

        // 2. 翻回首页，再按 -：同样吞键，尾巴不变。
        guard = 0;
        while (auto *list = pageable(inputContext)) {
            if (!list->hasPrev() || ++guard > 40) {
                break;
            }
            const bool moved = press(engine, entry, inputContext,
                                     FcitxKey_minus);
            if (!moved) {
                break;
            }
        }
        auto *firstPage = pageable(inputContext);
        const bool atFirst = firstPage && !firstPage->hasPrev();
        const std::string tailBeforeFirst = state ? state->contextTail : "";
        const bool filteredFirst =
            press(engine, entry, inputContext, FcitxKey_minus);
        const std::string leakedFirst = inputContext.take();
        const std::string tailAfterFirst = state ? state->contextTail : "";
        check("paging at_first hasPrev=0", atFirst,
              "hasPrev=" + flag(firstPage && firstPage->hasPrev()));
        check("paging at_first minus filtered", filteredFirst,
              "filtered=" + flag(filteredFirst));
        check("paging at_first no leak",
              leakedFirst.empty() && !endsWith(tailAfterFirst, '-'),
              "leak=" + leakedFirst + " tail=" + tailAfterFirst);
        check("paging at_first tail untouched",
              tailAfterFirst == tailBeforeFirst,
              "before=" + tailBeforeFirst + " after=" + tailAfterFirst);

        // 3. 没有候选列表时翻页键照常交给应用。
        clearBuffer(engine, entry, inputContext);
        state->contextTail.clear();
        const bool filteredIdle =
            press(engine, entry, inputContext, FcitxKey_equal);
        const std::string leakedIdle = inputContext.take();
        check("paging no-candidates equal passed",
              !filteredIdle && leakedIdle.empty() &&
                  endsWith(state->contextTail, '='),
              "filtered=" + flag(filteredIdle) + " leak=" + leakedIdle +
                  " tail=" + state->contextTail);

        // 4. 标点：一次退格只让下一次全角，再下一次回半角。
        state->contextTail.clear();
        state->restoreMarks.clear();
        state->punctPending = false;
        press(engine, entry, inputContext,
              static_cast<FcitxKeySym>('3'));
        const bool filteredFirstDot =
            press(engine, entry, inputContext, FcitxKey_period);
        const std::string firstDot = inputContext.take();
        const bool filteredBack =
            press(engine, entry, inputContext, FcitxKey_BackSpace);
        const std::string backOut = inputContext.take();
        press(engine, entry, inputContext, FcitxKey_period);
        const std::string restored = inputContext.take();
        // 换一行重新起句：尾巴又以数字结尾，这次该回到半角。
        press(engine, entry, inputContext, FcitxKey_Return);
        inputContext.take();
        press(engine, entry, inputContext,
              static_cast<FcitxKeySym>('3'));
        press(engine, entry, inputContext, FcitxKey_period);
        const std::string halfAgain = inputContext.take();
        check("punct first dot halfwidth",
              filteredFirstDot && firstDot == ".",
              "filtered=" + flag(filteredFirstDot) + " out=" + firstDot);
        check("punct backspace passed to app",
              !filteredBack && backOut.empty(),
              "filtered=" + flag(filteredBack) + " out=" + backOut);
        check("punct after delete fullwidth once", restored == "。",
              "out=" + restored);
        check("punct next dot back to halfwidth", halfAgain == ".",
              "out=" + halfAgain);

        // 5. 同场景连续两次删除：升到会话级，之后一直全角；删掉会话级
        // 还原出的全角后记录清空，再打回到半角。全角删除本身也是证据，
        // 所以第一步删半角、第二步删一次性全角就算两次。
        state->contextTail.clear();
        state->restoreMarks.clear();
        state->punctPending = false;
        press(engine, entry, inputContext,
              static_cast<FcitxKeySym>('3'));
        press(engine, entry, inputContext, FcitxKey_period);
        inputContext.take();
        press(engine, entry, inputContext, FcitxKey_BackSpace);
        press(engine, entry, inputContext, FcitxKey_period);
        const std::string once = inputContext.take();
        // 删掉刚才那次全角：窗口内第二下，升到会话级。
        press(engine, entry, inputContext, FcitxKey_BackSpace);
        inputContext.take();
        press(engine, entry, inputContext, FcitxKey_period);
        const std::string session = inputContext.take();
        press(engine, entry, inputContext, FcitxKey_Return);
        press(engine, entry, inputContext,
              static_cast<FcitxKeySym>('3'));
        press(engine, entry, inputContext, FcitxKey_period);
        const std::string keep = inputContext.take();
        // 再删掉会话级的全角：整条记录清掉，同一个键回到半角。
        press(engine, entry, inputContext, FcitxKey_BackSpace);
        press(engine, entry, inputContext, FcitxKey_Return);
        press(engine, entry, inputContext,
              static_cast<FcitxKeySym>('3'));
        press(engine, entry, inputContext, FcitxKey_period);
        const std::string back = inputContext.take();
        check("punct second delete upgrades to session",
              once == "。" && session == "。" && keep == "。",
              "once=" + once + " session=" + session + " keep=" + keep);
        check("punct delete session returns halfwidth", back == ".",
              "out=" + back);

        // 6. 数字后的小数点：逐键打 11.2424，累计上屏必须原样。
        // 数字键没有候选可吞时由引擎放行，客户端收到的是 forwardKey 的字符。
        resetLine(engine, entry, inputContext);
        state = stateOf(inputContext);
        std::string trace;
        const std::string decimal = pressSequence(
            engine, entry, inputContext,
            {static_cast<FcitxKeySym>('1'), static_cast<FcitxKeySym>('1'),
             FcitxKey_period, static_cast<FcitxKeySym>('2'),
             static_cast<FcitxKeySym>('4'), static_cast<FcitxKeySym>('2'),
             static_cast<FcitxKeySym>('4')},
            &trace);
        check("punct seq decimal", decimal == "11.2424",
              "cumulative=" + decimal + " tail=" + state->contextTail +
                  " per-key=" + trace);

        // 6a. 多段数字：每一段后的 `.` 都半角，尾巴逐字节接住标点。
        resetLine(engine, entry, inputContext);
        state = stateOf(inputContext);
        std::string multiTrace;
        const std::string multi = pressSequence(
            engine, entry, inputContext,
            {static_cast<FcitxKeySym>('1'), static_cast<FcitxKeySym>('1'),
             FcitxKey_period, static_cast<FcitxKeySym>('2'),
             static_cast<FcitxKeySym>('4'), static_cast<FcitxKeySym>('2'),
             static_cast<FcitxKeySym>('4'), FcitxKey_period,
             static_cast<FcitxKeySym>('2'), static_cast<FcitxKeySym>('3'),
             FcitxKey_period, static_cast<FcitxKeySym>('1'),
             static_cast<FcitxKeySym>('2'), static_cast<FcitxKeySym>('3'),
             FcitxKey_period},
            &multiTrace);
        check("punct seq multi decimal",
              multi == "11.2424.23.123." &&
                  state->contextTail == "11.2424.23.123.",
              "cumulative=" + multi + " tail=" + state->contextTail +
                  " per-key=" + multiTrace);

        // 6b. 数字后的 `,` `:` `;` 同样半角。
        resetLine(engine, entry, inputContext);
        const std::string comma = pressSequence(
            engine, entry, inputContext,
            {static_cast<FcitxKeySym>('1'), FcitxKey_comma});
        resetLine(engine, entry, inputContext);
        const std::string colon = pressSequence(
            engine, entry, inputContext,
            {static_cast<FcitxKeySym>('2'), FcitxKey_colon});
        resetLine(engine, entry, inputContext);
        const std::string semi = pressSequence(
            engine, entry, inputContext,
            {static_cast<FcitxKeySym>('3'), FcitxKey_semicolon});
        check("punct seq digit puncts",
              comma == "1," && colon == "2:" && semi == "3;",
              "comma=" + comma + " colon=" + colon + " semi=" + semi);

        // 6c. 还原出的全角被删掉后不能把小数点锁死。
        // 删半角 → 一次性全角；再删掉这个全角是窗口内第二下，升到会话级；
        // 会话级的全角再被删掉就清掉记录，接下来 11.2424 仍原样半角。
        resetLine(engine, entry, inputContext);
        press(engine, entry, inputContext,
              static_cast<FcitxKeySym>('3'));
        press(engine, entry, inputContext, FcitxKey_period);
        inputContext.takeClient();
        press(engine, entry, inputContext, FcitxKey_BackSpace);
        press(engine, entry, inputContext, FcitxKey_period);
        inputContext.takeClient();
        press(engine, entry, inputContext, FcitxKey_BackSpace);
        press(engine, entry, inputContext, FcitxKey_period);
        const std::string sessionAgain = inputContext.takeClient();
        press(engine, entry, inputContext, FcitxKey_BackSpace);
        inputContext.takeClient();
        const std::string afterOnce = pressSequence(
            engine, entry, inputContext,
            {static_cast<FcitxKeySym>('1'), static_cast<FcitxKeySym>('1'),
             FcitxKey_period, static_cast<FcitxKeySym>('2'),
             static_cast<FcitxKeySym>('4'), static_cast<FcitxKeySym>('2'),
             static_cast<FcitxKeySym>('4')});
        check("punct seq decimal after once",
              sessionAgain == "。" && afterOnce == "11.2424",
              "cumulative=" + afterOnce + " session=" + sessionAgain);

        // 7. 汉字 + 数字后按 `.`：行里不全是 ASCII，行级判定不发声，
        // 只能靠尾巴判。带汉字前缀才不会「假绿」。
        resetLine(engine, entry, inputContext);
        state = stateOf(inputContext);
        const std::string cjkDigitWord =
            commitWord(engine, entry, inputContext, "jiage");
        press(engine, entry, inputContext,
              static_cast<FcitxKeySym>('3'));
        const std::string cjkDigitBefore = state->contextTail;
        press(engine, entry, inputContext, FcitxKey_period);
        const std::string cjkDigitOut = inputContext.take();
        check("punct seq cjk-digit",
              cjkDigitWord == "价格" && cjkDigitBefore == "价格3" &&
                  cjkDigitOut == ".",
              "word=" + cjkDigitWord + " prev=" + cjkDigitBefore +
                  " out=" + cjkDigitOut);

        // 8. 中文尾巴后 `.` 仍全角。
        resetLine(engine, entry, inputContext);
        state = stateOf(inputContext);
        const std::string cjkWord =
            commitWord(engine, entry, inputContext, "zhongwen");
        press(engine, entry, inputContext, FcitxKey_period);
        const std::string cjkOut = inputContext.take();
        check("punct seq cjk", cjkWord == "中文" && cjkOut == "。",
              "word=" + cjkWord + " out=" + cjkOut);

        // 9. 一次性还原：删掉半角小数点后下一次全角；删掉这次全角是窗口内
        // 第二下，升到会话级，仍是全角；再删掉会话级的全角就清掉记录，
        // 回到半角，不许多粘一次。
        resetLine(engine, entry, inputContext);
        press(engine, entry, inputContext,
              static_cast<FcitxKeySym>('3'));
        press(engine, entry, inputContext, FcitxKey_period);
        const std::string onceFirst = inputContext.take();
        press(engine, entry, inputContext, FcitxKey_BackSpace);
        press(engine, entry, inputContext, FcitxKey_period);
        const std::string onceRestored = inputContext.take();
        press(engine, entry, inputContext, FcitxKey_BackSpace);
        press(engine, entry, inputContext, FcitxKey_period);
        const std::string onceNext = inputContext.take();
        press(engine, entry, inputContext, FcitxKey_BackSpace);
        press(engine, entry, inputContext, FcitxKey_period);
        const std::string onceBack = inputContext.take();
        press(engine, entry, inputContext, FcitxKey_period);
        const std::string onceKeep = inputContext.take();
        check("punct once",
              onceFirst == "." && onceRestored == "。" &&
                  onceNext == "。" && onceBack == "." &&
                  onceKeep == ".",
              "first=" + onceFirst + " restored=" + onceRestored +
                  " next=" + onceNext + " back=" + onceBack +
                  " keep=" + onceKeep);

        // 10. 会话级只对同一场景：数字场景连删两次（半角 + 一次性全角）
        // 升级后，数字仍全角；同一会话里英文分号仍半角、中文分号仍全角。
        resetLine(engine, entry, inputContext);
        press(engine, entry, inputContext,
              static_cast<FcitxKeySym>('3'));
        press(engine, entry, inputContext, FcitxKey_period);
        inputContext.take();
        press(engine, entry, inputContext, FcitxKey_BackSpace);
        press(engine, entry, inputContext, FcitxKey_period);
        inputContext.take();
        press(engine, entry, inputContext, FcitxKey_BackSpace);
        press(engine, entry, inputContext, FcitxKey_period);
        const std::string stickyDigit = inputContext.take();
        press(engine, entry, inputContext, FcitxKey_Return);
        inputContext.take();
        typeWord(engine, entry, inputContext, "abc");
        press(engine, entry, inputContext, FcitxKey_Return);
        inputContext.take();
        press(engine, entry, inputContext, FcitxKey_semicolon);
        const std::string stickyLetter = inputContext.take();
        commitWord(engine, entry, inputContext, "zhongwen");
        press(engine, entry, inputContext, FcitxKey_semicolon);
        const std::string stickyCjk = inputContext.take();
        check("punct sticky scope",
              stickyDigit == "。" && stickyLetter == ";" &&
                  stickyCjk == "；",
              "digit=" + stickyDigit + " letter=" + stickyLetter +
                  " cjk=" + stickyCjk);
    }
    // Engine 已析构：日志线程刷完并停掉。

    std::filesystem::remove_all(work);
    const int passed = gTotal - gFailures;
    std::printf("total=%d pass=%d fail=%d\n", gTotal, passed, gFailures);
    return gFailures == 0 ? 0 : 1;
}
