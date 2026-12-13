#pragma once

#include <optional>
#include <string>
#include <string_view>

namespace huixin {

/// 数字金额大写。输入只认「数字 + 至多一个 `.`」的串，
/// 长度不超过 20、整数部分不超过 16 位；不合规返回 nullopt。
/// 口径见 docs/verification/b92.md 第 1 节。
std::optional<std::string> moneyUpper(std::string_view digits);

} // namespace huixin
