// huixin-emoji-probe：表情/符号表的离线断言。
// 默认读仓库 data/ 下的 emoji.tsv 与 symbols.tsv；找不到安装文件时退回源码目录。
// 探针自己造的临时文件只用于坏行与缺文件两项。
// 退出码：0 全过，1 有失败，3 词库或语言模型不可用（会话部分跑不了）。

#include "core/emoji_table.h"
#include "core/pinyin_core.h"
#include "core/vmenu.h"

#include "core/platform.h"

#include <unistd.h>


#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <string>
#include <string_view>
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

bool writeFile(const std::string &path, const std::string &content) {
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    if (!out) {
        return false;
    }
    out.write(content.data(), static_cast<std::streamsize>(content.size()));
    return static_cast<bool>(out);
}

std::string tempPath(const std::string &tag) {
    const char *dir = std::getenv("TMPDIR");
    std::string prefix = (dir && *dir) ? std::string(dir) : "/tmp";
    std::string pattern = prefix + "/huixin-emoji-probe-" + tag + "-XXXXXX";
    std::vector<char> buffer(pattern.begin(), pattern.end());
    buffer.push_back('\0');
    const int fd = ::mkstemp(buffer.data());
    if (fd >= 0) {
        ::close(fd);
        ::unlink(buffer.data());
        return std::string(buffer.data());
    }
    return prefix + "/huixin-emoji-probe-" + tag + ".tmp";
}

/// 家目录下的路径输出成 `$HOME` / `~` 形式，不暴露绝对路径。
std::string displayPath(const std::string &path) {
    const char *home = std::getenv("HOME");
    if (home == nullptr || *home == '\0') {
        return path;
    }
    const std::string prefix(home);
    if (path == prefix) {
        return "$HOME";
    }
    if (path.size() > prefix.size() &&
        path.compare(0, prefix.size(), prefix) == 0 &&
        path[prefix.size()] == '/') {
        return "~" + path.substr(prefix.size());
    }
    return path;
}

/// 会话里带 emoji 标记的候选条数。
std::size_t emojiCount(const std::vector<huixin::Candidate> &candidates) {
    std::size_t count = 0;
    for (const auto &candidate : candidates) {
        if (candidate.emoji) {
            ++count;
        }
    }
    return count;
}

/// 表情/符号表直接从仓库数据读取，不经会话。
huixin::EmojiTable loadDefaults() {
    huixin::EmojiTable table;
    table.load(huixin::defaultEmojiPath());
    table.load(huixin::defaultSymbolsPath());
    return table;
}

/// 命中一块表情别名，确认候选在最前且带「表情」徽标。
bool checkEmojiSession(huixin::PinyinCore &core, const huixin::EmojiTable &table) {
    const auto hits = table.lookup("vweixiao", false);
    const bool tableHit =
        !hits.empty() && hits.front().text == "😊" &&
        hits.front().badge == "表情" && !hits.front().phrase &&
        !hits.front().correction;
    std::printf("emoji: keys=vweixiao count=%zu first=%s badge=%s\n",
                hits.size(), hits.empty() ? "-" : hits.front().text.c_str(),
                hits.empty() || hits.front().badge.empty()
                    ? "-"
                    : hits.front().badge.c_str());

    huixin::PinyinSession session(core.ime(), &core.corrector());
    session.setEmoji(core.emoji());
    if (!session.type("vweixiao")) {
        std::cout << "session: type failed\n";
        return false;
    }
    const auto &candidates = session.candidates();
    const bool first = !candidates.empty() && candidates.front().text == "😊" &&
                       candidates.front().badge == "表情" &&
                       candidates.front().emoji;
    std::string chosen;
    bool complete = false;
    const bool selected = session.select(0, chosen, &complete) && complete &&
                          chosen == "😊";
    // 表情不进学习：上屏后会话没有记下这次上屏。
    const bool learned = session.tracker().lastCommittedText().empty();
    return tableHit && first && learned && selected;
}

/// 前缀隔离：同样的别名不带 v，不出任何表情候选。
bool checkIsolate(huixin::PinyinCore &core) {
    huixin::PinyinSession session(core.ime(), &core.corrector());
    session.setEmoji(core.emoji());
    if (!session.type("weixiao")) {
        return false;
    }
    const std::size_t count = emojiCount(session.candidates());
    std::printf("isolate: keys=weixiao emoji=%zu\n", count);
    return count == 0;
}

/// 单字母 v 不触发，正常走拼音。
bool checkSingle(huixin::PinyinCore &core) {
    huixin::PinyinSession session(core.ime(), &core.corrector());
    session.setEmoji(core.emoji());
    if (!session.type("v")) {
        return false;
    }
    const std::size_t count = emojiCount(session.candidates());
    std::printf("single: keys=v emoji=%zu\n", count);
    return count == 0;
}

