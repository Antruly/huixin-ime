#pragma once

#include <fcitx-utils/key.h>

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>

namespace huixin {

/// 已上屏文本的尾巴最多留这么多字节，够判 URL 与末尾字符。
constexpr std::size_t kContextTailMax = 256;

/// 往尾巴追加已上屏文本；超长从最旧的字节开始丢。
void appendTail(std::string &tail, std::string_view text);

/// 没接住的键原样交给客户端时，若会打印可见 ASCII（sym 落在 0x21–0x7e，
/// 除 Shift / CapsLock / NumLock 外无修饰键），就把这个字符追加进尾巴并
/// 返回 true。`/`、`&`、`=` 这类不进拼音的键靠它进尾巴，URL 的 `://`
/// 才拼得起来；`:` 是 Shift + `;` 打出来的，Shift 不算修饰。
bool appendTailKey(std::string &tail, const fcitx::Key &key);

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
    /// 光标所在的这一行（不含换行），由调用方从 surroundingText 截取。
    /// hasLine 为 false 时按 previous 退化为尾巴里的当前行。
    std::string_view line;
    bool hasLine = false;
    /// SmartPunctuation 开关。
    bool smart = false;
    /// 同一场景退格删掉过半角标点，这次改回全角。
    bool preferFullWidth = false;
};

/// keyEvent 用的完整判定：映射 + 是否先提交候选。
/// composing 为缓冲非空。不认识的键、带修饰键的键返回空。
std::optional<PunctuationHit> punctuationForKey(const fcitx::Key &key,
                                                bool composing);

/// 带情境的判定。smart 打开时先看 codeLine：整行可见文本都是 ASCII
/// 就按代码行给半角，不看尾巴；行里有汉字 / 中文标点时立刻回全角。
/// 没有可见行（拿不到 surroundingText）才退化为按 previous 的尾巴判。
/// preferFullWidth（刚被退格删过半角）优先于以上所有。
std::optional<PunctuationHit>
punctuationForKey(const fcitx::Key &key, bool composing,
                  const PunctuationContext &context);

/// 这一键在上文里属于哪个半角场景，形如 `digit:.`、`letter:;`、
/// `url::`、`term::`。空串表示没有场景，一律走全角。
/// 调用方按场景记「退格删掉过」，下次同场景给全角。
std::string punctuationScenario(const fcitx::Key &key,
                                std::string_view previous);

} // namespace huixin
