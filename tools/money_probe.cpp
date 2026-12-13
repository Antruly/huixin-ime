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
    std::printf("total=%d pass=%d fail=%d\n", gTotal, gTotal - gFailures,
                gFailures);
    return gFailures == 0 ? 0 : 1;
}