/// 符号组：vsx 出数学符号，第一条是「＋」。
bool checkSymbols(const huixin::EmojiTable &table) {
    const auto hits = table.lookup("vsx", true);
    std::printf("symbols: keys=vsx count=%zu first=%s\n", hits.size(),
                hits.empty() ? "-" : hits.front().text.c_str());
    bool ok = !hits.empty() && hits.front().text == "＋" &&
              hits.front().badge == "符号" && !hits.front().phrase &&
              !hits.front().correction;
    if (!ok) {
        return false;
    }
    // 四组别名都要有内容。
    for (const char *alias : {"vbd", "vsx", "vjt", "vxh"}) {
        if (table.lookup(alias, true).empty()) {
            return false;
        }
    }
    return true;
}

/// 符号也走同一条会话链路：vsx 的第一条是「＋」，整段上屏。
bool checkSymbolSession(huixin::PinyinCore &core) {
    huixin::PinyinSession session(core.ime(), &core.corrector());
    session.setEmoji(core.emoji());
    if (!session.type("vsx")) {
        return false;
    }
    const auto &candidates = session.candidates();
    std::printf("symbol-session: keys=vsx first=%s badge=%s\n",
                candidates.empty() ? "-" : candidates.front().text.c_str(),
                candidates.empty() ? "-" : candidates.front().badge.c_str());
    if (candidates.empty() || candidates.front().text != "＋" ||
        candidates.front().badge != "符号" || !candidates.front().emoji) {
        return false;
    }
    std::string chosen;
    bool complete = false;
    return session.select(0, chosen, &complete) && complete && chosen == "＋";
}

/// 坏行只跳过，不影响其前后的正常条目。
bool checkBad(const std::string &path) {
    if (!writeFile(path, "weixiao\t😊\t微笑\n"
                         "badrow1\n"
                         "\t🌫️\t雾\n"
                         "xiaoxiao\t😄\t大笑\n")) {
        return false;
    }
    huixin::EmojiTable table;
    const bool loaded = table.load(path);
    const std::size_t size = table.size();
    const std::size_t bad = table.badLines();
    std::printf("bad: loaded=%zu bad=%zu\n", size, bad);
    const auto hit = table.lookup("vweixiao", false);
    return loaded && table.enabled() && size == 2 && bad == 2 &&
           hit.size() == 1 && hit.front().text == "😊";
}

/// 多个别名命中按文件顺序；同一别名多行算多条。
bool checkAliases(const std::string &path) {
    if (!writeFile(path, "weixiao,xiao\t😊\t微笑\n"
                         "weixiao\t😄\t大笑\n")) {
        return false;
    }
    huixin::EmojiTable table;
    if (!table.load(path)) {
        return false;
    }
    const auto both = table.lookup("vweixiao", false);
    const auto one = table.lookup("vxiao", false);
    std::printf("alias: keys=vweixiao count=%zu first=%s second=%s\n",
                both.size(), both.empty() ? "-" : both[0].text.c_str(),
                both.size() < 2 ? "-" : both[1].text.c_str());
    return both.size() == 2 && both[0].text == "😊" &&
           both[1].text == "😄" && one.size() == 1 &&
           one.front().text == "😊";
}

bool checkMissing(const std::string &path) {
    ::unlink(path.c_str());
    huixin::EmojiTable table;
    const bool loaded = table.load(path);
    std::printf("missing: enabled=%s\n", boolText(table.enabled()).c_str());
    return !loaded && !table.enabled() &&
           table.lookup("vweixiao", false).empty();
}

/// 表的完整快照，用来逐字节比对用户文件缺失前后的内容。
std::string dumpTable(const huixin::EmojiTable &table) {
    std::string out;
    const auto appendList = [&out](const char *name,
                                   const std::vector<std::string> &list) {
        out += name;
        out += '=';
        for (const auto &item : list) {
            out += item;
            out += '\x1f';
        }
        out += '\n';
    };
    out += "enabled=" + boolText(table.enabled()) + "\n";
    out += "emoji=" + std::to_string(table.size()) + "\n";
    out += "symbols=" + std::to_string(table.symbolCount()) + "\n";
    out += "bad=" + std::to_string(table.badLines()) + "\n";
    appendList("emojiValues", table.emojiValues());
    appendList("symbolValues", table.symbolValues());
    for (const char *keys : {"vweixiao", "vbd", "vsx", "vjt", "vxh"}) {
        for (bool symbolsOnly : {false, true}) {
            out += keys;
            out += symbolsOnly ? " sym=" : " emo=";
            for (const auto &hit : table.lookup(keys, symbolsOnly)) {
                out += hit.text;
                out += ',';
            }
            out += '\n';
        }
    }
    return out;
}

