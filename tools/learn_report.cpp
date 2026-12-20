// huixin-learn-report：只读列出被提权的词。
// 条目走 GlobalLearner 的 listEntries() / listSuppressions()，本工具不打开、
// 不解析 weights.tsv，也不写盘、不建目录。
// 退出码：0 正常（含「没有学习数据」），2 用法错误，3 数据根读不了。

#include "learn_report.h"

#include <algorithm>
#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <sstream>
#include <string>
#include <system_error>
#include <vector>

namespace {

namespace lr = huixin::learn_report;

constexpr int kExitOk = 0;
constexpr int kExitFail = 1;
constexpr int kExitUsage = 2;
constexpr int kExitUnreadable = 3;

int runCli(int argc, char **argv, std::ostream &out, std::ostream &err) {
    std::vector<std::string> args;
    args.reserve(static_cast<std::size_t>(argc));
    for (int i = 1; i < argc; ++i) {
        args.emplace_back(argv[i]);
    }
    lr::Options options;
    std::string error;
    switch (lr::parseArgs(args, options, error)) {
        case lr::ParseStatus::Help:
            out << lr::helpText();
            return kExitOk;
        case lr::ParseStatus::Error:
            err << "huixin-learn-report: " << error << '\n';
            err << lr::helpText();
            return kExitUsage;
        case lr::ParseStatus::Ok:
            break;
    }

    const std::string root = lr::resolveDataRoot(options);
    if (options.typos) {
        const auto table = lr::readTypos(root);
        if (table.state == lr::TypoTable::State::Unreadable) {
            err << "huixin-learn-report: 读不了敲错表 " << table.path;
            if (!table.reason.empty()) {
                err << ": " << table.reason;
            }
            err << '\n';
            return kExitUnreadable;
        }
        if (options.json) {
            lr::writeTyposJson(out, table, options);
        } else if (options.tsv) {
            lr::writeTyposTsv(out, table, options);
        } else if (options.quiet) {
            out << "total=" << table.entries.size() << " bad=" << table.bad
                << '\n';
        } else {
            lr::writeTyposTable(out, table, options);
        }
        return kExitOk;
    }
    const auto status = lr::inspect(root);
    if (status.kind == lr::DataStatus::Kind::Unreadable) {
        err << "huixin-learn-report: " << status.reason << '\n';
        return kExitUnreadable;
    }
    if (status.kind == lr::DataStatus::Kind::Missing) {
        // 没有数据不算错：不建目录、不写学习数据；JSON 给空两表，要 HTML 就写空报告。
        if (options.json) {
            lr::writeJson(out, {}, {}, options);
            return kExitOk;
        }
        if (!options.html.empty()) {
            if (!lr::writeHtmlFile(options.html, {}, {}, options)) {
                err << "huixin-learn-report: 写不了报告: " << options.html
                    << '\n';
                return kExitUnreadable;
            }
            out << "没有学习数据：" << status.path << '\n';
            return kExitOk;
        }
        out << "没有学习数据：" << status.path << '\n';
        return kExitOk;
    }

    // 只读打开：enabled=true 让构造函数读盘；读路径不置脏，析构不会写回。
    huixin::LearnConfig config;
    config.enabled = true;
    config.dir = root;
    huixin::GlobalLearner learner(config);
    if (!learner.enabled()) {
        err << "huixin-learn-report: 读不了学习数据："
            << learner.path() << '\n';
        return kExitUnreadable;
    }
    auto gatherEntries = [&learner, &options]() {
        std::vector<huixin::LearnedRecord> rows;
        if (options.scope == "global") {
            rows = learner.listEntries();
        } else if (options.scope == "app") {
            rows = learner.listAppEntries(options.app);
        } else {
            rows = learner.listEntries();
            for (auto &record : rows) {
                record.scope = "global";
            }
            auto appRows = learner.listAppEntries(options.app);
            rows.insert(rows.end(), appRows.begin(), appRows.end());
            std::sort(rows.begin(), rows.end(),
                      [](const huixin::LearnedRecord &a,
                         const huixin::LearnedRecord &b) {
                          if (a.w != b.w) {
                              return a.w > b.w;
                          }
                          const std::string as =
                              a.scope.empty() ? "global" : a.scope;
                          const std::string bs =
                              b.scope.empty() ? "global" : b.scope;
                          if (as != bs) {
                              return as < bs;
                          }
                          if (a.app != b.app) {
                              return a.app < b.app;
                          }
                          if (a.pattern != b.pattern) {
                              return a.pattern < b.pattern;
                          }
                          return a.target < b.target;
                      });
        }
        return rows;
    };
    const auto entries = options.suppressed ? std::vector<huixin::LearnedRecord>{}
                                            : gatherEntries();
    const auto suppressions = learner.listSuppressions();
    if (options.json) {
        lr::writeJson(out, entries, suppressions, options);
        return kExitOk;
    }
    const auto rows = options.suppressed ? suppressions : entries;
    const auto selected = lr::select(rows, options);
    if (!options.html.empty()) {
        // HTML 两节都要，不受 --suppressed 影响。
        if (!lr::writeHtmlFile(options.html, entries, suppressions,
                               options)) {
            err << "huixin-learn-report: 写不了报告: " << options.html
                << '\n';
            return kExitUnreadable;
        }
        return kExitOk;
    }
    if (options.tsv) {
        lr::writeTsv(out, selected, options.scope);
    } else if (options.quiet) {
        out << "total=" << selected.size() << '\n';
    } else {
        lr::writeTable(out, selected, options);
    }
    return kExitOk;
}

// ---- 自检 ----

struct Harness {
    int total = 0;
    int pass = 0;
    int fail = 0;

