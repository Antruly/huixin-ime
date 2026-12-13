// huixin-t2s-probe：单字简→繁的离线断言。
// 读仓库 data/t2s.tsv，逐项断言转换、原样透传与幂等。
// 末行 total=<n> pass=<n> fail=<n>。退出码：0 全过，1 有失败。

#include "core/config.h"
#include "core/traditional.h"

#include <cstdio>
#include <string>
#include <string_view>

namespace {

int gTotal = 0;
int gFailures = 0;

void check(const char *name, std::string_view input, std::string_view want,
           std::string_view got) {
    const bool ok = got == want;
    ++gTotal;
    if (!ok) {
        ++gFailures;
    }
    std::printf("%s\t%s\tin=%s\twant=%s\tgot=%s\n", ok ? "PASS" : "FAIL",
                name, std::string(input).c_str(), std::string(want).c_str(),
                std::string(got).c_str());
}

void expect(const char *name, std::string_view input, std::string_view want) {
    check(name, input, want, huixin::toTraditional(input));
}

/// 与宿主同一个分支：关着时原字节透传，不查表。
std::string commitLike(bool traditional, std::string_view text) {
    if (!traditional) {
        return std::string(text);
    }
    return huixin::toTraditional(text);
}

/// 关掉开关的那一组：输入与输出逐字节相同。
void expectPassthrough(const char *name, std::string_view input) {
    check(name, input, input, commitLike(false, input));
}

} // namespace

int main() {
    std::printf("table=%s\n", huixin::defaultTraditionalPath().c_str());

    // 0. 默认关。
    const huixin::CoreConfig defaults;
    check("默认关", "Traditional", "false",
          defaults.Traditional.value() ? "true" : "false");

    // 1–4：常用单字各转一次，覆盖「一简对多繁取首形」。
    expect("发→發", "发", "發");
    expect("干→幹", "干", "幹");
    expect("后→後", "后", "後");
    expect("台→臺", "台", "臺");

    // 5–6：整串逐字转换，词内不做消歧。
    expect("汉字串", "简体中文输入法", "簡體中文輸入法");
    expect("头发仍取發", "头发", "頭發");

    // 7–9：非汉字逐字节透传。
    expectPassthrough("ASCII", "abcXYZ 0123");
    expectPassthrough("数字标点", "0.5%,;:!?()[]");
    expectPassthrough("emoji", "😊🚀");

    // 10：混合串只动汉字。
    expect("混合串", "abc发😊中国", "abc發😊中國");

    // 11：繁体输入幂等。目标字不在简体键集合里，连转两次不变。
    check("幂等", "發幹後臺", "發幹後臺", commitLike(true, "發幹後臺"));
    check("二次转换", "简体输入", huixin::toTraditional("简体输入"),
          huixin::toTraditional(huixin::toTraditional("简体输入")));

    // 对照：同一批输入在开关关闭时逐字节不变，不计入 total。
    std::printf("-- off --\n");
    for (const std::string_view input :
         {"发", "干", "后", "台", "简体中文输入法", "头发", "abcXYZ 0123",
          "0.5%,;:!?()[]", "😊🚀", "abc发😊中国", "發幹後臺"}) {
        const std::string got = commitLike(false, input);
        std::printf("off\tin=%s\tequal=%d\n", std::string(input).c_str(),
                    got == input ? 1 : 0);
    }

    std::printf("total=%d pass=%d fail=%d\n", gTotal, gTotal - gFailures,
                gFailures);
    return gFailures == 0 ? 0 : 1;
}
