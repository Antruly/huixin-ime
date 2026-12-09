#pragma once

#include <fcitx-utils/key.h>

#include <optional>
#include <string>
#include <string_view>

namespace huixin {

/// 一次标点键的转换结果。
struct PunctuationHit {
    /// 要上屏的标点，可能是全角也可能是半角。
    std::string text;
    /// 转换前拼音缓冲非空：先把首选上屏，再上屏 text。
    bool commitFirst = false;
};

/// 半角键 → 全角标点。只认没有 Shift / Ctrl / Alt 的十个键；
/// 其余一律返回空。
std::optional<std::string> mapPunctuation(const fcitx::Key &key);

/// 情境标点用的上文。previous 只放已上屏的文本尾巴；
/// 还没上屏的拼音缓冲不参与判定。
struct PunctuationContext {
    std::string_view previous;
    /// SmartPunctuation 开关。
    bool smart = false;
    /// 同一场景退格删掉过半角标点，这次改回全角。
    bool preferFullWidth = false;
};

/// keyEvent 用的完整判定：映射 + 是否先提交候选。
/// composing 为缓冲非空。不认识的键、带修饰键的键返回空。
std::optional<PunctuationHit> punctuationForKey(const fcitx::Key &key,
                                                bool composing);

/// 带情境的判定。smart 打开时按 previous 的尾巴给半角，其余照旧全角。
std::optional<PunctuationHit>
punctuationForKey(const fcitx::Key &key, bool composing,
                  const PunctuationContext &context);

/// 这一键在上文里属于哪个半角场景，形如 `digit:.`、`letter:;`、
/// `url::`、`term::`。空串表示没有场景，一律走全角。
/// 调用方按场景记「退格删掉过」，下次同场景给全角。
std::string punctuationScenario(const fcitx::Key &key,
                                std::string_view previous);

} // namespace huixin
