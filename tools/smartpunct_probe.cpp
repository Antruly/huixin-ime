// huixin-smartpunct-probe：情境标点的离线断言。
// 只构造 core 的 Key 与内存里的上文，不接输入法、不读文件。
// 输出固定前缀，便于 grep：
//   smart: prev=3 key=. out=. ok=1
//   smart: digit=3 key=: out=: ok=1
//   smart: scenario prev=HTTP key=: name=term:: ok=1
//   smart: backspaced=1 prev=3 key=. out=。 ok=1
//   smart: off prev=3 key=. out=。 ok=1
// 末行 total=<n> pass=<n> fail=<n>。

#include "core/config.h"
#include "core/punctuation.h"

#include <chrono>
#include <cstdio>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>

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

/// 会话里记还原档位，和线上 State 共用 src/ 的同一份实现。
struct Session {
    bool smart = true;
    std::unordered_map<std::string, huixin::RestoreMark> marks;
    std::chrono::steady_clock::time_point now =
        std::chrono::steady_clock::now();

    std::string scenario(const huixin::Key &key, std::string_view previous) const {
        return smart ? huixin::punctuationScenario(key, previous)
                     : std::string();
    }

    /// 退格删掉刚上屏的标点。halfWidth 表示删的是半角标点。
    /// 判定层只认「删的是不是全角」，所以这里取反传进去。
    void backspace(const huixin::Key &key, std::string_view previous,
                   bool halfWidth = true) {
        huixin::notePunctuationDelete(marks, scenario(key, previous),
                                      !halfWidth, now);
    }

    void advance(std::chrono::seconds seconds) { now += seconds; }

    /// 按引擎的顺序记一次删除：场景是按键当时算的，不是删除时按新尾巴
    /// 重算（删掉 `。` 之后尾巴已经不以标点结尾了）。
    void backspaceScenario(std::string_view name, bool halfWidth) {
        huixin::notePunctuationDelete(marks, name, !halfWidth, now);
    }

    std::string press(const huixin::Key &key, std::string_view previous) {
        huixin::PunctuationContext context;
        context.previous = previous;
        context.smart = smart;
        const std::string name = scenario(key, previous);
        context.preferFullWidth =
            huixin::takeRestoreLevel(marks, name) !=
            huixin::RestoreLevel::None;
        const auto hit = huixin::punctuationForKey(key, false, context);
        return hit ? hit->text : std::string("<none>");
    }

    /// surroundingText 可见行版的按键：行级代码判定走这条。
    std::string pressLine(const huixin::Key &key, std::string_view previous,
                          std::string_view line, bool hasLine = true) {
        huixin::PunctuationContext context;
        context.previous = previous;
        context.line = line;
        context.hasLine = hasLine;
        context.smart = smart;
        const auto hit = huixin::punctuationForKey(key, false, context);
        return hit ? hit->text : std::string("<none>");
    }
};

struct KeyName {
    const char *name;
    huixin::KeySym sym;
};

constexpr KeyName kKeys[] = {
    {".", huixin::kSymPeriod},
    {",", huixin::kSymComma},
    {";", huixin::kSymSemicolon},
    {":", huixin::kSymColon},
    {"?", huixin::kSymQuestion},
    {"!", huixin::kSymExclam},
    {"(", huixin::kSymParenLeft},
};

huixin::KeySym symOf(std::string_view name) {
    for (const auto &item : kKeys) {
        if (name == item.name) {
            return item.sym;
        }
    }
    // 字母、数字直接用 ASCII 当 keysym，序列断言用它逐字追加。
    if (name.size() == 1) {
        const unsigned char ch = static_cast<unsigned char>(name[0]);
        if (ch >= 0x21 && ch <= 0x7e) {
            return static_cast<huixin::KeySym>(ch);
        }
    }
    return huixin::kSymNone;
}

/// 一次断言：给上文与键，要得到的输出。
void expect(const std::string &label, std::string_view previous,
            std::string_view keyName, std::string_view want,
            Session &session) {
    const huixin::Key key(symOf(keyName));
    const std::string out = session.press(key, previous);
    const std::string prefix =
        label.empty() ? std::string() : " " + label;
    report("smart:" + prefix + " prev=" + std::string(previous) + " key=" +
               std::string(keyName) + " out=" + out,
           out == want);
}

