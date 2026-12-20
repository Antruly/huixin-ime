// huixin-import：把关输入法的本机选择史导成会心的权重表。
//   --from <dir>     源 learning 目录（只读）
//   --to <root>      数据根目录，产物写 <root>/learning/weights.tsv
//   --data-dir <dir> 与 --to 同义，--to 优先
//   --replace        覆盖已有 weights.tsv；默认跳过
//   --json           汇总打成单行 JSON；不带则输出文本行
// 只打印计数，不打印学到的内容。不联网。

#include "import_core.h"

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

constexpr int kExitOk = 0;
constexpr int kExitFail = 1;
constexpr int kExitUsage = 2;

struct Options {
    std::string from;
    std::string to;
    std::string dataDir;
    bool replace = false;
    bool dryRun = false;
    bool json = false;
};

void printUsage(std::ostream &out) {
    out << "用法: huixin-import --from <dir> [--to <root>] [--data-dir <dir>] [--replace] [--dry-run] [--json]\n"
        << "  --version        打版本号（配合 --json 输出单行 JSON {\"version\":\"…\"}）\n"
        << "  --selftest      在临时目录里跑内置自检\n"
        << "  --data-dir <dir> 与 --to 同义，--to 优先\n"
        << "  --dry-run        只统计，不建目录、不写盘\n"
        << "  --json           汇总打成单行 JSON；不带则输出文本行；配合 --version 输出单行 JSON\n"
        << "  同时把源 user-typos.tsv 合并进 <to>/learning/typos.tsv；--replace 只作用于权重与 ngram。\n"
        << "退出码: 0 成功，2 用法错误或源目录不可读\n";
}

