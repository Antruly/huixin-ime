#pragma once

#include <chrono>
#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace huixin {

/// 三个模糊音开关，默认全关。
struct FuzzyOptions {
    bool zhiChiShi = false;
    bool nl = false;
    bool nasal = false;

    bool any() const { return zhiChiShi || nl || nasal; }
};

/// 延迟模糊候选的信号阈值。
/// 停顿：候选窗保持打开且无按键达到这么久；翻页：按过几次翻页键；
/// 多次尝试：同一串被放弃后重打累计达到几次。
inline constexpr std::chrono::milliseconds kFuzzyDelayPause{2000};
inline constexpr int kFuzzyDelayPageTurns = 1;
inline constexpr int kFuzzyDelayRepeatAttempts = 2;
/// 延迟触发的模糊候选默认落在前几条精确候选之后（0 起）。
/// 权重更高时最多挪到第 2 位，绝不顶掉已有的第 1 条精确候选。
/// 每次只追加一条最合适的模糊候选，不连出多个变体。
inline constexpr std::size_t kFuzzyDelayExactLead = 2;

/// 把 keys 展开成等价写法，含自身。
/// 去重、保序、最多 8 条；替换字符少的在前，等距保持生成顺序。
/// 只处理小写 ASCII 字母，其余原样返回。
std::vector<std::string> expand(std::string_view keys,
                                const FuzzyOptions &opt);

/// 给模糊候选加正确拼音标注：字体 + 原串 zhiti + 写法 ziti → 字(zi)体。
/// 只标与输入不同的音节；字数与音节数对不上时原样返回。
std::string annotateFuzzy(std::string_view text, std::string_view typedKeys,
                          std::string_view variant);

} // namespace huixin
