#pragma once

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

/// 把 keys 展开成等价写法，含自身。
/// 去重、保序、最多 8 条；替换字符少的在前，等距保持生成顺序。
/// 只处理小写 ASCII 字母，其余原样返回。
std::vector<std::string> expand(std::string_view keys,
                                const FuzzyOptions &opt);

} // namespace huixin