/// 数字尾巴的断言：输出固定为 `smart: digit=<上文> key=<键> out=<输出>`，
/// 和任务单里的逐条格式一致。
void expectDigit(std::string_view previous, std::string_view keyName,
                 std::string_view want, Session &session) {
    const huixin::Key key(symOf(keyName));
    const std::string out = session.press(key, previous);
    report("smart: digit=" + std::string(previous) + " key=" +
               std::string(keyName) + " out=" + out,
           out == want);
}

/// 场景名断言：看判定落进哪一组，而不是只看输出。
void expectScenario(std::string_view previous, std::string_view keyName,
                    std::string_view want, Session &session) {
    const std::string name = session.scenario(huixin::Key(symOf(keyName)),
                                              previous);
    report("smart: scenario prev=" + std::string(previous) + " key=" +
               std::string(keyName) + " name=" +
               (name.empty() ? "<none>" : name),
           name == want);
}

/// 行级代码判定的断言：给 surroundingText 的可见行、尾巴与键，要得到的输出。
/// line 为空表示客户端没给 surroundingText，走退化路径。
void expectLine(const std::string &prefix, std::string_view line,
                std::string_view keyName, std::string_view want,
                Session &session, std::string_view previous = "") {
    const huixin::Key key(symOf(keyName));
    const std::string out =
        session.pressLine(key, previous, line, !line.empty());
    report(prefix + " line=" + std::string(line) + " key=" +
               std::string(keyName) + " out=" + out,
           out == want);
}

} // namespace

