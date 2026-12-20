#pragma once

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>

namespace huixin {

/// 数字金额大写。输入只认「数字 + 至多一个 `.`」的串，
/// 长度不超过 20、整数部分不超过 16 位；不合规返回 nullopt。
/// 口径见 docs/verification/b92.md 第 1 节。
std::optional<std::string> moneyUpper(std::string_view digits);

/// `j/` 金额通道读光标前数字时允许的最长数字串（含小数点）。
inline constexpr std::size_t kMoneyTailMaxLength = 32;

/// 从光标前文本尾部截出金额数字串：数字与至多一个 `.`，末尾必须是数字，
/// 整数部分至少一位；前面紧挨着 `¥` / `￥` 也算（返回时不带符号）。
/// 超过 32 个字符或有多个小数点/尾部不是数字返回 nullopt。
std::optional<std::string_view> moneyTailBefore(std::string_view beforeCursor);

/// 两位小数金额：`¥12.70`。输入口径与 moneyUpper 相同，不合规返回 nullopt。
std::optional<std::string> moneyDecimal(std::string_view digits);

/// 带前缀的大写金额：`人民币壹拾贰元柒角整`；已有「整」不重复补，
/// 以「分」结尾时也不补「整」。
std::optional<std::string> moneyRmbUpper(std::string_view digits);

} // namespace huixin