    void check(const std::string &name, bool ok,
               const std::string &detail = std::string()) {
        ++total;
        if (ok) {
            ++pass;
            std::cout << "PASS\t" << name << '\n';
            return;
        }
        ++fail;
        std::cout << "FAIL\t" << name;
        if (!detail.empty()) {
            std::cout << '\t' << detail;
        }
        std::cout << '\n';
    }
};

std::string readAll(const std::string &path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        return {};
    }
    return std::string((std::istreambuf_iterator<char>(in)),
                       std::istreambuf_iterator<char>());
}

void writeAll(const std::string &path, const std::string &content) {
    const std::filesystem::path target(path);
    std::error_code ec;
    if (!target.parent_path().empty()) {
        std::filesystem::create_directories(target.parent_path(), ec);
    }
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    out << content;
}

std::vector<std::string> splitLines(const std::string &text) {
    std::vector<std::string> lines;
    std::size_t start = 0;
    while (start < text.size()) {
        const std::size_t newline = text.find('\n', start);
        if (newline == std::string::npos) {
            lines.push_back(text.substr(start));
            break;
        }
        lines.push_back(text.substr(start, newline - start));
        start = newline + 1;
    }
    return lines;
}

std::vector<std::string> splitTabs(const std::string &line) {
    std::vector<std::string> fields;
    std::string::size_type start = 0;
    for (;;) {
        const auto tab = line.find('\t', start);
        if (tab == std::string::npos) {
            fields.emplace_back(line.substr(start));
            return fields;
        }
        fields.emplace_back(line.substr(start, tab - start));
        start = tab + 1;
    }
}

int runArgs(const std::vector<std::string> &args, std::ostream &out,
            std::ostream &err) {
    std::vector<std::string> copy = args;
    std::vector<char *> argv;
    argv.reserve(copy.size() + 1);
    for (auto &arg : copy) {
        argv.push_back(arg.data());
    }
    argv.push_back(nullptr);
    return runCli(static_cast<int>(copy.size()), argv.data(), out, err);
}

bool contains(const std::string &text, const std::string &needle) {
    return text.find(needle) != std::string::npos;
}

std::size_t countOf(const std::string &text, const std::string &needle) {
    if (needle.empty()) {
        return 0;
    }
    std::size_t count = 0;
    std::string::size_type pos = 0;
    while ((pos = text.find(needle, pos)) != std::string::npos) {
        ++count;
        pos += needle.size();
    }
    return count;
}

