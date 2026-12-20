// huixin-profdict-probe：专业词库包的离线断言。
// 读仓库 data/prof-*.tsv，逐项断言解析、开关隔离、候选落位与名额。
// 会话层同进程对照：不开包与开包后的候选清单逐条比较。
// 末行 total=<n> pass=<n> fail=<n>。退出码：0 全过，1 有失败。

#include "core/pinyin_core.h"
#include "core/prof_dict.h"

#include "core/platform.h"

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

int gTotal = 0;
int gFailures = 0;

void check(const char *name, bool ok, const std::string &detail) {
    ++gTotal;
    if (!ok) {
        ++gFailures;
    }
    std::printf("%s\t%s\t%s\n", ok ? "PASS" : "FAIL", name,
                detail.c_str());
}

std::string boolText(bool value) { return value ? "1" : "0"; }

/// 一个词按 UTF-8 算几个字。非法字节也各算一个。
std::size_t utf8Length(std::string_view text) {
    std::size_t count = 0;
    for (const char c : text) {
        if ((static_cast<unsigned char>(c) & 0xC0) != 0x80) {
            ++count;
        }
    }
    return count;
}

std::size_t countSpaces(std::string_view text) {
    std::size_t count = 0;
    for (const char c : text) {
        if (c == ' ') {
            ++count;
        }
    }
    return count;
}

std::string joinTexts(const std::vector<huixin::Candidate> &candidates,
                      std::size_t limit) {
    std::string out;
    const std::size_t count = std::min(limit, candidates.size());
    for (std::size_t i = 0; i < count; ++i) {
        if (i != 0) {
            out.push_back('|');
        }
        out += candidates[i].text;
    }
    return out;
}

/// 候选文本清单，逐条比对用。
std::vector<std::string> texts(const std::vector<huixin::Candidate> &list) {
    std::vector<std::string> out;
    out.reserve(list.size());
    for (const auto &candidate : list) {
        out.push_back(candidate.text);
    }
    return out;
}

bool containsText(const std::vector<huixin::Candidate> &list,
                  std::string_view text, std::size_t limit) {
    for (std::size_t i = 0; i < list.size() && i < limit; ++i) {
        if (list[i].text == text) {
            return true;
        }
    }
    return false;
}

bool hasProf(const std::vector<huixin::Candidate> &list) {
    for (const auto &candidate : list) {
        if (candidate.badge == "专") {
            return true;
        }
    }
    return false;
}

std::size_t phraseCount(const std::vector<huixin::Candidate> &list) {
    std::size_t count = 0;
    for (const auto &candidate : list) {
        if (candidate.phrase) {
            ++count;
        }
    }
    return count;
}

/// 与插件同一套挂法：简拼表、用户词库；专业词库按需接。
std::unique_ptr<huixin::PinyinSession> makeSession(huixin::PinyinCore &core) {
    auto session = std::make_unique<huixin::PinyinSession>(
        core.ime(), &core.corrector());
    session->setAbbrevIndex(&core.abbrevIndex());
    session->setUserDict(&core.userDict());
    return session;
}

std::vector<huixin::Candidate> type(huixin::PinyinSession &session,
                                    const std::string &keys) {
    session.type(keys);
    return session.candidates();
}

/// 直接读表文件，逐行核对「字数 = 拼音段数」，并数有效行。
/// 返回 false 表示文件读不动。
bool checkTableFile(const std::string &path, std::size_t &lines,
                    std::string &firstBad) {
    lines = 0;
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        firstBad = "打不开 " + path;
        return false;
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
            firstBad = line;
            return true;
        }
        const std::string_view word(line.data(), tab);
        std::string_view pinyin(line.data() + tab + 1,
                               line.size() - tab - 1);
        while (!pinyin.empty() &&
               (pinyin.front() == ' ' || pinyin.front() == '\t')) {
            pinyin.remove_prefix(1);
        }
        while (!pinyin.empty() &&
               (pinyin.back() == ' ' || pinyin.back() == '\t')) {
            pinyin.remove_suffix(1);
        }
        const std::size_t chars = utf8Length(word);
        const std::size_t syllables = countSpaces(pinyin) + 1;
        if (chars < 2 || chars > 4 || chars != syllables) {
            firstBad = line;
            return true;
        }
        ++lines;
    }
    return true;
}