int runCli(int argc, char **argv, std::ostream &out, std::ostream &err) {
    Options options;
    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        auto value = [&](std::string &field) -> bool {
            if (i + 1 >= argc) {
                return false;
            }
            field = argv[++i];
            return true;
        };
        if (arg == "--from") {
            if (!value(options.from)) {
                printUsage(err);
                return kExitUsage;
            }
        } else if (arg.rfind("--from=", 0) == 0) {
            options.from = arg.substr(7);
        } else if (arg == "--to") {
            if (!value(options.to)) {
                printUsage(err);
                return kExitUsage;
            }
        } else if (arg.rfind("--to=", 0) == 0) {
            options.to = arg.substr(5);
        } else if (arg == "--data-dir") {
            if (!value(options.dataDir) || options.dataDir.empty()) {
                printUsage(err);
                return kExitUsage;
            }
        } else if (arg.rfind("--data-dir=", 0) == 0) {
            options.dataDir = arg.substr(11);
            if (options.dataDir.empty()) {
                printUsage(err);
                return kExitUsage;
            }
        } else if (arg == "--replace") {
            options.replace = true;
        } else if (arg == "--dry-run") {
            options.dryRun = true;
        } else if (arg == "--json") {
            options.json = true;
        } else if (arg == "--help" || arg == "-h") {
            printUsage(out);
            return kExitOk;
        } else {
            err << "未知参数: " << arg << '\n';
            printUsage(err);
            return kExitUsage;
        }
    }
    if (options.from.empty()) {
        printUsage(err);
        return kExitUsage;
    }
    if (options.to.empty() && !options.dataDir.empty()) {
        options.to = options.dataDir;
    }
    if (options.to.empty()) {
        options.to = huixin::importer::defaultDataHome();
    }
    if (options.to.empty()) {
        err << "找不到数据目录：给 --to\n";
        return kExitUsage;
    }

    huixin::importer::ImportOptions import;
    import.from = options.from;
    import.to = options.to;
    import.replace = options.replace;
    import.dryRun = options.dryRun;
    huixin::importer::ImportResult result;
    std::string error;
    if (!huixin::importer::runImport(import, result, error)) {
        err << error << '\n';
        return kExitUsage;
    }

    const std::size_t weights = result.wroteWeights ? result.words : 0;
    const std::size_t weightsSkipped = result.wroteWeights ? 0 : result.words;
    const std::size_t ngram = result.wroteNgram ? result.ngram : 0;
    if (options.json) {
        out << "{\"weights\":" << weights
            << ",\"weights_skipped\":" << weightsSkipped
            << ",\"bad_lines\":" << result.badLines
            << ",\"ngram\":" << ngram
            << ",\"ngram_bad_lines\":" << result.ngramBadLines
            << ",\"typos\":" << result.typos
            << ",\"typos_added\":" << result.typosAdded
            << ",\"typos_skipped\":" << result.typosSkipped
            << ",\"typos_bad_lines\":" << result.typosBadLines << "}\n";
    } else {
        out << "weights=" << weights
            << " weights_skipped=" << weightsSkipped
            << " bad_lines=" << result.badLines
            << " ngram=" << ngram
            << " ngram_bad_lines=" << result.ngramBadLines
            << " typos=" << result.typos
            << " typos_added=" << result.typosAdded
            << " typos_skipped=" << result.typosSkipped
            << " typos_bad_lines=" << result.typosBadLines << '\n';
    }
    if (!result.wroteWeights && result.words > 0) {
        err << "已有产物未覆盖；加 --replace 重写\n";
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

int selftest() {
    std::error_code ec;
    const auto tempBase = std::filesystem::temp_directory_path(ec).string();
    if (ec) {
        std::cerr << "拿不到临时目录\n";
        return kExitFail;
    }
    std::string tmpl = tempBase + "/huixin-import-selftest-XXXXXX";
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
    const std::string work = home + "/work";
    const std::string src = work + "/src";
    writeAll(src + "/user-choices.tsv",
             "nihao\t你好\t9\n"
             "nihao\t尼好\t3\n"
             "^zg\t这个\t5\n"
             "bad\trow\n");
    writeAll(src + "/user-ngram.tsv",
             "我\t你\t8\n"
             "前\t后\tx\n");

    // --help 走 stdout 退 0
    {
        std::ostringstream out;
        std::ostringstream err;
        const int code = runArgs({"huixin-import", "--help"}, out, err);
        harness.check("--help 走 stdout 退 0",
                      code == kExitOk &&
                          out.str().find("用法: huixin-import") !=
                              std::string::npos &&
                          err.str().empty(),
                      out.str() + err.str());
    }

    // 1. 缺 --from 退 2
    {
        std::ostringstream out;
        std::ostringstream err;
        const int code = runArgs({"huixin-import"}, out, err);
        harness.check("缺 --from 退 2",
                      code == kExitUsage && out.str().empty() &&
                          contains(err.str(), "用法: huixin-import"),
                      out.str() + err.str());
    }

    // 2. --from 不存在目录退 2
    {
        std::ostringstream out;
        std::ostringstream err;
        const int code =
            runArgs({"huixin-import", "--from", work + "/missing"}, out, err);
        harness.check("--from 不存在目录退 2",
                      code == kExitUsage && out.str().empty() &&
                          contains(err.str(), "源目录不存在"),
                      out.str() + err.str());
    }

    // 3. 首次导入计数与产物
    const std::string dst = work + "/dst";
    {
        std::ostringstream out;
        std::ostringstream err;
        const int code = runArgs(
            {"huixin-import", "--from", src, "--to", dst}, out, err);
        const std::string weightsText =
            readAll(dst + "/learning/weights.tsv");
        const std::string ngramText = readAll(dst + "/learning/ngram.tsv");
        const auto lines = splitLines(weightsText);
        bool rowsOk = lines.size() == 3;
        bool sawNihao = false;
        bool sawNihao2 = false;
        bool sawZg = false;
        for (const auto &line : lines) {
            const auto fields = splitTabs(line);
            if (fields.size() != 8 || fields[7] != "import" ||
                fields[5].empty() || fields[6].empty()) {
                rowsOk = false;
                continue;
            }
            if (!fields[0].empty() && fields[0].front() == '^') {
                rowsOk = false;
            }
            if (fields[0] == "nihao" && fields[1] == "你好" &&
                fields[2] == "1.0000" && fields[3] == "9" &&
                fields[4] == "9") {
                sawNihao = true;
            }
            if (fields[0] == "nihao" && fields[1] == "尼好" &&
                fields[2] == "0.3333" && fields[3] == "3" &&
                fields[4] == "3") {
                sawNihao2 = true;
            }
            if (fields[0] == "zg" && fields[1] == "这个" &&
                fields[2] == "1.0000" && fields[3] == "5" &&
                fields[4] == "5") {
                sawZg = true;
            }
        }
        const std::string wantOut =
            "weights=3 weights_skipped=0 bad_lines=1 ngram=1 "
            "ngram_bad_lines=1 typos=0 typos_added=0 typos_skipped=0 typos_bad_lines=0\n";
        harness.check("首次导入计数与产物",
                      code == kExitOk && out.str() == wantOut &&
                          err.str().empty() && rowsOk && sawNihao &&
                          sawNihao2 && sawZg && !contains(weightsText, "\t^") &&
                          ngramText == "我\t你\t8\n",
                      out.str() + err.str() + weightsText + ngramText);
    }

    // 4. --json 单行五字段
    {
        std::ostringstream textOut;
        std::ostringstream textErr;
        const int textCode =
            runArgs({"huixin-import", "--from", src, "--to", dst}, textOut,
                    textErr);
        std::ostringstream jsonOut;
        std::ostringstream jsonErr;
        const int jsonCode =
            runArgs({"huixin-import", "--from", src, "--to", dst, "--json"},
                    jsonOut, jsonErr);
        const std::string wantText =
            "weights=0 weights_skipped=3 bad_lines=1 ngram=0 "
            "ngram_bad_lines=1 typos=0 typos_added=0 typos_skipped=0 typos_bad_lines=0\n";
        const std::string wantJson =
            "{\"weights\":0,\"weights_skipped\":3,\"bad_lines\":1,"
            "\"ngram\":0,\"ngram_bad_lines\":1,\"typos\":0,\"typos_added\":0,\"typos_skipped\":0,\"typos_bad_lines\":0}\n";
        const std::string json = jsonOut.str();
        const std::size_t newlines =
            static_cast<std::size_t>(std::count(json.begin(), json.end(), '\n'));
        harness.check("--json 单行五字段",
                      textCode == kExitOk && jsonCode == kExitOk &&
                          textOut.str() == wantText && json == wantJson &&
                          newlines == 1 &&
                          contains(textErr.str(), "已有产物未覆盖；加 --replace 重写") &&
                          contains(jsonErr.str(), "已有产物未覆盖；加 --replace 重写"),
                      textOut.str() + textErr.str() + json + jsonErr.str());
    }

    // 5. 已有产物跳过与 --replace
    {
        const std::string skipDst = work + "/skip-dst";
        std::ostringstream firstOut;
        std::ostringstream firstErr;
        const int firstCode =
            runArgs({"huixin-import", "--from", src, "--to", skipDst},
                    firstOut, firstErr);
        const std::string original =
            readAll(skipDst + "/learning/weights.tsv");
        std::ostringstream skipOut;
        std::ostringstream skipErr;
        const int skipCode =
            runArgs({"huixin-import", "--from", src, "--to", skipDst},
                    skipOut, skipErr);
        const bool skippedOk =
            skipCode == kExitOk &&
            skipOut.str() ==
                "weights=0 weights_skipped=3 bad_lines=1 ngram=0 "
                "ngram_bad_lines=1 typos=0 typos_added=0 typos_skipped=0 typos_bad_lines=0\n" &&
            contains(skipErr.str(), "已有产物未覆盖；加 --replace 重写") &&
            readAll(skipDst + "/learning/weights.tsv") == original;

        // 先改坏产物，确认不带 --replace 不动它，带 --replace 才重写。
        writeAll(skipDst + "/learning/weights.tsv", "MARKER\n");
        std::ostringstream markerOut;
        std::ostringstream markerErr;
        const int markerCode =
            runArgs({"huixin-import", "--from", src, "--to", skipDst},
                    markerOut, markerErr);
        const bool markerKept =
            markerCode == kExitOk && markerOut.str() == skipOut.str() &&
            readAll(skipDst + "/learning/weights.tsv") == "MARKER\n";
        std::ostringstream replaceOut;
        std::ostringstream replaceErr;
        const int replaceCode =
            runArgs({"huixin-import", "--from", src, "--to", skipDst,
                     "--replace"},
                    replaceOut, replaceErr);
        const std::string replaced =
            readAll(skipDst + "/learning/weights.tsv");
        harness.check("已有产物跳过与 --replace",
                      firstCode == kExitOk && skippedOk && markerKept &&
                          replaceCode == kExitOk &&
                          replaceOut.str() ==
                              "weights=3 weights_skipped=0 bad_lines=1 "
                              "ngram=1 ngram_bad_lines=1 typos=0 typos_added=0 typos_skipped=0 typos_bad_lines=0\n" &&
                          replaceErr.str().empty() &&
                          replaced != "MARKER\n" &&
                          splitLines(replaced).size() == 3 &&
                          readAll(skipDst + "/learning/ngram.tsv") ==
                              "我\t你\t8\n",
                      firstOut.str() + skipOut.str() + skipErr.str() +
                          markerOut.str() + replaceOut.str() +
                          replaceErr.str());
    }

    // 6. --to 优先于 --data-dir 与 --data-dir 单独
    {
        const std::string toDst = work + "/to-dst";
        const std::string dataDst = work + "/data-dst";
        std::ostringstream out;
        std::ostringstream err;
        const int code = runArgs(
            {"huixin-import", "--from", src, "--to", toDst, "--data-dir",
             dataDst},
            out, err);
        const bool priorityOk =
            code == kExitOk &&
            std::filesystem::exists(toDst + "/learning/weights.tsv") &&
            !std::filesystem::exists(dataDst);

        const std::string onlyData = work + "/only-data";
        std::ostringstream dataOut;
        std::ostringstream dataErr;
        const int dataCode =
            runArgs({"huixin-import", "--from", src, "--data-dir", onlyData},
                    dataOut, dataErr);
        harness.check("--to 优先于 --data-dir 与 --data-dir 单独",
                      priorityOk && dataCode == kExitOk &&
                          std::filesystem::exists(onlyData +
                                                  "/learning/weights.tsv") &&
                          dataErr.str().empty(),
                      out.str() + err.str() + dataOut.str() + dataErr.str());
    }

    // 7. 坏行计入且不落盘
    {
        const std::string badSrc = work + "/bad-src";
        writeAll(badSrc + "/user-choices.tsv",
                 "nihao\t你好\t9\n"
                 "zero\t零\t0\n"
                 "neg\t负\t-3\n"
                 "onlytwo\t列\n"
                 "^\t空\t2\n");
        writeAll(badSrc + "/user-ngram.tsv",
                 "x\ty\t3\n"
                 "前\t\t后\t2\n");
        const std::string badDst = work + "/bad-dst";
        std::ostringstream out;
        std::ostringstream err;
        const int code = runArgs(
            {"huixin-import", "--from", badSrc, "--to", badDst}, out, err);
        const std::string weightsText =
            readAll(badDst + "/learning/weights.tsv");
        const std::string ngramText = readAll(badDst + "/learning/ngram.tsv");
        harness.check("坏行计入且不落盘",
                      code == kExitOk &&
                          out.str() ==
                              "weights=1 weights_skipped=0 bad_lines=4 "
                              "ngram=1 ngram_bad_lines=1 typos=0 typos_added=0 typos_skipped=0 typos_bad_lines=0\n" &&
                          err.str().empty() &&
                          splitLines(weightsText).size() == 1 &&
                          contains(weightsText, "nihao\t你好\t1.0000") &&
                          !contains(weightsText, "zero") &&
                          !contains(weightsText, "neg") &&
                          !contains(weightsText, "onlytwo") &&
                          ngramText == "x\ty\t3\n",
                      out.str() + err.str() + weightsText + ngramText);
    }

    // 8. --version --json 输出裸版本号单行 JSON 且不建目录
    {
        std::error_code txEc;
        const std::string root = work + "/version-json-empty";
        std::filesystem::create_directories(root, txEc);
        const std::string conf = root + "/ver-conf";
        const std::string data = root + "/ver-data";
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
        const auto runCli = [&](const std::string &args, std::string &outText,
                                std::string &errText, int &code) {
            const std::string tag = std::to_string(++seq);
            const std::string outFile = work + "/verjson-" + tag + ".out";
            const std::string errFile = work + "/verjson-" + tag + ".err";
            const std::string rcFile = work + "/verjson-" + tag + ".rc";
            std::error_code rmEc;
            std::filesystem::remove(outFile, rmEc);
            std::filesystem::remove(errFile, rmEc);
            std::filesystem::remove(rcFile, rmEc);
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
        const std::string textLine = "huixin-import " + ver + "\n";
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
            const bool ran = runCli(args, outText, errText, code);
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
        expect("json-from-version",
               "--json --from " + shellQuote(src) + " --version", kExitOk,
               jsonLine, true);
        expect("version-json-eq", "--version --json=1", kExitOk, textLine,
               true);
        expect("version-eq", "--version=1", kExitUsage, "", false);
        const std::string findOut = work + "/verjson-find.out";
        std::error_code rmFindEc;
        std::filesystem::remove(findOut, rmFindEc);
        const std::string findCmd = "find " + shellQuote(root) +
                                    " -mindepth 1 -print > " +
                                    shellQuote(findOut) + " 2>&1";
        if (std::system(findCmd.c_str()) == -1) {
            ok = false;
            detail += " find=fail";
        }
        const std::string leftovers = readAll(findOut);
        if (!leftovers.empty()) {
            ok = false;
            detail += " leftover=" + leftovers;
        }
        if (std::filesystem::exists(conf) || std::filesystem::exists(data)) {
            ok = false;
            detail += " conf-or-data-created";
        }
        harness.check("--version --json 输出裸版本号单行 JSON 且不建目录", ok,
                      detail);
        std::filesystem::remove_all(root, txEc);
    }

    // 9. 缺 user-typos.tsv 不算错，四项计数为 0
    {
        const std::string srcNoTypo = work + "/no-typo-src";
        writeAll(srcNoTypo + "/user-choices.tsv", "nihao\t你好\t1\n");
        const std::string dstNoTypo = work + "/no-typo-dst";
        std::ostringstream out;
        std::ostringstream err;
        const int code = runArgs(
            {"huixin-import", "--from", srcNoTypo, "--to", dstNoTypo}, out,
            err);
        harness.check("缺 user-typos.tsv 不算错",
                      code == kExitOk &&
                          out.str() ==
                              "weights=1 weights_skipped=0 bad_lines=0 "
                              "ngram=0 ngram_bad_lines=0 typos=0 "
                              "typos_added=0 typos_skipped=0 "
                              "typos_bad_lines=0\n" &&
                          err.str().empty() &&
                          !std::filesystem::exists(dstNoTypo +
                                                   "/learning/typos.tsv"),
                      out.str() + err.str());
    }

    // 10. 敲错表去重、取最大次数、同次数留先出现
    {
        const std::string typoSrc = work + "/typo-src";
        writeAll(typoSrc + "/user-choices.tsv", "nihao\t你好\t9\n");
        writeAll(typoSrc + "/user-typos.tsv",
                 "# 注释\n"
                 "dogn\tdong\t2\n"
                 "dogn\tdong\t4\n"
                 "tie\tone\t3\n"
                 "tie\ttwo\t3\n");
        const std::string typoDst = work + "/typo-dst";
        std::ostringstream out;
        std::ostringstream err;
        const int code = runArgs(
            {"huixin-import", "--from", typoSrc, "--to", typoDst}, out, err);
        const std::string typosText =
            readAll(typoDst + "/learning/typos.tsv");
        harness.check("敲错表去重与排序",
                      code == kExitOk &&
                          out.str() ==
                              "weights=1 weights_skipped=0 bad_lines=0 "
                              "ngram=0 ngram_bad_lines=0 typos=4 "
                              "typos_added=2 typos_skipped=0 "
                              "typos_bad_lines=0\n" &&
                          err.str().empty() &&
                          typosText == "dogn\tdong\ntie\tone\n",
                      out.str() + err.str() + typosText);
    }

    // 11. 敲错表坏行只进 typos_bad_lines
    {
        const std::string badTypoSrc = work + "/typo-bad-src";
        writeAll(badTypoSrc + "/user-choices.tsv", "nihao\t你好\t1\n");
        writeAll(badTypoSrc + "/user-typos.tsv",
                 "badcols\n"
                 "no1\tdong\t2\n"
                 "dogn\td0ng\t2\n"
                 "dogn\tdong\t0\n"
                 "dogn\tdong\tabc\n"
                 "\tempty\t1\n"
                 "AB\tba\t1\n"
                 "ok\ttrue\t1\n");
        const std::string badTypoDst = work + "/typo-bad-dst";
        std::ostringstream out;
        std::ostringstream err;
        const int code =
            runArgs({"huixin-import", "--from", badTypoSrc, "--to",
                     badTypoDst},
                    out, err);
        const std::string typosText =
            readAll(badTypoDst + "/learning/typos.tsv");
        harness.check("敲错表坏行计数",
                      code == kExitOk &&
                          out.str() ==
                              "weights=1 weights_skipped=0 bad_lines=0 "
                              "ngram=0 ngram_bad_lines=0 typos=1 "
                              "typos_added=1 typos_skipped=0 "
                              "typos_bad_lines=7\n" &&
                          err.str().empty() && typosText == "ok\ttrue\n",
                      out.str() + err.str() + typosText);
    }

    // 12. 仅敲错表：空 choices 也照写 typos.tsv，wroteTypos 为真
    {
        const std::string onlyTypoSrc = work + "/only-typo-src";
        writeAll(onlyTypoSrc + "/user-choices.tsv", "");
        writeAll(onlyTypoSrc + "/user-typos.tsv", "xi\txu\t2\n");
        const std::string onlyTypoDst = work + "/only-typo-dst";
        std::ostringstream out;
        std::ostringstream err;
        const int code =
            runArgs({"huixin-import", "--from", onlyTypoSrc, "--to",
                     onlyTypoDst},
                    out, err);
        const bool cliOk =
            code == kExitOk &&
            out.str() ==
                "weights=0 weights_skipped=0 bad_lines=0 ngram=0 "
                "ngram_bad_lines=0 typos=1 typos_added=1 typos_skipped=0 "
                "typos_bad_lines=0\n" &&
            err.str().empty() &&
            !std::filesystem::exists(onlyTypoDst + "/learning/weights.tsv") &&
            readAll(onlyTypoDst + "/learning/typos.tsv") == "xi\txu\n";
        huixin::importer::ImportOptions opts;
        opts.from = onlyTypoSrc;
        opts.to = work + "/only-typo-dst2";
        huixin::importer::ImportResult result;
        std::string error;
        const bool ran = huixin::importer::runImport(opts, result, error);
        harness.check("仅敲错表也写出且 wroteTypos=true",
                      cliOk && ran && error.empty() && result.wroteTypos &&
                          result.typosAdded == 1 && result.words == 0 &&
                          result.wroteWeights == false &&
                          readAll(work + "/only-typo-dst2/learning/typos.tsv") ==
                              "xi\txu\n",
                      out.str() + err.str() + error);
    }

    // 13. 合并已有目标表：原字节保留，新 from 追加在末尾
    {
        const std::string mergeSrc = work + "/merge-src";
        writeAll(mergeSrc + "/user-choices.tsv", "nihao\t你好\t1\n");
        writeAll(mergeSrc + "/user-typos.tsv",
                 "xi\txu\t3\n"
                 "ab\tba\t2\n");
        const std::string mergeDst = work + "/merge-dst";
        writeAll(mergeDst + "/learning/typos.tsv", "# 注释\nxi\txu\n");
        std::ostringstream out1;
        std::ostringstream err1;
        const int code1 =
            runArgs({"huixin-import", "--from", mergeSrc, "--to", mergeDst},
                    out1, err1);
        const std::string merged =
            readAll(mergeDst + "/learning/typos.tsv");
        const bool withNewline =
            code1 == kExitOk &&
            out1.str() ==
                "weights=1 weights_skipped=0 bad_lines=0 ngram=0 "
                "ngram_bad_lines=0 typos=2 typos_added=1 typos_skipped=1 "
                "typos_bad_lines=0\n" &&
            merged == "# 注释\nxi\txu\nab\tba\n";

        const std::string mergeDst2 = work + "/merge-dst2";
        writeAll(mergeDst2 + "/learning/typos.tsv", "# 注释\nxi\txu");
        std::ostringstream out2;
        std::ostringstream err2;
        const int code2 =
            runArgs({"huixin-import", "--from", mergeSrc, "--to", mergeDst2},
                    out2, err2);
        const std::string merged2 =
            readAll(mergeDst2 + "/learning/typos.tsv");
        const bool noNewline =
            code2 == kExitOk && merged2 == "# 注释\nxi\txu\nab\tba\n";
        harness.check("合并目标表保留原行并无换行可追加",
                      withNewline && noNewline,
                      out1.str() + err1.str() + out2.str() + err2.str() +
                          merged + "|" + merged2);
    }

    // 14. --dry-run 只统计，不建目录不写盘
    {
        const std::string drySrc = work + "/dry-src";
        writeAll(drySrc + "/user-choices.tsv", "nihao\t你好\t1\n");
        writeAll(drySrc + "/user-typos.tsv", "xi\txu\t3\nab\tba\t2\n");
        const std::string dryDst = work + "/dry-dst";
        std::ostringstream out;
        std::ostringstream err;
        const int code =
            runArgs({"huixin-import", "--from", drySrc, "--to", dryDst,
                     "--dry-run", "--json"},
                    out, err);
        harness.check("--dry-run 不建目录不写盘",
                      code == kExitOk &&
                          out.str() ==
                              "{\"weights\":0,\"weights_skipped\":1,"
                              "\"bad_lines\":0,\"ngram\":0,"
                              "\"ngram_bad_lines\":0,\"typos\":2,"
                              "\"typos_added\":0,\"typos_skipped\":2,"
                              "\"typos_bad_lines\":0}\n" &&
                          err.str() == "已有产物未覆盖；加 --replace 重写\n" &&
                          !std::filesystem::exists(dryDst),
                      out.str() + err.str());
    }

    // 15. --replace 不清掉原有敲错表条目
    {
        const std::string replaceSrc = work + "/replace-typo-src";
        writeAll(replaceSrc + "/user-choices.tsv", "nihao\t你好\t1\n");
        writeAll(replaceSrc + "/user-typos.tsv",
                 "old\tnew\t1\n"
                 "new\tentry\t1\n");
        const std::string replaceDst = work + "/replace-typo-dst";
        writeAll(replaceDst + "/learning/typos.tsv", "old\tkeep\n");
        writeAll(replaceDst + "/learning/weights.tsv", "MARKER\n");
        std::ostringstream out;
        std::ostringstream err;
        const int code =
            runArgs({"huixin-import", "--from", replaceSrc, "--to",
                     replaceDst, "--replace"},
                    out, err);
        const std::string typosText =
            readAll(replaceDst + "/learning/typos.tsv");
        harness.check("--replace 保留原有敲错表只追加新 from",
                      code == kExitOk &&
                          out.str() ==
                              "weights=1 weights_skipped=0 bad_lines=0 "
                              "ngram=0 ngram_bad_lines=0 typos=2 "
                              "typos_added=1 typos_skipped=1 "
                              "typos_bad_lines=0\n" &&
                          err.str().empty() &&
                          typosText == "old\tkeep\nnew\tentry\n" &&
                          readAll(replaceDst + "/learning/weights.tsv") !=
                              "MARKER\n",
                      out.str() + err.str() + typosText);
    }

    // 16. 全流程结束后不留 .tmp
    {
        bool noTmp = true;
        std::string leftovers;
        std::error_code walkEc;
        for (std::filesystem::recursive_directory_iterator it(
                 work, std::filesystem::directory_options::skip_permission_denied,
                 walkEc),
             end;
             !walkEc && it != end; it.increment(walkEc)) {
            const std::string name = it->path().filename().string();
            if (name.find(".tmp") != std::string::npos) {
                noTmp = false;
                leftovers += it->path().string() + " ";
            }
        }
        harness.check("learning/ 下无 .tmp 残留", noTmp, leftovers);
    }

    std::filesystem::remove_all(home, ec);
    std::cout << "total=" << harness.total << " pass=" << harness.pass
              << " fail=" << harness.fail << '\n';
    return harness.fail == 0 ? kExitOk : kExitFail;
}

} // namespace

int main(int argc, char **argv) {
    bool hasVersion = false;
    bool hasJson = false;
    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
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
            std::cout << "huixin-import " << HUIXIN_VERSION << '\n';
        }
        return kExitOk;
    }
    if (argc >= 2 && std::string(argv[1]) == "--selftest") {
        return selftest();
    }
    return runCli(argc, argv, std::cout, std::cerr);
}
