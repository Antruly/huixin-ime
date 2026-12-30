// huixin-key-probe：翻页到头、标点还原与 j/ 金额候选的引擎级断言。
// 起一个真实 Engine 与假输入框，只从 Engine::keyEvent 走：
//   翻到末页按 =、翻回首页按 -：键必须被吞掉，不上屏、不进 contextTail；
//   没有候选时同样两个键照常交给应用；
//   数字与小数点一律直通上屏，不再进旧的金额缓冲；
//   光标前是数字时打 j/ 弹三条金额候选，选 1 上屏大写。
// 不连输入法、不碰用户配置：XDG 目录都指向临时目录。
// 逐条打印 PASS / FAIL，末行 total=<n> pass=<n> fail=<n>。
// 退出码：0 全过，1 有失败。

#include "probe_engine.h"

#include "core/feedback.h"
#include "core/fullwidth.h"
#include "core/vmenu.h"

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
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

std::string flag(bool value) { return value ? "1" : "0"; }

/// 一把按键：engine.keyEvent 之后返回事件是否被输入法吞下。
/// 没被吞的键由宿主转发给客户端，探针里补上这一跳，
/// 数字、符号才会出现在 takeClient() 里。
bool press(probe::ProbeEngine &engine,
           probe::ProbeInputContext &inputContext, huixin::KeySym sym) {
    const bool filtered = engine.keyEvent(inputContext, sym);
    if (!filtered) {
        inputContext.forwardKey(sym);
    }
    return filtered;
}

void typeWord(probe::ProbeEngine &engine,
              probe::ProbeInputContext &inputContext,
              const std::string &letters) {
    for (const char letter : letters) {
        press(engine, inputContext, static_cast<huixin::KeySym>(letter));
    }
}

/// 取消当前缓冲，保证每组从空串起。
void clearBuffer(probe::ProbeEngine &engine,
                 probe::ProbeInputContext &inputContext) {
    press(engine, inputContext, probe::kKeyEscape);
}

probe::ProbeState *stateOf(probe::ProbeInputContext &inputContext) {
    return &inputContext.state;
}

bool endsWith(const std::string &text, char tail) {
    return !text.empty() && text.back() == tail;
}

std::string candidateText(probe::ProbeInputContext &inputContext, int index) {
    return inputContext.panel.textAt(index);
}

/// 候选窗是否开着。金额通道挨个退格，删空即收窗。
bool candidateOpen(probe::ProbeInputContext &inputContext) {
    return !inputContext.panel.empty();
}

/// 换行重起：清掉拼音缓冲、会话尾巴与还原档位。
void resetLine(probe::ProbeEngine &engine,
               probe::ProbeInputContext &inputContext) {
    clearBuffer(engine, inputContext);
    inputContext.take();
    inputContext.takeForwarded();
    if (probe::ProbeState *state = stateOf(inputContext)) {
        state->resetLogState();
    }
}

/// 逐键打一串按键，返回每键之后客户端看到的文本拼成的累计串。
/// trace 记下每键之后的尾巴（`1->11|.->11.`），失败时能看见尾巴到底记了什么。
std::string pressSequence(probe::ProbeEngine &engine,
                          probe::ProbeInputContext &inputContext,
                          std::initializer_list<huixin::KeySym> keys,
                          std::string *trace = nullptr) {
    std::string cumulative;
    for (const huixin::KeySym sym : keys) {
        press(engine, inputContext, sym);
        cumulative += inputContext.takeClient();
        if (trace) {
            if (!trace->empty()) {
                trace->push_back('|');
            }
            if (sym >= 0x21 && sym <= 0x7e) {
                trace->push_back(static_cast<char>(sym));
            } else {
                trace->append(sym == probe::kKeyBackSpace ? "<BS>" : "<key>");
            }
            trace->append("->");
            probe::ProbeState *state = stateOf(inputContext);
            trace->append(state ? state->contextTail : std::string());
        }
    }
    return cumulative;
}

/// 打一串拼音再按数字 1 选第一条，走真实的候选上屏路径。
std::string commitWord(probe::ProbeEngine &engine,
                       probe::ProbeInputContext &inputContext,
                       const std::string &letters) {
    typeWord(engine, inputContext, letters);
    press(engine, inputContext, static_cast<huixin::KeySym>('1'));
    return inputContext.take();
}

std::string readWholeFile(const std::filesystem::path &path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        return {};
    }
    return std::string((std::istreambuf_iterator<char>(in)),
                       std::istreambuf_iterator<char>());
}

std::vector<std::filesystem::path>
feedbackFiles(const std::filesystem::path &dir) {
    std::vector<std::filesystem::path> files;
    std::error_code ec;
    if (!std::filesystem::is_directory(dir, ec)) {
        return files;
    }
    for (const auto &entry :
         std::filesystem::directory_iterator(dir, ec)) {
        if (ec) {
            break;
        }
        std::error_code entryEc;
        if (!entry.is_regular_file(entryEc)) {
            continue;
        }
        const std::string name = entry.path().filename().string();
        if (name.rfind("feedback-", 0) == 0 &&
            name.size() > 5 &&
            name.compare(name.size() - 5, 5, ".json") == 0) {
            files.push_back(entry.path());
        }
    }
    return files;
}