void checkParsing(const huixin::ProfDict &dict,
                  const huixin::ProfDictPaths &paths) {
    const std::string bad = "bad=" + std::to_string(dict.badLines());
    check("解析坏行", dict.badLines() == 0, bad);
    const std::pair<huixin::ProfPack, const std::string *> packs[] = {
        {huixin::ProfPack::code, &paths.code},
        {huixin::ProfPack::med, &paths.med},
        {huixin::ProfPack::law, &paths.law},
    };
    for (const auto &[pack, path] : packs) {
        const std::size_t size = dict.size(pack);
        check("包条目数", size >= 2000,
              "pack=" + std::to_string(static_cast<int>(pack)) +
                  " size=" + std::to_string(size));
        std::size_t lines = 0;
        std::string firstBad;
        const bool readable = checkTableFile(*path, lines, firstBad);
        // 文件有效行数要与装载结果一致：解析口径没把好行判掉。
        check("逐条字数=段数",
              readable && firstBad.empty() && lines == size,
              "pack=" + std::to_string(static_cast<int>(pack)) +
                  " lines=" + std::to_string(lines) +
                  (firstBad.empty() ? "" : " first=" + firstBad));
        // 装载后的条目再核一遍，防止解析与段数计数脱节。
        bool shape = true;
        std::string entryBad;
        for (const auto &entry : dict.entries(pack)) {
            if (entry.syllables < 2 || entry.syllables > 4) {
                shape = false;
                entryBad = entry.word;
                break;
            }
        }
        check("装载段数在界内", shape,
              "pack=" + std::to_string(static_cast<int>(pack)) +
                  (entryBad.empty() ? "" : " first=" + entryBad));
    }
    // 词不重复：同一包内按文本查重，跨包也不许重。
    bool unique = true;
    std::string duplicate;
    std::vector<std::string> seen;
    for (const auto pack : {huixin::ProfPack::code, huixin::ProfPack::med,
                            huixin::ProfPack::law}) {
        for (const auto &entry : dict.entries(pack)) {
            for (const auto &existing : seen) {
                if (existing == entry.word) {
                    unique = false;
                    duplicate = entry.word;
                }
            }
            seen.push_back(entry.word);
        }
    }
    check("词不重复", unique, duplicate.empty() ? "unique=1" : "dup=" + duplicate);
}

void checkMatch(const huixin::ProfDict &dict) {
    using huixin::ProfMask;
    using huixin::ProfPack;
    const ProfMask off;
    const auto offHit = dict.match("bibao", off);
    check("全关不出词", offHit.empty(),
          "count=" + std::to_string(offHit.size()));

    ProfMask code;
    code.code = true;
    const auto codeHit = dict.match("bibao", code);
    check("编程包命中", codeHit.size() == 1 && codeHit[0] == "闭包",
          "count=" + std::to_string(codeHit.size()) +
              " first=" + (codeHit.empty() ? "-" : codeHit[0]));
    const auto codeMiss = dict.match("buluofen", code);
    check("编程包不串医学", codeMiss.empty(),
          "count=" + std::to_string(codeMiss.size()));

    ProfMask med;
    med.med = true;
    const auto medHit = dict.match("buluofen", med);
    check("医学包命中", medHit.size() == 1 && medHit[0] == "布洛芬",
          "count=" + std::to_string(medHit.size()) +
              " first=" + (medHit.empty() ? "-" : medHit[0]));

    ProfMask law;
    law.law = true;
    const auto lawHit = dict.match("bukekangli", law);
    check("法律包命中", lawHit.size() == 1 && lawHit[0] == "不可抗力",
          "count=" + std::to_string(lawHit.size()) +
              " first=" + (lawHit.empty() ? "-" : lawHit[0]));

    ProfMask all;
    all.code = all.med = all.law = true;
    const auto allHit = dict.match("bibao", all);
    check("合并顺序", allHit.size() == 1 && allHit[0] == "闭包",
          "count=" + std::to_string(allHit.size()));

    check("按键去撇号", dict.match("bi'bao", code).size() == 1,
          "keys=bi'bao");
}