int main() {
    huixin::CoreConfig config;
    report(std::string("smart: config=default value=") +
               (config.SmartPunctuation.value() ? "true" : "false"),
           config.SmartPunctuation.value());

    Session session;
    // 数字后面：小数点和千分位都半角。
    expect("", "3", ".", ".", session);
    expect("", "3.14", ".", ".", session);
    expect("", "1", ",", ",", session);
    expect("", "42", "?", "？", session);
    // 英文后面：只认 ; , . :，其它标点不激进。
    expect("", "abc", ";", ";", session);
    expect("", "abc", ",", ",", session);
    expect("", "abc", ".", ".", session);
    expect("", "abc", ":", ":", session);
    expect("", "abc", "?", "？", session);
    expect("", "abc", "!", "！", session);
    // 末尾是中文、标点、空白：一律全角。
    expect("", "中文", ",", "，", session);
    expect("", "中文abc,", ";", "；", session);
    expect("", "abc ", ".", "。", session);
    // 协议头后面接冒号半角。
    expect("", "http", ":", ":", session);
    expect("", "https", ":", ":", session);
    expect("", "ws", ":", ":", session);
    expect("", "wss", ":", ":", session);
    expect("", "http", "?", "？", session);
    // URL 里：. : ? 都半角，空白之后退出 URL。
    expect("", "http://example", ".", ".", session);
    expect("", "https://a.com/x", ".", ".", session);
    expect("", "http://example.com/a", "?", "?", session);
    expect("", "http://example.com/a?b=1&c", ":", ":", session);
    expect("", "http://example.com 然后", ".", "。", session);
    expect("", "http://example.com 然后", "?", "？", session);
    expect("", "http://example.com ", "?", "？", session);
    // 中文标点开关关着时情境标点不生效。
    {
        Session off;
        off.smart = false;
        expect("off", "3", ".", "。", off);
        expect("off", "abc", ";", "；", off);
        expect("off", "https", ":", "：", off);
    }

    // 数字后面 `:` `;`：时间里、编号里都半角。`.` 是回归，不许变。
    // 纯 ASCII 尾巴本来就被 b21 的行级判定覆盖；这里同时压上中文前缀，
    // 行级判定不发声，走的就是本轮的 digit 分支。
    {
        Session digit;
        expectDigit("3", ":", ":", digit);
        expectDigit("3", ";", ";", digit);
        expectDigit("3", ".", ".", digit);
        expectDigit("3", ",", ",", digit);
        // 多位数字与汉字前缀：行级判定不发声时全看尾巴。
        expect("", "11", ".", ".", digit);
        expect("", "中文3", ".", ".", digit);
        // 刚上屏过小数点：尾巴是 `3.`，再打一次仍是数字场景。
        expect("", "3.", ".", ".", digit);
        expectScenario("3.", ".", "digit:.", digit);
        // 场景仍叫 `digit:`，退格还原按同一个键记。
        expectScenario("3", ":", "digit::", digit);
        // 行里有汉字：b21 的行级判定不发声，只有 digit 分支能判半角。
        expect("", "中文3", ":", ":", digit);
        expect("", "中文3", ";", ";", digit);
        expectScenario("中文3", ":", "digit::", digit);
    }
    {
        Session cjkDigit;
        expectLine("cjk:", "价格 3", ":", ":", cjkDigit, "价格 3");
        expectLine("cjk:", "12:30 的 5", ";", ";", cjkDigit, "12:30 的 5");
        // 汉字尾巴后冒号仍全角。
        expectLine("cjk:", "价格", ":", "：", cjkDigit, "价格");
    }
    // scheme 判定大小写不敏感：大写协议头后冒号同样半角，场景是 `term:`。
    // 注意 `prev=HTTP key=:` 在 b20 的 letter 规则下本来就半角，
    // 这里真正新增的是场景归属（`term:` 而不是 `letter:`）。
    {
        Session scheme;
        expect("", "HTTP", ":", ":", scheme);
        expectScenario("HTTP", ":", "term::", scheme);
        expect("", "HTTPS", ":", ":", scheme);
        expectScenario("HTTPS", ":", "term::", scheme);
        expect("", "WS", ":", ":", scheme);
        expectScenario("WS", ":", "term::", scheme);
        expect("", "WSS", ":", ":", scheme);
        expectScenario("WSS", ":", "term::", scheme);
        expectScenario("ws", ":", "term::", scheme);
        expectScenario("Http", ":", "term::", scheme);
        // 前一字节是字母的不算协议：news / myhttp 仍走 letter 场景。
        expectScenario("news", ":", "letter::", scheme);
        expectScenario("myhttp", ":", "letter::", scheme);
        expect("", "news", ":", ":", scheme);
        // 汉字后冒号仍全角。
        expect("", "中文", ":", "：", scheme);
        expectScenario("中文", ":", "", scheme);
        // 中文后接 ASCII 协议头，前面的汉字不影响判定。
        expectScenario("中文HTTP", ":", "term::", scheme);
    }

    // 退格还原两档：一次退格只对下一次生效；同场景 2 分钟内第二次
    // 被删才升到会话级，之后一直全角。
    {
        Session bs;
        const huixin::Key dot(symOf("."));
        const std::string first = bs.press(dot, "3");
        bs.backspace(dot, "3");
        const std::string second = bs.press(dot, "3");
        report("smart: bs1 prev=3 key=. seq=" + first + "," + second,
               first == "." && second == "。");
        // Once 用完即清：再下一次回到半角。
        const std::string third = bs.press(dot, "3");
        report("smart: bs1next prev=3 key=. out=" + third, third == ".");
        // 只影响被删的那个场景：英文分号仍半角。
        const std::string other = bs.press(huixin::Key(symOf(";")), "abc");
        report("smart: backspaced=1 prev=abc key=; out=" + other,
               other == ";");
    }
    {
        // 同一场景 2 分钟内删掉两次**全角**结果：升到会话级。
        // 删半角只是「我要全角」，不计入升级；删全角才是撤销这次例外。
        Session bs;
        const huixin::Key dot(symOf("."));
        bs.press(dot, "3");
        bs.backspace(dot, "3");
        const std::string once = bs.press(dot, "3");
        bs.backspace(dot, "3", false);
        // 第一次删全角：撤掉 Once，下次回常态判定。
        const std::string afterFull = bs.press(dot, "3");
        bs.backspace(dot, "3");
        const std::string onceAgain = bs.press(dot, "3");
        bs.backspace(dot, "3", false);
        // 窗口内第二次删全角：升到会话级。
        const std::string session = bs.press(dot, "3");
        report("smart: bs2 prev=3 key=. once=" + once + " afterFull=" +
                   afterFull + " onceAgain=" + onceAgain +
                   " session=" + session,
               once == "。" && afterFull == "." && onceAgain == "。" &&
                   session == "。");
        const std::string keep = bs.press(dot, "3");
        report("smart: bs2keep prev=3 key=. out=" + keep, keep == "。");
        // 数字场景升级不影响 letter 场景。
        const std::string letter = bs.press(huixin::Key(symOf(";")), "abc");
        report("smart: bs2scope prev=abc key=; out=" + letter,
               letter == ";");
    }
    {
        // 超过 2 分钟的退格重新按第一次算，只给一次全角。
        Session bs;
        const huixin::Key dot(symOf("."));
        bs.press(dot, "3");
        bs.backspace(dot, "3");
        const std::string first = bs.press(dot, "3");
        bs.advance(std::chrono::minutes(3));
        bs.backspace(dot, "3");
        const std::string again = bs.press(dot, "3");
        const std::string after = bs.press(dot, "3");
        report("smart: bs2expire prev=3 key=. first=" + first +
                   " again=" + again + " after=" + after,
               first == "。" && again == "。" && after == ".");
    }

    // 全角本来就不记场景；退格删全角不会误伤别的。
    {
        Session plain;
        const std::string out = plain.press(huixin::Key(symOf(",")), "中文");
        const std::string name =
            huixin::punctuationScenario(huixin::Key(symOf(",")), "中文");
        report("smart: prev=中文 key=, scenario=" +
                   (name.empty() ? "<none>" : name) + " out=" + out,
               out == "，" && name.empty());
    }

    // 缓冲非空时仍要先上屏候选，这条与开关无关。
    {
        huixin::PunctuationContext context;
        context.previous = "3";
        context.smart = true;
        const auto hit = huixin::punctuationForKey(
            huixin::Key(huixin::kSymPeriod), true, context);
        report(std::string("smart: prev=3 key=. composing=1 out=") +
                   (hit ? hit->text : "<none>") + " commitFirst=" +
                   (hit && hit->commitFirst ? "1" : "0"),
               hit && hit->text == "." && hit->commitFirst);
    }

    // 顺序断言：从空尾巴起，逐键经 keyEvent 那条追加函数把字符喂进上文。
    // `http`、`:` 之后 `/` 是没接住的键：`/` 不在标点表里，直通应用，
    // 只有 appendTailKey 会把它记下来；两个 `/` 之后尾巴里才出现 `://`。
    const auto feed = [](std::string &tail, std::string_view text) {
        for (const char c : text) {
            const huixin::Key key(
                static_cast<huixin::KeySym>(static_cast<unsigned char>(c)));
            huixin::appendTailKey(tail, key);
        }
    };
    {
        Session seq;
        std::string tail;
        feed(tail, "http://x");
        const huixin::Key dot(symOf("."));
        const std::string out = seq.press(dot, tail);
        report("smart: chain prev=" + tail + " key=. out=" + out,
               tail == "http://x" && out == ".");
        // 空白打断后按 `.` 回全角。
        huixin::appendTail(tail, " ");
        const std::string afterSpace = seq.press(dot, tail);
        report("smart: chain prev=" + tail + " key=. out=" + afterSpace,
               afterSpace == "。");
    }
    {
        Session seq;
        std::string tail;
        feed(tail, "https://");
        const std::string out = seq.press(huixin::Key(symOf(".")), tail);
        report("smart: chain prev=" + tail + " key=. out=" + out,
               tail == "https://" && out == ".");
    }
    {
        Session seq;
        std::string tail;
        feed(tail, "https://a");
        const std::string out = seq.press(huixin::Key(symOf(":")), tail);
        report("smart: chain prev=" + tail + " key=: out=" + out,
               tail == "https://a" && out == ":");
    }

    // 尾巴追加的边界：Shift 的符号（`:` 是 Shift + `;`）照记，
    // Ctrl / Alt / Super 与功能键不记。
    {
        std::string tail;
        const huixin::Key colonShift(huixin::kSymColon, huixin::KeyState::Shift);
        huixin::appendTailKey(tail, colonShift);
        report("smart: tail key=shift+colon value=" + tail,
               tail == ":");
        const huixin::Key slashCtrl(huixin::kSymSlash, huixin::KeyState::Ctrl);
        huixin::appendTailKey(tail, slashCtrl);
        const huixin::Key slashSuper(huixin::kSymSlash, huixin::KeyState::Super);
        huixin::appendTailKey(tail, slashSuper);
        const huixin::Key f1(static_cast<huixin::KeySym>(0xffbe));
        huixin::appendTailKey(tail, f1);
        const huixin::Key space(static_cast<huixin::KeySym>(0x20));
        huixin::appendTailKey(tail, space);
        report("smart: tail modifiers skipped value=" + tail, tail == ":");
    }

    // 行级代码判定：surroundingText 光标前这一行全是 ASCII 就按代码行，
    // 八个键一律半角，不看尾巴。
    {
        Session code;
        expectLine("code:", "int a = f(x", ";", ";", code);
        expectLine("code:", "  if (x) {", "(", "(", code);
        expectLine("code:", "int a = 1", ".", ".", code);
        expectLine("code:", "  printf(\"%d\"", "(", "(", code);
        expectLine("code:", "std::vector<int>", "]", "]", code);
        expectLine("code:", "x = (a + b)", ",", ",", code);
        // 空白缩进不影响；`?` `!` 不在八键表里，保持全角。
        expectLine("code:", "\treturn x", ";", ";", code);
        expectLine("code:", "a ? b", "?", "？", code);
    }
    // 行内有汉字 / 中文标点：不是代码行，回落到 b20 的尾巴规则。
    // 行级判定只加不压：尾巴上是英文字母就给半角，是汉字才全角。
    {
        Session cjk;
        expectLine("cjk:", "中文 int", ";", ";", cjk, "int");
        expectLine("cjk:", "价格 3", ".", ".", cjk, "3");
        expectLine("cjk:", "价格 3.1", ".", ".", cjk, "3.1");
        expectLine("cjk:", "地址:https://x", ":", ":", cjk, "地址:https://x");
        // 尾巴是汉字：b20 就是全角，不许被行级判定带成半角。
        expectLine("cjk:", "中文", ";", "；", cjk, "中文");
        // 中文行里的英文字母仍照 b20 走：`;` 半角，`(` 不在 letter 场景里，全角。
        expectLine("cjk:", "中文，abc", ";", ";", cjk, "abc");
        expectLine("cjk:", "中文 int", "(", "（", cjk, "int");
    }
    // 拿不到 surroundingText：退化为会话尾巴，空尾巴给全角，不崩不吞键。
    {
        Session plain;
        const std::string out =
            plain.pressLine(huixin::Key(symOf(";")), "", "", false);
        report(std::string("empty: no-surrounding key=; out=") + out,
               out == "；");
        const std::string fallback =
            plain.pressLine(huixin::Key(symOf(";")), "abc", "", false);
        report("empty: fallback prev=abc key=; out=" + fallback,
               fallback == ";");
    }
    // 开关关掉时与 b20 完全一致，不看行。
    {
        Session off;
        off.smart = false;
        const std::string out =
            off.pressLine(huixin::Key(symOf(";")), "", "int a = f(x");
        report("off: code key=; out=" + out, out == "；");
    }

    // 多段小数与还原可逆。按引擎的顺序走：按键 → 上屏 → 尾巴追加；
    // 退格 → 按按键当时的场景记一次删除 → 尾巴弹掉一个字符。
    const huixin::Key dot(symOf("."));
    const auto pressAppend = [](Session &s, std::string &tail,
                                    const huixin::Key &key,
                                    std::string &scenarioOut) {
        scenarioOut = huixin::punctuationScenario(key, tail);
        const std::string out = s.press(key, tail);
        huixin::appendTail(tail, out);
        return out;
    };
    const auto popChar = [](std::string &tail) {
        while (!tail.empty() &&
               (static_cast<unsigned char>(tail.back()) & 0xC0) == 0x80) {
            tail.pop_back();
        }
        if (!tail.empty()) {
            tail.pop_back();
        }
    };
    // 逐键打 keys，`.` 走标点判定并把上屏结果接回尾巴，其余字符直接进尾巴。
    const auto typeDigits = [&dot, &pressAppend](Session &s, std::string &tail,
                                                 std::string_view keys) {
        std::string out;
        for (const char c : keys) {
            if (c == '.') {
                std::string scenarioName;
                const std::string hit =
                    pressAppend(s, tail, dot, scenarioName);
                out += hit;
            } else {
                huixin::appendTail(tail, std::string_view(&c, 1));
                out.push_back(c);
            }
        }
        return out;
    };
    {
        Session multi;
        std::string tail;
        const std::string out = typeDigits(multi, tail, "11.2424.23.123.");
        report("multi: keys=11.2424.23.123. out=" + out,
               out == "11.2424.23.123.");
    }
    {
        Session multi;
        std::string tail;
        const std::string out = typeDigits(multi, tail, "3.14.15");
        report("multi2: keys=3.14.15 out=" + out, out == "3.14.15");
    }
    {
        // 刚删掉句号：尾巴仍是 `1`，再按 `.` 必须按常态判成小数点。
        Session rev;
        std::string tail = "1";
        std::string scenarioName;
        const std::string first = pressAppend(rev, tail, dot, scenarioName);
        const std::string next = rev.press(dot, tail);
        report("rev1: keys=1. → 点 → out=" + next,
               first == "." && next == ".");
    }
    {
        // 自然路径：删半角 → 得到「。」→ 删掉这个「。」→ 下一次回小数点。
        Session rev;
        std::string tail = "1";
        std::string scenarioName;
        const std::string first = pressAppend(rev, tail, dot, scenarioName);
        rev.backspaceScenario(scenarioName, true);
        popChar(tail);
        const std::string once = pressAppend(rev, tail, dot, scenarioName);
        rev.backspaceScenario(scenarioName, false);
        popChar(tail);
        const std::string next = rev.press(dot, tail);
        report("rev2: keys=1. bs=1（删掉句号）→ 点 → out=" + next,
               first == "." && once == "。" && next == ".");
    }
    {
        // 连续两次删掉全角 → 会话级；再删掉这个全角一次 → 回小数点。
        Session rev;
        std::string tail = "1";
        std::string scenarioName;
        pressAppend(rev, tail, dot, scenarioName);
        rev.backspaceScenario(scenarioName, true);
        popChar(tail);
        const std::string once = pressAppend(rev, tail, dot, scenarioName);
        rev.backspaceScenario(scenarioName, false);
        popChar(tail);
        pressAppend(rev, tail, dot, scenarioName);
        rev.backspaceScenario(scenarioName, true);
        popChar(tail);
        pressAppend(rev, tail, dot, scenarioName);
        rev.backspaceScenario(scenarioName, false);
        popChar(tail);
        const std::string sticky = pressAppend(rev, tail, dot, scenarioName);
        rev.backspaceScenario(scenarioName, false);
        popChar(tail);
        const std::string back = rev.press(dot, tail);
        report("rev3: 连续两次删掉全角结果 → 全角；再删一次 → 回到小数点",
               once == "。" && sticky == "。" && back == ".");
    }
    {
        // 从 Once 出的「。」删一次就回半角，不许先预置会话档。
        Session rev;
        std::string tail = "1";
        std::string scenarioName;
        const std::string first = pressAppend(rev, tail, dot, scenarioName);
        rev.backspaceScenario(scenarioName, true);
        popChar(tail);
        const std::string once = pressAppend(rev, tail, dot, scenarioName);
        rev.backspaceScenario(scenarioName, false);
        popChar(tail);
        const std::string next = pressAppend(rev, tail, dot, scenarioName);
        const std::string again = rev.press(dot, tail);
        report("rev4: keys=1. bs=1（删掉半角）→ 点（得到全角）→ bs=1（删掉这个全角）→ 点 → out=" +
                   next,
               first == "." && once == "。" && next == "." && again == ".");
    }

    std::printf("total=%d pass=%d fail=%d\n", gTotal, gTotal - gFailures,
                gFailures);
    return gFailures == 0 ? 0 : 1;
}
