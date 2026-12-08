// huixin-shuangpin-probe：三套双拼方案的离线断言。
// 只查内存里的表，不接输入法、不读文件。
// 输出固定前缀，便于 grep：
//   scheme: name=<flypy|ms|abc> cases=<n> pass=<n>
//   decode: keys=<ab> syllable=<x> ok=<0|1>
//   literal: keys=<a> syllable=<a> ok=1
// 末行 total=<n> pass=<n> fail=<n>。
// 退出码：0 全过，1 有失败。

#include "../src/shuangpin.h"

#include <cstddef>
#include <cstdio>
#include <string>
#include <vector>

namespace {

int gTotal = 0;
int gFailures = 0;

/// 一条两键用例。期望音节用 v 写 ü（lve、nv），与音节表一致。
struct Case {
    const char *keys;
    const char *syllable;
};

/// 零声母、zh/ch/sh、er 每套都覆盖；其余挑同键双韵母的歧义项。
constexpr Case kFlypyCases[] = {
    {"ad", "ai"},    {"aj", "an"},  {"ah", "ang"}, {"ac", "ao"},
    {"ew", "ei"},    {"ef", "en"},  {"eg", "eng"}, {"er", "er"},
    {"ou", "ou"},    {"vs", "zhong"}, {"ih", "chang"}, {"uh", "shang"},
    {"va", "zha"},   {"ia", "cha"}, {"ua", "sha"}, {"vl", "zhuang"},
    {"ir", "chuan"}, {"uk", "shuai"}, {"bg", "beng"}, {"js", "jiong"},
    {"lt", "lve"},   {"nv", "nv"},  {"wj", "wan"}, {"jk", "jing"},
    {"dz", "dou"},
};

constexpr Case kMsCases[] = {
    {"oa", "a"},     {"ol", "ai"},  {"oj", "an"},  {"oh", "ang"},
    {"ok", "ao"},    {"oz", "ei"},  {"of", "en"},  {"og", "eng"},
    {"or", "er"},    {"ob", "ou"},  {"vs", "zhong"}, {"ih", "chang"},
    {"uh", "shang"}, {"va", "zha"}, {"ia", "cha"}, {"ua", "sha"},
    {"vd", "zhuang"}, {"ir", "chuan"}, {"uy", "shuai"}, {"bg", "beng"},
    {"js", "jiong"}, {"lv", "lve"}, {"ny", "nv"},  {"d;", "ding"},
    {"b;", "bing"},
};

constexpr Case kAbcCases[] = {
    {"oa", "a"},     {"ol", "ai"},  {"oj", "an"},  {"oh", "ang"},
    {"ok", "ao"},    {"oq", "ei"},  {"of", "en"},  {"og", "eng"},
    {"or", "er"},    {"ob", "ou"},  {"as", "zhong"}, {"eh", "chang"},
    {"vh", "shang"}, {"aa", "zha"}, {"ea", "cha"}, {"va", "sha"},
    {"at", "zhuang"}, {"ep", "chuan"}, {"vc", "shuai"}, {"bg", "beng"},
    {"js", "jiong"}, {"lm", "lve"}, {"nv", "nv"},  {"bi", "bi"},
    {"dz", "diao"},
};

/// 单键成音节。小鹤、微软 a / o / e，智能 ABC 只有 o。
struct LiteralCase {
    huixin::Scheme scheme;
    const char *keys;
};

constexpr LiteralCase kLiterals[] = {
    {huixin::Scheme::Flypy, "a"}, {huixin::Scheme::Flypy, "o"},
    {huixin::Scheme::Flypy, "e"}, {huixin::Scheme::Ms, "a"},
    {huixin::Scheme::Ms, "o"},    {huixin::Scheme::Ms, "e"},
    {huixin::Scheme::Abc, "o"},
};

template <typename T, std::size_t N>
constexpr std::size_t countOf(const T (&)[N]) {
    return N;
}

const char *nameOf(huixin::Scheme scheme) {
    switch (scheme) {
    case huixin::Scheme::Flypy:
        return "flypy";
    case huixin::Scheme::Ms:
        return "ms";
    case huixin::Scheme::Abc:
        return "abc";
    case huixin::Scheme::None:
        break;
    }
    return "none";
}

struct Result {
    std::string syllable;
    bool decoded = false;
    bool ok = false;
};

/// 跑一套方案的两键用例：先打印方案汇总，再逐条打明细。
void runScheme(huixin::Scheme scheme, const Case *cases, std::size_t count) {
    std::vector<Result> results(count);
    std::size_t pass = 0;
    for (std::size_t i = 0; i < count; ++i) {
        Result &result = results[i];
        result.decoded = huixin::decode(scheme, cases[i].keys[0],
                                        cases[i].keys[1], result.syllable);
        result.ok = result.decoded && result.syllable == cases[i].syllable;
        ++gTotal;
        if (result.ok) {
            ++pass;
        } else {
            ++gFailures;
        }
    }
    std::printf("scheme: name=%s cases=%zu pass=%zu\n", nameOf(scheme), count,
                pass);
    for (std::size_t i = 0; i < count; ++i) {
        std::printf("decode: keys=%s syllable=%s ok=%d\n", cases[i].keys,
                    results[i].decoded ? results[i].syllable.c_str()
                                       : "<none>",
                    results[i].ok ? 1 : 0);
    }
}

} // namespace

int main() {
    runScheme(huixin::Scheme::Flypy, kFlypyCases, countOf(kFlypyCases));
    runScheme(huixin::Scheme::Ms, kMsCases, countOf(kMsCases));
    runScheme(huixin::Scheme::Abc, kAbcCases, countOf(kAbcCases));

    for (const auto &item : kLiterals) {
        std::string syllable;
        const bool decoded = huixin::decodeSingle(item.scheme, item.keys[0],
                                                  syllable);
        const bool ok = decoded && syllable == item.keys;
        ++gTotal;
        if (!ok) {
            ++gFailures;
        }
        std::printf("literal: keys=%s syllable=%s ok=%d\n", item.keys,
                    decoded ? syllable.c_str() : "<none>", ok ? 1 : 0);
    }

    std::printf("total=%d pass=%d fail=%d\n", gTotal, gTotal - gFailures,
                gFailures);
    return gFailures == 0 ? 0 : 1;
}
