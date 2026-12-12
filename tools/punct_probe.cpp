// huixin-punct-probe：中文标点的离线断言。
// 只构造 core 的 Key 与内存里的拼音会话，不接输入法、不读文件。
// 输出固定前缀，便于 grep：
//   punct: key=comma shift=0 composed=0 out=， ok=1
//   punct: key=comma shift=1 composed=0 out=<none> ok=1
//   punct: key=period shift=0 composed=1 action=commit-then-punct out=。 ok=1
// 末行 total=<n> pass=<n> fail=<n>。
// 退出码：0 全过，1 有失败，3 词库不可用。

#include "core/config.h"
#include "core/pinyin_core.h"
#include "core/punctuation.h"

#include <cstdio>
#include <optional>
#include <string>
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

std::string shown(const std::optional<huixin::PunctuationHit> &hit) {
    return hit ? hit->text : std::string("<none>");
}

/// keyEvent 的两道门：英文状态不进来，配置关着不转换。
/// 其余与线上一致，交给 punctuationForKey。
std::optional<huixin::PunctuationHit>
handleKey(bool active, const huixin::CoreConfig &config, bool composing,
          const huixin::Key &key) {
    if (!active || !config.Punctuation.value()) {
        return std::nullopt;
    }
    return huixin::punctuationForKey(key, composing);
}

huixin::KeyStates statesOf(bool shift, bool ctrl, bool alt) {
    huixin::KeyStates states;
    if (shift) {
        states = states | huixin::KeyState::Shift;
    }
    if (ctrl) {
        states = states | huixin::KeyState::Ctrl;
    }
    if (alt) {
        states = states | huixin::KeyState::Alt;
    }
    return states;
}

struct Rule {
    const char *name;
    huixin::KeySym sym;
    const char *text;
};

constexpr Rule kRules[] = {
    {"comma", huixin::kSymComma, "，"},
    {"period", huixin::kSymPeriod, "。"},
    {"question", huixin::kSymQuestion, "？"},
    {"exclam", huixin::kSymExclam, "！"},
    {"semicolon", huixin::kSymSemicolon, "；"},
    {"colon", huixin::kSymColon, "："},
    {"parenleft", huixin::kSymParenLeft, "（"},
    {"parenright", huixin::kSymParenRight, "）"},
    {"bracketleft", huixin::kSymBracketLeft, "【"},
    {"bracketright", huixin::kSymBracketRight, "】"},
};

/// 同一键的七种组合：激活 / 未激活、缓冲空 / 非空、
/// Shift / Ctrl / Alt、配置开 / 关。
void runRule(const Rule &rule, const huixin::CoreConfig &config,
             const huixin::CoreConfig &off) {
    // 1. 激活、无修饰、缓冲空。
    {
        const huixin::Key key(rule.sym);
        const auto hit = handleKey(true, config, false, key);
        const bool ok = hit && hit->text == rule.text && !hit->commitFirst;
        report(std::string("punct: key=") + rule.name +
                   " shift=0 composed=0 out=" + shown(hit),
               ok);
    }
    // 2. 激活、Shift：半角原样交回应用。
    {
        const huixin::Key key(rule.sym, statesOf(true, false, false));
        const auto hit = handleKey(true, config, false, key);
        report(std::string("punct: key=") + rule.name +
                   " shift=1 composed=0 out=" + shown(hit),
               !hit);
    }
    // 3. Ctrl / Alt 同样不拦。
    for (const bool ctrl : {true, false}) {
        const huixin::Key key(rule.sym, statesOf(false, ctrl, !ctrl));
        const auto hit = handleKey(true, config, false, key);
        report(std::string("punct: key=") + rule.name +
                   (ctrl ? " ctrl=1" : " alt=1") + " composed=0 out=" +
                   shown(hit),
               !hit);
    }
    // 4. 缓冲非空：先上屏候选再出标点。
    {
        const huixin::Key key(rule.sym);
        const auto hit = handleKey(true, config, true, key);
        const bool ok = hit && hit->text == rule.text && hit->commitFirst;
        report(std::string("punct: key=") + rule.name +
                   " shift=0 composed=1 action=commit-then-punct out=" +
                   shown(hit),
               ok);
    }
    // 5. 英文状态：引擎不接这一键。
    {
        const huixin::Key key(rule.sym);
        const auto hit = handleKey(false, config, false, key);
        report(std::string("punct: key=") + rule.name +
                   " active=0 composed=0 out=" + shown(hit),
               !hit);
    }
    // 6. 配置关：原样交回应用。
    {
        const huixin::Key key(rule.sym);
        const auto hit = handleKey(true, off, false, key);
        report(std::string("punct: key=") + rule.name +
                   " config=0 composed=0 out=" + shown(hit),
               !hit);
    }
}

/// 字母、空格这些不在表里，缓冲非空时也不能拦。
void runUnmapped() {
    const std::pair<const char *, huixin::KeySym> cases[] = {
        {"a", static_cast<huixin::KeySym>(0x61)},
        {"space", static_cast<huixin::KeySym>(0x20)},
        {"slash", huixin::kSymSlash},
    };
    huixin::CoreConfig config;
    for (const auto &item : cases) {
        const auto hit =
            huixin::punctuationForKey(huixin::Key(item.second), true);
        report(std::string("punct: key=") + item.first +
                   " shift=0 composed=1 out=" + shown(hit),
               !hit);
    }
}

/// 缓冲非空时的完整路径：首选上屏，再输出全角标点。
void runComposed(const huixin::PinyinCore &core) {
    huixin::PinyinSession session(core.ime(), &core.corrector());
    if (!session.type("nihao")) {
        report("punct: keys=nihao type=failed", false);
        return;
    }
    const auto &list = session.candidates();
    const std::string first = list.empty() ? "-" : list.front().text;
    const bool composing = !session.empty();
    const auto hit =
        huixin::punctuationForKey(huixin::Key(huixin::kSymComma), composing);
    std::string committed;
    bool complete = false;
    const bool picked =
        !list.empty() && session.select(0, committed, &complete) && complete;
    const bool ok = composing && hit && hit->commitFirst &&
                    hit->text == "，" && picked && committed == first;
    report(std::string("punct: keys=nihao composed=1 first=") + first +
               " action=commit-then-punct out=" + shown(hit),
           ok);
}

} // namespace

int main() {
    huixin::CoreConfig config;
    huixin::CoreConfig off;
    off.Punctuation.setValue(false);
    report(std::string("punct: config=default value=") +
               (config.Punctuation.value() ? "true" : "false"),
           config.Punctuation.value());

    for (const auto &rule : kRules) {
        runRule(rule, config, off);
    }
    runUnmapped();

    huixin::PinyinCore core;
    if (!core.available()) {
        std::printf("punct: core unavailable\n");
        return 3;
    }
    runComposed(core);

    std::printf("total=%d pass=%d fail=%d\n", gTotal, gTotal - gFailures,
                gFailures);
    return gFailures == 0 ? 0 : 1;
}
