// huixin-phrase-probe：用户短语表的离线断言。
//   --file <path>  临时文件路径；不给就在 TMPDIR 下自己造一个。
// 探针只读写自己造的临时文件，不读用户真实配置。
// 逐项打印固定前缀的行与 PASS / FAIL，末行汇总。
// 退出码：0 全过，1 有失败，3 词库或语言模型不可用（会话部分跑不了）。

#include "core/phrase_table.h"
#include "core/pinyin_core.h"

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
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

/// 写文件，内容原样。
bool writeFile(const std::string &path, const std::string &content) {
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    if (!out) {
        return false;
    }
    out.write(content.data(), static_cast<std::streamsize>(content.size()));
    return static_cast<bool>(out);
}

/// 把 mtime 往后拨一秒，保证「改写文件 mtime 后重载」这条断言稳定。
void bumpMtime(const std::string &path) {
    struct stat info {};
    if (::stat(path.c_str(), &info) != 0) {
        return;
    }
    struct timespec times[2];
    times[0] = info.st_atim;
    times[1] = info.st_mtim;
    times[1].tv_sec += 1;
    ::utimensat(AT_FDCWD, path.c_str(), times, 0);
}

/// 截断到最短：不打文件系统兜底，找不到 TMPDIR 就用 /tmp。
std::string tempPath() {
    const char *dir = std::getenv("TMPDIR");
    std::string prefix = (dir && *dir) ? std::string(dir) : "/tmp";
    std::string pattern = prefix + "/huixin-phrase-probe-XXXXXX";
    std::vector<char> buffer(pattern.begin(), pattern.end());
    buffer.push_back('\0');
    const int fd = ::mkstemp(buffer.data());
    if (fd >= 0) {
        ::close(fd);
        ::unlink(buffer.data());
        return std::string(buffer.data());
    }
    return prefix + "/huixin-phrase-probe.tmp";
}

/// 基础内容：注释、空行、制表符、空格分隔、同一缩写多行、两条坏行。
const char *const kGoodContent =
    "# 注释行\n"
    "\n"
    "gsid\t61441059@example.com\n"
    "gsid  git@example.com\n"
    "  dz\t北京市朝阳区  \n"
    "ab\t\n"
    "no-separator-line\n"
    "\t \n";

std::string matchSummary(const huixin::PhraseTable &table,
                         const std::string &keys) {
    const auto hits = table.match(keys);
    std::string detail = "keys=" + keys + " count=" +
                         std::to_string(hits.size());
    if (!hits.empty()) {
        detail += " first=" + hits.front();
    } else {
        detail += " first=-";
    }
    return detail;
}

/// 会话层：短语候选在最前、带「短语」徽标，拼音候选相对顺序不变。
bool checkSession(huixin::PinyinCore &core, const std::string &path) {
    if (!core.available()) {
        std::cout << "session: unavailable\n";
        return false;
    }
    if (!writeFile(path, "gsid\t第一行短语\n"
                         "gsid\t第二行短语\n")) {
        return false;
    }
    huixin::PhraseTable table(path);
    if (!table.enabled()) {
        return false;
    }

    huixin::PinyinSession baseline(core.ime(), &core.corrector());
    huixin::PinyinSession session(core.ime(), &core.corrector());
    session.setPhrases(&table, table.generation());
    if (!baseline.type("gsid") || !session.type("gsid")) {
        return false;
    }

    const auto &baseList = baseline.candidates();
    const auto &list = session.candidates();
    bool ok = list.size() >= baseList.size() + 2;
    std::string detail =
        "cand0=" + (list.empty() ? std::string("-") : list[0].text);
    if (ok) {
        ok = list[0].text == "第一行短语" && list[0].badge == "短语" &&
             list[0].phrase && list[1].text == "第二行短语" &&
             list[1].badge == "短语" && list[1].phrase;
        detail += " badge0=" + list[0].badge +
                  " badge1=" + list[1].badge;
    }
    if (ok) {
        // 短语之后的候选与不带短语的基线逐条相同，相对顺序没被改动。
        bool same = true;
        for (std::size_t i = 0; i < baseList.size(); ++i) {
            if (list[i + 2].text != baseList[i].text) {
                same = false;
                break;
            }
        }
        detail += " baseline_same=" + boolText(same);
        ok = same;
    }
    std::string chosen;
    bool complete = false;
    if (ok) {
        ok = session.select(0, chosen, &complete) && complete &&
             chosen == "第一行短语";
        detail += " chosen=" + chosen + " complete=" + boolText(complete);
    }
    std::cout << "session: " << detail << '\n';
    return ok;
}

/// 会话层热重载：同一个表与会话，改文件并拨 mtime 刷新后新短语立刻能选出。
bool checkSessionReload(huixin::PinyinCore &core, const std::string &path) {
    if (!core.available()) {
        std::cout << "session-reload: unavailable\n";
        return false;
    }
    if (!writeFile(path, "gsid\t旧的短语\n")) {
        return false;
    }
    huixin::PhraseTable table(path);
    huixin::PinyinSession session(core.ime(), &core.corrector());
    session.setPhrases(&table, table.generation());
    if (!session.type("gsid")) {
        return false;
    }
    const auto &before = session.candidates();
    const bool hadOld = !before.empty() && before.front().text == "旧的短语";
    if (!writeFile(path, "gsid\t旧的短语\ngsid\t新加的短语\n")) {
        return false;
    }
    bumpMtime(path);
    table.refreshIfChanged();
    session.setPhrases(&table, table.generation());
    const auto &after = session.candidates();
    bool hit = false;
    std::string first = after.empty() ? "-" : after.front().text;
    for (const auto &candidate : after) {
        if (candidate.text == "新加的短语" && candidate.badge == "短语" &&
            candidate.phrase) {
            hit = true;
            break;
        }
    }
    std::string chosen;
    bool complete = false;
    const bool selectOk = hit && session.select(0, chosen, &complete) &&
                          complete && chosen == "旧的短语";
    const bool ok = hadOld && hit && selectOk;
    std::cout << "session-reload: before=" << boolText(hadOld)
              << " hit=" << boolText(hit) << " first=" << first
              << " chosen=" << chosen << " complete=" << boolText(complete)
              << '\n';
    return ok;
}

