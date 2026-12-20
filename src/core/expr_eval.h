#pragma once

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>

namespace huixin {

/// 算式最长 64 字符；超长一律不算。
inline constexpr std::size_t kArithMaxLength = 64;

/// 四则运算求值：`0-9 . + - * / ( ) %`，含至少一个二元运算符。
/// 支持括号、乘除取余优先、一元正负号；拒绝非法字符、超长、
/// 不完整写法、除零 / 对零取余与非有限结果。
/// 结果固定 4 位小数四舍五入后去尾零，整数不带 `.0`。
std::optional<std::string> evalArith(std::string_view expr);

/// 从光标前文本尾部截出算式候选：只收算术字符（全角括号 `（）` 也算），
/// 最长 64 个字符；末尾必须是数字或 `)` / `）`。不判语法，交给 evalArith。
std::optional<std::string_view> arithTailBefore(std::string_view beforeCursor);

/// 把算式里的全角括号换成半角，其它字符必须是算术字符；
/// 含非法字符返回 nullopt。输出为 ASCII，字节数即原算式字符数。
std::optional<std::string> normalizeArith(std::string_view expr);

} // namespace huixin
