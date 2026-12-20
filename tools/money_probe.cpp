// huixin-money-probe：数字金额大写的离线断言。
// 逐行打印 money: keys=<串> first=<大写或空> ok=<0|1>，
// 末行 total=<n> pass=<n> fail=<n>。退出码：0 全过，1 有失败。

#include "core/money.h"

#include <cstdio>
#include <string>
#include <vector>

namespace {

int gTotal = 0;
int gFailures = 0;

void report(const std::string &keys, const std::string &want) {
    const auto upper = huixin::moneyUpper(keys);
    const std::string first = upper ? *upper : std::string();
    const bool ok = first == want;
    ++gTotal;
    if (!ok) {
        ++gFailures;
    }
    std::printf("money: keys=%s first=%s ok=%d\n", keys.c_str(), first.c_str(),
                ok ? 1 : 0);
}

void reportTail(const std::string &before, const std::string &want) {
    const auto tail = huixin::moneyTailBefore(before);
    const std::string got = tail ? std::string(*tail) : std::string();
    const bool ok = got == want;
    ++gTotal;
    if (!ok) {
        ++gFailures;
    }
    std::printf("money-tail: before=%s got=%s ok=%d\n", before.c_str(),
                got.c_str(), ok ? 1 : 0);
}

void reportDecimal(const std::string &digits, const std::string &want) {
    const auto value = huixin::moneyDecimal(digits);
    const std::string got = value ? *value : std::string();
    const bool ok = got == want;
    ++gTotal;
    if (!ok) {
        ++gFailures;
    }
    std::printf("money-decimal: digits=%s got=%s ok=%d\n", digits.c_str(),
                got.c_str(), ok ? 1 : 0);
}

void reportRmb(const std::string &digits, const std::string &want) {
    const auto value = huixin::moneyRmbUpper(digits);
    const std::string got = value ? *value : std::string();
    const bool ok = got == want;
    ++gTotal;
    if (!ok) {
        ++gFailures;
    }
    std::printf("money-rmb: digits=%s got=%s ok=%d\n", digits.c_str(),
                got.c_str(), ok ? 1 : 0);
}

} // namespace

int main() {
    struct Case {
        const char *keys;
        const char *want;
    };
    const std::vector<Case> cases = {
        // #573 正文的 8 条正常用例。
        {"1234", "壹仟贰佰叁拾肆元整"},
        {"1234.56", "壹仟贰佰叁拾肆元伍角陆分"},
        {"1005", "壹仟零伍元整"},
        {"10", "壹拾元整"},
        {"0.05", "伍分"},
        {"1.5", "壹元伍角"},
        {"100000000", "壹亿元整"},
        {"1234567890.12", "壹拾贰亿叁仟肆佰伍拾陆万柒仟捌佰玖拾元壹角贰分"},
        // 边界：全零、两个小数点、超长、纯点、前导零。
        {"0", "零元整"},
        {"0.00", "零元整"},
        {"00.5", "伍角"},
        {"1.2.3", ""},
        {"123456789012345678901", ""},
        {".", ""},
        {".5", "伍角"},
        {"0001234", "壹仟贰佰叁拾肆元整"},
        // 零位的合并与组间补零。
        {"10050000", "壹仟零伍万元整"},
        {"10001000", "壹仟万壹仟元整"},
        {"1.05", "壹元零伍分"},
        {"12.", "壹拾贰元整"},
        {"1.239", "壹元贰角叁分"},
    };
    for (const auto &c : cases) {
        report(c.keys, c.want);
    }

    // B298：j/ 触发读光标前数字的尾部截取。
    const std::vector<Case> tailCases = {
        {"12.7", "12.7"},
        {"abc12.7", "12.7"},
        {"¥12.7", "12.7"},
        {"￥1234.56", "1234.56"},
        {"12.7元", ""},
        {"12.", ""},
        {"12.7.8", ""},
        {".5", ""},
        {"abc", ""},
    };
    for (const auto &c : tailCases) {
        reportTail(c.keys, c.want);
    }
    reportTail(std::string(33, '9'), "");
    {
        const std::string maxTail(32, '8');
        reportTail(maxTail, maxTail);
    }

    // B298：候选 2 两位小数、候选 3 人民币前缀大写。
    const std::vector<Case> decimalCases = {
        {"12.7", "¥12.70"},
        {"1234", "¥1234.00"},
        {"1234.56", "¥1234.56"},
        {"00.5", "¥0.50"},
        {"1.239", "¥1.23"},
        {"abc", ""},
    };
    for (const auto &c : decimalCases) {
        reportDecimal(c.keys, c.want);
    }
    const std::vector<Case> rmbCases = {
        {"12.7", "人民币壹拾贰元柒角整"},
        {"1234", "人民币壹仟贰佰叁拾肆元整"},
        {"1234.56", "人民币壹仟贰佰叁拾肆元伍角陆分"},
        {"abc", ""},
    };
    for (const auto &c : rmbCases) {
        reportRmb(c.keys, c.want);
    }
    std::printf("total=%d pass=%d fail=%d\n", gTotal, gTotal - gFailures,
                gFailures);
    return gFailures == 0 ? 0 : 1;
}