/// 热重载的持有语义：没被引用的临时刷新不改变已持有的表，
/// 已持有的表调 refreshIfChanged 仍保持原 generation（文件没变）。
bool checkDeferLifetime(const std::string &path) {
    huixin::PhraseTable held(path);
    bool droppedRan = false;
    bool keptRan = false;
    {
        huixin::PhraseTable temporary(path + ".missing");
        temporary.refreshIfChanged();
        droppedRan = temporary.enabled();
    }
    const std::uint64_t generation = held.generation();
    held.refreshIfChanged();
    keptRan = held.generation() == generation;
    const bool ok = !droppedRan && keptRan;
    std::printf("defer: dropped=%s kept=%s\n", boolText(droppedRan).c_str(),
                boolText(keptRan).c_str());
    return ok;
}

} // namespace

int main(int argc, char **argv) {
    std::string path;
    for (int i = 1; i < argc; ++i) {
        const std::string_view arg = argv[i];
        if (arg == "--file" && i + 1 < argc) {
            path = argv[++i];
        } else if (arg.rfind("--file=", 0) == 0) {
            path = std::string(arg.substr(7));
        } else {
            std::cerr << "用法: huixin-phrase-probe [--file <path>]\n";
            return 2;
        }
    }
    if (path.empty()) {
        path = tempPath();
    }
    const std::string missing = path + ".missing";
    ::unlink(missing.c_str());

    // 1. 解析：注释、空行、制表符、空格、同键多行、坏行。
    bool ok = writeFile(path, kGoodContent);
    check("write", ok, path);
    huixin::PhraseTable table(path);
    const std::size_t loaded = table.size();
    const std::size_t bad = table.badLines();
    std::printf("phrases: loaded=%zu bad=%zu\n", loaded, bad);
    // 坏行两条：内容为空、没有分隔符。纯空白行算空行，不计数。
    check("phrases", table.enabled() && loaded == 3 && bad == 2,
          "enabled=" + boolText(table.enabled()) +
              " loaded=" + std::to_string(loaded) +
              " bad=" + std::to_string(bad));

    // 2. 命中：完全相等才出，顺序按文件。
    const std::string hit = matchSummary(table, "gsid");
    std::printf("match: %s\n", hit.c_str());
    const auto gsid = table.match("gsid");
    check("match", gsid.size() == 2 && gsid[0] == "61441059@example.com" &&
                       gsid[1] == "git@example.com",
          hit);

    // 3. 不精确匹配：前缀、带空格都不命中。
    const std::string miss = matchSummary(table, "gs");
    std::printf("match: %s\n", miss.c_str());
    check("no-prefix-match", table.match("gs").empty(), miss);
    check("no-trimmed-match", table.match("gsid ").empty(),
          "keys=gsid_ count=" +
              std::to_string(table.match("gsid ").size()));

    // 4. 未变不重读：generation 不动，命中不变。
    const std::uint64_t generation = table.generation();
    table.refreshIfChanged();
    check("no-reload", table.generation() == generation &&
                           table.match("gsid").size() == 2,
          "generation=" + std::to_string(table.generation()) +
              " before=" + std::to_string(generation));

    // 5. 热重载：改写文件并拨 mtime，下一次 refreshIfChanged 生效。
    const std::size_t before = table.match("gsid").size();
    writeFile(path, std::string(kGoodContent) + "gsid\t第三条\n");
    bumpMtime(path);
    table.refreshIfChanged();
    const std::size_t after = table.match("gsid").size();
    const bool changed = table.generation() != generation && after == 3;
    std::printf("reload: before=%zu after=%zu changed=%s\n", before, after,
                boolText(changed).c_str());
    check("reload", changed,
          "before=" + std::to_string(before) +
              " after=" + std::to_string(after) +
              " generation=" + std::to_string(table.generation()));

    // 6. 文件不存在：空表、enabled=0，刷新也不启用。
    huixin::PhraseTable absent(missing);
    absent.refreshIfChanged();
    std::printf("missing: enabled=%s\n", boolText(absent.enabled()).c_str());
    check("missing", !absent.enabled() && absent.size() == 0 &&
                         absent.match("gsid").empty(),
          "enabled=" + boolText(absent.enabled()) +
              " size=" + std::to_string(absent.size()));

    // 7. 事件源语义：defer 的返回值必须持有，否则热重载不会触发。
    const bool deferOk = checkDeferLifetime(path);
    check("defer-lifetime", deferOk, "热重载依赖它");

    // 8. 会话层：插到最前、徽标、可整段上屏、拼音顺序不变。
    huixin::PinyinCore core;
    const bool sessionOk = checkSession(core, path);
    check("session", sessionOk, core.available() ? "ok" : "无词库");
    const bool sessionReloadOk = checkSessionReload(core, path);
    check("session-reload", sessionReloadOk,
          core.available() ? "改文件后无需重启即命中" : "无词库");
    if (!core.available()) {
        ::unlink(path.c_str());
        std::printf("total=%d pass=%d fail=%d\n", gTotal,
                    gTotal - gFailures, gFailures);
        return 3;
    }

    ::unlink(path.c_str());
    std::printf("total=%d pass=%d fail=%d\n", gTotal, gTotal - gFailures,
                gFailures);
    return gFailures == 0 ? 0 : 1;
}
