// huixin-emoji-probe：表情/符号表的离线断言。
// 默认读仓库 data/ 下的 emoji.tsv 与 symbols.tsv；找不到安装文件时退回源码目录。
// 探针自己造的临时文件只用于坏行与缺文件两项。
// 退出码：0 全过，1 有失败，3 词库或语言模型不可用（会话部分跑不了）。

#include "core/emoji_table.h"
#include "core/pinyin_core.h"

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

} // namespace

int main() {
    // 命令行输出要能直接比对，日志只留告警。
    huixin::platform::setLogLevel(huixin::platform::LogLevel::Error);
    const std::string badPath = tempPath("bad");
    const std::string aliasPath = tempPath("alias");
    const std::string missingPath = tempPath("missing");
    ::unlink(missingPath.c_str());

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
        check("bad", checkBad(badPath), badPath);
        check("alias", checkAliases(aliasPath), aliasPath);
        check("missing", checkMissing(missingPath), missingPath);
        ::unlink(badPath.c_str());
        ::unlink(aliasPath.c_str());
        std::printf("total=%d pass=%d fail=%d\n", gTotal,
                    gTotal - gFailures, gFailures);
        return 3;
    }
    check("emoji", checkEmojiSession(core, table), "vweixiao");
    check("isolate", checkIsolate(core), "weixiao");
    check("single", checkSingle(core), "v");
    check("symbols", checkSymbols(table), "vsx");
    check("symbol-session", checkSymbolSession(core), "vsx");
    check("bad", checkBad(badPath), badPath);
    check("alias", checkAliases(aliasPath), aliasPath);
    check("missing", checkMissing(missingPath), missingPath);

    ::unlink(badPath.c_str());
    ::unlink(aliasPath.c_str());
    std::printf("total=%d pass=%d fail=%d\n", gTotal, gTotal - gFailures,
                gFailures);
    return gFailures == 0 ? 0 : 1;
}