/// 开编程包后的三条具体 keys→词 命中断言：词库层与候选层都核。
void checkCodeHits(huixin::PinyinCore &core, const huixin::ProfDict &dict) {
    huixin::ProfMask code;
    code.code = true;
    struct Hit {
        const char *keys;
        const char *word;
    };
    const Hit hits[] = {
        {"bibao", "闭包"},
        {"duotai", "多态"},
        {"digui", "递归"},
    };
    for (const auto &hit : hits) {
        const auto matched = dict.match(hit.keys, code);
        const bool dictOk =
            !matched.empty() && matched.front() == hit.word;
        auto session = makeSession(core);
        session->setProfDict(&dict, code);
        const auto list = type(*session, hit.keys);
        bool badgeOk = false;
        for (const auto &candidate : list) {
            if (candidate.text == hit.word) {
                badgeOk = candidate.badge == "专" && candidate.phrase;
                break;
            }
        }
        check("编程命中", dictOk && badgeOk,
              std::string("keys=") + hit.keys + " word=" + hit.word +
                  " dict=" + boolText(dictOk) + " badge=" +
                  boolText(badgeOk));
    }
}

/// 同进程对照：不开包与开包全关的候选逐条相同（文本、标记、规则、来源）。
void checkOffState(huixin::PinyinCore &core, const huixin::ProfDict &dict) {
    const huixin::ProfMask off;
    for (const char *keys : {"bibao", "buluofen", "bukekangli"}) {
        auto base = makeSession(core);
        auto closed = makeSession(core);
        closed->setProfDict(&dict, off);
        const auto baseList = type(*base, keys);
        const auto offList = type(*closed, keys);
        bool same = texts(baseList) == texts(offList);
        if (same) {
            for (std::size_t i = 0; i < baseList.size(); ++i) {
                if (baseList[i].badge != offList[i].badge ||
                    baseList[i].rule != offList[i].rule ||
                    baseList[i].correction != offList[i].correction ||
                    baseList[i].source != offList[i].source ||
                    baseList[i].phrase != offList[i].phrase) {
                    same = false;
                    break;
                }
            }
        }
        check("全关同基线", same,
              std::string("keys=") + keys +
                  " base=" + std::to_string(baseList.size()) +
                  " off=" + std::to_string(offList.size()));
    }
}

struct Row {
    const char *name;
    huixin::ProfMask mask;
    const char *keys;
    const char *want;
    const char *otherKeys;
};

void checkPacks(huixin::PinyinCore &core, const huixin::ProfDict &dict) {
    using huixin::ProfMask;
    ProfMask code;
    code.code = true;
    ProfMask med;
    med.med = true;
    ProfMask law;
    law.law = true;

    const Row rows[] = {
        {"单开编程", code, "bibao", "闭包", "buluofen"},
        {"单开医学", med, "buluofen", "布洛芬", "bibao"},
        {"单开法律", law, "bukekangli", "不可抗力", "buluofen"},
    };
    for (const auto &row : rows) {
        auto session = makeSession(core);
        session->setProfDict(&dict, row.mask);
        const auto list = type(*session, row.keys);
        const bool hit = containsText(list, row.want, 5);
        bool badgeOk = false;
        for (std::size_t i = 0; i < list.size() && i < 5; ++i) {
            if (list[i].text == row.want) {
                badgeOk = list[i].badge == "专" && list[i].phrase &&
                          list[i].source == row.keys;
            }
        }
        check(row.name, hit && badgeOk,
              std::string("keys=") + row.keys + " top5=" +
                  joinTexts(list, 5) + " badge=" + boolText(badgeOk));

        // 互不串只看专业层：系统词库本来就可能给出同名词
        // （本机的 libime 词库就有「布洛芬」），不能拿词是否存在判。
        auto other = makeSession(core);
        other->setProfDict(&dict, row.mask);
        const auto otherList = type(*other, row.otherKeys);
        check("互不串", !hasProf(otherList),
              std::string("keys=") + row.otherKeys + " prof=" +
                  boolText(hasProf(otherList)));
    }
}

