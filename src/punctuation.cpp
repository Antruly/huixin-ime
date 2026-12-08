#include "punctuation.h"

#include <fcitx-utils/keysym.h>

#include <array>
#include <cstddef>
#include <string>
#include <string_view>
#include <utility>

namespace huixin {

namespace {

struct PunctuationRule {
    fcitx::KeySym sym;
    std::string_view text;
};

/// 十个键的全角输出。顺序只影响查表时间，不影响行为。
constexpr std::array<PunctuationRule, 10> kRules{{
    {FcitxKey_comma, "，"},
    {FcitxKey_period, "。"},
    {FcitxKey_question, "？"},
    {FcitxKey_exclam, "！"},
    {FcitxKey_semicolon, "；"},
    {FcitxKey_colon, "："},
    {FcitxKey_parenleft, "（"},
    {FcitxKey_parenright, "）"},
    {FcitxKey_bracketleft, "【"},
    {FcitxKey_bracketright, "】"},
}};

/// 带 Shift / Ctrl / Alt 一律不转换，交回应用。
bool modified(const fcitx::Key &key) {
    const fcitx::KeyStates states = key.states();
    return states.testAny(fcitx::KeyState::Shift) ||
           states.testAny(fcitx::KeyState::Ctrl) ||
           states.testAny(fcitx::KeyState::Alt);
}

} // namespace

std::optional<std::string> mapPunctuation(const fcitx::Key &key) {
    if (modified(key)) {
        return std::nullopt;
    }
    const fcitx::KeySym sym = key.sym();
    for (const auto &rule : kRules) {
        if (rule.sym == sym) {
            return std::string(rule.text);
        }
    }
    return std::nullopt;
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

} // namespace huixin
