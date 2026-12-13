#include "money.h"

#include <algorithm>
#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace huixin {

namespace {

constexpr std::string_view kDigits[] = {"零", "壹", "贰", "叁", "肆",
                                        "伍", "陆", "柒", "捌", "玖"};
constexpr std::string_view kUnits[] = {"", "拾", "佰", "仟"};
constexpr std::string_view kGroupUnits[] = {"", "万", "亿", "万亿"};

/// 一个至多四位的组 → 组内大写，组内零合并成一个、末尾零不出字。
std::string upperGroup(std::string_view group) {
    std::string part;
    bool pendingZero = false;
    for (std::size_t i = 0; i < group.size(); ++i) {
        const int digit = group[i] - '0';
        const std::size_t unit = group.size() - 1 - i;
        if (digit == 0) {
            pendingZero = !part.empty();
            continue;
        }
        if (pendingZero) {
            part += kDigits[0];
            pendingZero = false;
        }
        part += kDigits[digit];
        part += kUnits[unit];
    }
    return part;
}

/// 一串纯数字 → 大写。四位一组从高到低拼：组间遇到整组为零，
/// 或本组不足四位的千位（组值 < 1000）时补一个「零」。
std::string upperInteger(std::string_view digits) {
    // 去掉前导零；全零时结果为空，调用方按「零元」处理。
    std::size_t begin = 0;
    while (begin + 1 < digits.size() && digits[begin] == '0') {
        ++begin;
    }
    digits = digits.substr(begin);

    // 从右边按四位切，groups[0] 是最高一级。
    std::vector<std::string_view> groups;
    for (std::size_t end = digits.size();; end = end > 4 ? end - 4 : 0) {
        const std::size_t start = end >= 4 ? end - 4 : 0;
        groups.push_back(digits.substr(start, end - start));
        if (start == 0) {
            break;
        }
    }
    std::reverse(groups.begin(), groups.end());

    std::string out;
    bool pendingZero = false;
    for (std::size_t i = 0; i < groups.size(); ++i) {
        const std::string_view group = groups[i];
        const std::size_t level = groups.size() - 1 - i;
        const std::string part = upperGroup(group);
        if (part.empty()) {
            // 整组为零：不写组单位，零位留给下一组补。
            pendingZero = true;
            continue;
        }
        if (!out.empty() &&
            (pendingZero || group.front() == '0')) {
            out += kDigits[0];
        }
        out += part;
        out += kGroupUnits[level];
        pendingZero = false;
    }
    return out;
}

} // namespace

std::optional<std::string> moneyUpper(std::string_view digits) {
    if (digits.empty() || digits.size() > 20) {
        return std::nullopt;
    }
    const auto dot = digits.find('.');
    if (dot != std::string_view::npos &&
        digits.find('.', dot + 1) != std::string_view::npos) {
        return std::nullopt;
    }
    const std::string_view integer =
        dot == std::string_view::npos ? digits : digits.substr(0, dot);
    const std::string_view fraction =
        dot == std::string_view::npos ? std::string_view()
                                      : digits.substr(dot + 1);
    // `12.` 合法（整数位必有），`.5` 合法（小数位必有），`.` 两个都没有。
    if (integer.empty() && fraction.empty()) {
        return std::nullopt;
    }
    for (const char c : integer) {
        if (c < '0' || c > '9') {
            return std::nullopt;
        }
    }
    for (const char c : fraction) {
        if (c < '0' || c > '9') {
            return std::nullopt;
        }
    }
    if (integer.size() > 16) {
        return std::nullopt;
    }

    // 小数第三位起截断；只取角、分。
    const int jiao = !fraction.empty() ? fraction[0] - '0' : 0;
    const int fen = fraction.size() > 1 ? fraction[1] - '0' : 0;
    const std::string whole = upperInteger(integer);
    const bool wholeZero = whole.empty();

    std::string out;
    if (!wholeZero) {
        out = whole + "元";
    }
    if (jiao > 0) {
        out += std::string(kDigits[jiao]) + "角";
    }
    if (fen > 0) {
        // 有分无角且整数非零时，角位补零：1.05 → 壹元零伍分。
        if (jiao == 0 && !wholeZero) {
            out += "零";
        }
        out += std::string(kDigits[fen]) + "分";
    }
    if (jiao == 0 && fen == 0) {
        // 只有 0 元几分的串才补零元；整元补「整」。
        return wholeZero ? "零元整" : whole + "元整";
    }
    return out;
}

} // namespace huixin
