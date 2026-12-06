#pragma once

#include "correction.h"

#include <cstddef>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace libime {
class PinyinContext;
class PinyinIME;
} // namespace libime

namespace huixin {

/// 一条候选。correction 标记这条候选走了敲错纠正，M3 排序要用；
/// rule 是修正规则，没修正时为空串；source 是 origin 或修正串本身。
struct Candidate {
    std::string text;
    bool correction = false;
    bool sentence = false;
    std::string rule;
    std::string source;
};

/// 词库与语言模型全进程只加载一次，可被多个会话共享。
class PinyinCore {
public:
    PinyinCore();
    ~PinyinCore();

    PinyinCore(const PinyinCore &) = delete;
    PinyinCore &operator=(const PinyinCore &) = delete;

    /// 词库或语言模型缺一个就返回 false，此时按键原样交给应用。
    bool available() const { return ime_ != nullptr; }
    std::shared_ptr<libime::PinyinIME> ime() const { return ime_; }
    const Corrector &corrector() const { return corrector_; }

    /// 读敲错表，接 libime 的 Qwerty 纠错档。
    void setupCorrection();

private:
    std::shared_ptr<libime::PinyinIME> ime_;
    Corrector corrector_;
};

/// 一个输入框一个拼音缓冲。本轮不保存会话证据，只负责解码与选词。
class PinyinSession {
public:
    /// corrector 可以为空，此时只出原始串的候选。
    PinyinSession(std::shared_ptr<libime::PinyinIME> ime,
                  const Corrector *corrector);
    ~PinyinSession();

    PinyinSession(const PinyinSession &) = delete;
    PinyinSession &operator=(const PinyinSession &) = delete;

    bool available() const { return context_ != nullptr; }
    bool empty() const;

    bool type(std::string_view text);
    bool backspace();
    void clear();

    /// 原始按键串（只有 a–z），日志的 keys 字段。
    const std::string &keys() const { return keys_; }

    /// 修正串候选在前，按 text 去重，总量不超过 20。
    const std::vector<Candidate> &candidates() const;
    /// 选中第 idx 条并取回上屏文本。修正串的候选直接返回文本。
    bool select(std::size_t idx, std::string &text);

    /// 拼音预览，日志的 pinyin 字段。
    std::string preedit() const;

    /// 当前修正串，probe 用。
    const std::vector<CorrectionVariant> &variants() const { return variants_; }

private:
    /// 解码一个串，结果追加到 out。
    void decodeInto(const std::string &keys, bool correction,
                    const std::string &rule,
                    std::vector<Candidate> &out) const;

    std::shared_ptr<libime::PinyinIME> ime_;
    const Corrector *corrector_ = nullptr;
    std::unique_ptr<libime::PinyinContext> context_;
    std::unique_ptr<libime::PinyinContext> scratch_;
    std::string keys_;
    mutable std::vector<CorrectionVariant> variants_;
    /// 原始串候选在 context_->candidates() 里的下标，-1 表示修正串候选。
    mutable std::vector<std::size_t> originIndex_;
    mutable std::vector<Candidate> cache_;
    mutable bool cacheValid_ = false;
};

} // namespace huixin