bool checkUserMissing(const std::string &path) {
    ::unlink(path.c_str());
    const huixin::EmojiTable baseline = loadDefaults();
    huixin::EmojiTable table = loadDefaults();
    const bool loaded = table.loadUser(path);
    const std::string before = dumpTable(baseline);
    const std::string after = dumpTable(table);
    const bool same = before == after;
    std::printf("user-missing: loaded=%s same=%s bytes=%zu\n",
                boolText(loaded).c_str(), boolText(same).c_str(),
                after.size());
    return !loaded && same;
}

/// 用户表情/符号合并：用户在前、去重、坏行 +1、别名命中用户条目。
void checkUserMerge(const std::string &emojiPath, const std::string &symbolsPath) {
    const bool written =
        writeFile(emojiPath, "weixiao\t😻\t用户微笑\n"
                             "weixiao\t😻\t重复微笑\n"
                             "myuser\t🌟\t用户星\n"
                             "# 注释行\n"
                             "\n"
                             "baduserline\n") &&
        writeFile(symbolsPath, "vsym\t★ ☆\t用户符号\n");
    const huixin::EmojiTable baseline = loadDefaults();
    huixin::EmojiTable table;
    const bool loaded =
        written && table.loadUser(emojiPath) &&
        table.load(huixin::defaultEmojiPath()) &&
        table.loadUser(symbolsPath) &&
        table.load(huixin::defaultSymbolsPath());

    const auto hits = table.lookup("vweixiao", false);
    std::size_t userFaces = 0;
    std::size_t systemFaces = 0;
    std::size_t userIndex = hits.size();
    std::size_t systemIndex = hits.size();
    for (std::size_t i = 0; i < hits.size(); ++i) {
        if (hits[i].text == "😻") {
            ++userFaces;
            if (userIndex == hits.size()) {
                userIndex = i;
            }
        } else if (hits[i].text == "😊") {
            ++systemFaces;
            if (systemIndex == hits.size()) {
                systemIndex = i;
            }
        }
    }
    const bool orderOk = loaded && !hits.empty() &&
                         hits.front().text == "😻" &&
                         userIndex < systemIndex &&
                         !table.emojiValues().empty() &&
                         table.emojiValues().front() == "😻";
    std::printf("user-order: first=%s count=%zu\n",
                hits.empty() ? "-" : hits.front().text.c_str(), hits.size());
    check("user-order", orderOk, "vweixiao first=" +
                                     (hits.empty() ? std::string("-")
                                                   : hits.front().text));

    const bool dedupOk = loaded && userFaces == 1 && systemFaces == 1;
    std::printf("user-dedup: user_faces=%zu system_faces=%zu\n", userFaces,
                systemFaces);
    check("user-dedup", dedupOk, "weixiao 😻x" + std::to_string(userFaces));

    const auto symHits = table.lookup("vsym", true);
    const bool symbolsOk =
        loaded && symHits.size() == 2 && symHits[0].text == "★" &&
        symHits[1].text == "☆" && symHits[0].badge == "符号" &&
        table.symbolValues().size() >= 2 &&
        table.symbolValues()[0] == "★" && table.symbolValues()[1] == "☆";
    std::printf("user-symbols: keys=vsym count=%zu first=%s\n",
                symHits.size(),
                symHits.empty() ? "-" : symHits.front().text.c_str());
    check("user-symbols", symbolsOk, "vsym");

    const std::size_t bad = table.badLines();
    const std::size_t baselineBad = baseline.badLines();
    const bool badOk = loaded && bad == baselineBad + 1;
    std::printf("user-bad: bad=%zu baseline=%zu delta=%zu\n", bad, baselineBad,
                bad - baselineBad);
    check("user-bad", badOk, "delta=" + std::to_string(bad - baselineBad));

    const auto aliasHits = table.lookup("vmyuser", false);
    const bool aliasOk =
        loaded && aliasHits.size() == 1 && aliasHits.front().text == "🌟" &&
        aliasHits.front().badge == "表情" && aliasHits.front().emoji;
    std::printf("user-v-alias: keys=vmyuser count=%zu first=%s badge=%s\n",
                aliasHits.size(),
                aliasHits.empty() ? "-" : aliasHits.front().text.c_str(),
                aliasHits.empty() ? "-" : aliasHits.front().badge.c_str());
    check("user-v-alias", aliasOk, "vmyuser");
}