bool containsText(const std::string &text, const std::string &needle) {
    return text.find(needle) != std::string::npos;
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

    {
        // 0. 空配置起 Engine：打 3. 透传字面，不出旧金额候选。
        {
            probe::ProbeEngine defaultEngine;
            probe::ProbeInputContext defaultContext;
            press(defaultEngine, defaultContext,
                  static_cast<huixin::KeySym>('3'));
            press(defaultEngine, defaultContext, probe::kKeyPeriod);
            const std::string literal = defaultContext.takeClientOrder();
            const std::string first = candidateText(defaultContext, 0);
            check("money default off passes 3.",
                  literal == "3." && first != "叁元整",
                  "out=" + literal + " first=" + first);
        }

        probe::ProbeEngine engine;
        probe::ProbeInputContext inputContext;

        probe::RawConfig raw;
        raw["PageSize"] = "5";
        raw["Punctuation"] = "True";
        raw["SmartPunctuation"] = "True";
        raw["Money"] = "True";
        engine.setConfig(raw);

        // 1. 翻到末页，再按 =：吞键，不上屏，不写尾巴。
        clearBuffer(engine, inputContext);
        typeWord(engine, inputContext, "ni");
        int guard = 0;
        while (!inputContext.panel.empty()) {
            if (!inputContext.panel.hasNext() || ++guard > 40) {
                break;
            }
            press(engine, inputContext, probe::kKeyEqual);
        }
        probe::ProbeState *state = stateOf(inputContext);
        const bool atLast = !inputContext.panel.hasNext();
        const std::string before = candidateText(inputContext, 0);
        const bool filteredLast =
            press(engine, inputContext, probe::kKeyEqual);
        const std::string leakedLast = inputContext.take();
        const std::string tailAfter = state ? state->contextTail : "";
        check("paging at_last hasNext=0", atLast,
              "hasNext=" + flag(inputContext.panel.hasNext()));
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
        while (!inputContext.panel.empty()) {
            if (!inputContext.panel.hasPrev() || ++guard > 40) {
                break;
            }
            const bool moved = press(engine, inputContext,
                                     probe::kKeyMinus);
            if (!moved) {
                break;
            }
        }
        const bool atFirst = !inputContext.panel.hasPrev();
        const std::string tailBeforeFirst = state ? state->contextTail : "";
        const bool filteredFirst =
            press(engine, inputContext, probe::kKeyMinus);
        const std::string leakedFirst = inputContext.take();
        const std::string tailAfterFirst = state ? state->contextTail : "";
        check("paging at_first hasPrev=0", atFirst,
              "hasPrev=" + flag(inputContext.panel.hasPrev()));
        check("paging at_first minus filtered", filteredFirst,
              "filtered=" + flag(filteredFirst));
        check("paging at_first no leak",
              leakedFirst.empty() && !endsWith(tailAfterFirst, '-'),
              "leak=" + leakedFirst + " tail=" + tailAfterFirst);
        check("paging at_first tail untouched",
              tailAfterFirst == tailBeforeFirst,
              "before=" + tailBeforeFirst + " after=" + tailAfterFirst);

        // 3. 没有候选列表时翻页键照常交给应用。
        clearBuffer(engine, inputContext);
        state->contextTail.clear();
        const bool filteredIdle =
            press(engine, inputContext, probe::kKeyEqual);
        const std::string leakedIdle = inputContext.take();
        check("paging no-candidates equal passed",
              !filteredIdle && leakedIdle.empty() &&
                  endsWith(state->contextTail, '='),
              "filtered=" + flag(filteredIdle) + " leak=" + leakedIdle +
                  " tail=" + state->contextTail);

        // 4. 数字与小数点直通：不再进金额缓冲，也没有金额候选。
        resetLine(engine, inputContext);
        state = stateOf(inputContext);
        inputContext.setSurroundingText("");
        state->contextTail.clear();
        state->restoreMarks.clear();
        state->punctPending = false;
        std::string digitTrace;
        const std::string literal = pressSequence(
            engine, inputContext,
            {static_cast<huixin::KeySym>('3'), probe::kKeyPeriod},
            &digitTrace);
        check("digits pass through",
              literal == "3." && !candidateOpen(inputContext) &&
                  !state->moneyJActive && state->contextTail == "3.",
              "out=" + literal + " tail=" + state->contextTail +
                  " per-key=" + digitTrace);

        // 5. 连续数字不被吞：打完 1231 立刻整串落到应用。
        resetLine(engine, inputContext);
        state = stateOf(inputContext);
        std::string digitFlow;
        const std::string allDigits = pressSequence(
            engine, inputContext,
            {static_cast<huixin::KeySym>('1'),
             static_cast<huixin::KeySym>('2'),
             static_cast<huixin::KeySym>('3'),
             static_cast<huixin::KeySym>('1')},
            &digitFlow);
        check("digits 1231 flow straight through",
              allDigits == "1231" && !candidateOpen(inputContext) &&
                  state->contextTail == "1231",
              "out=" + allDigits + " tail=" + state->contextTail +
                  " per-key=" + digitFlow);

        // 6. 数字后 `,` `:` `;`：标点仍按数字场景半角。
        resetLine(engine, inputContext);
        const std::string comma = pressSequence(
            engine, inputContext,
            {static_cast<huixin::KeySym>('1'), probe::kKeyComma});
        resetLine(engine, inputContext);
        const std::string colon = pressSequence(
            engine, inputContext,
            {static_cast<huixin::KeySym>('2'), probe::kKeyColon});
        resetLine(engine, inputContext);
        const std::string semi = pressSequence(
            engine, inputContext,
            {static_cast<huixin::KeySym>('3'), probe::kKeySemicolon});
        check("punct seq digit puncts",
              comma == "1," && colon == "2:" && semi == "3;",
              "comma=" + comma + " colon=" + colon + " semi=" + semi);

        // 7. 汉字 + 数字 + `.`：数字直通，`.` 仍按数字场景半角。
        resetLine(engine, inputContext);
        state = stateOf(inputContext);
        const std::string cjkDigitWord =
            commitWord(engine, inputContext, "jiage");
        const std::string cjkDigit = pressSequence(
            engine, inputContext,
            {static_cast<huixin::KeySym>('3'), probe::kKeyPeriod});
        check("punct seq cjk-digit",
              cjkDigitWord == "价格" && cjkDigit == "3." &&
                  state->contextTail.find("价格3.") != std::string::npos &&
                  !candidateOpen(inputContext),
              "word=" + cjkDigitWord + " out=" + cjkDigit +
                  " tail=" + state->contextTail);

        // 8. 中文尾巴后 `.` 仍全角。
        resetLine(engine, inputContext);
        const std::string cjkWord =
            commitWord(engine, inputContext, "zhongwen");
        press(engine, inputContext, probe::kKeyPeriod);
        const std::string cjkOut = inputContext.take();
        check("punct seq cjk", cjkWord == "中文" && cjkOut == "。",
              "word=" + cjkWord + " out=" + cjkOut);

        // 9. 连着打 `.`：都按数字场景半角直通，不吞键不改缓冲。
        resetLine(engine, inputContext);
        state = stateOf(inputContext);
        const std::string dots = pressSequence(
            engine, inputContext,
            {static_cast<huixin::KeySym>('3'), probe::kKeyPeriod,
             probe::kKeyPeriod, probe::kKeyPeriod});
        check("punct repeated dots pass through",
              dots == "3..." && !candidateOpen(inputContext) &&
                  state->contextTail == "3...",
              "out=" + dots + " tail=" + state->contextTail);

        // 10. 标点场景范围没被金额通道改坏：数字后冒号半角、英文半角、中文全角。
        resetLine(engine, inputContext);
        state = stateOf(inputContext);
        const std::string stickyDigit = pressSequence(
            engine, inputContext,
            {static_cast<huixin::KeySym>('3'), probe::kKeyPeriod,
             probe::kKeyColon});
        const std::string stickyDigitTail = state->contextTail;
        typeWord(engine, inputContext, "abc");
        press(engine, inputContext, probe::kKeyReturn);
        inputContext.take();
        press(engine, inputContext, probe::kKeyColon);
        const std::string stickyLetter = inputContext.take();
        commitWord(engine, inputContext, "zhongwen");
        press(engine, inputContext, probe::kKeySemicolon);
        const std::string stickyCjk = inputContext.take();
        check("punct sticky scope",
              stickyDigit == "3.:" &&
                  stickyDigitTail.find("3.:") != std::string::npos &&
                  stickyLetter == ":" && stickyCjk == "；",
              "digit=" + stickyDigit + " tail=" + stickyDigitTail +
                  " letter=" + stickyLetter + " cjk=" + stickyCjk);

        // 10b. j/ 金额候选：光标前 12.7，打 j/ 弹三条；
        // 选 1 上屏大写并清掉 preedit，不挂撤回。
        resetLine(engine, inputContext);
        state = stateOf(inputContext);
        inputContext.setSurroundingText("12.7");
        typeWord(engine, inputContext, "j");
        const bool moneyJFiltered =
            press(engine, inputContext, probe::kKeySlash);
        const std::string moneyPreedit = inputContext.panel.preedit();
        check("money-j trigger",
              moneyJFiltered && state->moneyJActive &&
                  moneyPreedit == "j/" &&
                  inputContext.panel.size() == 3 &&
                  candidateText(inputContext, 0) == "壹拾贰元柒角" &&
                  candidateText(inputContext, 1) == "¥12.70" &&
                  candidateText(inputContext, 2) ==
                      "人民币壹拾贰元柒角整",
              "preedit=" + moneyPreedit +
                  " size=" + std::to_string(inputContext.panel.size()) +
                  " first=" + candidateText(inputContext, 0));
        const bool moneyJCommit =
            press(engine, inputContext,
                  static_cast<huixin::KeySym>('1'));
        const std::string moneyJOut = inputContext.take();
        check("money-j commits upper",
              moneyJCommit && moneyJOut == "壹拾贰元柒角" &&
                  !state->moneyJActive && inputContext.panel.empty() &&
                  inputContext.panel.preedit().empty() &&
                  !state->hasLastCommit,
              "out=" + moneyJOut + " preedit=" +
                  inputContext.panel.preedit());

        // 10c. 尾部不是数字：j/ 不弹金额候选，/ 按普通输入给应用。
        resetLine(engine, inputContext);
        state = stateOf(inputContext);
        inputContext.setSurroundingText("abc");
        typeWord(engine, inputContext, "j");
        inputContext.takeClient();
        const bool moneyJNoTailFiltered =
            press(engine, inputContext, probe::kKeySlash);
        const std::string moneyJNoTailClient = inputContext.takeClient();
        check("money-j non-digit tail stays normal",
              !moneyJNoTailFiltered && !state->moneyJActive &&
                  inputContext.panel.preedit() != "j/" &&
                  moneyJNoTailClient == "/",
              "filtered=" + flag(moneyJNoTailFiltered) +
                  " preedit=" + inputContext.panel.preedit() +
                  " client=" + moneyJNoTailClient);
        press(engine, inputContext, probe::kKeyEscape);
        inputContext.take();
        inputContext.takeClient();
        inputContext.surroundingText = false;
        inputContext.surrounding.clear();

        // 11. v/ 快捷菜单：分类 5 项、颜文字、选词上屏、单 v 不进、Esc 与退格退出。
        huixin::KaomojiTable kaomoji;
        kaomoji.load(huixin::defaultKaomojiPath());
        const std::string firstKaomoji =
            kaomoji.texts().empty() ? std::string() : kaomoji.texts().front();

        // 单打 v：不进菜单，仍是拼音缓冲与拼音候选。
        resetLine(engine, inputContext);
        state = stateOf(inputContext);
        state->vmenu.reset();
        typeWord(engine, inputContext, "v");
        const bool vAloneInactive = !state->vmenu.active;
        const std::string vPreedit = inputContext.panel.preedit();
        const std::string vFirst = candidateText(inputContext, 0);
        const int vVisible = inputContext.panel.size();
        check("vmenu single v stays pinyin",
              vAloneInactive && vPreedit == "v" && vFirst != "颜文字" &&
                  vVisible >= 1,
              "active=" + flag(state->vmenu.active) + " preedit=" + vPreedit +
                  " visible=" + std::to_string(vVisible) + " first=" + vFirst);

        // v 再按 /：分类层 5 项，preedit 显示 v/。
        const bool slashFiltered =
            press(engine, inputContext, probe::kKeySlash);
        std::string labels;
        for (int i = 0; i < inputContext.panel.size(); ++i) {
            if (!labels.empty()) {
                labels += "/";
            }
            labels += candidateText(inputContext, i);
        }
        check("vmenu categories",
              slashFiltered && state->vmenu.active &&
                  !state->vmenu.entries &&
                  inputContext.panel.preedit() == "v/" &&
                  inputContext.panel.size() == 5 &&
                  labels == "颜文字/表情/特殊符号/短语/常用日期",
              "filtered=" + flag(slashFiltered) +
                  " active=" + flag(state->vmenu.active) +
                  " preedit=" + inputContext.panel.preedit() +
                  " labels=" + labels);

        // 选 1 进颜文字层：首条等于 kaomoji.tsv 第一行文本，每页按 PageSize。
        const bool categoryFiltered =
            press(engine, inputContext, static_cast<huixin::KeySym>('1'));
        const std::string kaomojiFirst = candidateText(inputContext, 0);
        const std::string kaomojiPreedit = inputContext.panel.preedit();
        check("vmenu kaomoji layer",
              categoryFiltered && state->vmenu.active &&
                  state->vmenu.entries && state->vmenu.category == 0 &&
                  !firstKaomoji.empty() && kaomojiFirst == firstKaomoji &&
                  kaomojiPreedit == "v/" && inputContext.panel.size() == 5,
              "first=" + kaomojiFirst + " expected=" + firstKaomoji +
                  " page=" + std::to_string(inputContext.panel.size()) +
                  " preedit=" + kaomojiPreedit);

        // - / = 翻页：下一页首条变化，翻回首页复原。
        const bool nextFiltered =
            press(engine, inputContext, probe::kKeyEqual);
        const std::string secondPageFirst = candidateText(inputContext, 0);
        const bool prevFiltered =
            press(engine, inputContext, probe::kKeyMinus);
        const std::string firstPageAgain = candidateText(inputContext, 0);
        check("vmenu paging",
              nextFiltered && prevFiltered && secondPageFirst != kaomojiFirst &&
                  firstPageAgain == kaomojiFirst,
              "page1_first=" + secondPageFirst + " back=" + firstPageAgain);

        // 再按 1：直接 commitString 第一条颜文字并退出菜单。
        const bool commitFiltered =
            press(engine, inputContext, static_cast<huixin::KeySym>('1'));
        const std::string committed = inputContext.take();
        check("vmenu commit",
              commitFiltered && committed == firstKaomoji &&
                  !state->vmenu.active && inputContext.panel.empty() &&
                  state->contextTail == firstKaomoji,
              "committed=" + committed + " active=" +
                  flag(state->vmenu.active) + " tail=" + state->contextTail);

        // Esc：分类层退出，清掉 v/ 与候选，键被吞掉。
        resetLine(engine, inputContext);
        state = stateOf(inputContext);
        state->vmenu.reset();
        typeWord(engine, inputContext, "v");
        press(engine, inputContext, probe::kKeySlash);
        const bool escExit = press(engine, inputContext, probe::kKeyEscape);
        check("vmenu esc exit",
              escExit && !state->vmenu.active && inputContext.panel.empty() &&
                  inputContext.panel.preedit().empty(),
              "filtered=" + flag(escExit) + " active=" +
                  flag(state->vmenu.active) +
                  " preedit=" + inputContext.panel.preedit());

        // Esc：条目层先退回分类层，再退出。
        resetLine(engine, inputContext);
        state = stateOf(inputContext);
        state->vmenu.reset();
        typeWord(engine, inputContext, "v");
        press(engine, inputContext, probe::kKeySlash);
        press(engine, inputContext, static_cast<huixin::KeySym>('1'));
        const bool escLayer = press(engine, inputContext, probe::kKeyEscape);
        const bool backToCategories =
            state->vmenu.active && !state->vmenu.entries &&
            inputContext.panel.preedit() == "v/" &&
            candidateText(inputContext, 0) == "颜文字" &&
            inputContext.panel.size() == 5;
        const bool escAgain =
            press(engine, inputContext, probe::kKeyEscape);
        check("vmenu esc backs a layer",
              escLayer && backToCategories && escAgain &&
                  !state->vmenu.active && inputContext.panel.empty(),
              "layer_ok=" + flag(backToCategories) + " exit_active=" +
                  flag(state->vmenu.active));

        // 退格逐步删 v/：先回拼音 v，再删空退出，第三次交还应用。
        resetLine(engine, inputContext);
        state = stateOf(inputContext);
        state->vmenu.reset();
        typeWord(engine, inputContext, "v");
        press(engine, inputContext, probe::kKeySlash);
        const bool bsFirst =
            press(engine, inputContext, probe::kKeyBackSpace);
        const std::string afterFirst = inputContext.panel.preedit();
        const bool firstLeftMenu = !state->vmenu.active;
        const bool bsSecond =
            press(engine, inputContext, probe::kKeyBackSpace);
        const std::string afterSecond = inputContext.panel.preedit();
        const bool emptyPanel = inputContext.panel.empty();
        const bool bsThird =
            press(engine, inputContext, probe::kKeyBackSpace);
        check("vmenu backspace clears v/",
              bsFirst && firstLeftMenu && afterFirst == "v" && bsSecond &&
                  afterSecond.empty() && emptyPanel && !bsThird,
              "first=" + afterFirst + " second=" + afterSecond +
                  " empty=" + flag(emptyPanel) +
                  " third_filtered=" + flag(bsThird));

        // 密码框照常可用：不写日志，不碰学习，上屏到当前输入框。
        probe::ProbeInputContext passwordContext;
        passwordContext.password = true;
        typeWord(engine, passwordContext, "v");
        press(engine, passwordContext, probe::kKeySlash);
        press(engine, passwordContext,
              static_cast<huixin::KeySym>('1'));
        press(engine, passwordContext,
              static_cast<huixin::KeySym>('1'));
        const std::string passwordOut = passwordContext.take();
        check("vmenu password works",
              passwordOut == firstKaomoji &&
                  !passwordContext.state.vmenu.active,
              "committed=" + passwordOut);

        // v/ → 4 短语：phrases.txt 不存在时表未启用，条目为空但不能崩。
        const std::filesystem::path phrasePath =
            configHome / "huixin" / "phrases.txt";
        std::error_code removeEc;
        std::filesystem::remove(phrasePath, removeEc);
        engine.refreshPhrases();
        const auto openVMenu = [&] {
            resetLine(engine, inputContext);
            state = stateOf(inputContext);
            state->vmenu.reset();
            typeWord(engine, inputContext, "v");
            press(engine, inputContext, probe::kKeySlash);
        };
        openVMenu();
        press(engine, inputContext, static_cast<huixin::KeySym>('4'));
        const bool absentLayer =
            state->vmenu.active && state->vmenu.entries &&
            state->vmenu.category == 3 && inputContext.panel.empty() &&
            inputContext.panel.size() == 0 &&
            inputContext.panel.preedit() == "v/";
        const bool absentPaging =
            press(engine, inputContext, probe::kKeyEqual) &&
            press(engine, inputContext, probe::kKeyMinus);
        const bool absentDigit =
            press(engine, inputContext, static_cast<huixin::KeySym>('1'));
        const std::string absentOut = inputContext.take();
        const bool absentBack =
            press(engine, inputContext, probe::kKeyEscape) &&
            state->vmenu.active && !state->vmenu.entries &&
            inputContext.panel.size() == 5 &&
            candidateText(inputContext, 0) == "颜文字";
        const bool absentExit =
            press(engine, inputContext, probe::kKeyEscape) &&
            !state->vmenu.active && inputContext.panel.empty();
        check("vmenu phrases missing table",
              absentLayer && absentPaging && absentDigit &&
                  absentOut.empty() && absentBack && absentExit,
              "layer=" + flag(absentLayer) +
                  " paging=" + flag(absentPaging) +
                  " digit=" + flag(absentDigit) +
                  " out=" + absentOut + " back=" + flag(absentBack) +
                  " exit=" + flag(absentExit));

        // v/ → 4 短语：phrases.txt 是空文件，表启用但 0 条，同样不能崩。
        std::filesystem::create_directories(phrasePath.parent_path());
        {
            std::ofstream out(phrasePath,
                              std::ios::binary | std::ios::trunc);
        }
        engine.refreshPhrases();
        openVMenu();
        press(engine, inputContext, static_cast<huixin::KeySym>('4'));
        const bool emptyLayer =
            state->vmenu.active && state->vmenu.entries &&
            state->vmenu.category == 3 && inputContext.panel.empty() &&
            inputContext.panel.preedit() == "v/";
        const bool emptyDigit =
            press(engine, inputContext, static_cast<huixin::KeySym>('1'));
        const bool emptyPaging =
            press(engine, inputContext, probe::kKeyEqual) &&
            press(engine, inputContext, probe::kKeyMinus);
        const std::string emptyOut = inputContext.take();
        const bool emptyBack =
            press(engine, inputContext, probe::kKeyEscape) &&
            state->vmenu.active && !state->vmenu.entries &&
            inputContext.panel.size() == 5;
        const bool emptyExit =
            press(engine, inputContext, probe::kKeyEscape) &&
            !state->vmenu.active && inputContext.panel.empty();
        check("vmenu phrases empty file",
              emptyLayer && emptyDigit && emptyPaging &&
                  emptyOut.empty() && emptyBack && emptyExit,
              "layer=" + flag(emptyLayer) +
                  " digit=" + flag(emptyDigit) +
                  " paging=" + flag(emptyPaging) +
                  " out=" + emptyOut + " back=" + flag(emptyBack) +
                  " exit=" + flag(emptyExit));

        // v/ → 4 短语：有 7 条时按 PageSize 分页，翻页后仍能选中上屏。
        {
            std::ofstream out(phrasePath,
                              std::ios::binary | std::ios::trunc);
            out << "dz\t短语一\n"
                   "dz\t短语二\n"
                   "dz\t短语三\n"
                   "dz\t短语四\n"
                   "dz\t短语五\n"
                   "dz\t短语六\n"
                   "dz\t短语七\n";
        }
        engine.refreshPhrases();
        openVMenu();
        press(engine, inputContext, static_cast<huixin::KeySym>('4'));
        const bool phrasesPage1 =
            state->vmenu.active && state->vmenu.entries &&
            state->vmenu.category == 3 && inputContext.panel.size() == 5 &&
            candidateText(inputContext, 0) == "短语一" &&
            inputContext.panel.preedit() == "v/";
        press(engine, inputContext, probe::kKeyEqual);
        const std::string phrasesPage2First = candidateText(inputContext, 0);
        const bool phrasesPage2 = inputContext.panel.size() == 2 &&
                                  phrasesPage2First == "短语六";
        press(engine, inputContext, static_cast<huixin::KeySym>('1'));
        const std::string phrasesCommitted = inputContext.take();
        const bool phrasesCommit =
            phrasesCommitted == "短语六" && !state->vmenu.active &&
            inputContext.panel.empty() &&
            state->contextTail == "短语六";
        check("vmenu phrases paging and commit",
              phrasesPage1 && phrasesPage2 && phrasesCommit,
              "page1=" + flag(phrasesPage1) +
                  " page2_first=" + phrasesPage2First +
                  " size2=" +
                  std::to_string(phrasesPage2 ? 2 : -1) +
                  " committed=" + phrasesCommitted +
                  " tail=" + state->contextTail);

        // v/ → 5 常用日期：4 条（明天 / 后天各两种写法），翻页与选中不崩。
        const auto looksIsoDate = [](const std::string &text) {
            return text.size() == 10 && text[4] == '-' && text[7] == '-';
        };
        const auto looksCnDate = [](const std::string &text) {
            return text.find("月") != std::string::npos &&
                   text.find("日") != std::string::npos;
        };
        openVMenu();
        press(engine, inputContext, static_cast<huixin::KeySym>('5'));
        const std::string date0 = candidateText(inputContext, 0);
        const std::string date1 = candidateText(inputContext, 1);
        const std::string date2 = candidateText(inputContext, 2);
        const std::string date3 = candidateText(inputContext, 3);
        const bool dateLayer =
            state->vmenu.active && state->vmenu.entries &&
            state->vmenu.category == 4 && inputContext.panel.size() == 4 &&
            inputContext.panel.preedit() == "v/" && looksIsoDate(date0) &&
            looksCnDate(date1) && looksIsoDate(date2) &&
            looksCnDate(date3) && date0 != date2 && date1 != date3;
        const bool datePaging =
            press(engine, inputContext, probe::kKeyEqual) &&
            press(engine, inputContext, probe::kKeyMinus);
        press(engine, inputContext, static_cast<huixin::KeySym>('1'));
        const std::string dateCommitted = inputContext.take();
        const bool dateCommit =
            dateCommitted == date0 && !state->vmenu.active &&
            inputContext.panel.empty() &&
            state->contextTail == date0;
        openVMenu();
        press(engine, inputContext, static_cast<huixin::KeySym>('5'));
        press(engine, inputContext, static_cast<huixin::KeySym>('2'));
        const std::string dateCommitted2 = inputContext.take();
        const bool dateCommit2 =
            dateCommitted2 == date1 && !state->vmenu.active &&
            state->contextTail == date1;
        check("vmenu dates layer and commit",
              dateLayer && datePaging && dateCommit && dateCommit2,
              "layer=" + flag(dateLayer) + " dates=" + date0 + "/" + date1 +
                  "/" + date2 + "/" + date3 +
                  " paging=" + flag(datePaging) +
                  " committed=" + dateCommitted + "/" + dateCommitted2);

        // ---- B345 h/ 帮助菜单与反馈标记 ----
        const std::filesystem::path feedbackDir =
            dataHome / "huixin" / "feedback";
        resetLine(engine, inputContext);
        state = stateOf(inputContext);
        state->helpMenu.reset();
        inputContext.setSurroundingText("甲乙丙丁", 6);

        // 单打 h：不进帮助菜单，仍是拼音缓冲与候选。
        typeWord(engine, inputContext, "h");
        const bool helpAloneInactive = !state->helpMenu.active;
        const std::string helpH = inputContext.panel.preedit();
        check("helpmenu single h stays pinyin",
              helpAloneInactive && helpH == "h" &&
                  state->session()->keys() == "h" &&
                  !inputContext.panel.empty() &&
                  candidateText(inputContext, 0) != "标记上下文",
              "active=" + flag(state->helpMenu.active) +
                  " preedit=" + helpH);

        // 再按 /：吞键、进菜单、preedit=h/、候选只有一条「标记上下文」。
        const std::string tailBeforeHelp = state->contextTail;
        const bool helpSlashFiltered =
            press(engine, inputContext, probe::kKeySlash);
        const std::string helpSlashLeak = inputContext.takeClient();
        const std::string helpPreedit = inputContext.panel.preedit();
        check("helpmenu h/ opens",
              helpSlashFiltered && state->helpMenu.active &&
                  helpPreedit == "h/" &&
                  inputContext.panel.size() == 1 &&
                  candidateText(inputContext, 0) == "标记上下文" &&
                  helpSlashLeak.empty() &&
                  state->contextTail == tailBeforeHelp &&
                  state->session()->keys().empty(),
              "filtered=" + flag(helpSlashFiltered) +
                  " active=" + flag(state->helpMenu.active) +
                  " preedit=" + helpPreedit +
                  " size=" + std::to_string(inputContext.panel.size()) +
                  " first=" + candidateText(inputContext, 0) +
                  " leak=" + helpSlashLeak);

        // 菜单里其它键一律吞掉，不动缓冲。
        const bool helpOtherFiltered =
            press(engine, inputContext, static_cast<huixin::KeySym>('a'));
        const std::string helpOtherLeak = inputContext.takeClient();
        check("helpmenu other key swallowed",
              helpOtherFiltered && state->helpMenu.active &&
                  inputContext.panel.preedit() == "h/" &&
                  helpOtherLeak.empty() &&
                  state->session()->keys().empty(),
              "filtered=" + flag(helpOtherFiltered) +
                  " leak=" + helpOtherLeak);

        // 选 1：执行标记，菜单关闭，不上屏、不动尾巴、不写学习。
        const bool helpMarkFiltered =
            press(engine, inputContext, static_cast<huixin::KeySym>('1'));
        const std::string helpMarkLeak = inputContext.takeClient();
        const auto filesAfterMark = feedbackFiles(feedbackDir);
        const std::string markJson =
            filesAfterMark.empty() ? std::string()
                                   : readWholeFile(filesAfterMark.front());
        check("helpmenu mark closes without commit",
              helpMarkFiltered && !state->helpMenu.active &&
                  inputContext.panel.empty() && helpMarkLeak.empty() &&
                  state->contextTail == tailBeforeHelp &&
                  state->session()->keys().empty(),
              "filtered=" + flag(helpMarkFiltered) +
                  " active=" + flag(state->helpMenu.active) +
                  " leak=" + helpMarkLeak +
                  " tail=" + state->contextTail);
        check("helpmenu mark writes feedback json",
              filesAfterMark.size() == 1 &&
                  containsText(markJson, "\"schema\":1") &&
                  containsText(markJson, "\"status\":\"collecting\"") &&
                  containsText(markJson, "\"followup_target\":10") &&
                  containsText(markJson, "\"app\":\"probe\"") &&
                  containsText(markJson,
                               "\"context\":{\"before\":\"甲乙\",\"after\":\"丙丁\"}") &&
                  containsText(markJson, "\"recent\":["),
              "files=" + std::to_string(filesAfterMark.size()) +
                  " path=" +
                  (filesAfterMark.empty()
                       ? std::string()
                       : filesAfterMark.front().string()));

        // 后续上屏 5 次「中文」= 10 个汉字，状态收尾为 complete。
        inputContext.surroundingText = false;
        inputContext.surrounding.clear();
        std::string followOutput;
        for (int i = 0; i < 5; ++i) {
            resetLine(engine, inputContext);
            state = stateOf(inputContext);
            followOutput += commitWord(engine, inputContext, "zhongwen");
        }
        const std::string completeJson =
            filesAfterMark.empty() ? std::string()
                                   : readWholeFile(filesAfterMark.front());
        check("helpmenu followup 10 chars complete",
              followOutput == "中文中文中文中文中文" &&
                  containsText(completeJson, "\"status\":\"complete\"") &&
                  containsText(completeJson, "\"followup_chars\":10") &&
                  !containsText(completeJson, "\"completed_at\":\"\"") &&
                  containsText(completeJson, "\"followup\":[{") &&
                  containsText(completeJson, "\"text\":\"中文\""),
              "out=" + followOutput +
                  " path=" +
                  (filesAfterMark.empty()
                       ? std::string()
                       : filesAfterMark.front().string()));

        // Esc：关闭菜单并清空。
        resetLine(engine, inputContext);
        state = stateOf(inputContext);
        state->helpMenu.reset();
        typeWord(engine, inputContext, "h");
        press(engine, inputContext, probe::kKeySlash);
        const bool helpEscFiltered =
            press(engine, inputContext, probe::kKeyEscape);
        check("helpmenu esc clears",
              helpEscFiltered && !state->helpMenu.active &&
                  inputContext.panel.empty() &&
                  inputContext.panel.preedit().empty() &&
                  state->session()->keys().empty(),
              "filtered=" + flag(helpEscFiltered) +
                  " active=" + flag(state->helpMenu.active) +
                  " preedit=" + inputContext.panel.preedit());

        // Backspace：删掉 /，回到拼音缓冲 h，菜单关闭。
        resetLine(engine, inputContext);
        state = stateOf(inputContext);
        state->helpMenu.reset();
        typeWord(engine, inputContext, "h");
        press(engine, inputContext, probe::kKeySlash);
        const bool helpBsFiltered =
            press(engine, inputContext, probe::kKeyBackSpace);
        const std::string helpBsPreedit = inputContext.panel.preedit();
        check("helpmenu backspace returns to h",
              helpBsFiltered && !state->helpMenu.active &&
                  helpBsPreedit == "h" &&
                  state->session()->keys() == "h" &&
                  !inputContext.panel.empty(),
              "filtered=" + flag(helpBsFiltered) +
                  " active=" + flag(state->helpMenu.active) +
                  " preedit=" + helpBsPreedit +
                  " keys=" + state->session()->keys());
        check("helpmenu esc/backspace add no mark",
              feedbackFiles(feedbackDir).size() == 1,
              "files=" +
                  std::to_string(feedbackFiles(feedbackDir).size()));
        resetLine(engine, inputContext);

        // B348：客户端不提供 surroundingText 时，用本会话最近上屏的尾巴兜底。
        {
            resetLine(engine, inputContext);
            state = stateOf(inputContext);
            state->helpMenu.reset();
            inputContext.surroundingText = false;
            inputContext.surrounding.clear();
            std::string longTail;
            for (int i = 0; i < 45; ++i) {
                longTail += "甲";
            }
            state->contextTail = longTail;
            const std::string expectedBefore =
                huixin::utf8Tail(longTail, 40);
            typeWord(engine, inputContext, "h");
            const bool slashOk =
                press(engine, inputContext, probe::kKeySlash);
            const bool markOk = press(
                engine, inputContext, static_cast<huixin::KeySym>('1'));
            inputContext.takeClient();
            const auto files = feedbackFiles(feedbackDir);
            bool fallbackOk = false;
            for (const auto &file : files) {
                const std::string json = readWholeFile(file);
                if (containsText(json,
                                 "\"before\":\"" + expectedBefore + "\"") &&
                    containsText(json, "\"after\":\"\"")) {
                    fallbackOk = true;
                }
            }
            check("helpmenu fallback context from tail",
                  slashOk && markOk && files.size() == 2 && fallbackOk,
                  "files=" + std::to_string(files.size()) +
                      " before_bytes=" +
                      std::to_string(expectedBefore.size()));
            resetLine(engine, inputContext);
        }

        // B318 全角模式：toggle 后 abc/123/标点直接上全角，切回恢复拼音。
        resetLine(engine, inputContext);
        state = stateOf(inputContext);
        engine.toggleFullwidth();
        const std::string fullwidthOn = pressSequence(
            engine, inputContext,
            {static_cast<huixin::KeySym>('a'),
             static_cast<huixin::KeySym>('b'),
             static_cast<huixin::KeySym>('c'),
             static_cast<huixin::KeySym>('1'),
             static_cast<huixin::KeySym>('2'),
             static_cast<huixin::KeySym>('3'),
             static_cast<huixin::KeySym>('!')});
        const bool fullwidthOnOk =
            engine.fullwidth() && fullwidthOn == "ａｂｃ１２３！" &&
            state->session()->empty() && inputContext.panel.empty();
        engine.toggleFullwidth();
        state = stateOf(inputContext);
        typeWord(engine, inputContext, "ni");
        const bool fullwidthOffOk =
            !engine.fullwidth() && state->session()->keys() == "ni" &&
            inputContext.take().empty();
        check("fullwidth toggle abc/123",
              fullwidthOnOk && fullwidthOffOk,
              "on=" + fullwidthOn + " on_ok=" + flag(fullwidthOnOk) +
                  " off_ok=" + flag(fullwidthOffOk) +
                  " keys=" + state->session()->keys());
        check("fullwidth text helper",
              huixin::toFullwidth("a1 !") == "ａ１　！" &&
                  huixin::toFullwidth("中文") == "中文",
              "out=" + huixin::toFullwidth("a1 !"));
        resetLine(engine, inputContext);

        // B343：Delete 撤销学习后候选带 ´，翻页找到它再按数字键仍能上屏。
        {
            probe::ProbeEngine undoEngine;
            probe::RawConfig undoConfig;
            undoConfig["PageSize"] = "5";
            undoConfig["Learning"] = "True";
            undoEngine.setConfig(undoConfig);
            probe::ProbeInputContext undoContext;
            auto undoCase = [&](const std::string &keys) {
                undoContext = probe::ProbeInputContext{};
                typeWord(undoEngine, undoContext, keys);
                const std::string deleted =
                    candidateText(undoContext, 0);
                const bool deleteFiltered = press(
                    undoEngine, undoContext, probe::kKeyDelete);
                bool found = false;
                int local = -1;
                std::string foundLabel;
                std::string foundText;
                int guard = 0;
                while (!undoContext.panel.empty() && guard++ < 100) {
                    for (int i = 0; i < undoContext.panel.size(); ++i) {
                        if (undoContext.panel.labelAt(i).find(
                                "\xC2\xB4") != std::string::npos) {
                            found = true;
                            local = i;
                            foundLabel =
                                undoContext.panel.labelAt(i);
                            foundText =
                                undoContext.panel.textAt(i);
                            break;
                        }
                    }
                    if (found || !undoContext.panel.hasNext()) {
                        break;
                    }
                    press(undoEngine, undoContext, probe::kKeyEqual);
                }
                std::string committed;
                if (found) {
                    press(undoEngine, undoContext,
                          static_cast<huixin::KeySym>('1' + local));
                    committed = undoContext.take();
                }
                resetLine(undoEngine, undoContext);
                return deleteFiltered && !deleted.empty() && found &&
                       foundText == deleted && committed == deleted &&
                       undoContext.panel.empty() &&
                       undoContext.state.session()->keys().empty()
                           ? std::string("ok")
                           : std::string("fail") + " deleted=" + deleted +
                                 " found=" + flag(found) +
                                 " label=" + foundLabel +
                                 " got=" + committed;
            };
            const std::string shiResult = undoCase("shi");
            const std::string zgResult = undoCase("zg");
            check("undo mark candidate pages and selects by digit",
                  shiResult == "ok" && zgResult == "ok",
                  "shi=" + shiResult + " zg=" + zgResult);
        }
    }
    // Engine 已析构：日志线程刷完并停掉。

    std::filesystem::remove_all(work);
    const int passed = gTotal - gFailures;
    std::printf("total=%d pass=%d fail=%d\n", gTotal, passed, gFailures);
    return gFailures == 0 ? 0 : 1;
}