/// 名额与落位：专业词插在 whole 层最前，最多 20 条；
/// 拼音候选之间的相对顺序不变（开包后的清单 = 专业层 + 开包前的清单，
/// 文本重复的条目被 insertWhole 去掉）。用「专业层条数 = 清单长度差」判。
void checkQuota(huixin::PinyinCore &core, const huixin::ProfDict &dict) {
    using huixin::ProfMask;
    ProfMask all;
    all.code = all.med = all.law = true;
    const ProfMask off;
    // 任务单点名的三个串：专业词本就在系统词库的头部，注入后前三名不变。
    for (const char *keys : {"bibao", "buluofen", "bukekangli"}) {
        auto closed = makeSession(core);
        closed->setProfDict(&dict, off);
        auto open = makeSession(core);
        open->setProfDict(&dict, all);
        const auto offList = type(*closed, keys);
        const auto onList = type(*open, keys);
        check("名额与前三名", phraseCount(onList) <= 20 &&
                                  joinTexts(offList, 3) == joinTexts(onList, 3),
              std::string("keys=") + keys + " phrase=" +
                  std::to_string(phraseCount(onList)) + " off3=" +
                  joinTexts(offList, 3) + " on3=" + joinTexts(onList, 3));
    }
    // 口径更宽的落位检查：系统词库没有的专业词（多态 / 头孢 / 调解）
    // 注入后落在第 0 名，其余候选保持原来的相对顺序。
    for (const char *keys : {"duotai", "toubao", "tiaojie"}) {
        auto closed = makeSession(core);
        closed->setProfDict(&dict, off);
        auto open = makeSession(core);
        open->setProfDict(&dict, all);
        const auto offList = type(*closed, keys);
        const auto onList = type(*open, keys);
        const std::size_t phrases = phraseCount(onList);
        if (phrases == 0) {
            check("名额与落位", false, std::string("keys=") + keys +
                                          " 没有专业层");
            continue;
        }
        // 专业层整段在最前，带「专」徽标；其余条目逐个来自开包前清单，
        // 相对顺序不变。文本与专业层重名的候选由 insertWhole 去掉，
        // 所以清单长度 = 专业层条数 + 保留的基线条目数。
        bool layoutOk = true;
        for (std::size_t i = 0; i < phrases && i < onList.size(); ++i) {
            if (!onList[i].phrase || onList[i].badge != "专") {
                layoutOk = false;
                break;
            }
        }
        std::size_t matched = 0;
        std::size_t cursor = 0;
        if (layoutOk) {
            for (std::size_t i = phrases; i < onList.size(); ++i) {
                const std::string &text = onList[i].text;
                const auto found = std::find_if(
                    offList.begin() + static_cast<std::ptrdiff_t>(cursor),
                    offList.end(), [&text](const huixin::Candidate &base) {
                        return base.text == text;
                    });
                if (found == offList.end()) {
                    layoutOk = false;
                    break;
                }
                cursor = static_cast<std::size_t>(found - offList.begin()) + 1;
                ++matched;
            }
        }
        check("名额与落位",
              phrases <= 20 && layoutOk &&
                  onList.size() == phrases + matched,
              std::string("keys=") + keys + " phrase=" +
                  std::to_string(phrases) + " off=" +
                  std::to_string(offList.size()) + " on=" +
                  std::to_string(onList.size()) + " kept=" +
                  std::to_string(matched));
    }
}

/// 自造夹具：同一读音 25 条，验合并上限与候选层名额。
bool writeFixture(const std::string &path, std::size_t count) {
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    if (!out) {
        return false;
    }
    out << "# 探针夹具\n";
    for (std::size_t i = 0; i < count; ++i) {
        // 两个生僻汉字拼成一个两字词，读 bi bao，只用于名额断言。
        std::string word;
        for (const char32_t code :
             {static_cast<char32_t>(0x4E00 + i),
              static_cast<char32_t>(0x9000 + i)}) {
            word.push_back(static_cast<char>(0xE0 | (code >> 12)));
            word.push_back(static_cast<char>(0x80 | ((code >> 6) & 0x3F)));
            word.push_back(static_cast<char>(0x80 | (code & 0x3F)));
        }
        out << word << "\tbi bao\n";
    }
    return static_cast<bool>(out);
}

