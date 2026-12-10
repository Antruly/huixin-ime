#pragma once

#include <fcitx-utils/key.h>

#include <chrono>
#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>

namespace huixin {

/// 已上屏文本的尾巴最多留这么多字节，够判 URL 与末尾字符。
constexpr std::size_t kContextTailMax = 256;

/// 同一场景第二次被退格删掉的升级窗口。超过这个窗口的退格按新的
/// 第一次算，只记 Once。
constexpr auto kRestoreEscalateWindow = std::chrono::minutes(2);

/// 一个场景被退格删掉标点的记录。放在 State 里，只在会话内有效。
struct RestoreMark {
    /// 窗口内被退格删掉的全角次数；2 表示已升到会话级。
    /// 删半角不进这个计数。
    int deletes = 0;
    /// 最近一次删掉全角的时间，用来判 2 分钟窗口。
    std::chrono::steady_clock::time_point lastDelete;
    /// 还有一次「下次同场景用全角」没用掉。
    bool once = false;
};

/// 标点还原档位。Session 一直生效到会话结束；Once 用完即清。
enum class RestoreLevel { None, Once, Session };

/// 退格删掉了刚上屏的标点。
/// 删半角 = 「我要全角」：记一次 Once，只让下一次全角，不计入升级。
/// 删全角 = 撤销这次例外：第一次删清掉 Once 回默认判定；同一场景
/// 2 分钟内第二次删全角才升到 Session；Session 档被删一次就整条清掉。
/// 窗口外的第一下重新按第一次算。`term::` 不参与，中文上文本就全角。
void notePunctuationDelete(
    std::unordered_map<std::string, RestoreMark> &marks,
    std::string_view scenario, bool fullWidth,
    std::chrono::steady_clock::time_point now);

/// 这一键的还原档位。Once 取走即清空，Session 保留到会话结束。
RestoreLevel takeRestoreLevel(
    std::unordered_map<std::string, RestoreMark> &marks,
    std::string_view scenario);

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
    /// 这一键按还原档位（Once / Session）改回全角。
    bool preferFullWidth = false;
};

/// keyEvent 用的完整判定：映射 + 是否先提交候选。
/// composing 为缓冲非空。不认识的键、带修饰键的键返回空。
std::optional<PunctuationHit> punctuationForKey(const fcitx::Key &key,
                                                bool composing);

/// 带情境的判定。smart 打开时先看 codeLine：整行可见文本都是 ASCII
/// 就按代码行给半角，不看尾巴；行里有汉字 / 中文标点时立刻回全角。
/// 没有可见行（拿不到 surroundingText）才退化为按 previous 的尾巴判。
/// preferFullWidth（RestoreLevel 不是 None）优先于以上所有。
std::optional<PunctuationHit>
punctuationForKey(const fcitx::Key &key, bool composing,
                  const PunctuationContext &context);

/// 这一键在上文里属于哪个半角场景，形如 `digit:.`、`letter:;`、
/// `url::`、`term::`。空串表示没有场景，一律走全角。
/// 调用方交给 notePunctuationDelete() 按场景记还原。
std::string punctuationScenario(const fcitx::Key &key,
                                std::string_view previous);

} // namespace huixin
