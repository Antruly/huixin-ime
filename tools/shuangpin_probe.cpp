// huixin-shuangpin-probe：三套双拼方案的离线断言。
// 前半段只查内存里的表，不接输入法、不读文件；后半段接 PinyinSession，
// 验接入后的解码、preedit 与简拼/纠错/模糊音/短语/v 前缀的共存。
// 输出固定前缀，便于 grep：
//   scheme: name=<flypy|ms|abc> cases=<n> pass=<n>
//   decode: keys=<ab> syllable=<x> ok=<0|1>
//   literal: keys=<a> syllable=<a> ok=1
//   coexist: name=<x> ok=<0|1> detail
// 末行 total=<n> pass=<n> fail=<n>。
// 退出码：0 全过，1 有失败，3 词库或语言模型不可用（共存部分跑不了）。

#include "core/pinyin_core.h"
#include "core/shuangpin.h"

#include "core/platform.h"

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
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

// ---- 共存用例 ----

bool report(const char *name, bool ok, const std::string &detail) {
    ++gTotal;
    if (!ok) {
        ++gFailures;
    }
    std::printf("coexist: name=%s ok=%d %s\n", name, ok ? 1 : 0,
                detail.c_str());
    return ok;
}

/// 候选文本是否在列表里，顺手带上标记。
bool hasText(const std::vector<huixin::Candidate> &list,
             const std::string &text, std::string *badge = nullptr) {
    for (const auto &candidate : list) {
        if (candidate.text == text) {
            if (badge) {
                *badge = candidate.badge;
            }
            return true;
        }
    }
    return false;
}

std::string joinTop(const std::vector<huixin::Candidate> &list,
                    std::size_t count) {
    std::string out;
    for (std::size_t i = 0; i < list.size() && i < count; ++i) {
        if (!out.empty()) {
            out += ',';
        }
        out += list[i].text;
    }
    return out;
}

/// 造一份只给本探针用的临时短语表，退出时删掉。
std::string writePhraseFile() {
    std::error_code ec;
    const auto dir = std::filesystem::temp_directory_path(ec);
    if (ec) {
        return {};
    }
    const auto path = dir / "huixin-shuangpin-probe-phrases.txt";
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    if (!out) {
        return {};
    }
    out << "vsgo\t中国\n";
    out.close();
    return path.string();
}

/// 简拼：双拼方案下，原始键仍按全拼再解一遍，wj / bjdx 有候选。
void runAbbrev(huixin::PinyinCore &core) {
    huixin::PinyinSession session(core.ime(), &core.corrector());
    session.setShuangpin(huixin::Scheme::Flypy);
    // 逐键输入，与引擎按键路径一致。
    for (const char *p = "wj"; *p; ++p) {
        session.type(std::string(1, *p));
    }
    const auto &list = session.candidates();
    const bool ok = hasText(list, "文件");
    report("abbrev", ok,
           "keys=wj found=" + std::to_string(ok ? 1 : 0) +
               " top=" + joinTop(list, 3));

    session.clear();
    for (const char *p = "bjdx"; *p; ++p) {
        session.type(std::string(1, *p));
    }
    const auto &longList = session.candidates();
    const bool longOk = hasText(longList, "北京大学");
    report("abbrev-long", longOk,
           "keys=bjdx found=" + std::to_string(longOk ? 1 : 0) +
               " top=" + joinTop(longList, 3));
}

/// 纠错：解不出双拼的串整串回退全拼，纠错与全拼时逐条相同。
void runCorrection(huixin::PinyinCore &core) {
    huixin::PinyinSession shuangpin(core.ime(), &core.corrector());
    shuangpin.setShuangpin(huixin::Scheme::Flypy);
    for (const char *p = "dogn"; *p; ++p) {
        shuangpin.type(std::string(1, *p));
    }
    const auto &withScheme = shuangpin.candidates();

    huixin::PinyinSession plain(core.ime(), &core.corrector());
    for (const char *p = "dogn"; *p; ++p) {
        plain.type(std::string(1, *p));
    }
    const auto &baseline = plain.candidates();

    bool same = withScheme.size() == baseline.size();
    bool corrected = false;
    for (std::size_t i = 0; same && i < withScheme.size(); ++i) {
        same = withScheme[i].text == baseline[i].text &&
               withScheme[i].correction == baseline[i].correction &&
               withScheme[i].rule == baseline[i].rule;
        corrected = corrected || withScheme[i].correction;
    }
    report("correction", same && corrected,
           "keys=dogn same_as_none=" + std::to_string(same ? 1 : 0) +
               " corrected=" + std::to_string(corrected ? 1 : 0) +
               " top=" + joinTop(withScheme, 3));
}

