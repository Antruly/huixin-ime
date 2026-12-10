#include "punctuation.h"

#include <fcitx-utils/keysym.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <utility>

namespace huixin {

namespace {

struct PunctuationRule {
    fcitx::KeySym sym;
    std::string_view text;
    char ascii;
};

/// 十个键的全角输出与对应的半角字符。顺序只影响查表时间，不影响行为。
constexpr std::array<PunctuationRule, 10> kRules{{
    {FcitxKey_comma, "，", ','},
    {FcitxKey_period, "。", '.'},
    {FcitxKey_question, "？", '?'},
    {FcitxKey_exclam, "！", '!'},
    {FcitxKey_semicolon, "；", ';'},
    {FcitxKey_colon, "：", ':'},
    {FcitxKey_parenleft, "（", '('},
    {FcitxKey_parenright, "）", ')'},
    {FcitxKey_bracketleft, "【", '['},
    {FcitxKey_bracketright, "】", ']'},
}};

/// 带 Shift / Ctrl / Alt 一律不转换，交回应用。
bool modified(const fcitx::Key &key) {
    const fcitx::KeyStates states = key.states();
    return states.testAny(fcitx::KeyState::Shift) ||
           states.testAny(fcitx::KeyState::Ctrl) ||
           states.testAny(fcitx::KeyState::Alt);
}

const PunctuationRule *ruleOf(fcitx::KeySym sym) {
    for (const auto &rule : kRules) {
        if (rule.sym == sym) {
            return &rule;
        }
    }
    return nullptr;
}

/// URL 里可以半角直出的键：. / : ? & =
bool urlKey(fcitx::KeySym sym) {
    return sym == FcitxKey_period || sym == FcitxKey_slash ||
           sym == FcitxKey_colon || sym == FcitxKey_question ||
           sym == FcitxKey_ampersand || sym == FcitxKey_equal;
}

/// 场景键里用的字符，和 ASCII 输出一致；查不到返回 0。
char scenarioChar(fcitx::KeySym sym) {
    if (const PunctuationRule *rule = ruleOf(sym)) {
        return rule->ascii;
    }
    switch (sym) {
    case FcitxKey_slash:
        return '/';
    case FcitxKey_ampersand:
        return '&';
    case FcitxKey_equal:
        return '=';
    default:
        break;
    }
    return 0;
}

/// 尾部最近一段是否已经在 URL 里：最后一个空白之后出现过 `://`。
bool inUrl(std::string_view previous) {
    const auto space = previous.find_last_of(" \t\n\r");
    const std::string_view token =
        space == std::string_view::npos ? previous : previous.substr(space + 1);
    return token.find("://") != std::string_view::npos;
}

/// ASCII 字母或数字。
bool isAsciiAlnum(unsigned char ch) {
    return (ch >= '0' && ch <= '9') || (ch >= 'a' && ch <= 'z') ||
           (ch >= 'A' && ch <= 'Z');
}

/// 只把 ASCII 大写转小写，别的字节原样返回。
unsigned char asciiLower(unsigned char ch) {
    return ch >= 'A' && ch <= 'Z' ? static_cast<unsigned char>(ch - 'A' + 'a')
                                  : ch;
}

/// 末尾整个词是 http / https / ws / wss（大小写不敏感）。按长的先比。
/// 前面紧挨着字母或数字的不算，免得把 news、myhttp 当协议。
bool endsWithScheme(std::string_view previous) {
    constexpr std::string_view kSchemes[] = {"https", "http", "wss", "ws"};
    for (const auto scheme : kSchemes) {
        if (previous.size() < scheme.size()) {
            continue;
        }
        const std::string_view tail =
            previous.substr(previous.size() - scheme.size());
        bool same = true;
        for (std::size_t i = 0; i < scheme.size(); ++i) {
            if (asciiLower(static_cast<unsigned char>(tail[i])) != scheme[i]) {
                same = false;
                break;
            }
        }
        if (!same) {
            continue;
        }
        if (previous.size() == scheme.size()) {
            return true;
        }
        const unsigned char before = static_cast<unsigned char>(
            previous[previous.size() - scheme.size() - 1]);
        if (!isAsciiAlnum(before)) {
            return true;
        }
    }
    return false;
}

/// 解出上一个 UTF-8 字符。空串或坏字节返回 0。
std::uint32_t lastChar(std::string_view text) {
    if (text.empty()) {
        return 0;
    }
    std::size_t start = text.size() - 1;
    while (start > 0 &&
           (static_cast<unsigned char>(text[start]) & 0xC0) == 0x80) {
        --start;
    }
    const unsigned char lead = static_cast<unsigned char>(text[start]);
    std::uint32_t value = 0;
    std::size_t extra = 0;
    if (lead < 0x80) {
        value = lead;
    } else if ((lead & 0xE0) == 0xC0) {
        value = lead & 0x1F;
        extra = 1;
    } else if ((lead & 0xF0) == 0xE0) {
        value = lead & 0x0F;
        extra = 2;
    } else if ((lead & 0xF8) == 0xF0) {
        value = lead & 0x07;
        extra = 3;
    } else {
        return 0;
    }
    if (text.size() - start - 1 != extra) {
        return 0;
    }
    for (std::size_t i = 1; i <= extra; ++i) {
        const unsigned char next =
            static_cast<unsigned char>(text[start + i]);
        if ((next & 0xC0) != 0x80) {
            return 0;
        }
        value = (value << 6) | (next & 0x3F);
    }
    return value;
}

bool asciiDigit(std::uint32_t ch) { return ch >= '0' && ch <= '9'; }

bool asciiLetter(std::uint32_t ch) {
    return (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z');
}

/// 最后一个 UTF-8 字符的起始字节位置；空串返回 npos。
std::size_t lastCharStart(std::string_view text) {
    if (text.empty()) {
        return std::string_view::npos;
    }
    std::size_t start = text.size() - 1;
    while (start > 0 &&
           (static_cast<unsigned char>(text[start]) & 0xC0) == 0x80) {
        --start;
    }
    return start;
}

/// 末尾那位若是刚上屏的半角标点，它前面那位是不是数字。
/// `3.` 之后再打 `.` 仍算数字场景；退格还原只影响一次，不能把
/// 小数点粘死。中文标点（`。` `，` `；` `：`）不在此列。
bool punctBeforeDigit(std::string_view text) {
    const std::size_t start = lastCharStart(text);
    if (start == std::string_view::npos || start == 0) {
        return false;
    }
    const char last = text[start];
    if (last != '.' && last != ',' && last != ';' && last != ':') {
        return false;
    }
    return asciiDigit(lastChar(text.substr(0, start)));
}

/// 这一行从行首到光标是否在写代码：只有 0x20–0x7e 的可见 ASCII 与制表符，
/// 至少有一个非空白字符。任何非 ASCII 字节（汉字、中文标点、其它文字）
/// 一律判成不是代码行。
bool allAscii(std::string_view line) {
    bool content = false;
    for (const char ch : line) {
        const unsigned char byte = static_cast<unsigned char>(ch);
        if (byte >= 0x80) {
            return false;
        }
        if (byte == ' ' || byte == '\t') {
            continue;
        }
        if (byte < 0x21 || byte > 0x7e) {
            return false;
        }
        content = true;
    }
    return content;
}

/// 光标前的这一行：取文本里最后一个换行之后的部分。
/// 拿不到 surroundingText 时用它把尾巴退化成当前行。
std::string_view currentLine(std::string_view previous) {
    const auto newline = previous.find_last_of('\n');
    return newline == std::string_view::npos ? previous
                                             : previous.substr(newline + 1);
}

/// 代码行里一律半角的八个键。`?` `!` 不在内：代码里也少见，保持全角。
/// `{` `}` 不经标点表，本来就直通半角。
char codeChar(fcitx::KeySym sym) {
    switch (sym) {
    case FcitxKey_comma:
        return ',';
    case FcitxKey_period:
        return '.';
    case FcitxKey_semicolon:
        return ';';
    case FcitxKey_colon:
        return ':';
    case FcitxKey_parenleft:
        return '(';
    case FcitxKey_parenright:
        return ')';
    case FcitxKey_bracketleft:
        return '[';
    case FcitxKey_bracketright:
        return ']';
    default:
        break;
    }
    return 0;
}

/// 这次的「当前行」：优先用调用方从 surroundingText 截的可见文本；
/// 拿不到就退化为会话尾巴里最后一个换行之后的部分。
std::string_view contextLine(const PunctuationContext &context) {
    return currentLine(context.hasLine ? context.line : context.previous);
}

/// 在写代码的行。退化时尾巴行尾是空白就不算：b20 的「空白即断句」
/// 要保留，`prev=abc ` 仍按全角。
bool codeLine(const PunctuationContext &context) {
    const std::string_view line = contextLine(context);
    if (!context.hasLine && !line.empty() &&
        (line.back() == ' ' || line.back() == '\t')) {
        return false;
    }
    return allAscii(line);
}

} // namespace

std::optional<std::string> mapPunctuation(const fcitx::Key &key) {
    if (modified(key)) {
        return std::nullopt;
    }
    if (const PunctuationRule *rule = ruleOf(key.sym())) {
        return std::string(rule->text);
    }
    return std::nullopt;
}

void appendTail(std::string &tail, std::string_view text) {
    tail.append(text);
    if (tail.size() > kContextTailMax) {
        tail.erase(0, tail.size() - kContextTailMax);
    }
}

bool appendTailKey(std::string &tail, const fcitx::Key &key) {
    // Shift / CapsLock / NumLock 不算：`:` 本来就是 Shift + `;` 打出来的，
    // sym 已经是应用真正收到的字符。Ctrl / Alt / Super 等一律不记。
    constexpr auto kAllowed =
        fcitx::KeyStates({fcitx::KeyState::Shift, fcitx::KeyState::CapsLock,
                          fcitx::KeyState::NumLock});
    if (static_cast<bool>(key.states() & ~kAllowed)) {
        return false;
    }
    const fcitx::KeySym sym = key.sym();
    // 只认可见 ASCII；空格、控制键、功能键都不记。
    if (sym < 0x21 || sym > 0x7e) {
        return false;
    }
    const char ch = static_cast<char>(sym);
    appendTail(tail, std::string_view(&ch, 1));
    return true;
}

std::string punctuationScenario(const fcitx::Key &key,
                                std::string_view previous) {
    const fcitx::KeySym sym = key.sym();
    const char keyChar = scenarioChar(sym);
    if (keyChar == 0 || previous.empty()) {
        return {};
    }
    // URL 的判断优先：进了 URL 之后数字、字母都照半角走。
    if (inUrl(previous) && urlKey(sym)) {
        return std::string("url:") + keyChar;
    }
    if (sym == FcitxKey_colon && endsWithScheme(previous)) {
        return std::string("term:") + keyChar;
    }
    const std::uint32_t last = lastChar(previous);
    const bool digitKey = sym == FcitxKey_period || sym == FcitxKey_comma ||
                          sym == FcitxKey_colon ||
                          sym == FcitxKey_semicolon;
    if (asciiDigit(last)) {
        // 数字后面 `:` `;` 也半角：时间、编号。
        if (digitKey) {
            return std::string("digit:") + keyChar;
        }
        return {};
    }
    // 末尾是上一个半角标点、再往前是数字：`3.` `1,` 之后仍是数字场景。
    // 一次性还原只让下一次全角，这一次删掉后还得回到半角。
    if (digitKey && punctBeforeDigit(previous)) {
        return std::string("digit:") + keyChar;
    }
    if (asciiLetter(last)) {
        // 只认这四个键；其它标点不激进，保持全角。
        if (sym == FcitxKey_semicolon || sym == FcitxKey_comma ||
            sym == FcitxKey_period || sym == FcitxKey_colon) {
            return std::string("letter:") + keyChar;
        }
    }
    return {};
}

std::optional<PunctuationHit> punctuationForKey(const fcitx::Key &key,
                                                bool composing) {
    auto text = mapPunctuation(key);
    if (!text) {
        return std::nullopt;
    }
    PunctuationHit hit;
    hit.text = std::move(*text);
    hit.commitFirst = composing;
    return hit;
}

std::optional<PunctuationHit>
punctuationForKey(const fcitx::Key &key, bool composing,
                  const PunctuationContext &context) {
    auto text = mapPunctuation(key);
    if (!text) {
        return std::nullopt;
    }
    PunctuationHit hit;
    hit.commitFirst = composing;
    if (context.smart && !context.preferFullWidth) {
        // 代码行判定只加不压：整行可见文本是 ASCII 就给半角。
        // 行里有汉字 / 中文标点时它不发声，回落到下面 b20 的尾巴规则，
        // 行级判定不能把中文句子里的 `3.14`、中文行里的 URL 冒号压成全角。
        if (codeChar(key.sym()) != 0 && codeLine(context)) {
            hit.text = std::string(1, codeChar(key.sym()));
            return hit;
        }
        // 尾巴规则：URL / scheme / 数字 / 英文。行级判定只加不压，
        // 行里有汉字时仍按已上屏尾巴判。
        if (!punctuationScenario(key, context.previous).empty()) {
            if (const PunctuationRule *rule = ruleOf(key.sym())) {
                hit.text = std::string(1, rule->ascii);
                return hit;
            }
        }
    }
    hit.text = std::move(*text);
    return hit;
}

namespace {

/// 退格还原只管这些场景；`term::` 的上文本来就是中文，不记。
bool trackedScenario(std::string_view scenario) {
    return !scenario.empty() && !scenario.starts_with("term:");
}

} // namespace

void notePunctuationDelete(
    std::unordered_map<std::string, RestoreMark> &marks,
    std::string_view scenario, bool halfWidth,
    std::chrono::steady_clock::time_point now) {
    if (!trackedScenario(scenario)) {
        return;
    }
    RestoreMark &mark = marks[std::string(scenario)];
    // 窗口外的删除与第一次一样，把上一次的档位整个丢掉。
    if (mark.deletes > 0 &&
        now - mark.lastDelete > kRestoreEscalateWindow) {
        mark = RestoreMark{};
    }
    // 已经是会话级：这一下删的正是还原出来的全角，说明用户要半角。
    // 记录清掉，下一个同场景按键按上下文重新判，不留在全角。
    if (mark.deletes >= 2) {
        mark = RestoreMark{};
        return;
    }
    if (halfWidth) {
        // 删半角：下一次同场景给一次全角。
        if (mark.deletes == 1) {
            // 2 分钟内的第二次：升到会话级，Once 作废。
            mark.deletes = 2;
            mark.once = false;
        } else {
            mark.deletes = 1;
            mark.once = true;
        }
        mark.lastDelete = now;
        return;
    }
    // 删全角：前一下若是半角（Once 已经用完），这次是窗口内第二下，
    // 升到会话级；没有前因就当作不要还原，回到默认判定。
    if (mark.deletes == 1) {
        mark.deletes = 2;
        mark.once = false;
        mark.lastDelete = now;
        return;
    }
    mark = RestoreMark{};
}

RestoreLevel takeRestoreLevel(
    std::unordered_map<std::string, RestoreMark> &marks,
    std::string_view scenario) {
    if (!trackedScenario(scenario)) {
        return RestoreLevel::None;
    }
    auto it = marks.find(std::string(scenario));
    if (it == marks.end()) {
        return RestoreLevel::None;
    }
    RestoreMark &mark = it->second;
    if (mark.deletes >= 2) {
        return RestoreLevel::Session;
    }
    if (mark.once) {
        mark.once = false;
        return RestoreLevel::Once;
    }
    return RestoreLevel::None;
}

} // namespace huixin
