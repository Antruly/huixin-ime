#pragma once

#include <fcitx-utils/key.h>

#include <optional>
#include <string>

namespace huixin {

/// 一次标点键的转换结果。
struct PunctuationHit {
    /// 要上屏的全角标点。
    std::string text;
    /// 转换前拼音缓冲非空：先把首选上屏，再上屏 text。
    bool commitFirst = false;
};

/// 半角键 → 全角标点。只认没有 Shift / Ctrl / Alt 的十个键；
/// 其余一律返回空。
std::optional<std::string> mapPunctuation(const fcitx::Key &key);

/// keyEvent 用的完整判定：映射 + 是否先提交候选。
/// composing 为缓冲非空。不认识的键、带修饰键的键返回空。
std::optional<PunctuationHit> punctuationForKey(const fcitx::Key &key,
                                                bool composing);

} // namespace huixin
