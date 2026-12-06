#pragma once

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
/// sentence 表示这条候选是分了几段拼出来的整句。
struct Candidate {
    std::string text;
    bool correction = false;
    bool sentence = false;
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

private:
    std::shared_ptr<libime::PinyinIME> ime_;
};

/// 一个输入框一个拼音缓冲。本轮不保存会话证据，只负责解码与选词。
class PinyinSession {
public:
    explicit PinyinSession(std::shared_ptr<libime::PinyinIME> ime);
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

    const std::vector<Candidate> &candidates() const;
    void select(std::size_t idx);
    bool selected() const;

    std::string selectedSentence() const;
    /// 拼音预览，日志的 pinyin 字段。
    std::string preedit() const;

private:
    std::shared_ptr<libime::PinyinIME> ime_;
    std::unique_ptr<libime::PinyinContext> context_;
    std::string keys_;
    mutable std::vector<Candidate> cache_;
    mutable bool cacheValid_ = false;
};

} // namespace huixin