/// 用户颜文字：排在系统前，重复文本只留一条，坏行 +1。
bool checkUserKaomoji(const std::string &path) {
    const bool written = writeFile(path, "自定义\t(o_o)\n"
                                         "开心\t(*^▽^*)\n"
                                         "自定义\t(o_o)\n"
                                         "# 注释\n"
                                         "badkaomoji\n");
    huixin::KaomojiTable baseline;
    baseline.load(huixin::defaultKaomojiPath());
    huixin::KaomojiTable table;
    const bool loaded = written && table.loadUser(path) &&
                        table.load(huixin::defaultKaomojiPath());
    const auto &texts = table.texts();
    std::size_t userCount = 0;
    std::size_t dupSystemCount = 0;
    for (const auto &text : texts) {
        if (text == "(o_o)") {
            ++userCount;
        } else if (text == "(*^▽^*)") {
            ++dupSystemCount;
        }
    }
    const bool ok = loaded && !texts.empty() && texts.front() == "(o_o)" &&
                    userCount == 1 && dupSystemCount == 1 &&
                    table.badLines() == baseline.badLines() + 1;
    std::printf("user-kaomoji: first=%s user=%zu dup_system=%zu bad=%zu\n",
                texts.empty() ? "-" : texts.front().c_str(), userCount,
                dupSystemCount, table.badLines());
    return ok;
}

} // namespace

int main() {
    // 命令行输出要能直接比对，日志只留告警。
    huixin::platform::setLogLevel(huixin::platform::LogLevel::Error);
    const std::string badPath = tempPath("bad");
    const std::string aliasPath = tempPath("alias");
    const std::string missingPath = tempPath("missing");
    const std::string userEmojiPath = tempPath("emoji-user");
    const std::string userSymbolsPath = tempPath("symbols-user");
    const std::string userMissingPath = tempPath("user-missing");
    const std::string userKaomojiPathTmp = tempPath("kaomoji-user");
    ::unlink(missingPath.c_str());
    ::unlink(userMissingPath.c_str());

    // 1. 表本身：默认数据装得上。
    const huixin::EmojiTable table = loadDefaults();
    check("table", table.enabled() && table.size() >= 200 &&
                       table.symbolCount() >= 4,
          "enabled=" + boolText(table.enabled()) +
              " emoji=" + std::to_string(table.size()) +
              " symbols=" + std::to_string(table.symbolCount()));

    // 2. 会话：命中、隔离、单字母都不碰拼音通道。
    huixin::PinyinCore core;
    if (!core.available()) {
        check("emoji", false, "无词库");
        check("isolate", false, "无词库");
        check("single", false, "无词库");
        check("symbols", checkSymbols(table), "只查表");
        check("symbol-session", false, "无词库");
        check("bad", checkBad(badPath), displayPath(badPath));
        check("alias", checkAliases(aliasPath), displayPath(aliasPath));
        check("missing", checkMissing(missingPath), displayPath(missingPath));
        check("user-missing", checkUserMissing(userMissingPath), "缺用户表");
        checkUserMerge(userEmojiPath, userSymbolsPath);
        check("user-kaomoji", checkUserKaomoji(userKaomojiPathTmp),
              displayPath(userKaomojiPathTmp));
        ::unlink(badPath.c_str());
        ::unlink(aliasPath.c_str());
        ::unlink(userEmojiPath.c_str());
        ::unlink(userSymbolsPath.c_str());
        ::unlink(userKaomojiPathTmp.c_str());
        std::printf("total=%d pass=%d fail=%d\n", gTotal,
                    gTotal - gFailures, gFailures);
        return 3;
    }
    check("emoji", checkEmojiSession(core, table), "vweixiao");
    check("isolate", checkIsolate(core), "weixiao");
    check("single", checkSingle(core), "v");
    check("symbols", checkSymbols(table), "vsx");
    check("symbol-session", checkSymbolSession(core), "vsx");
    check("bad", checkBad(badPath), displayPath(badPath));
    check("alias", checkAliases(aliasPath), displayPath(aliasPath));
    check("missing", checkMissing(missingPath), displayPath(missingPath));
    check("user-missing", checkUserMissing(userMissingPath), "缺用户表");
    checkUserMerge(userEmojiPath, userSymbolsPath);
    check("user-kaomoji", checkUserKaomoji(userKaomojiPathTmp),
          displayPath(userKaomojiPathTmp));

    ::unlink(badPath.c_str());
    ::unlink(aliasPath.c_str());
    ::unlink(userEmojiPath.c_str());
    ::unlink(userSymbolsPath.c_str());
    ::unlink(userKaomojiPathTmp.c_str());
    std::printf("total=%d pass=%d fail=%d\n", gTotal, gTotal - gFailures,
                gFailures);
    return gFailures == 0 ? 0 : 1;
}