int selftest() {
    std::error_code ec;
    const auto tempBase = std::filesystem::temp_directory_path(ec).string();
    if (ec) {
        std::cerr << "拿不到临时目录\n";
        return kExitFail;
    }
    std::string tmpl = tempBase + "/huixin-learn-report-selftest-XXXXXX";
    std::vector<char> buffer(tmpl.begin(), tmpl.end());
    buffer.push_back('\0');
    if (::mkdtemp(buffer.data()) == nullptr) {
        std::cerr << "建不了临时目录: " << std::strerror(errno) << '\n';
        return kExitFail;
    }
    const std::string home(buffer.data());
    const std::string xdgData = home + "/xdg-data";
    const std::string xdgConfig = home + "/xdg-config";
    ::setenv("HOME", home.c_str(), 1);
    ::setenv("XDG_DATA_HOME", xdgData.c_str(), 1);
    ::setenv("XDG_CONFIG_HOME", xdgConfig.c_str(), 1);

    Harness harness;
    const auto cli = [](const std::vector<std::string> &args,
                        std::string &out, std::string &err) -> int {
        std::ostringstream outStream;
        std::ostringstream errStream;
        std::vector<std::string> full{"huixin-learn-report"};
        full.insert(full.end(), args.begin(), args.end());
        const int code = runArgs(full, outStream, errStream);
        out = outStream.str();
        err = errStream.str();
        return code;
    };

    // 夹具：5 条正向 + 1 条抑制，9 列。
    const std::string root = home + "/fixture-root";
    const std::string weightsPath = root + "/learning/weights.tsv";
    writeAll(weightsPath,
             "nihao\t你好\t0.900000\t12\t3\t2024-01-01T08:00:00\t"
             "2025-03-02T10:00:00\tuser\t5\n"
             "nihao\t尼好\t0.600000\t8\t2\t2024-01-02T08:00:00\t"
             "2025-02-01T10:00:00\tuser\t3\n"
             "zg\t这个\t0.500000\t5\t2\t2024-02-01T08:00:00\t"
             "2024-12-01T10:00:00\tuser\t2\n"
             "zg\t知更\t0.400000\t4\t1\t2024-02-02T08:00:00\t"
             "2024-06-01T10:00:00\tuser\t1\n"
             "shijie\t世界\t0.300000\t3\t1\t2024-03-01T08:00:00\t"
             "2024-05-01T10:00:00\timport\t1\n"
             "zg\t资格\t0.050000\t2\t1\t2024-01-01T08:00:00\t"
             "2024-04-01T10:00:00\tsuppress\t1\n");

    const std::string root2 = home + "/fixture-root2";
    writeAll(root2 + "/learning/weights.tsv",
             "only\t唯一\t0.250000\t1\t1\t2024-04-01T08:00:00\t"
             "2024-04-02T10:00:00\tuser\t1\n");

    // 1. 帮助含 --selftest
    {
        std::string out;
        std::string err;
        const int code = cli({"--help"}, out, err);
        harness.check("帮助含 --selftest",
                      code == kExitOk && err.empty() &&
                          contains(out, "  --selftest        在临时目录里跑内置自检"),
                      out + err);
    }

    // 2. 未知选项退 2
    {
        std::string out;
        std::string err;
        const int code = cli({"--bogus"}, out, err);
        harness.check("未知选项退 2",
                      code == kExitUsage && out.empty() &&
                          contains(err, "不认识的选项: --bogus") &&
                          contains(err, "用法: huixin-learn-report"),
                      out + err);
    }

    // 3. 缺值退 2
    {
        std::string out;
        std::string err;
        const int code = cli({"--dir"}, out, err);
        harness.check("缺值退 2",
                      code == kExitUsage && out.empty() &&
                          contains(err, "--dir 缺值") &&
                          contains(err, "用法: huixin-learn-report"),
                      out + err);
    }

    // 4. 数据根不存在：文本与 JSON
    {
        const std::string missing = home + "/missing-root";
        std::string out;
        std::string err;
        const int textCode = cli({"--dir", missing}, out, err);
        const bool textOk =
            textCode == kExitOk && err.empty() &&
            out == "没有学习数据：" + missing + "/learning/weights.tsv\n";
        std::string jsonOut;
        std::string jsonErr;
        const int jsonCode =
            cli({"--dir", missing, "--json"}, jsonOut, jsonErr);
        const bool jsonOk = jsonCode == kExitOk && jsonErr.empty() &&
                            jsonOut == "{\"entries\":[],\"suppressed\":[]}\n";
        harness.check("数据根不存在文本与 JSON",
                      textOk && jsonOk,
                      out + err + jsonOut + jsonErr);
    }

    // 5. 表格：总数、降序、total=
    {
        std::string out;
        std::string err;
        const int code = cli({"--dir", root}, out, err);
        const auto lines = splitLines(out);
        bool rowsOk = lines.size() == 8;
        if (rowsOk) {
            if (!contains(lines[0], "表=entries 总数=5")) {
                rowsOk = false;
            }
            if (lines[7] != "total=5") {
                rowsOk = false;
            }
            const std::vector<std::string> patterns{
                "nihao", "nihao", "zg", "zg", "shijie"};
            const std::vector<std::string> weights{
                "0.900", "0.600", "0.500", "0.400", "0.300"};
            for (std::size_t i = 0; rowsOk && i < patterns.size(); ++i) {
                if (!contains(lines[i + 2], patterns[i]) ||
                    !contains(lines[i + 2], weights[i])) {
                    rowsOk = false;
                }
            }
        }
        harness.check("表格总数与 w 降序",
                      code == kExitOk && err.empty() && rowsOk, out + err);
    }

    // 6. TSV：8 列，权重 4 位与盘上一致
    {
        std::string out;
        std::string err;
        const int code = cli({"--dir", root, "--tsv"}, out, err);
        const auto lines = splitLines(out);
        const std::vector<std::string> weights{
            "0.9000", "0.6000", "0.5000", "0.4000", "0.3000"};
        bool ok = code == kExitOk && err.empty() && lines.size() == 5;
        for (std::size_t i = 0; ok && i < lines.size(); ++i) {
            const auto fields = splitTabs(lines[i]);
            if (fields.size() != 8 || fields[2] != weights[i]) {
                ok = false;
            }
        }
        harness.check("TSV 8 列与权重 4 位", ok, out + err);
    }

    // 7. JSON：两节各自过滤
    {
        std::string out;
        std::string err;
        const int code = cli({"--dir", root, "--json"}, out, err);
        bool ok = code == kExitOk && err.empty() &&
                  countOf(out, "\"pattern\":") == 6 &&
                  contains(out, "\"suppressed\":[{\"pattern\":\"zg\"") &&
                  !contains(out, "\"entries\":[]");
        std::string filteredOut;
        std::string filteredErr;
        const int filteredCode =
            cli({"--dir", root, "--json", "--pattern", "zg"}, filteredOut,
                filteredErr);
        ok = ok && filteredCode == kExitOk && filteredErr.empty() &&
             countOf(filteredOut, "\"pattern\":\"zg\"") == 3 &&
             !contains(filteredOut, "nihao");
        harness.check("JSON 两节各自过滤", ok,
                      out + err + filteredOut + filteredErr);
    }

    // 8. --suppressed 只列抑制表
    {
        std::string out;
        std::string err;
        const int code = cli({"--dir", root, "--suppressed"}, out, err);
        harness.check("--suppressed 只列抑制表",
                      code == kExitOk && err.empty() &&
                          contains(out, "表=suppressed 总数=1") &&
                          contains(out, "资格") &&
                          !contains(out, "nihao") &&
                          contains(out, "total=1"),
                      out + err);
    }

    // 9. --pattern 含撇号与位置参数等价
    {
        std::string outPattern;
        std::string errPattern;
        const int codePattern =
            cli({"--dir", root, "--pattern", "z'g"}, outPattern, errPattern);
        std::string outPos;
        std::string errPos;
        const int codePos =
            cli({"--dir", root, "z'g"}, outPos, errPos);
        std::string outPlain;
        std::string errPlain;
        const int codePlain =
            cli({"--dir", root, "--pattern", "zg"}, outPlain, errPlain);
        harness.check("--pattern 撇号与位置参数等价",
                      codePattern == kExitOk && codePos == kExitOk &&
                          codePlain == kExitOk && errPattern.empty() &&
                          errPos.empty() && errPlain.empty() &&
                          outPattern == outPos && outPattern == outPlain &&
                          contains(outPattern, "总数=2") &&
                          countOf(outPattern, "这个") == 1 &&
                          countOf(outPattern, "知更") == 1 &&
                          !contains(outPattern, "nihao"),
                      outPattern + errPattern + outPos + errPos);
    }

    // 10. --source 与 --since 过滤
    {
        std::string sourceOut;
        std::string sourceErr;
        const int sourceCode =
            cli({"--dir", root, "--source", "import"}, sourceOut, sourceErr);
        const bool sourceOk =
            sourceCode == kExitOk && sourceErr.empty() &&
            contains(sourceOut, "总数=1") && contains(sourceOut, "世界") &&
            contains(sourceOut, "total=1") &&
            !contains(sourceOut, "nihao");
        std::string sinceOut;
        std::string sinceErr;
        const int sinceCode =
            cli({"--dir", root, "--since", "2025-01-01"}, sinceOut, sinceErr);
        const bool sinceOk = sinceCode == kExitOk && sinceErr.empty() &&
                             contains(sinceOut, "总数=2") &&
                             contains(sinceOut, "你好") &&
                             contains(sinceOut, "尼好") &&
                             contains(sinceOut, "total=2") &&
                             !contains(sinceOut, "这个");
        harness.check("--source 与 --since 过滤", sourceOk && sinceOk,
                      sourceOut + sourceErr + sinceOut + sinceErr);
    }

    // 11. --limit 1 与 --limit 0
    {
        std::string oneOut;
        std::string oneErr;
        const int oneCode =
            cli({"--dir", root, "--limit", "1"}, oneOut, oneErr);
        const bool oneOk = oneCode == kExitOk && oneErr.empty() &&
                           contains(oneOut, "总数=1") &&
                           contains(oneOut, "total=1") &&
                           contains(oneOut, "你好") &&
                           !contains(oneOut, "尼好");
        std::string allOut;
        std::string allErr;
        const int allCode =
            cli({"--dir", root, "--limit", "0"}, allOut, allErr);
        const bool allOk = allCode == kExitOk && allErr.empty() &&
                           contains(allOut, "总数=5") &&
                           contains(allOut, "total=5");
        harness.check("--limit 1 与 --limit 0", oneOk && allOk,
                      oneOut + oneErr + allOut + allErr);
    }

    // 12. 互斥三组退 2
    {
        const std::string htmlPath = home + "/mutex.html";
        const std::vector<std::pair<std::string, std::vector<std::string>>>
            cases{
                {"--tsv 与 --html",
                 {"--dir", root, "--tsv", "--html", htmlPath}},
                {"--json 与 --tsv", {"--dir", root, "--json", "--tsv"}},
                {"--json 与 --html",
                 {"--dir", root, "--json", "--html", htmlPath}},
            };
        bool ok = true;
        std::string detail;
        for (const auto &item : cases) {
            std::string out;
            std::string err;
            const int code = cli(item.second, out, err);
            if (code != kExitUsage || !out.empty() ||
                !contains(err, "不能同时使用") ||
                !contains(err, "用法: huixin-learn-report")) {
                ok = false;
                detail += item.first + ":" + std::to_string(code) + out + err;
            }
        }
        harness.check("互斥三组退 2", ok, detail);
    }

    // 13. HTML 报告内容
    {
        const std::string htmlPath = home + "/report.html";
        std::string out;
        std::string err;
        const int code = cli({"--dir", root, "--html", htmlPath}, out, err);
        const std::string html = readAll(htmlPath);
        const bool ok = code == kExitOk && err.empty() && out.empty() &&
                        html.rfind("<!DOCTYPE html>", 0) == 0 &&
                        contains(html, "<title>会心输入法学习报告</title>") &&
                        contains(html, "<h2>正向权重</h2>") &&
                        contains(html, "<h2>抑制权重</h2>") &&
                        contains(html, "entries=5 suppressed=1") &&
                        countOf(html, "<tr>") == 8 &&
                        contains(html, "nihao") && contains(html, "资格");
        harness.check("HTML 报告内容", ok, out + err + html.substr(0, 200));
    }

    // 14. HTML 写不了退 3
    {
        const std::string badPath = home + "/no-such-dir/x.html";
        std::string out;
        std::string err;
        const int code = cli({"--dir", root, "--html", badPath}, out, err);
        harness.check("HTML 写不了退 3",
                      code == kExitUnreadable && out.empty() &&
                          contains(err, "写不了报告"),
                      out + err);
    }

    // 15. --dir 优先于 --data-dir
    {
        std::string firstOut;
        std::string firstErr;
        const int firstCode = cli(
            {"--data-dir", root2, "--dir", root}, firstOut, firstErr);
        std::string secondOut;
        std::string secondErr;
        const int secondCode = cli(
            {"--dir", root, "--data-dir", root2}, secondOut, secondErr);
        const bool ok = firstCode == kExitOk && secondCode == kExitOk &&
                        firstErr.empty() && secondErr.empty() &&
                        contains(firstOut, "总数=5") &&
                        contains(firstOut, root) &&
                        !contains(firstOut, "only") &&
                        contains(secondOut, "总数=5") &&
                        contains(secondOut, root) &&
                        !contains(secondOut, "only");
        harness.check("--dir 优先于 --data-dir", ok,
                      firstOut + firstErr + secondOut + secondErr);
    }

    // 16. 默认数据根未建目录
    {
        const bool xdgClean = !std::filesystem::exists(xdgData + "/huixin");
        const bool homeClean =
            !std::filesystem::exists(home + "/.local/share/huixin");
        harness.check("默认数据根未建目录", xdgClean && homeClean,
                      std::string("xdg=") + (xdgClean ? "ok" : "dirty") +
                          " home=" + (homeClean ? "ok" : "dirty"));
    }

    // 17. --quiet 文本与筛选
    {
        std::string plainOut;
        std::string plainErr;
        const int plainCode = cli({"--dir", root}, plainOut, plainErr);
        const auto plainLines = splitLines(plainOut);
        std::string quietOut;
        std::string quietErr;
        const int quietCode =
            cli({"--dir", root, "--quiet"}, quietOut, quietErr);
        bool ok = plainCode == kExitOk && plainErr.empty() &&
                  !plainLines.empty() && quietCode == kExitOk &&
                  quietErr.empty() && quietOut == "total=5\n" &&
                  quietOut == plainLines.back() + "\n";

        std::string limitOut;
        std::string limitErr;
        const int limitCode =
            cli({"--dir", root, "--quiet", "--limit", "1"}, limitOut, limitErr);
        ok = ok && limitCode == kExitOk && limitErr.empty() &&
             limitOut == "total=1\n";

        std::string patternOut;
        std::string patternErr;
        const int patternCode = cli(
            {"--dir", root, "--quiet", "--pattern", "nihao"}, patternOut,
            patternErr);
        ok = ok && patternCode == kExitOk && patternErr.empty() &&
             patternOut == "total=2\n";

        std::string plainPatternOut;
        std::string plainPatternErr;
        const int plainPatternCode = cli(
            {"--dir", root, "--pattern", "nihao"}, plainPatternOut,
            plainPatternErr);
        const auto plainPatternLines = splitLines(plainPatternOut);
        ok = ok && plainPatternCode == kExitOk && plainPatternErr.empty() &&
             !plainPatternLines.empty() &&
             patternOut == plainPatternLines.back() + "\n";

        std::string suppressedOut;
        std::string suppressedErr;
        const int suppressedCode = cli(
            {"--dir", root, "--quiet", "--suppressed"}, suppressedOut,
            suppressedErr);
        ok = ok && suppressedCode == kExitOk && suppressedErr.empty() &&
             suppressedOut == "total=1\n";
        harness.check("--quiet 文本与筛选", ok,
                      quietOut + quietErr + limitOut + limitErr + patternOut +
                          patternErr + suppressedOut + suppressedErr);
    }

    // 18. --quiet 边界与其它输出面
    {
        const std::string missing = home + "/missing-root";
        std::string missingPlainOut;
        std::string missingPlainErr;
        const int missingPlainCode =
            cli({"--dir", missing}, missingPlainOut, missingPlainErr);
        std::string missingQuietOut;
        std::string missingQuietErr;
        const int missingQuietCode = cli(
            {"--dir", missing, "--quiet"}, missingQuietOut, missingQuietErr);
        bool ok = missingPlainCode == kExitOk && missingQuietCode == kExitOk &&
                  missingPlainErr.empty() && missingQuietErr.empty() &&
                  missingPlainOut == missingQuietOut &&
                  missingQuietOut ==
                      "没有学习数据：" + missing + "/learning/weights.tsv\n";

        std::string noMatchOut;
        std::string noMatchErr;
        const int noMatchCode = cli(
            {"--dir", root, "--quiet", "--pattern", "no-such"}, noMatchOut,
            noMatchErr);
        ok = ok && noMatchCode == kExitOk && noMatchErr.empty() &&
             noMatchOut == "total=0\n";

        std::string jsonOut;
        std::string jsonErr;
        const int jsonCode = cli({"--dir", root, "--json"}, jsonOut, jsonErr);
        std::string jsonQuietOut;
        std::string jsonQuietErr;
        const int jsonQuietCode = cli(
            {"--dir", root, "--json", "--quiet"}, jsonQuietOut, jsonQuietErr);
        ok = ok && jsonCode == kExitOk && jsonQuietCode == kExitOk &&
             jsonErr.empty() && jsonQuietErr.empty() &&
             jsonOut == jsonQuietOut;

        std::string tsvOut;
        std::string tsvErr;
        const int tsvCode = cli({"--dir", root, "--tsv"}, tsvOut, tsvErr);
        std::string tsvQuietOut;
        std::string tsvQuietErr;
        const int tsvQuietCode = cli(
            {"--dir", root, "--tsv", "--quiet"}, tsvQuietOut, tsvQuietErr);
        ok = ok && tsvCode == kExitOk && tsvQuietCode == kExitOk &&
             tsvErr.empty() && tsvQuietErr.empty() &&
             tsvOut == tsvQuietOut;

        const std::string htmlPlain = home + "/quiet-plain.html";
        const std::string htmlQuiet = home + "/quiet-quiet.html";
        std::string htmlPlainOut;
        std::string htmlPlainErr;
        const int htmlPlainCode = cli(
            {"--dir", root, "--html", htmlPlain}, htmlPlainOut, htmlPlainErr);
        std::string htmlQuietOut;
        std::string htmlQuietErr;
        const int htmlQuietCode = cli(
            {"--dir", root, "--quiet", "--html", htmlQuiet}, htmlQuietOut,
            htmlQuietErr);
        const std::string htmlPlainBody = readAll(htmlPlain);
        const std::string htmlQuietBody = readAll(htmlQuiet);
        ok = ok && htmlPlainCode == kExitOk && htmlQuietCode == kExitOk &&
             htmlPlainErr.empty() && htmlQuietErr.empty() &&
             htmlPlainOut.empty() && htmlQuietOut.empty() &&
             !htmlPlainBody.empty() && htmlPlainBody == htmlQuietBody;
        harness.check("--quiet 边界与其它输出面", ok,
                      missingQuietOut + missingQuietErr + noMatchOut +
                          noMatchErr + jsonQuietOut + tsvQuietOut +
                          htmlQuietOut + htmlQuietErr);
    }

    // 19. --quiet 参数面
    {
        std::string singleOut;
        std::string singleErr;
        const int singleCode = cli({"--quiet", "--dir", root}, singleOut,
                                   singleErr);
        std::string twiceOut;
        std::string twiceErr;
        const int twiceCode = cli({"--quiet", "--quiet", "--dir", root},
                                  twiceOut, twiceErr);
        bool ok = singleCode == kExitOk && twiceCode == kExitOk &&
                  singleErr.empty() && twiceErr.empty() &&
                  singleOut == twiceOut && singleOut == "total=5\n";

        std::string patternFirstOut;
        std::string patternFirstErr;
        const int patternFirstCode = cli(
            {"--pattern", "nihao", "--quiet", "--dir", root}, patternFirstOut,
            patternFirstErr);
        std::string quietFirstOut;
        std::string quietFirstErr;
        const int quietFirstCode = cli(
            {"--quiet", "--pattern", "nihao", "--dir", root}, quietFirstOut,
            quietFirstErr);
        ok = ok && patternFirstCode == kExitOk && quietFirstCode == kExitOk &&
             patternFirstErr.empty() && quietFirstErr.empty() &&
             patternFirstOut == quietFirstOut &&
             patternFirstOut == "total=2\n";

        std::string badOut;
        std::string badErr;
        const int badCode = cli({"--quiet=1"}, badOut, badErr);
        ok = ok && badCode == kExitUsage && badOut.empty() && !badErr.empty();

        std::string helpOut;
        std::string helpErr;
        const int helpCode = cli({"--help"}, helpOut, helpErr);
        const auto helpLines = splitLines(helpOut);
        const std::size_t absent = helpLines.size();
        std::size_t suppressedLine = absent;
        std::size_t quietLine = absent;
        std::size_t tsvLine = absent;
        for (std::size_t i = 0; i < helpLines.size(); ++i) {
            if (suppressedLine == absent &&
                contains(helpLines[i], "--suppressed")) {
                suppressedLine = i;
            }
            if (quietLine == absent && contains(helpLines[i], "--quiet")) {
                quietLine = i;
            }
            if (tsvLine == absent && contains(helpLines[i], "--tsv")) {
                tsvLine = i;
            }
        }
        ok = ok && helpCode == kExitOk && helpErr.empty() &&
             contains(helpOut, "--quiet") &&
             contains(helpOut, "文本只输出汇总行 total=<n>") &&
             suppressedLine < quietLine && quietLine < tsvLine;
        harness.check("--quiet 参数面", ok, singleOut + singleErr + badErr);
    }

    // 21. --version --json 输出裸版本号单行 JSON 且不建目录
    {
        std::error_code txEc;
        const std::string probe = home + "/ver-probe";
        std::filesystem::create_directories(probe, txEc);
        const std::string conf = home + "/ver-conf";
        const std::string data = home + "/ver-data";
        const std::string self =
            std::filesystem::read_symlink("/proc/self/exe", txEc).string();
        const auto shellQuote = [](const std::string &text) {
            std::string quoted = "'";
            for (const char ch : text) {
                if (ch == '\'') {
                    quoted += "'\\''";
                } else {
                    quoted += ch;
                }
            }
            quoted += "'";
            return quoted;
        };
        int seq = 0;
        const auto runSub = [&](const std::string &args, std::string &outText,
                                std::string &errText, int &code) {
            const std::string tag = std::to_string(++seq);
            const std::string outFile = probe + "/out-" + tag;
            const std::string errFile = probe + "/err-" + tag;
            const std::string rcFile = probe + "/rc-" + tag;
            const std::string cmd =
                "env XDG_CONFIG_HOME=" + shellQuote(conf) +
                " XDG_DATA_HOME=" + shellQuote(data) + " " +
                shellQuote(self) + " " + args + " > " + shellQuote(outFile) +
                " 2> " + shellQuote(errFile) + "; echo $? > " +
                shellQuote(rcFile);
            if (self.empty() || std::system(cmd.c_str()) == -1) {
                return false;
            }
            const std::string rcText = readAll(rcFile);
            if (rcText.empty()) {
                return false;
            }
            code = std::atoi(rcText.c_str());
            outText = readAll(outFile);
            errText = readAll(errFile);
            return true;
        };
        const std::string ver = HUIXIN_VERSION;
        const std::string textLine = "huixin-learn-report " + ver + "\n";
        const std::string jsonLine = "{\"version\":\"" + ver + "\"}\n";
        bool ok = !self.empty();
        std::string detail;
        const auto expect = [&](const std::string &label,
                                const std::string &args, int wantCode,
                                const std::string &wantOut,
                                bool wantErrEmpty) {
            std::string outText;
            std::string errText;
            int code = -1;
            const bool ran = runSub(args, outText, errText, code);
            const bool pass = ran && code == wantCode &&
                              outText == wantOut &&
                              (wantErrEmpty ? errText.empty()
                                            : !errText.empty());
            if (!pass) {
                ok = false;
                detail += " " + label + ":rc=" + std::to_string(code) +
                          ",out=" + outText +
                          ",errlen=" + std::to_string(errText.size());
            }
        };
        expect("version", "--version", kExitOk, textLine, true);
        expect("version-json", "--version --json", kExitOk, jsonLine, true);
        expect("json-version", "--json --version", kExitOk, jsonLine, true);
        expect("version-json-quiet", "--version --json --quiet", kExitOk,
               jsonLine, true);
        expect("json-nihao-version", "--json nihao --version", kExitOk,
               jsonLine, true);
        expect("version-json-eq", "--version --json=1", kExitOk, textLine,
               true);
        expect("version-eq", "--version=1", kExitUsage, "", false);
        if (std::filesystem::exists(conf) || std::filesystem::exists(data)) {
            ok = false;
            detail += " conf-or-data-created";
        }
        harness.check("--version --json 输出裸版本号单行 JSON 且不建目录", ok,
                      detail);
        std::filesystem::remove_all(probe, txEc);
        if (std::filesystem::exists(conf) || std::filesystem::exists(data)) {
            std::filesystem::remove_all(conf, txEc);
            std::filesystem::remove_all(data, txEc);
        }
    }

    // 22. --typos 只读敲错表：夹具只有 typos.tsv，没有 weights.tsv
    const std::string typoRoot = home + "/typos-root";
    const std::string typoPath = typoRoot + "/learning/typos.tsv";
    writeAll(typoPath, "# c\n\nabc\tdef\nbadline\nxyz\tuvw\nabc\tghi\n");

    // 22a. --quiet 计数与坏行
    {
        std::string out;
        std::string err;
        const int code =
            cli({"--typos", "--dir", typoRoot, "--quiet"}, out, err);
        harness.check("--typos --quiet 计数与坏行",
                      code == kExitOk && err.empty() &&
                          out == "total=3 bad=1\n",
                      out + err);
    }

    // 22b. JSON 不依赖 weights.tsv，保留顺序与重复
    {
        std::string out;
        std::string err;
        const int code = cli({"--typos", "--dir", typoRoot, "--json"}, out,
                             err);
        const std::string want =
            "{\"path\":\"" + typoPath +
            "\",\"entries\":[{\"from\":\"abc\",\"to\":\"def\"},"
            "{\"from\":\"xyz\",\"to\":\"uvw\"},"
            "{\"from\":\"abc\",\"to\":\"ghi\"}],"
            "\"total\":3,\"bad\":1}\n";
        harness.check("--typos --json 不依赖 weights 且保序",
                      code == kExitOk && err.empty() && out == want,
                      out + err);
    }

    // 22c. TSV 与 --limit 截断
    {
        std::string out;
        std::string err;
        const int code = cli(
            {"--typos", "--dir", typoRoot, "--tsv", "--limit", "2"}, out, err);
        harness.check("--typos --tsv --limit 截断",
                      code == kExitOk && err.empty() &&
                          out == "abc\tdef\nxyz\tuvw\n",
                      out + err);
    }

    // 22d. 空根当 0 条，且不建 learning 目录
    {
        const std::string emptyRoot = home + "/typos-empty";
        std::error_code dirEc;
        std::filesystem::create_directories(emptyRoot, dirEc);
        std::string out;
        std::string err;
        const int code =
            cli({"--typos", "--dir", emptyRoot, "--quiet"}, out, err);
        const bool clean =
            !std::filesystem::exists(emptyRoot + "/learning");
        harness.check("--typos 空根不建目录",
                      code == kExitOk && err.empty() &&
                          out == "total=0 bad=0\n" && clean,
                      out + err + (clean ? "" : " learning-created"));
    }

    // 22e. --typos 与 --pattern 互斥退 2
    {
        std::string out;
        std::string err;
        const int code = cli(
            {"--typos", "--dir", typoRoot, "--pattern", "nihao"}, out, err);
        const auto lines = splitLines(err);
        harness.check("--typos 与 --pattern 互斥退 2",
                      code == kExitUsage && out.empty() && !lines.empty() &&
                          lines.front() ==
                              "huixin-learn-report: --typos 不能与 --pattern 同用",
                      out + err);
    }

    // 22f. --typos 与 --html 互斥且不写文件
    {
        const std::string htmlPath = home + "/typos-mutex.html";
        std::string out;
        std::string err;
        const int code = cli(
            {"--typos", "--dir", typoRoot, "--html", htmlPath}, out, err);
        const bool absent = !std::filesystem::exists(htmlPath);
        harness.check("--typos 与 --html 互斥不写文件",
                      code == kExitUsage && out.empty() && absent,
                      out + err + (absent ? "" : " html-created"));
    }

    std::filesystem::remove_all(home, ec);
    harness.check("临时根已清理", !std::filesystem::exists(home),
                  ec ? ec.message() : std::string("still exists"));

    std::cout << "total=" << harness.total << " pass=" << harness.pass
              << " fail=" << harness.fail << '\n';
    return harness.fail == 0 ? kExitOk : kExitFail;
}

} // namespace

int main(int argc, char **argv) {
    bool hasVersion = false;
    bool hasJson = false;
    for (int i = 1; i < argc; ++i) {
        const std::string arg(argv[i]);
        if (arg == "--version") {
            hasVersion = true;
        } else if (arg == "--json") {
            hasJson = true;
        }
    }
    if (hasVersion) {
        if (hasJson) {
            std::cout << "{\"version\":\"" << HUIXIN_VERSION << "\"}\n";
        } else {
            std::cout << "huixin-learn-report " << HUIXIN_VERSION << '\n';
        }
        return kExitOk;
    }
    if (argc >= 2 && std::string(argv[1]) == "--selftest") {
        return selftest();
    }
    return runCli(argc, argv, std::cout, std::cerr);
}
