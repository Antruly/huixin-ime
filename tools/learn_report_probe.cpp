// huixin-learn-report-probe：只读学习报告的离线断言。
// 夹具落在 build/ 下：learning/weights.tsv 写 5 条正向 + 1 条抑制（9 列），
// 另写一份 learning/undo.tsv；只在 build/ 里造，绝不碰用户目录。
// 断言只走 core 的列表接口与报告的格式化函数，不起子进程。
// 输出每行 PASS/FAIL\t<名字>\t<细节>，末行 total=<n> pass=<n> fail=<n>。
// 退出码：0 全过，1 有失败，3 夹具写不进去。

#include "learn_report.h"

#include "core/global_learner.h"

#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <map>
#include <sstream>
#include <string>
#include <vector>

namespace {

int gTotal = 0;
int gFailures = 0;

using huixin::LearnedRecord;
using huixin::learn_report::Options;

bool check(const std::string &name, bool ok, const std::string &detail) {
    ++gTotal;
    if (!ok) {
        ++gFailures;
    }
    std::printf("%s\t%s\t%s\n", ok ? "PASS" : "FAIL", name.c_str(),
                detail.c_str());
    return ok;
}

std::string readWholeFile(const std::filesystem::path &path) {
    std::ifstream input(path, std::ios::binary);
    return std::string((std::istreambuf_iterator<char>(input)),
                       std::istreambuf_iterator<char>());
}

uint32_t rotr32(uint32_t x, uint32_t n) {
    return (x >> n) | (x << (32 - n));
}

/// 自带的 SHA-256，只给夹具快照比对用。
std::string sha256Hex(const std::string &data) {
    static const uint32_t k[64] = {
        0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b,
        0x59f111f1, 0x923f82a4, 0xab1c5ed5, 0xd807aa98, 0x12835b01,
        0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7,
        0xc19bf174, 0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc,
        0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da, 0x983e5152,
        0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147,
        0x06ca6351, 0x14292967, 0x27b70a85, 0x2e1b2138, 0x4d2c6dfc,
        0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
        0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819,
        0xd6990624, 0xf40e3585, 0x106aa070, 0x19a4c116, 0x1e376c08,
        0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f,
        0x682e6ff3, 0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208,
        0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2};
    uint32_t h[8] = {0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a,
                     0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19};
    std::vector<unsigned char> msg(data.begin(), data.end());
    const uint64_t bitLen = static_cast<uint64_t>(data.size()) * 8;
    msg.push_back(0x80);
    while (msg.size() % 64 != 56) {
        msg.push_back(0);
    }
    for (int i = 7; i >= 0; --i) {
        msg.push_back(static_cast<unsigned char>((bitLen >> (i * 8)) & 0xFF));
    }
    for (std::size_t off = 0; off < msg.size(); off += 64) {
        uint32_t w[64];
        for (std::size_t i = 0; i < 16; ++i) {
            w[i] = (static_cast<uint32_t>(msg[off + i * 4]) << 24) |
                   (static_cast<uint32_t>(msg[off + i * 4 + 1]) << 16) |
                   (static_cast<uint32_t>(msg[off + i * 4 + 2]) << 8) |
                   static_cast<uint32_t>(msg[off + i * 4 + 3]);
        }
        for (std::size_t i = 16; i < 64; ++i) {
            const uint32_t s0 =
                rotr32(w[i - 15], 7) ^ rotr32(w[i - 15], 18) ^ (w[i - 15] >> 3);
            const uint32_t s1 =
                rotr32(w[i - 2], 17) ^ rotr32(w[i - 2], 19) ^ (w[i - 2] >> 10);
            w[i] = w[i - 16] + s0 + w[i - 7] + s1;
        }
        uint32_t a = h[0], b = h[1], c = h[2], d = h[3];
        uint32_t e = h[4], f = h[5], g = h[6], hh = h[7];
        for (std::size_t i = 0; i < 64; ++i) {
            const uint32_t S1 =
                rotr32(e, 6) ^ rotr32(e, 11) ^ rotr32(e, 25);
            const uint32_t ch = (e & f) ^ (~e & g);
            const uint32_t t1 = hh + S1 + ch + k[i] + w[i];
            const uint32_t S0 =
                rotr32(a, 2) ^ rotr32(a, 13) ^ rotr32(a, 22);
            const uint32_t maj = (a & b) ^ (a & c) ^ (b & c);
            const uint32_t t2 = S0 + maj;
            hh = g;
            g = f;
            f = e;
            e = d + t1;
            d = c;
            c = b;
            b = a;
            a = t1 + t2;
        }
        h[0] += a;
        h[1] += b;
        h[2] += c;
        h[3] += d;
        h[4] += e;
        h[5] += f;
        h[6] += g;
        h[7] += hh;
    }
    std::string out;
    char buffer[16];
    for (uint32_t value : h) {
        std::snprintf(buffer, sizeof(buffer), "%08x", value);
        out += buffer;
    }
    return out;
}

/// 数据根快照：相对路径 -> sha256。
std::map<std::string, std::string>
snapshotTree(const std::filesystem::path &root) {
    std::map<std::string, std::string> out;
    std::error_code ec;
    for (const auto &item :
         std::filesystem::recursive_directory_iterator(root, ec)) {
        if (!item.is_regular_file(ec)) {
            continue;
        }
        out[std::filesystem::relative(item.path(), root).string()] =
            sha256Hex(readWholeFile(item.path()));
    }
    return out;
}

std::vector<std::string> splitTabs(const std::string &line) {
    std::vector<std::string> fields;
    std::string::size_type start = 0;
    for (;;) {
        const auto tab = line.find('\t', start);
        if (tab == std::string::npos) {
            fields.push_back(line.substr(start));
            return fields;
        }
        fields.push_back(line.substr(start, tab - start));
        start = tab + 1;
    }
}

/// 行按 '\n' 切开，去掉末尾空串。
std::vector<std::string> splitLines(const std::string &text) {
    std::vector<std::string> lines;
    std::string::size_type start = 0;
    while (start < text.size()) {
        const auto newline = text.find('\n', start);
        if (newline == std::string::npos) {
            lines.push_back(text.substr(start));
            break;
        }
        lines.push_back(text.substr(start, newline - start));
        start = newline + 1;
    }
    return lines;
}

std::size_t countOf(const std::string &text, const std::string &needle) {
    std::size_t count = 0;
    std::string::size_type pos = 0;
    while ((pos = text.find(needle, pos)) != std::string::npos) {
        ++count;
        pos += needle.size();
    }
    return count;
}

std::string join(const std::vector<std::string> &values) {
    std::string out;
    for (std::size_t i = 0; i < values.size(); ++i) {
        if (i > 0) {
            out += '|';
        }
        out += values[i];
    }
    return out;
}

std::string describe(const LearnedRecord &record) {
    char weight[32];
    std::snprintf(weight, sizeof(weight), "%.4f", record.w);
    return record.pattern + "/" + record.target + "/" + weight;
}

/// 5 条正向 + 1 条抑制。前三条权重区分明显，方便断言排序与限量。
bool writeFixture(const std::filesystem::path &root, std::string &reason) {
    std::error_code ec;
    std::filesystem::create_directories(root / "learning", ec);
    if (ec) {
        reason = "建不了夹具目录: " + ec.message();
        return false;
    }
    std::ofstream weights(root / "learning" / "weights.tsv",
                          std::ios::binary | std::ios::trunc);
    if (!weights) {
        reason = "写不了夹具 weights.tsv";
        return false;
    }
    weights << "zg\t中国\t0.6200\t6\t4\t2026-12-01T09:00:00\t"
               "2026-12-10T10:00:00\tselect\t6\n"
            << "zg\t这个\t0.4100\t3\t2\t2026-12-02T09:00:00\t"
               "2026-12-09T10:00:00\tsplit\t3\n"
            << "yg\t因果\t0.2800\t2\t2\t2026-12-03T09:00:00\t"
               "2026-12-08T10:00:00\tretype\t2\n"
            << "hao\t好\t0.1500\t1\t1\t2026-12-04T09:00:00\t"
               "2026-12-07T10:00:00\tselect\t1\n"
            << "shi\t是\t0.1000\t1\t1\t2026-12-05T09:00:00\t"
               "2026-12-06T10:00:00\tselect\t1\n"
            << "zg\t这个\t0.3000\t0\t0\t2026-12-11T09:00:00\t"
               "2026-12-11T09:00:00\tsuppress\t0\n";
    if (!weights.good()) {
        reason = "夹具 weights.tsv 写失败";
        return false;
    }
    weights.close();

    // 撤销栈：一条完整快照（H + P），格式与 undo.tsv 一致。
    std::ofstream journal(root / "learning" / "undo.tsv",
                          std::ios::binary | std::ios::trunc);
    if (!journal) {
        reason = "写不了夹具 undo.tsv";
        return false;
    }
    journal << "H\t1\t0\tzg\t中国\n"
            << "P\tzg\t中国\t0.6000\t5\t3\t2026-12-01T09:00:00\t"
               "2026-12-09T10:00:00\tselect\t5\n";
    if (!journal.good()) {
        reason = "夹具 undo.tsv 写失败";
        return false;
    }
    // 应用层桶独立文件：editor 两条、browser 一条。
    std::ofstream app(root / "learning" / "app-weights.tsv",
                      std::ios::binary | std::ios::trunc);
    if (!app) {
        reason = "写不了夹具 app-weights.tsv";
        return false;
    }
    app << "# huixin-app-weights v1\n"
        << "editor\tzg\t中国\t0.4500\t4\t3\t2026-12-01T09:00:00\t"
           "2026-12-10T10:00:00\tselect\t4\n"
        << "editor\tcs\t测试\t0.2500\t2\t1\t2026-12-02T09:00:00\t"
           "2026-12-09T10:00:00\tselect\t2\n"
        << "browser\tzg\t中国\t0.7000\t5\t4\t2026-12-01T09:00:00\t"
           "2026-12-10T10:00:00\tselect\t5\n";
    if (!app.good()) {
        reason = "夹具 app-weights.tsv 写失败";
        return false;
    }
    return true;
}

bool weightsOk(const LearnedRecord &record) {
    return record.pattern == "zg" && record.target == "中国" &&
           record.w > 0.61 && record.w < 0.63;
}

void runListChecks(huixin::GlobalLearner &learner,
                   const std::filesystem::path &fixtureRoot) {
    const auto entries = learner.listEntries();
    check("正向条目数", entries.size() == 5,
          "size=" + std::to_string(entries.size()));
    const auto appEntries = learner.listAppEntries();
    check("应用层条目数", appEntries.size() == 3,
          "size=" + std::to_string(appEntries.size()));
    const auto editorEntries = learner.listAppEntries("editor");
    check("--app editor 过滤", editorEntries.size() == 2 &&
                                  editorEntries.front().app == "editor" &&
                                  editorEntries.front().scope == "app",
          "size=" + std::to_string(editorEntries.size()));
    Options appOptions;
    appOptions.scope = "app";
    appOptions.app = "editor";
    const auto appFiltered =
        huixin::learn_report::select(appEntries, appOptions);
    check("--scope app --app editor",
          appFiltered.size() == 2 && appFiltered.front().app == "editor",
          "size=" + std::to_string(appFiltered.size()));
    Options allOptions;
    allOptions.scope = "all";
    auto combined = entries;
    for (auto row : appEntries) {
        combined.push_back(std::move(row));
    }
    const auto allFiltered =
        huixin::learn_report::select(combined, allOptions);
    check("--scope all 含两层", allFiltered.size() == 8,
          "size=" + std::to_string(allFiltered.size()));
    Options globalOptions;
    const auto globalFiltered =
        huixin::learn_report::select(combined, globalOptions);
    check("默认只列 global 层", globalFiltered.size() == 5,
          "size=" + std::to_string(globalFiltered.size()));
    {
        std::ostringstream scoped;
        huixin::learn_report::writeTsv(scoped, appFiltered, "app");
        const auto scopedLines = splitLines(scoped.str());
        const auto firstFields = scopedLines.empty()
                                     ? std::vector<std::string>{}
                                     : splitTabs(scopedLines.front());
        check("--scope app TSV 首列为 app",
              scopedLines.size() == 2 && firstFields.size() == 9 &&
                  firstFields.front() == "editor",
              "lines=" + std::to_string(scopedLines.size()) +
                  " cols=" + std::to_string(firstFields.size()));
    }
    {
        std::ostringstream unchanged;
        huixin::learn_report::writeTsv(unchanged, entries);
        const auto lines = splitLines(unchanged.str());
        bool eightColumns = !lines.empty();
        for (const auto &line : lines) {
            if (splitTabs(line).size() != 8) {
                eightColumns = false;
            }
        }
        check("默认 TSV 仍为 8 列", eightColumns,
              "lines=" + std::to_string(lines.size()));
    }
    check("坏行=0", learner.badLineCount() == 0,
          "bad=" + std::to_string(learner.badLineCount()));
    check("首条权重最大",
          !entries.empty() && weightsOk(entries.front()),
          "first=" + (entries.empty() ? std::string("-")
                                      : describe(entries.front())));
    bool descending = true;
    for (std::size_t i = 1; i < entries.size(); ++i) {
        if (entries[i - 1].w < entries[i].w) {
            descending = false;
        }
    }
    check("按 w 降序", descending, "size=" + std::to_string(entries.size()));

    const auto suppressions = learner.listSuppressions();
    bool onlySuppress = suppressions.size() == 1;
    for (const auto &record : suppressions) {
        if (record.source != huixin::GlobalLearner::kSuppressSource) {
            onlySuppress = false;
        }
    }
    check("抑制条目数", suppressions.size() == 1,
          "size=" + std::to_string(suppressions.size()));
    check("抑制来源", onlySuppress,
          "sources=" + join([&] {
              std::vector<std::string> sources;
              for (const auto &record : suppressions) {
                  sources.push_back(record.source);
              }
              return sources;
          }()));

    // 负向：正向表里看不到抑制行，抑制表里看不到正向行。
    bool suppressInEntries = false;
    for (const auto &record : entries) {
        if (record.source == huixin::GlobalLearner::kSuppressSource) {
            suppressInEntries = true;
        }
    }
    check("正向表不含抑制", !suppressInEntries,
          "entries=" + std::to_string(entries.size()));

    // --limit
    Options limited;
    limited.limit = 2;
    const auto two = huixin::learn_report::select(entries, limited);
    check("--limit 2 只出 2 条", two.size() == 2,
          "size=" + std::to_string(two.size()));
    check("--limit 后首条不变",
          !two.empty() && weightsOk(two.front()),
          "first=" + (two.empty() ? std::string("-") : describe(two.front())));

    // --pattern（选项与位置参数两种写法）
    Options byPattern;
    byPattern.pattern = "zg";
    const auto zg = huixin::learn_report::select(entries, byPattern);
    bool allZg = zg.size() == 2;
    for (const auto &record : zg) {
        if (record.pattern != "zg") {
            allZg = false;
        }
    }
    check("--pattern 只回该串", allZg,
          "size=" + std::to_string(zg.size()) +
              " patterns=" + join([&] {
                  std::vector<std::string> patterns;
                  for (const auto &record : zg) {
                      patterns.push_back(record.pattern);
                  }
                  return patterns;
              }()));

    // 带音节分隔符的写法按 core 口径归一。
    Options separated;
    separated.pattern = "z'g";
    check("--pattern 去分隔符",
          huixin::learn_report::select(entries, separated).size() == 2,
          "pattern=z'g");

    Options none;
    none.pattern = "meiyou";
    check("--pattern 无命中", huixin::learn_report::select(entries, none).empty(),
          "size=0");

    Options limitZero;
    limitZero.limit = 0;
    check("--limit 0 不限",
          huixin::learn_report::select(entries, limitZero).size() == 5,
          "size=" + std::to_string(
                        huixin::learn_report::select(entries, limitZero)
                            .size()));

    // --source：只留该来源；不存在的来源 0 条。
    Options bySource;
    bySource.source = "select";
    const auto selects = huixin::learn_report::select(entries, bySource);
    bool selectTargets = selects.size() == 3;
    if (selectTargets) {
        selectTargets = selects[0].target == "中国" &&
                        selects[1].target == "好" &&
                        selects[2].target == "是";
    }
    check("--source select 剩 3 条", selectTargets,
          "size=" + std::to_string(selects.size()));
    Options bySplit;
    bySplit.source = "split";
    const auto splits = huixin::learn_report::select(entries, bySplit);
    check("--source split 剩 1 条", splits.size() == 1,
          "size=" + std::to_string(splits.size()));
    Options byMissingSource;
    byMissingSource.source = "assemble";
    check("--source 不存在 0 条",
          huixin::learn_report::select(entries, byMissingSource).empty(),
          "size=" + std::to_string(
                        huixin::learn_report::select(entries, byMissingSource)
                            .size()));

    // --since：按 last 前 10 位比较，不早于该日期的留下。
    Options since09;
    since09.since = "2026-12-09";
    const auto since09Rows = huixin::learn_report::select(entries, since09);
    bool since09Ok = since09Rows.size() == 2;
    if (since09Ok) {
        since09Ok = since09Rows[0].target == "中国" &&
                    since09Rows[1].target == "这个";
    }
    check("--since 2026-12-09 剩 2 条", since09Ok,
          "size=" + std::to_string(since09Rows.size()));
    Options since07;
    since07.since = "2026-12-07";
    check("--since 2026-12-07 剩 4 条",
          huixin::learn_report::select(entries, since07).size() == 4,
          "size=" + std::to_string(
                        huixin::learn_report::select(entries, since07).size()));
    Options since11;
    since11.since = "2026-12-11";
    check("--since 2026-12-11 剩 0 条",
          huixin::learn_report::select(entries, since11).empty(),
          "size=" + std::to_string(
                        huixin::learn_report::select(entries, since11).size()));

    // 交集：--source select 且 --since 2026-12-08 只剩 中国。
    Options both;
    both.source = "select";
    both.since = "2026-12-08";
    const auto bothRows = huixin::learn_report::select(entries, both);
    check("--source select --since 2026-12-08 剩 1 条",
          bothRows.size() == 1 && bothRows[0].target == "中国",
          "size=" + std::to_string(bothRows.size()));

    Options defaultSelect;
    defaultSelect.limit = 0;
    check("不给新开关结果不变",
          huixin::learn_report::select(entries, defaultSelect).size() == 5,
          "size=" + std::to_string(
                        huixin::learn_report::select(entries, defaultSelect)
                            .size()));

    // --suppressed
    Options suppressed;
    suppressed.suppressed = true;
    const auto onlySuppressed =
        huixin::learn_report::select(suppressions, suppressed);
    check("--suppressed 只回抑制", onlySuppressed.size() == 1 &&
                                       onlySuppressed.front().source ==
                                           huixin::GlobalLearner::kSuppressSource,
          "size=" + std::to_string(onlySuppressed.size()));

    // --tsv：无表头、8 列、列序对。
    std::ostringstream tsv;
    huixin::learn_report::writeTsv(tsv, entries);
    const auto lines = splitLines(tsv.str());
    bool eightColumns = lines.size() == 5;
    for (const auto &line : lines) {
        if (splitTabs(line).size() != 8) {
            eightColumns = false;
        }
    }
    check("--tsv 行数", lines.size() == 5,
          "lines=" + std::to_string(lines.size()));
    check("--tsv 每行 8 列", eightColumns, "lines=" + std::to_string(lines.size()));
    if (!lines.empty()) {
        const auto fields = splitTabs(lines.front());
        check("--tsv 列序",
              fields.size() == 8 && fields[0] == entries.front().pattern &&
                  fields[1] == entries.front().target &&
                  fields[2] == "0.6200" &&
                  fields[3] == std::to_string(entries.front().nEff) &&
                  fields[4] == std::to_string(entries.front().sessions) &&
                  fields[5] == entries.front().source &&
                  fields[6] == entries.front().first &&
                  fields[7] == entries.front().last,
              "fields=" + join(fields));
    } else {
        check("--tsv 列序", false, "lines=0");
    }

    // 按传入的选项解析（数据根影响表头文案），limit 0 不截断。
    std::ostringstream table;
    huixin::learn_report::Options tableOptions;
    tableOptions.dir = fixtureRoot.string();
    tableOptions.limit = 0;
    huixin::learn_report::writeTable(table, entries, tableOptions);
    const auto tableLines = splitLines(table.str());
    check("报告含 total",
          !tableLines.empty() && tableLines.back() == "total=5",
          "last=" + (tableLines.empty() ? std::string("-")
                                        : tableLines.back()));
    check("报告 w 三位小数", table.str().find("0.620") != std::string::npos,
          "found=" + std::to_string(
                         table.str().find("0.620") != std::string::npos));
    check("报告表头带数据根",
          table.str().find(fixtureRoot.string()) != std::string::npos,
          "header=" + std::to_string(
                         table.str().find(fixtureRoot.string()) !=
                         std::string::npos));

    // 空表：一行「无条目」。
    std::ostringstream empty;
    huixin::learn_report::writeTable(empty, {}, tableOptions);
    check("空表打无条目", empty.str().find("无条目") != std::string::npos,
          "text=" + join(splitLines(empty.str())));
}

void runArgsChecks() {
    using huixin::learn_report::ParseStatus;
    const auto parse = [](std::vector<std::string> args, Options &options,
                          std::string &error) {
        return huixin::learn_report::parseArgs(args, options, error);
    };

    Options options;
    std::string error;
    const auto positional = parse({"zg"}, options, error);
    check("解析位置参数",
          positional == ParseStatus::Ok && options.pattern == "zg",
          "pattern=" + options.pattern);

    Options piped;
    const auto pipedStatus = parse({"--pattern", "yg"}, piped, error);
    check("解析 --pattern",
          pipedStatus == ParseStatus::Ok && piped.pattern == "yg",
          "pattern=" + piped.pattern);

    Options defaults;
    const auto defaultsStatus = parse({}, defaults, error);
    check("默认 limit=20",
          defaultsStatus == ParseStatus::Ok && defaults.limit == 20 &&
              !defaults.tsv && !defaults.suppressed,
          "limit=" + std::to_string(defaults.limit));

    Options limited;
    const auto limitedStatus = parse({"--limit=7"}, limited, error);
    check("解析 --limit=7",
          limitedStatus == ParseStatus::Ok && limited.limit == 7,
          "limit=" + std::to_string(limited.limit));

    Options badLimit;
    const auto badLimitStatus = parse({"--limit", "abc"}, badLimit, error);
    check("--limit 非数字报错",
          badLimitStatus == ParseStatus::Error && !error.empty(),
          "error=" + error);

    Options unknown;
    const auto unknownStatus = parse({"--nope"}, unknown, error);
    check("未知参数报错",
          unknownStatus == ParseStatus::Error && !error.empty(),
          "error=" + error);

    Options missingValue;
    const auto missingStatus = parse({"--dir"}, missingValue, error);
    check("缺值报错",
          missingStatus == ParseStatus::Error && !error.empty(),
          "error=" + error);

    Options dataDirSeparate;
    const auto dataDirSeparateStatus =
        parse({"--data-dir", "/tmp/a"}, dataDirSeparate, error);
    check("解析 --data-dir /tmp/a",
          dataDirSeparateStatus == ParseStatus::Ok &&
              dataDirSeparate.dir == "/tmp/a",
          "dir=" + dataDirSeparate.dir);

    Options dataDirEquals;
    const auto dataDirEqualsStatus =
        parse({"--data-dir=/tmp/a"}, dataDirEquals, error);
    check("解析 --data-dir=/tmp/a",
          dataDirEqualsStatus == ParseStatus::Ok &&
              dataDirEquals.dir == "/tmp/a",
          "dir=" + dataDirEquals.dir);

    Options dataDirMissing;
    const auto dataDirMissingStatus = parse({"--data-dir"}, dataDirMissing, error);
    check("--data-dir 缺值报错",
          dataDirMissingStatus == ParseStatus::Error && !error.empty(),
          "error=" + error);

    Options dataDirEmpty;
    const auto dataDirEmptyStatus = parse({"--data-dir="}, dataDirEmpty, error);
    check("--data-dir= 空串报错",
          dataDirEmptyStatus == ParseStatus::Error && !error.empty(),
          "error=" + error);

    Options dirThenDataDir;
    const auto dirThenDataDirStatus =
        parse({"--dir", "A", "--data-dir", "B"}, dirThenDataDir, error);
    check("--dir 先于 --data-dir 仍取 --dir",
          dirThenDataDirStatus == ParseStatus::Ok &&
              dirThenDataDir.dir == "A",
          "dir=" + dirThenDataDir.dir);

    Options dataDirThenDir;
    const auto dataDirThenDirStatus =
        parse({"--data-dir", "B", "--dir", "A"}, dataDirThenDir, error);
    check("--data-dir 先于 --dir 仍取 --dir",
          dataDirThenDirStatus == ParseStatus::Ok &&
              dataDirThenDir.dir == "A",
          "dir=" + dataDirThenDir.dir);

    Options extra;
    const auto extraStatus = parse({"zg", "yg"}, extra, error);
    check("多余位置参数报错",
          extraStatus == ParseStatus::Error && !error.empty(),
          "error=" + error);

    Options flags;
    const auto flagsStatus =
        parse({"--tsv", "--suppressed", "--dir", "/tmp/x"}, flags, error);
    check("解析 --tsv --suppressed",
          flagsStatus == ParseStatus::Ok && flags.tsv && flags.suppressed &&
              flags.dir == "/tmp/x",
          "dir=" + flags.dir);

    Options help;
    const auto helpStatus = parse({"--help"}, help, error);
    check("--help", helpStatus == ParseStatus::Help, "status=help");

    Options htmlSeparate;
    const auto htmlSeparateStatus =
        parse({"--html", "out.html"}, htmlSeparate, error);
    check("解析 --html out.html",
          htmlSeparateStatus == ParseStatus::Ok &&
              htmlSeparate.html == "out.html",
          "html=" + htmlSeparate.html);

    Options htmlEquals;
    const auto htmlEqualsStatus = parse({"--html=out.html"}, htmlEquals, error);
    check("解析 --html=out.html",
          htmlEqualsStatus == ParseStatus::Ok && htmlEquals.html == "out.html",
          "html=" + htmlEquals.html);

    Options htmlMissing;
    const auto htmlMissingStatus = parse({"--html"}, htmlMissing, error);
    check("--html 缺值报错",
          htmlMissingStatus == ParseStatus::Error && !error.empty(),
          "error=" + error);

    Options htmlConflict;
    const auto htmlConflictStatus =
        parse({"--tsv", "--html", "x"}, htmlConflict, error);
    check("--tsv 与 --html 冲突报错",
          htmlConflictStatus == ParseStatus::Error && !error.empty(),
          "error=" + error);

    Options htmlEmpty;
    const auto htmlEmptyStatus = parse({"--html="}, htmlEmpty, error);
    check("--html 空路径报错",
          htmlEmptyStatus == ParseStatus::Error && !error.empty(),
          "error=" + error);

    Options jsonOnly;
    const auto jsonOnlyStatus = parse({"--json"}, jsonOnly, error);
    check("解析 --json",
          jsonOnlyStatus == ParseStatus::Ok && jsonOnly.json,
          "json=" + std::to_string(jsonOnly.json));

    Options jsonTsv;
    const auto jsonTsvStatus = parse({"--json", "--tsv"}, jsonTsv, error);
    check("--json 与 --tsv 冲突报错",
          jsonTsvStatus == ParseStatus::Error && !error.empty(),
          "error=" + error);

    Options sourceSeparate;
    const auto sourceSeparateStatus =
        parse({"--source", "select"}, sourceSeparate, error);
    check("解析 --source select",
          sourceSeparateStatus == ParseStatus::Ok &&
              sourceSeparate.source == "select",
          "source=" + sourceSeparate.source);

    Options sourceEquals;
    const auto sourceEqualsStatus =
        parse({"--source=split"}, sourceEquals, error);
    check("解析 --source=split",
          sourceEqualsStatus == ParseStatus::Ok &&
              sourceEquals.source == "split",
          "source=" + sourceEquals.source);

    Options sinceSeparate;
    const auto sinceSeparateStatus =
        parse({"--since", "2026-12-09"}, sinceSeparate, error);
    check("解析 --since 2026-12-09",
          sinceSeparateStatus == ParseStatus::Ok &&
              sinceSeparate.since == "2026-12-09",
          "since=" + sinceSeparate.since);

    Options sinceEquals;
    const auto sinceEqualsStatus =
        parse({"--since=2026-12-08"}, sinceEquals, error);
    check("解析 --since=2026-12-08",
          sinceEqualsStatus == ParseStatus::Ok &&
              sinceEquals.since == "2026-12-08",
          "since=" + sinceEquals.since);

    Options sinceShort;
    const auto sinceShortStatus = parse({"--since", "2026-12"}, sinceShort,
                                        error);
    check("--since 2026-12 报错",
          sinceShortStatus == ParseStatus::Error &&
              error == "--since 要 YYYY-MM-DD 日期: 2026-12",
          "error=" + error);

    Options sinceMonth;
    const auto sinceMonthStatus = parse({"--since", "2026-13-01"}, sinceMonth,
                                        error);
    check("--since 2026-13-01 报错",
          sinceMonthStatus == ParseStatus::Error &&
              error == "--since 要 YYYY-MM-DD 日期: 2026-13-01",
          "error=" + error);

    Options sinceMissing;
    const auto sinceMissingStatus = parse({"--since"}, sinceMissing, error);
    check("--since 缺值报错",
          sinceMissingStatus == ParseStatus::Error &&
              error == "--since 缺值",
          "error=" + error);

    Options sourceEmpty;
    const auto sourceEmptyStatus = parse({"--source="}, sourceEmpty, error);
    check("--source= 空串报错",
          sourceEmptyStatus == ParseStatus::Error &&
              error == "--source 不能为空",
          "error=" + error);

    Options jsonHtml;
    const auto jsonHtmlStatus =
        parse({"--json", "--html", "x"}, jsonHtml, error);
    check("--json 与 --html 冲突报错",
          jsonHtmlStatus == ParseStatus::Error && !error.empty(),
          "error=" + error);

    Options scopeApp;
    const auto scopeAppStatus =
        parse({"--scope", "app", "--app", "editor"}, scopeApp, error);
    check("解析 --scope app --app editor",
          scopeAppStatus == ParseStatus::Ok && scopeApp.scope == "app" &&
              scopeApp.app == "editor",
          "scope=" + scopeApp.scope + " app=" + scopeApp.app);

    Options scopeAll;
    const auto scopeAllStatus =
        parse({"--scope=all"}, scopeAll, error);
    check("解析 --scope=all",
          scopeAllStatus == ParseStatus::Ok && scopeAll.scope == "all",
          "scope=" + scopeAll.scope);

    Options scopeBad;
    const auto scopeBadStatus =
        parse({"--scope", "bogus"}, scopeBad, error);
    check("--scope 非法值报错",
          scopeBadStatus == ParseStatus::Error && !error.empty(),
          "error=" + error);

    Options appEmpty;
    const auto appEmptyStatus = parse({"--app="}, appEmpty, error);
    check("--app= 空串报错",
          appEmptyStatus == ParseStatus::Error &&
              error == "--app 不能为空",
          "error=" + error);
}

void runEmptyChecks(const std::filesystem::path &root) {
    std::error_code ec;
    std::filesystem::remove_all(root, ec);
    std::filesystem::create_directories(root, ec);
    if (ec) {
        check("空目录可建", false, "ec=" + ec.message());
        return;
    }
    const auto status = huixin::learn_report::inspect(root.string());
    check("空目录判为没有数据",
          status.kind == huixin::learn_report::DataStatus::Kind::Missing,
          "kind=" + std::to_string(static_cast<int>(status.kind)) +
              " path=" + status.path);
    check("inspect 不建目录",
          !std::filesystem::exists(root / "learning"),
          "learning_exists=0");

    // 条目数为 0：数据根存在、learning 目录在、权重文件缺失。
    std::filesystem::create_directories(root / "learning", ec);
    huixin::LearnConfig config;
    config.enabled = true;
    config.dir = root.string();
    {
        huixin::GlobalLearner learner(config);
        check("空表条目数 0", learner.listEntries().empty(),
              "size=" + std::to_string(learner.listEntries().size()));
        check("空表抑制数 0", learner.listSuppressions().empty(),
              "size=" + std::to_string(learner.listSuppressions().size()));
    }
    check("读空表不建权重文件",
          !std::filesystem::exists(root / "learning" / "weights.tsv"),
          "weights_exists=0");
}

void runHtmlChecks() {
    namespace lr = huixin::learn_report;
    const std::filesystem::path root("build/learn-report-probe-html");
    const std::filesystem::path report("build/learn-report-probe-html-report.html");
    const std::filesystem::path emptyReport(
        "build/learn-report-probe-html-empty-report.html");
    const std::filesystem::path dirTarget("build/learn-report-probe-html-dir");
    std::error_code ec;
    std::filesystem::remove_all(root, ec);
    std::filesystem::remove(report, ec);
    std::filesystem::remove(emptyReport, ec);
    std::filesystem::remove_all(dirTarget, ec);
    std::filesystem::create_directories(root / "learning", ec);
    if (ec) {
        check("HTML 夹具目录可建", false, "ec=" + ec.message());
        return;
    }
    std::ofstream weights(root / "learning" / "weights.tsv",
                          std::ios::binary | std::ios::trunc);
    weights << "zg\t中国\t0.6200\t6\t4\t2026-12-01T09:00:00\t"
               "2026-12-10T10:00:00\tselect\t6\n"
            << "xss\t<script>alert(1)</script> &\t0.4100\t3\t2\t"
               "2026-12-02T09:00:00\t2026-12-09T10:00:00\tsplit\t3\n"
            << "zg\t这个\t0.3000\t0\t0\t2026-12-11T09:00:00\t"
               "2026-12-11T09:00:00\tsuppress\t0\n";
    if (!weights.good()) {
        weights.close();
        check("HTML 夹具写盘", false, "weights");
        return;
    }
    weights.close();

    const auto before = snapshotTree(root);
    {
        huixin::LearnConfig config;
        config.enabled = true;
        config.dir = root.string();
        huixin::GlobalLearner learner(config);
        if (!learner.enabled()) {
            check("HTML 夹具可读", false, "learner disabled");
            std::filesystem::remove_all(root, ec);
            std::filesystem::remove(report, ec);
            std::filesystem::remove(emptyReport, ec);
            std::filesystem::remove_all(dirTarget, ec);
            return;
        }
        const auto entries = learner.listEntries();
        const auto suppressions = learner.listSuppressions();

        Options htmlOptions;
        htmlOptions.dir = root.string();
        htmlOptions.limit = 0;
        std::ostringstream html;
        lr::writeHtml(html, entries, suppressions, htmlOptions);
        const std::string text = html.str();
        check("HTML 含 DOCTYPE",
              text.find("<!DOCTYPE html>") != std::string::npos, "len=" +
                                                                std::to_string(text.size()));
        check("HTML 两节标题",
              text.find("<h2>正向权重</h2>") != std::string::npos &&
                  text.find("<h2>抑制权重</h2>") != std::string::npos,
              "sections=2");
        check("HTML 计数",
              text.find("entries=2") != std::string::npos &&
                  text.find("suppressed=1") != std::string::npos,
              "counts=2/1");
        check("HTML 原文 script 不出现",
              text.find("<script>") == std::string::npos,
              "raw=" + std::to_string(text.find("<script>")));
        check("HTML script 已转义",
              text.find("&lt;script&gt;alert(1)&lt;/script&gt;") !=
                  std::string::npos,
              "escaped=1");
        check("HTML & 已转义",
              text.find("&amp;") != std::string::npos, "amp=1");
        check("HTML 无外链",
              text.find("http://") == std::string::npos &&
                  text.find("https://") == std::string::npos,
              "links=0");

        Options filtered;
        filtered.dir = root.string();
        filtered.pattern = "zg";
        filtered.limit = 1;
        std::ostringstream filteredHtml;
        lr::writeHtml(filteredHtml, entries, suppressions, filtered);
        const std::string filteredText = filteredHtml.str();
        check("HTML 两节按 pattern/limit 过滤",
              filteredText.find("entries=1") != std::string::npos &&
                  filteredText.find("suppressed=1") != std::string::npos &&
                  filteredText.find("xss") == std::string::npos,
              "filtered=1/1");

        check("writeHtmlFile 写报告失败在建不了临时文件时返回 false",
              !lr::writeHtmlFile("/nonexistent-b141-dir/report.html", entries,
                                 suppressions, htmlOptions),
              "path=/nonexistent-b141-dir/report.html");
        htmlOptions.html = report.string();
        check("writeHtmlFile 写报告成功",
              lr::writeHtmlFile(report.string(), entries, suppressions,
                                htmlOptions),
              "path=" + report.filename().string());
        check("报告文件内容一致", readWholeFile(report) == text,
              "bytes=" + std::to_string(readWholeFile(report).size()));

        // 目标已存在目录：rename 失败，清掉临时文件。
        std::filesystem::create_directories(dirTarget, ec);
        check("writeHtmlFile 目标为目录返回 false",
              !lr::writeHtmlFile(dirTarget.string(), entries, suppressions,
                                 htmlOptions),
              "target=dir");
        bool tempLeft = false;
        for (const auto &item :
             std::filesystem::directory_iterator("build", ec)) {
            if (item.path().filename().string().rfind(
                    ".learn-report-probe-html-dir.tmp.", 0) == 0) {
                tempLeft = true;
            }
        }
        check("失败不留临时文件", !tempLeft, "temp_left=0");

        Options emptyOptions;
        emptyOptions.dir = "build/learn-report-probe-empty";
        emptyOptions.limit = 0;
        check("空数据根 HTML 可写",
              lr::writeHtmlFile(emptyReport.string(), {}, {}, emptyOptions),
              "path=" + emptyReport.filename().string());
        const std::string emptyText = readWholeFile(emptyReport);
        check("空数据根 HTML 含无条目",
              emptyText.find("无条目") != std::string::npos &&
                  emptyText.find("entries=0") != std::string::npos &&
                  emptyText.find("suppressed=0") != std::string::npos,
              "empty=1");
    }
    const auto after = snapshotTree(root);
    check("夹具数据根文件 sha256 不变且无新建文件", before == after,
          "files=" + std::to_string(before.size()) + "->" +
              std::to_string(after.size()));

    std::filesystem::remove_all(root, ec);
    std::filesystem::remove(report, ec);
    std::filesystem::remove(emptyReport, ec);
    std::filesystem::remove_all(dirTarget, ec);
}

void runJsonChecks(const std::filesystem::path &fixtureRoot,
                   const std::filesystem::path &emptyRoot) {
    namespace lr = huixin::learn_report;
    huixin::LearnConfig config;
    config.enabled = true;
    config.dir = fixtureRoot.string();
    huixin::GlobalLearner learner(config);
    if (!learner.enabled()) {
        check("JSON 夹具可读", false, "learner disabled");
        return;
    }
    const auto entries = learner.listEntries();
    const auto suppressions = learner.listSuppressions();
    const auto before = snapshotTree(fixtureRoot);

    Options jsonOptions;
    jsonOptions.dir = fixtureRoot.string();
    jsonOptions.limit = 0;
    std::ostringstream full;
    lr::writeJson(full, entries, suppressions, jsonOptions);
    const std::string text = full.str();

    check("JSON 以 {\"entries\":[ 开头",
          text.rfind("{\"entries\":[", 0) == 0,
          "head=" + text.substr(0, 13));
    check("JSON 末尾换行",
          text.size() >= 2 && text.back() == '\n' &&
              text[text.size() - 2] == '}',
          "tail=" + (text.size() >= 3 ? text.substr(text.size() - 3) : text));
    const std::string sep = "],\"suppressed\":[";
    const auto sepPos = text.find(sep);
    check("JSON 两节分隔", sepPos != std::string::npos,
          "sep=" + std::to_string(sepPos));
    if (sepPos != std::string::npos) {
        const std::string entriesPart = text.substr(0, sepPos);
        const std::string suppressedPart = text.substr(sepPos + sep.size());
        const auto entryCount = countOf(entriesPart, "\"pattern\":");
        const auto suppressedCount = countOf(suppressedPart, "\"pattern\":");
        check("JSON 两节条数正确",
              entryCount == 5 && suppressedCount == 1,
              "entries=" + std::to_string(entryCount) +
                  " suppressed=" + std::to_string(suppressedCount));
    } else {
        check("JSON 两节条数正确", false, "no separator");
    }
    const std::string expectedFirst =
        "{\"pattern\":\"zg\",\"target\":\"中国\",\"w\":0.6200,\"nEff\":6,"
        "\"sessions\":4,\"source\":\"select\","
        "\"first\":\"2026-12-01T09:00:00\",\"last\":\"2026-12-10T10:00:00\"}";
    check("JSON 首条字段序与字段数",
          text.find(expectedFirst) != std::string::npos,
          "expected=" + expectedFirst);
    bool eightKeys = true;
    for (const char *key :
         {"\"pattern\":", "\"target\":", "\"w\":", "\"nEff\":",
          "\"sessions\":", "\"source\":", "\"first\":", "\"last\":"}) {
        if (countOf(text, key) != 6) {
            eightKeys = false;
        }
    }
    check("JSON 每条 8 个固定字段", eightKeys, "records=6");

    Options limitOne;
    limitOne.dir = fixtureRoot.string();
    limitOne.limit = 1;
    std::ostringstream limited;
    lr::writeJson(limited, entries, suppressions, limitOne);
    const std::string limitedText = limited.str();
    const auto limitedSep = limitedText.find(sep);
    check("JSON --limit 1 两节各 1 条",
          limitedSep != std::string::npos &&
              countOf(limitedText.substr(0, limitedSep), "\"pattern\":") == 1 &&
              countOf(limitedText.substr(limitedSep + sep.size()),
                      "\"pattern\":") == 1 &&
              limitedText.find("\"target\":\"这个\"") != std::string::npos &&
              limitedText.find("\"target\":\"中国\"") != std::string::npos,
          "records=" + std::to_string(countOf(limitedText, "\"pattern\":")));

    Options onlyYg;
    onlyYg.dir = fixtureRoot.string();
    onlyYg.limit = 0;
    onlyYg.pattern = "yg";
    std::ostringstream filtered;
    lr::writeJson(filtered, entries, suppressions, onlyYg);
    const std::string filteredText = filtered.str();
    const auto filteredSep = filteredText.find(sep);
    check("JSON --pattern 两节过滤",
          filteredSep != std::string::npos &&
              countOf(filteredText.substr(0, filteredSep), "\"pattern\":") ==
                  1 &&
              countOf(filteredText.substr(filteredSep + sep.size()),
                       "\"pattern\":") == 0 &&
              filteredText.find("因果") != std::string::npos,
          "text=" + filteredText);

    huixin::LearnConfig emptyConfig;
    emptyConfig.enabled = true;
    emptyConfig.dir = emptyRoot.string();
    huixin::GlobalLearner emptyLearner(emptyConfig);
    std::ostringstream emptyJson;
    lr::writeJson(emptyJson, emptyLearner.listEntries(),
                  emptyLearner.listSuppressions(), jsonOptions);
    check("JSON 缺数据给空两表",
          emptyJson.str() == "{\"entries\":[],\"suppressed\":[]}\n",
          "text=" + emptyJson.str());

    std::vector<LearnedRecord> tricky;
    LearnedRecord record;
    record.pattern = "a\"b\\c";
    record.target = "q\"\\\nend";
    record.w = 0.5;
    record.nEff = 1;
    record.sessions = 2;
    record.source = "select";
    record.first = "f";
    record.last = "l";
    tricky.push_back(record);
    std::ostringstream escaped;
    lr::writeJson(escaped, tricky, {}, jsonOptions);
    const std::string escapedText = escaped.str();
    const std::string escapedBody =
        !escapedText.empty() && escapedText.back() == '\n'
            ? escapedText.substr(0, escapedText.size() - 1)
            : escapedText;
    check("JSON 引号反斜杠换行已转义",
          escapedText.find("\\\"") != std::string::npos &&
              escapedText.find("\\\\") != std::string::npos &&
              escapedBody.find('\n') == std::string::npos &&
              escapedText.find("\"target\":\"q\\\"\\\\\\nend\"") !=
                  std::string::npos,
          "text=" + escapedText);

    const auto after = snapshotTree(fixtureRoot);
    check("JSON 读取后夹具 sha256 不变", before == after,
          "files=" + std::to_string(before.size()) + "->" +
              std::to_string(after.size()));
}

} // namespace

