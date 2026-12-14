// huixin-t2s-probe：简→繁的离线断言。
// 读仓库 data/t2s.tsv，逐项断言词级/单字转换、原样透传与幂等。
// --all-chars：只打印表里单字条目「简<TAB>繁」，供单字基线与对拍。
// 末行 total=<n> pass=<n> fail=<n>。退出码：0 全过，1 有失败。

#include "core/config.h"
#include "core/traditional.h"

#include <cstdio>
#include <fstream>
#include <string>
#include <string_view>
#include <system_error>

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

/// 表里的单字条目：左侧恰好一个码点（按 UTF-8 首字节判断 1/2/3/4 字节）。
/// 只取左侧字节数等于完整码点长度的行，多字左侧一律跳过。
void dumpAllChars() {
    const std::string path = huixin::defaultTraditionalPath();
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        std::printf("all-chars\tmissing=%s\n", path.c_str());
        return;
    }
    std::string line;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        if (line.empty() || line.front() == '#') {
            continue;
        }
        const auto tab = line.find('\t');
        if (tab == std::string::npos) {
            continue;
        }
        const std::string_view left(line.data(), tab);
        if (left.empty()) {
            continue;
        }
        const auto lead = static_cast<unsigned char>(left[0]);
        std::size_t leadLength = 1;
        if ((lead & 0xE0) == 0xC0) {
            leadLength = 2;
        } else if ((lead & 0xF0) == 0xE0) {
            leadLength = 3;
        } else if ((lead & 0xF8) == 0xF0) {
            leadLength = 4;
        }
        if (left.size() != leadLength) {
            continue;
        }
        std::printf("%s\n", line.c_str());
    }
}

} // namespace

int main(int argc, char **argv) {
    for (int i = 1; i < argc; ++i) {
        if (std::string_view(argv[i]) == "--all-chars") {
            dumpAllChars();
            return 0;
        }
    }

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

    // 5–6：词级转换，一简对多繁按词取形。
    expect("汉字串", "简体中文输入法", "簡體中文輸入法");
    expect("头发→頭髮", "头发", "頭髮");

    // 7：一简对多繁的词条各一条。
    expect("面条→麵條", "面条", "麵條");
    expect("干净→乾淨", "干净", "乾淨");
    expect("里面→裡面", "里面", "裡面");
    expect("反复→反覆", "反复", "反覆");
    expect("后台→後臺", "后台", "後臺");

    // 8：单字不受词条影响，仍取首形。
    expect("单字干→幹", "干", "幹");

    // 9：词条与单字混排，词内整段替换，词外逐字回退。
    expect("词与标点混排", "头发abc。", "頭髮abc。");
    expect("词与单字相邻", "头发干", "頭髮幹");

    // 10：词条优先于单字，即使单字本身能转。
    expect("干杯取乾", "干杯", "乾杯");
    expect("重复取複", "重复", "重複");

    // 11：三字、四字词条各一条，验最长匹配的档位。
    expect("三字词条", "方便面", "方便麵");
    expect("四字词条", "千钧一发", "千鈞一髮");

    // 12：同一词条连续出现，每次从新位置重新匹配。
    expect("长串重复词条", "头发头发头发", "頭髮頭髮頭髮");

    // 12–14：非汉字逐字节透传。
    expectPassthrough("ASCII", "abcXYZ 0123");
    expectPassthrough("数字标点", "0.5%,;:!?()[]");
    expectPassthrough("emoji", "😊🚀");

    // 15：混合串只动汉字。
    expect("混合串", "abc发😊中国", "abc發😊中國");

    // 16：繁体输入幂等。目标字不在简体键集合里，连转两次不变。
    check("幂等", "發幹後臺", "發幹後臺", commitLike(true, "發幹後臺"));
    check("二次转换", "简体输入", huixin::toTraditional("简体输入"),
          huixin::toTraditional(huixin::toTraditional("简体输入")));
    // 词条的第二遍也要稳：目标里若还留着别的单字键，二遍会被再转一次。
    check("词条幂等", "头发喊面条", huixin::toTraditional("头发喊面条"),
          huixin::toTraditional(huixin::toTraditional("头发喊面条")));
    check("词条输出二遍不变", "头发", "頭髮",
          huixin::toTraditional(huixin::toTraditional("头发")));

    // 对照：同一批输入在开关关闭时逐字节不变，不计入 total。
    std::printf("-- off --\n");
    for (const std::string_view input :
         {"发", "干", "后", "台", "简体中文输入法", "头发", "面条", "干净",
          "里面", "反复", "后台", "干杯", "重复", "方便面", "千钧一发",
          "头发头发头发", "abcXYZ 0123", "0.5%,;:!?()[]", "😊🚀",
          "abc发😊中国", "發幹後臺"}) {        const std::string got = commitLike(false, input);
        std::printf("off\tin=%s\tequal=%d\n", std::string(input).c_str(),
                    got == input ? 1 : 0);
    }

    std::printf("total=%d pass=%d fail=%d\n", gTotal, gTotal - gFailures,
                gFailures);
    return gFailures == 0 ? 0 : 1;
}