void checkFixtureQuota(huixin::PinyinCore &core) {
    std::error_code ec;
    const std::filesystem::path dir =
        std::filesystem::temp_directory_path(ec);
    if (ec) {
        check("夹具名额", false, "无临时目录");
        return;
    }
    const std::filesystem::path path = dir / "huixin-profdict-fixture.tsv";
    if (!writeFixture(path.string(), 25)) {
        check("夹具名额", false, "夹具写不进去");
        return;
    }
    huixin::ProfDictPaths paths;
    paths.code = path.string();
    huixin::ProfDict fixture(paths);
    huixin::ProfMask mask;
    mask.code = true;
    const auto hits = fixture.match("bibao", mask);
    check("夹具合并上限", hits.size() == huixin::ProfDict::kMaxMatches,
          "size=" + std::to_string(hits.size()));

    auto closed = makeSession(core);
    auto open = makeSession(core);
    open->setProfDict(&fixture, mask);
    const auto offList = type(*closed, "bibao");
    const auto onList = type(*open, "bibao");
    const std::size_t phrases = phraseCount(onList);
    // 夹具词都不是拼音候选，整段插在最前：层内 20 条、总量 = 基线 + 20。
    const std::size_t onSize = onList.size();
    const std::size_t offSize = offList.size();
    check("夹具名额", phrases == huixin::ProfDict::kMaxMatches &&
                          onSize == offSize + phrases,
          "phrase=" + std::to_string(phrases) + " off=" +
              std::to_string(offSize) + " on=" + std::to_string(onSize));

    std::filesystem::remove(path, ec);

    // 超过单包上限：整包拒绝加载，不静默截断。
    const std::filesystem::path overPath =
        dir / "huixin-profdict-limit-over.tsv";
    const std::filesystem::path edgePath =
        dir / "huixin-profdict-limit-edge.tsv";
    if (!writeFixture(overPath.string(),
                      huixin::ProfDict::kMaxProfessionEntries + 1) ||
        !writeFixture(edgePath.string(),
                      huixin::ProfDict::kMaxProfessionEntries)) {
        check("上限拒绝加载", false, "夹具写不进去");
        return;
    }
    huixin::ProfDictPaths overPaths;
    overPaths.code = overPath.string();
    huixin::ProfDict overDict(overPaths);
    check("上限拒绝加载",
          overDict.size(huixin::ProfPack::code) == 0 &&
              !overDict.enabled(huixin::ProfPack::code),
          "limit=" +
              std::to_string(huixin::ProfDict::kMaxProfessionEntries) +
              " input=" +
              std::to_string(huixin::ProfDict::kMaxProfessionEntries + 1) +
              " size=" +
              std::to_string(overDict.size(huixin::ProfPack::code)));
    huixin::ProfDictPaths edgePaths;
    edgePaths.code = edgePath.string();
    huixin::ProfDict edgeDict(edgePaths);
    check("上限内照常加载",
          edgeDict.size(huixin::ProfPack::code) ==
              huixin::ProfDict::kMaxProfessionEntries,
          "limit=" +
              std::to_string(huixin::ProfDict::kMaxProfessionEntries) +
              " size=" +
              std::to_string(edgeDict.size(huixin::ProfPack::code)));
    std::filesystem::remove(overPath, ec);
    std::filesystem::remove(edgePath, ec);
}

} // namespace

int main() {
    // 命令行输出要能直接比对，日志只留告警。
    huixin::platform::setLogLevel(huixin::platform::LogLevel::Error);

    const auto paths = huixin::defaultProfDictPaths();
    std::printf("paths\tcode=%s\tmed=%s\tlaw=%s\n", paths.code.c_str(),
                paths.med.c_str(), paths.law.c_str());
    const huixin::ProfDict dict(paths);
    for (const auto pack : {huixin::ProfPack::code, huixin::ProfPack::med,
                            huixin::ProfPack::law}) {
        std::printf("pack\t%d\tsize=%zu\tbad=%zu\n",
                    static_cast<int>(pack), dict.size(pack),
                    dict.badLines());
    }

    checkParsing(dict, paths);
    checkMatch(dict);

    huixin::PinyinCore core;
    check("词库可用", core.available(), core.available() ? "ok" : "无词库");
    if (core.available()) {
        checkOffState(core, dict);
        checkCodeHits(core, dict);
        checkPacks(core, dict);
        checkQuota(core, dict);
        checkFixtureQuota(core);
    }

    std::printf("total=%d pass=%d fail=%d\n", gTotal, gTotal - gFailures,
                gFailures);
    return gFailures == 0 ? 0 : 1;
}
