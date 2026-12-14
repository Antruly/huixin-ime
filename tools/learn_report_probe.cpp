// huixin-learn-report-probe：只读学习报告的离线断言。
// 夹具落在 build/ 下：learning/weights.tsv 写 5 条正向 + 1 条抑制（9 列），
// 另写一份 learning/undo.tsv；只在 build/ 里造，绝不碰用户目录。
// 断言只走 core 的列表接口与报告的格式化函数，不起子进程。
// 输出每行 PASS/FAIL\t<名字>\t<细节>，末行 total=<n> pass=<n> fail=<n>。
// 退出码：0 全过，1 有失败，3 夹具写不进去。

#include "learn_report.h"

#include "core/global_learner.h"

#include <cstdio>
#include <filesystem>
#include <fstream>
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

    std::filesystem::remove_all(empty, ec);
    std::filesystem::remove_all(fixture, ec);
    std::printf("total=%d pass=%d fail=%d\n", gTotal, gTotal - gFailures,
                gFailures);
    return gFailures == 0 ? 0 : 1;
}
