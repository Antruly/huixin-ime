// huixin-key-probe：翻页到头与标点还原的引擎级断言。
// 起一个真实 Engine 与假输入框，只从 Engine::keyEvent 走：
//   翻到末页按 =、翻回首页按 -：键必须被吞掉，不上屏、不进 contextTail；
//   没有候选时同样两个键照常交给应用；
//   标点走「一次退格 → 全角一次 → 回半角」；
//   空缓冲时数字与 `.` 归金额通道：先进缓冲、不即时上屏，`.` 不出句号。
// 不连输入法、不碰用户配置：XDG 目录都指向临时目录。
// 逐条打印 PASS / FAIL，末行 total=<n> pass=<n> fail=<n>。
// 退出码：0 全过，1 有失败。

#include "fcitx5/huixin.h"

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
        clientOrder += text;
    }
    void deleteSurroundingTextImpl(int, unsigned int) override {}
    void forwardKeyImpl(const fcitx::ForwardKeyEvent &event) override {
        // 客户端真正收到的是这个键的字符；数字键上屏走这里。
        const fcitx::KeySym sym = event.key().sym();
        if (sym >= 0x20 && sym <= 0x7e) {
            const char ch = static_cast<char>(sym);
            forwarded.push_back(ch);
            clientOrder.push_back(ch);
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

    /// 按发生顺序记下的客户端文本。
    std::string takeClientOrder() {
        std::string out = std::move(clientOrder);
        clientOrder.clear();
        return out;
    }

private:
    std::string committed;
    std::string forwarded;
    std::string clientOrder;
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

/// 候选窗是否开着。金额通道挨个退格，删空即收窗。
bool candidateOpen(fcitx::InputContext &inputContext) {
    const auto list = inputContext.inputPanel().candidateList();
    return list && !list->empty();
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
        // 0. 空配置起 Engine：金额大写默认关，打 3. 透传字面，不出金额候选。
        {
            huixin::Engine defaultEngine(&instance);
            FakeInputContext defaultContext(instance.inputContextManager());
            press(defaultEngine, entry, defaultContext,
                  static_cast<FcitxKeySym>('3'));
            press(defaultEngine, entry, defaultContext, FcitxKey_period);
            const std::string literal = defaultContext.takeClientOrder();
            const std::string first = candidateText(defaultContext, 0);
            check("money default off passes 3.",
                  literal == "3." && first != "叁元整",
                  "out=" + literal + " first=" + first);
        }

        huixin::Engine engine(&instance);
        FakeInputContext inputContext(instance.inputContextManager());

        fcitx::RawConfig raw;
        raw["PageSize"] = "5";
        raw["Punctuation"] = "True";
        raw["SmartPunctuation"] = "True";
        raw["Money"] = "True";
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

        // 4. 空缓冲时数字与 `.` 进金额缓冲：`.` 归小数，不出句号。
        state->contextTail.clear();
        state->restoreMarks.clear();
        state->punctPending = false;
        press(engine, entry, inputContext,
              static_cast<FcitxKeySym>('3'));
        const bool filteredFirstDot =
            press(engine, entry, inputContext, FcitxKey_period);
        const std::string firstDot = inputContext.take();
        const std::string bufferFirstDot = state->moneyKeys;
        check("punct first dot halfwidth",
              filteredFirstDot && firstDot.empty() &&
                  bufferFirstDot == "3." &&
                  candidateText(inputContext, 0) == "叁元整",
              "filtered=" + flag(filteredFirstDot) + " out=" + firstDot +
                  " buffer=" + bufferFirstDot);

        // 退格先退缓冲：删掉小数点后窗口还在，删空后窗口收起，
        // 缓冲空了下一次退格才交回应用。
        const bool filteredPop =
            press(engine, entry, inputContext, FcitxKey_BackSpace);
        const std::string popOut = inputContext.take();
        const std::string bufferAfterPop = state->moneyKeys;
        press(engine, entry, inputContext, FcitxKey_BackSpace);
        inputContext.take();
        const bool closedAfterEmpty = !candidateOpen(inputContext);
        const bool filteredPass =
            press(engine, entry, inputContext, FcitxKey_BackSpace);
        const std::string passOut = inputContext.take();
        check("punct backspace passed to app",
              filteredPop && popOut.empty() && bufferAfterPop == "3" &&
                  closedAfterEmpty && !filteredPass && passOut.empty(),
              "pop=" + bufferAfterPop +
                  " closed=" + flag(closedAfterEmpty) +
                  " filtered=" + flag(filteredPass) + " out=" + passOut);

        // 只退一位时窗口还开着，候选仍是退掉小数点前的金额。
        resetLine(engine, entry, inputContext);
        state = stateOf(inputContext);
        press(engine, entry, inputContext,
              static_cast<FcitxKeySym>('3'));
        press(engine, entry, inputContext, FcitxKey_period);
        const std::string beforePop = inputContext.take();
        const bool filteredOnePop =
            press(engine, entry, inputContext, FcitxKey_BackSpace);
        const std::string onePopOut = inputContext.take();
        check("punct after delete fullwidth once",
              beforePop.empty() && filteredOnePop && onePopOut.empty() &&
                  state->moneyKeys == "3" &&
                  candidateText(inputContext, 0) == "叁元整",
              "out=" + onePopOut + " buffer=" + state->moneyKeys);

        // 数字后的 `.` 再打一次仍归缓冲；非数字后的 `.` 照旧走半角标点，
        // 证明标点规则本身没被金额通道改坏。
        const bool filteredSecondDot =
            press(engine, entry, inputContext, FcitxKey_period);
        const std::string secondDot = inputContext.take();
        const std::string bufferSecondDot = state->moneyKeys;
        press(engine, entry, inputContext,
              static_cast<FcitxKeySym>('A'));
        const std::string upperOut = inputContext.takeClient();
        press(engine, entry, inputContext, FcitxKey_period);
        const std::string letterDot = inputContext.take();
        check("punct next dot back to halfwidth",
              filteredSecondDot && secondDot.empty() &&
                  bufferSecondDot == "3." && upperOut == "3.A" &&
                  letterDot == ".",
              "buffer=" + bufferSecondDot + " upper=" + upperOut +
                  " letterDot=" + letterDot);

        // 5. 退格退空后窗口收起；随后新数字从空缓冲重来，没有残留档位。
        resetLine(engine, entry, inputContext);
        state = stateOf(inputContext);
        press(engine, entry, inputContext,
              static_cast<FcitxKeySym>('3'));
        press(engine, entry, inputContext, FcitxKey_period);
        press(engine, entry, inputContext, FcitxKey_BackSpace);
        inputContext.take();
        press(engine, entry, inputContext, FcitxKey_BackSpace);
        const std::string secondDeleteOut = inputContext.take();
        const bool closedAfterSecond = !candidateOpen(inputContext);
        check("punct second delete upgrades to session",
              secondDeleteOut.empty() && closedAfterSecond &&
                  state->moneyKeys.empty(),
              "out=" + secondDeleteOut +
                  " closed=" + flag(closedAfterSecond));

        // 删空之后新数字仍从空缓冲起：候选按新串算，不继承上一次。
        press(engine, entry, inputContext,
              static_cast<FcitxKeySym>('7'));
        const std::string freshBuffer = state->moneyKeys;
        const std::string freshCandidate = candidateText(inputContext, 0);
        press(engine, entry, inputContext, FcitxKey_period);
        const std::string freshDotOut = inputContext.take();
        check("punct session level keeps fullwidth",
              freshBuffer == "7" && freshCandidate == "柒元整" &&
                  state->moneyKeys == "7." && freshDotOut.empty(),
              "buffer=" + freshBuffer + " first=" + freshCandidate +
                  " after=" + state->moneyKeys + " out=" + freshDotOut);

        // 6. 逐键打 11.2424：数字进缓冲不即时上屏。Esc 先 flush 原样数字
        // 并记进尾巴；另一路选 1 上屏金额大写。两条都要断言。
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
        const std::string decimalBuffer = state->moneyKeys;
        const std::string decimalCandidate =
            candidateText(inputContext, 0);
        press(engine, entry, inputContext, FcitxKey_Escape);
        const std::string decimalFlushed = decimal + inputContext.takeClient();
        const std::string decimalTail = state->contextTail;

        // 同一条串按 1：上屏的是金额大写，不是原样数字。
        resetLine(engine, entry, inputContext);
        state = stateOf(inputContext);
        const std::string typedAgain = pressSequence(
            engine, entry, inputContext,
            {static_cast<FcitxKeySym>('1'), static_cast<FcitxKeySym>('1'),
             FcitxKey_period, static_cast<FcitxKeySym>('2'),
             static_cast<FcitxKeySym>('4'), static_cast<FcitxKeySym>('2'),
             static_cast<FcitxKeySym>('4')});
        const bool filteredSelect =
            press(engine, entry, inputContext, FcitxKey_1);
        const std::string selected = typedAgain + inputContext.takeClient();
        const std::string selectedBuffer = state->moneyKeys;
        check("punct seq decimal",
              decimal.empty() && decimalBuffer == "11.2424" &&
                  decimalCandidate == "壹拾壹元贰角肆分" &&
                  decimalFlushed == "11.2424" &&
                  decimalTail.find("11.2424") != std::string::npos &&
                  typedAgain.empty() && filteredSelect &&
                  selected == "壹拾壹元贰角肆分" && selectedBuffer.empty(),
              "cumulative=" + decimal + " buffer=" + decimalBuffer +
                  " first=" + decimalCandidate + " flushed=" + decimalFlushed +
                  " tail=" + decimalTail + " selected=" + selected +
                  " per-key=" + trace);

        // 6b. 空缓冲时数字后按 `,` `:` `;`：键先把数字 flush 给应用再走标点，
        // 尾巴以数字结尾，标点仍按数字场景出半角。三条都要断言。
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

        // 6c. 退格退空之后缓冲从空重来，再打 11.2424：Esc flush 仍原样，
        // 候选按新串算，不继承上一次的档位。
        resetLine(engine, entry, inputContext);
        state = stateOf(inputContext);
        press(engine, entry, inputContext,
              static_cast<FcitxKeySym>('3'));
        press(engine, entry, inputContext, FcitxKey_period);
        inputContext.takeClient();
        press(engine, entry, inputContext, FcitxKey_BackSpace);
        press(engine, entry, inputContext, FcitxKey_BackSpace);
        inputContext.takeClient();
        const std::string afterOnce = pressSequence(
            engine, entry, inputContext,
            {static_cast<FcitxKeySym>('1'), static_cast<FcitxKeySym>('1'),
             FcitxKey_period, static_cast<FcitxKeySym>('2'),
             static_cast<FcitxKeySym>('4'), static_cast<FcitxKeySym>('2'),
             static_cast<FcitxKeySym>('4')});
        const std::string afterOnceCandidate =
            candidateText(inputContext, 0);
        press(engine, entry, inputContext, FcitxKey_Escape);
        const std::string afterOnceFlushed = afterOnce + inputContext.takeClient();
        const bool afterOnceTail =
            state->contextTail.find("11.2424") != std::string::npos;
        check("punct seq decimal after once",
              afterOnce.empty() &&
                  afterOnceCandidate == "壹拾壹元贰角肆分" &&
                  afterOnceFlushed == "11.2424" && afterOnceTail,
              "cumulative=" + afterOnce +
                  " first=" + afterOnceCandidate +
                  " flushed=" + afterOnceFlushed +
                  " tail=" + state->contextTail);

        // 7. 汉字 + 数字 + `.`：汉字先上屏成尾巴，数字进缓冲，`.` 归小数
        // 不出句号；flush 后数字原样落地，再按 1 则上屏金额大写。
        resetLine(engine, entry, inputContext);
        state = stateOf(inputContext);
        const std::string cjkDigitWord =
            commitWord(engine, entry, inputContext, "jiage");
        press(engine, entry, inputContext,
              static_cast<FcitxKeySym>('3'));
        const std::string cjkDigitBefore = state->contextTail;
        press(engine, entry, inputContext, FcitxKey_period);
        const std::string cjkDigitOut = inputContext.take();
        const std::string cjkDigitBuffer = state->moneyKeys;
        const std::string cjkDigitCandidate = candidateText(inputContext, 0);
        press(engine, entry, inputContext, FcitxKey_Return);
        const std::string cjkDigitFlushed =
            cjkDigitOut + inputContext.takeClient();
        const std::string cjkDigitTail = state->contextTail;
        check("punct seq cjk-digit",
              cjkDigitWord == "价格" && cjkDigitBefore == "价格" &&
                  cjkDigitOut.empty() && cjkDigitBuffer == "3." &&
                  cjkDigitCandidate == "叁元整" &&
                  cjkDigitFlushed == "3." &&
                  cjkDigitTail.find("价格3") != std::string::npos,
              "word=" + cjkDigitWord + " prev=" + cjkDigitBefore +
                  " out=" + cjkDigitOut + " buffer=" + cjkDigitBuffer +
                  " first=" + cjkDigitCandidate + " flushed=" + cjkDigitFlushed +
                  " tail=" + cjkDigitTail);

        // 8. 中文尾巴后 `.` 仍全角。
        resetLine(engine, entry, inputContext);
        state = stateOf(inputContext);
        const std::string cjkWord =
            commitWord(engine, entry, inputContext, "zhongwen");
        press(engine, entry, inputContext, FcitxKey_period);
        const std::string cjkOut = inputContext.take();
        check("punct seq cjk", cjkWord == "中文" && cjkOut == "。",
              "word=" + cjkWord + " out=" + cjkOut);

        // 9. 金额缓冲里反复打 `.`：第二个 `.` 吞掉，缓冲保持合规；
        // 一个标点都没上屏，Esc 交回原样数字且尾巴是「3.」。
        resetLine(engine, entry, inputContext);
        state = stateOf(inputContext);
        press(engine, entry, inputContext,
              static_cast<FcitxKeySym>('3'));
        press(engine, entry, inputContext, FcitxKey_period);
        const bool filteredOnceFirst =
            press(engine, entry, inputContext, FcitxKey_period);
        const std::string onceFirst = inputContext.take();
        press(engine, entry, inputContext, FcitxKey_period);
        const std::string onceKeep = inputContext.take();
        const std::string onceBuffer = state->moneyKeys;
        press(engine, entry, inputContext, FcitxKey_Escape);
        const std::string onceFlushed =
            onceFirst + onceKeep + inputContext.take();
        check("punct once",
              filteredOnceFirst && onceFirst.empty() && onceKeep.empty() &&
                  onceBuffer == "3." && onceFlushed == "3." &&
                  state->contextTail == "3.",
              "first=" + onceFirst + " keep=" + onceKeep +
                  " buffer=" + onceBuffer + " flushed=" + onceFlushed +
                  " tail=" + state->contextTail);

        // 10. 数字通道按原样 flush：数字后跟 `:` 仍半角；同一会话里
        // 英文分号仍半角、中文分号仍全角——标点的场景判定没被金额通道改坏。
        resetLine(engine, entry, inputContext);
        state = stateOf(inputContext);
        press(engine, entry, inputContext,
              static_cast<FcitxKeySym>('3'));
        press(engine, entry, inputContext, FcitxKey_period);
        inputContext.takeClient();
        press(engine, entry, inputContext, FcitxKey_Escape);
        const std::string stickyDigit = inputContext.takeClient();
        const std::string stickyDigitTail = state->contextTail;
        typeWord(engine, entry, inputContext, "abc");
        press(engine, entry, inputContext, FcitxKey_Return);
        inputContext.take();
        press(engine, entry, inputContext, FcitxKey_colon);
        const std::string stickyLetter = inputContext.take();
        commitWord(engine, entry, inputContext, "zhongwen");
        press(engine, entry, inputContext, FcitxKey_semicolon);
        const std::string stickyCjk = inputContext.take();
        check("punct sticky scope",
              stickyDigit == "3." &&
                  stickyDigitTail.find("3.") != std::string::npos &&
                  stickyLetter == ":" && stickyCjk == "；",
              "digit=" + stickyDigit + " tail=" + stickyDigitTail +
                  " letter=" + stickyLetter + " cjk=" + stickyCjk);
    }
    // Engine 已析构：日志线程刷完并停掉。

    std::filesystem::remove_all(work);
    const int passed = gTotal - gFailures;
    std::printf("total=%d pass=%d fail=%d\n", gTotal, passed, gFailures);
    return gFailures == 0 ? 0 : 1;
}