/// 模糊音：双拼还原后的音节照常展开模糊组，且排在精确组之后。
void runFuzzy(huixin::PinyinCore &core) {
    huixin::FuzzyOptions zcs;
    zcs.zhiChiShi = true;
    huixin::PinyinSession session(core.ime(), &core.corrector());
    session.setShuangpin(huixin::Scheme::Flypy);
    session.setFuzzy(zcs);
    // z + s = zong，g + o = guo：还原串是 zongguo，
    // 模糊 zh/z 后应多出「中国」这类候选。
    for (const char *p = "zsgo"; *p; ++p) {
        session.type(std::string(1, *p));
    }
    const auto &list = session.candidates();
    bool fuzzyFound = false;
    bool orderOk = true;
    bool seenFuzzy = false;
    for (const auto &candidate : list) {
        if (candidate.fuzzy) {
            seenFuzzy = true;
            fuzzyFound = fuzzyFound || candidate.text == "中国";
        } else if (seenFuzzy) {
            orderOk = false;
        }
    }
    report("fuzzy", fuzzyFound && orderOk,
           "keys=zsgo decoded=zongguo fuzzy_zhongguo=" +
               std::to_string(fuzzyFound ? 1 : 0) +
               " exact_first=" + std::to_string(orderOk ? 1 : 0) +
               " top=" + joinTop(list, 3));
}

/// 短语与 v 前缀：整段表仍按原始键命中，插在拼音候选之前。
void runPhraseAndEmoji(huixin::PinyinCore &core, const std::string &phrasePath) {
    if (!phrasePath.empty()) {
        huixin::PhraseTable table(phrasePath);
        huixin::PinyinSession session(core.ime(), &core.corrector());
        session.setShuangpin(huixin::Scheme::Flypy);
        session.setPhrases(&table);
        for (const char *p = "vsgo"; *p; ++p) {
            session.type(std::string(1, *p));
        }
        const auto &list = session.candidates();
        std::string badge;
        const bool found = hasText(list, "中国", &badge);
        const bool front = !list.empty() && list.front().text == "中国";
        report("phrase", found && badge == "短语" && front,
               "keys=vsgo found=" + std::to_string(found ? 1 : 0) +
                   " badge=" + (badge.empty() ? "-" : badge) +
                   " front=" + std::to_string(front ? 1 : 0));
    }

    huixin::PinyinSession session(core.ime(), &core.corrector());
    session.setShuangpin(huixin::Scheme::Flypy);
    session.setEmoji(core.emoji());
    for (const char *p = "vweixiao"; *p; ++p) {
        session.type(std::string(1, *p));
    }
    const auto &list = session.candidates();
    const bool found = hasText(list, "😊");
    report("emoji", found,
           "keys=vweixiao found=" + std::to_string(found ? 1 : 0) +
               " top=" + joinTop(list, 3));
}

/// 接入本身：还原后出候选、preedit 两种显示、部分上屏截原始键。
void runIntegration(huixin::PinyinCore &core) {
    huixin::PinyinSession session(core.ime(), &core.corrector());
    session.setShuangpin(huixin::Scheme::Flypy);
    // 逐键输入，触发中间态那一步的还原与候选。
    for (const char *p = "vsgo"; *p; ++p) {
        session.type(std::string(1, *p));
    }
    const auto &list = session.candidates();
    const std::string top = list.empty() ? "" : list.front().text;
    const std::string rawPreedit = session.preedit();
    report("decode-sentence", top == "中国",
           "keys=vsgo top=" + (top.empty() ? "-" : top));
    report("preedit-raw", rawPreedit == "vsgo", "preedit=" + rawPreedit);

    session.setShowFullPinyin(true);
    const std::string fullPreedit = session.preedit();
    report("preedit-full", fullPreedit == "zhongguo",
           "preedit=" + fullPreedit);
    session.setShowFullPinyin(false);

    // 选单字「中」：只吃掉第一个音节，原始键应剩 go。
    std::size_t index = list.size();
    for (std::size_t i = 0; i < list.size(); ++i) {
        if (list[i].text == "中") {
            index = i;
            break;
        }
    }
    std::string text;
    bool complete = true;
    const bool selected = index < list.size() &&
                          session.select(index, text, &complete);
    report("partial",
           selected && text == "中" && !complete && session.keys() == "go",
           "selected=" + std::to_string(selected ? 1 : 0) + " text=" + text +
               " complete=" + std::to_string(complete ? 1 : 0) +
               " keys=" + session.keys());
}

} // namespace

int main() {
    // 共存用例会加载词库，日志只留告警。
    huixin::platform::setLogLevel(huixin::platform::LogLevel::Error);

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

    huixin::PinyinCore core;
    if (!core.available()) {
        std::printf("coexist: core unavailable\n");
        std::printf("total=%d pass=%d fail=%d\n", gTotal, gTotal - gFailures,
                    gFailures);
        return 3;
    }
    core.setupCorrection();

    const std::string phrasePath = writePhraseFile();
    runAbbrev(core);
    runCorrection(core);
    runFuzzy(core);
    runPhraseAndEmoji(core, phrasePath);
    runIntegration(core);

    if (!phrasePath.empty()) {
        std::error_code ec;
        std::filesystem::remove(phrasePath, ec);
    }

    std::printf("total=%d pass=%d fail=%d\n", gTotal, gTotal - gFailures,
                gFailures);
    return gFailures == 0 ? 0 : 1;
}