int main() {
    const std::filesystem::path fixture("build/learn-report-probe-fixture");
    const std::filesystem::path empty("build/learn-report-probe-empty");
    std::error_code ec;
    std::filesystem::remove_all(fixture, ec);
    std::string reason;
    if (!writeFixture(fixture, reason)) {
        std::fprintf(stderr, "%s\n", reason.c_str());
        return 3;
    }
    const std::filesystem::path weightsPath =
        fixture / "learning" / "weights.tsv";
    const std::string before = readWholeFile(weightsPath);
    const std::string journalBefore =
        readWholeFile(fixture / "learning" / "undo.tsv");

    const auto status = huixin::learn_report::inspect(fixture.string());
    check("夹具判为可读",
          status.kind == huixin::learn_report::DataStatus::Kind::Ready,
          "kind=" + std::to_string(static_cast<int>(status.kind)) +
              " path=" + status.path);
    check("权重文件路径",
          status.path == (fixture / "learning" / "weights.tsv").string(),
          "path=" + status.path);

    {
        huixin::LearnConfig config;
        config.enabled = true;
        config.dir = fixture.string();
        huixin::GlobalLearner learner(config);
        if (!learner.enabled()) {
            std::fprintf(stderr, "夹具读不进来: %s\n",
                         learner.path().c_str());
            return 3;
        }
        runListChecks(learner, fixture);
    }

    check("权重文件读前读后相同", readWholeFile(weightsPath) == before,
          "bytes=" + std::to_string(readWholeFile(weightsPath).size()));
    check("撤销栈读前读后相同",
          readWholeFile(fixture / "learning" / "undo.tsv") == journalBefore,
          "bytes=" + std::to_string(
                        readWholeFile(fixture / "learning" / "undo.tsv")
                            .size()));

    runArgsChecks();
    runEmptyChecks(empty);
    runHtmlChecks();
    runJsonChecks(fixture, empty);

    std::filesystem::remove_all(empty, ec);
    std::filesystem::remove_all(fixture, ec);
    std::printf("total=%d pass=%d fail=%d\n", gTotal, gTotal - gFailures,
                gFailures);
    return gFailures == 0 ? 0 : 1;
}
