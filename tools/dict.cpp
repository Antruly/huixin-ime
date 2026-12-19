// huixin-dict：用户词库的命令行入口。
// add / list / remove / import / export，默认位置 <数据根>/userdict.txt。
// 退出码：0 成功，1 IO 失败，2 用法错误，4 找不到条目。

#include "core/user_dict.h"

#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <sstream>
#include <string>
#include <string_view>
#include <unordered_set>
#include <vector>

namespace {

constexpr int kExitOk = 0;
constexpr int kExitFail = 1;
constexpr int kExitUsage = 2;
constexpr int kExitNotFound = 4;

/// 导出文件的头行，import 必须原样见到它。
constexpr const char *kDictHeader = "# huixin-userdict v1";

void usage(std::ostream &out) {
    out << "用法: huixin-dict <子命令> [参数]\n"
           "  --version                  打版本号（配合 --json 输出单行 JSON {\"version\":\"…\"}）\n"
           "  --selftest      在临时目录里跑内置自检\n"
           "  add <词> <拼音> [--json]   追加一条；同词同拼音已存在则不动\n"
           "  list [--json] [--quiet]            列全部条目，末尾 total=<n> bad=<m>；--quiet 文本只输出总计行\n"
           "  remove <词> [拼音] [--json]  删条目；不给拼音删该词全部读音\n"
           "  export <文件> [--json]     导出为带版本头行的文本\n"
           "  import <文件> [--json]     从导出文件合并，打印 added=/skipped=\n"
           "  --path <文件>              覆盖默认位置 <数据根>/userdict.txt\n"
           "  --data-dir <目录>          等价于 --path <目录>/userdict.txt（--path 优先）\n"
           "  --json                     单行 JSON 输出（各子命令）；配合 --version 输出单行 JSON\n"
           "退出码: 0 成功，1 IO 失败，2 用法错误，4 找不到条目\n";
}

std::string_view trim(std::string_view text) {
    const auto blank = [](char c) {
        return c == ' ' || c == '\t' || c == '\r' || c == '\n';
    };
    std::size_t begin = 0;
    std::size_t end = text.size();
    while (begin < end && blank(text[begin])) {
        ++begin;
    }
    while (end > begin && blank(text[end - 1])) {
        --end;
    }
    return text.substr(begin, end - begin);
}

struct Document {
    std::vector<std::string> lines;
    bool finalNewline = true;
    bool exists = false;
};

/// 整份读入；文件不存在不算错，exists 保持 false。
bool readDocument(const std::string &path, Document &doc, std::string &reason) {
    doc = Document();
    std::error_code ec;
    doc.exists = std::filesystem::exists(path, ec);
    if (!doc.exists) {
        return true;
    }
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        reason = "打不开用户词库: " + path;
        return false;
    }
    std::string content((std::istreambuf_iterator<char>(in)),
                        std::istreambuf_iterator<char>());
    doc.finalNewline = !content.empty() && content.back() == '\n';
    std::size_t start = 0;
    while (start <= content.size()) {
        const std::size_t newline = content.find('\n', start);
        if (newline == std::string::npos) {
            if (start < content.size()) {
                doc.lines.push_back(content.substr(start));
            }
            break;
        }
        doc.lines.push_back(content.substr(start, newline - start));
        start = newline + 1;
        if (start == content.size()) {
            break;
        }
    }
    return true;
}

bool writeDocument(const std::string &path, const Document &doc,
                   std::string &reason) {
    const std::filesystem::path target(path);
    std::error_code ec;
    if (!target.parent_path().empty()) {
        std::filesystem::create_directories(target.parent_path(), ec);
        if (ec) {
            reason = "建不了词库目录: " + target.parent_path().string();
            return false;
        }
    }
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    if (!out) {
        reason = "写不了用户词库: " + path;
        return false;
    }
    for (std::size_t i = 0; i < doc.lines.size(); ++i) {
        out << doc.lines[i];
        if (i + 1 < doc.lines.size() || doc.finalNewline) {
            out << '\n';
        }
    }
    if (!out.good()) {
        reason = "写用户词库失败: " + path;
        return false;
    }
    return true;
}

int dictAdd(const std::string &path, const std::string &word,
            const std::string &pinyin, std::ostream &out,
            std::ostream &err, bool json) {
    std::string normalizedWord;
    std::string normalizedPinyin;
    const std::string line = word + '\t' + pinyin;
    if (huixin::parseUserDictLine(line, normalizedWord, normalizedPinyin) !=
        huixin::UserDictLine::Entry) {
        err << "词或拼音不合法: " << word << '\t' << pinyin << '\n';
        return kExitFail;
    }
    Document doc;
    std::string reason;
    if (!readDocument(path, doc, reason)) {
        err << reason << '\n';
        return kExitFail;
    }
    const std::string row = normalizedWord + '\t' + normalizedPinyin;
    for (const auto &existing : doc.lines) {
        std::string existingWord;
        std::string existingPinyin;
        if (huixin::parseUserDictLine(existing, existingWord,
                                      existingPinyin) ==
                huixin::UserDictLine::Entry &&
            existingWord == normalizedWord &&
            existingPinyin == normalizedPinyin) {
            out << (json ? "{\"added\":0}\n" : "added=0\n");
            return kExitOk;
        }
    }
    doc.lines.push_back(row);
    doc.finalNewline = true;
    if (!writeDocument(path, doc, reason)) {
        err << reason << '\n';
        return kExitFail;
    }
    out << (json ? "{\"added\":1}\n" : "added=1\n");
    return kExitOk;
}

int dictList(const std::string &path, std::ostream &out, std::ostream &err,
             bool quiet = false) {
    Document doc;
    std::string reason;
    if (!readDocument(path, doc, reason)) {
        err << reason << '\n';
        return kExitFail;
    }
    std::size_t total = 0;
    std::size_t bad = 0;
    for (const auto &line : doc.lines) {
        std::string word;
        std::string pinyin;
        switch (huixin::parseUserDictLine(line, word, pinyin)) {
            case huixin::UserDictLine::Entry:
                if (!quiet) {
                    out << word << '\t' << pinyin << '\n';
                }
                ++total;
                break;
            case huixin::UserDictLine::Bad:
                ++bad;
                break;
            case huixin::UserDictLine::Skip:
                break;
        }
    }
    out << "total=" << total << " bad=" << bad << '\n';
    return kExitOk;
}

void writeJsonString(std::string_view text, std::ostream &out) {
    static const char kHex[] = "0123456789abcdef";
    out << '"';
    for (const char ch : text) {
        const unsigned char byte = static_cast<unsigned char>(ch);
        if (byte == '"') {
            out << "\\\"";
        } else if (byte == '\\') {
            out << "\\\\";
        } else if (byte < 0x20) {
            out << "\\u00" << kHex[byte >> 4] << kHex[byte & 0x0F];
        } else {
            out << static_cast<char>(byte);
        }
    }
    out << '"';
}

int dictListJson(const std::string &path, std::ostream &out,
                 std::ostream &err) {
    Document doc;
    std::string reason;
    if (!readDocument(path, doc, reason)) {
        err << reason << '\n';
        return kExitFail;
    }
    std::size_t total = 0;
    std::size_t bad = 0;
    out << "{\"entries\":[";
    for (const auto &line : doc.lines) {
        std::string word;
        std::string pinyin;
        switch (huixin::parseUserDictLine(line, word, pinyin)) {
            case huixin::UserDictLine::Entry:
                if (total > 0) {
                    out << ',';
                }
                out << "{\"word\":";
                writeJsonString(word, out);
                out << ",\"pinyin\":";
                writeJsonString(pinyin, out);
                out << '}';
                ++total;
                break;
            case huixin::UserDictLine::Bad:
                ++bad;
                break;
            case huixin::UserDictLine::Skip:
                break;
        }
    }
    out << "],\"total\":" << total << ",\"bad\":" << bad << "}\n";
    return kExitOk;
}

int dictRemove(const std::string &path, const std::string &word,
               const std::string &pinyin, std::ostream &out,
               std::ostream &err, bool json) {
    Document doc;
    std::string reason;
    if (!readDocument(path, doc, reason)) {
        err << reason << '\n';
        return kExitFail;
    }
    if (!doc.exists) {
        err << "用户词库不存在: " << path << '\n';
        return kExitNotFound;
    }
    std::size_t removed = 0;
    auto iter = doc.lines.begin();
    while (iter != doc.lines.end()) {
        std::string lineWord;
        std::string linePinyin;
        const bool matches =
            huixin::parseUserDictLine(*iter, lineWord, linePinyin) ==
                huixin::UserDictLine::Entry &&
            lineWord == word &&
            (pinyin.empty() || linePinyin == pinyin);
        if (matches) {
            iter = doc.lines.erase(iter);
            ++removed;
        } else {
            ++iter;
        }
    }
    if (removed == 0) {
        err << "没有匹配的词: " << word
            << (pinyin.empty() ? "" : "\t" + pinyin) << '\n';
        return kExitNotFound;
    }
    if (!writeDocument(path, doc, reason)) {
        err << reason << '\n';
        return kExitFail;
    }
    if (json) {
        out << "{\"removed\":" << removed << "}\n";
    } else {
        out << "removed=" << removed << '\n';
    }
    return kExitOk;
}

int dictExport(const std::string &path, const std::string &file,
               std::ostream &out, std::ostream &err, bool json) {
    Document doc;
    std::string reason;
    if (!readDocument(path, doc, reason)) {
        err << reason << '\n';
        return kExitFail;
    }
    std::vector<std::string> rows;
    std::unordered_set<std::string> seen;
    if (doc.exists) {
        for (const auto &line : doc.lines) {
            std::string word;
            std::string pinyin;
            if (huixin::parseUserDictLine(line, word, pinyin) ==
                huixin::UserDictLine::Entry) {
                const std::string row = word + '\t' + pinyin;
                if (seen.insert(row).second) {
                    rows.push_back(row);
                }
            }
        }
    }
    const std::string tmp = file + ".tmp";
    {
        std::ofstream stream(tmp,
                             std::ios::out | std::ios::trunc | std::ios::binary);
        if (!stream) {
            err << "写不进: " << tmp << '\n';
            return kExitFail;
        }
        stream << kDictHeader << '\n';
        for (const auto &row : rows) {
            stream << row << '\n';
        }
        stream.flush();
        if (!stream) {
            stream.close();
            std::error_code removeEc;
            std::filesystem::remove(tmp, removeEc);
            err << "写不进: " << tmp << '\n';
            return kExitFail;
        }
    }
    std::error_code ec;
    std::filesystem::rename(tmp, file, ec);
    if (ec) {
        std::error_code ignored;
        std::filesystem::remove(tmp, ignored);
        err << "改名失败: " << file << ": " << ec.message() << '\n';
        return kExitFail;
    }
    std::error_code absEc;
    const auto absolute = std::filesystem::absolute(file, absEc);
    const std::string shown = absEc ? file : absolute.string();
    if (json) {
        out << "{\"entries\":" << rows.size() << ",\"file\":";
        writeJsonString(shown, out);
        out << "}\n";
    } else {
        out << "entries=" << rows.size() << " file=" << shown << '\n';
    }
    return kExitOk;
}

int dictImport(const std::string &path, const std::string &file,
               std::ostream &out, std::ostream &err, bool json) {
    std::error_code existsEc;
    if (!std::filesystem::exists(file, existsEc)) {
        err << "文件不存在: " << file << '\n';
        return kExitFail;
    }
    std::ifstream input(file, std::ios::in | std::ios::binary);
    if (!input) {
        err << "读不了: " << file << '\n';
        return kExitFail;
    }
    std::string text((std::istreambuf_iterator<char>(input)),
                     std::istreambuf_iterator<char>());
    std::string_view body = text;
    if (body.rfind("\xEF\xBB\xBF", 0) == 0) {
        body.remove_prefix(3);
    }
    const auto newline = body.find('\n');
    std::string_view header =
        newline == std::string_view::npos ? body : body.substr(0, newline);
    if (!header.empty() && header.back() == '\r') {
        header.remove_suffix(1);
    }
    if (header != kDictHeader) {
        err << "头行不是 " << kDictHeader << ": " << file << '\n';
        return kExitUsage;
    }
    body.remove_prefix(newline == std::string_view::npos ? body.size()
                                                         : newline + 1);

    Document doc;
    std::string reason;
    if (!readDocument(path, doc, reason)) {
        err << reason << '\n';
        return kExitFail;
    }
    // 现有条目集合；原文件里的坏行不算已存在。
    std::unordered_set<std::string> present;
    for (const auto &line : doc.lines) {
        std::string word;
        std::string pinyin;
        if (huixin::parseUserDictLine(line, word, pinyin) ==
            huixin::UserDictLine::Entry) {
            present.insert(word + '\t' + pinyin);
        }
    }

    std::size_t added = 0;
    std::size_t skipped = 0;
    std::size_t bad = 0;
    std::size_t start = 0;
    while (start <= body.size()) {
        const auto lineEnd = body.find('\n', start);
        std::string_view line =
            lineEnd == std::string_view::npos
                ? body.substr(start)
                : body.substr(start, lineEnd - start);
        if (!line.empty() && line.back() == '\r') {
            line.remove_suffix(1);
        }
        const std::string_view trimmed = trim(line);
        if (trimmed.empty() || trimmed.front() == '#') {
            if (lineEnd == std::string_view::npos) {
                break;
            }
            start = lineEnd + 1;
            continue;
        }
        std::string word;
        std::string pinyin;
        if (huixin::parseUserDictLine(line, word, pinyin) !=
            huixin::UserDictLine::Entry) {
            ++bad;
        } else if (!present.insert(word + '\t' + pinyin).second) {
            ++skipped;
        } else {
            doc.lines.push_back(word + '\t' + pinyin);
            ++added;
        }
        if (lineEnd == std::string_view::npos) {
            break;
        }
        start = lineEnd + 1;
    }
    if (added > 0) {
        doc.finalNewline = true;
        if (!writeDocument(path, doc, reason)) {
            err << reason << '\n';
            return kExitFail;
        }
    }
    if (json) {
        out << "{\"added\":" << added << ",\"skipped\":" << skipped
            << ",\"bad\":" << bad << "}\n";
    } else {
        out << "added=" << added << " skipped=" << skipped << " bad=" << bad
            << '\n';
    }
    return kExitOk;
}

/// 校验 --data-dir 并确定最终词库路径；--path 优先于 --data-dir。
int resolvePath(std::string &path, const std::string &dataDir,
                std::ostream &err) {
    if (!dataDir.empty()) {
        std::error_code ec;
        const bool exists = std::filesystem::exists(dataDir, ec);
        const bool directory =
            !ec && std::filesystem::is_directory(dataDir, ec);
        if (ec || !exists || !directory) {
            err << "数据目录不存在: " << dataDir << '\n';
            return kExitFail;
        }
    }
    if (path.empty()) {
        if (!dataDir.empty()) {
            path = (std::filesystem::path(dataDir) / "userdict.txt").string();
        } else {
            path = huixin::defaultUserDictPath();
        }
    }
    if (path.empty()) {
        err << "找不到用户数据目录：给 --path\n";
        return kExitFail;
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
    std::error_code ec;
    const std::filesystem::path target(path);
    if (!target.parent_path().empty()) {
        std::filesystem::create_directories(target.parent_path(), ec);
    }
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    out << content;
}

int selftest() {
    std::error_code ec;
    const auto tempBase = std::filesystem::temp_directory_path(ec).string();
    if (ec) {
        std::cerr << "拿不到临时目录\n";
        return kExitFail;
    }
    std::string tmpl = tempBase + "/huixin-dict-selftest-XXXXXX";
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
    const std::string dict = work + "/userdict.txt";

    // 1. add 新增
    {
        std::ostringstream out;
        std::ostringstream err;
        const int code = dictAdd(dict, "你好", "ni hao", out, err, false);
        const std::string content = readAll(dict);
        harness.check("add 新增",
                      code == kExitOk && out.str() == "added=1\n" &&
                          err.str().empty() &&
                          content == "你好\tnihao\n",
                      out.str() + err.str() + content);
    }

    // 2. add 重复
    {
        const std::string before = readAll(dict);
        std::ostringstream out;
        std::ostringstream err;
        const int code = dictAdd(dict, "你好", "ni hao", out, err, false);
        harness.check("add 重复",
                      code == kExitOk && out.str() == "added=0\n" &&
                          err.str().empty() && readAll(dict) == before,
                      out.str() + err.str());
    }

    // 3. list 文本与 JSON
    {
        const std::string fixture = work + "/list.txt";
        writeAll(fixture, "你好\tnihao\n坏行无制表符\n");
        std::ostringstream textOut;
        std::ostringstream textErr;
        std::ostringstream jsonOut;
        std::ostringstream jsonErr;
        const int textCode = dictList(fixture, textOut, textErr);
        const int jsonCode = dictListJson(fixture, jsonOut, jsonErr);
        const std::string wantText = "你好\tnihao\ntotal=1 bad=1\n";
        const std::string wantJson =
            "{\"entries\":[{\"word\":\"你好\",\"pinyin\":\"nihao\"}],"
            "\"total\":1,\"bad\":1}\n";
        harness.check("list 文本与 JSON",
                      textCode == kExitOk && jsonCode == kExitOk &&
                          textOut.str() == wantText &&
                          jsonOut.str() == wantJson,
                      textOut.str() + jsonOut.str());
    }

    // 4. export 与 import
    {
        const std::string source = work + "/export-source.txt";
        writeAll(source, "你好\tnihao\n世界\tshijie\n");
        const std::string exported = work + "/exported.txt";
        std::ostringstream exportOut;
        std::ostringstream exportErr;
        const int exportCode =
            dictExport(source, exported, exportOut, exportErr, false);
        const std::string exportText = readAll(exported);
        const std::size_t firstNewline = exportText.find('\n');
        const std::string header =
            firstNewline == std::string::npos
                ? exportText
                : exportText.substr(0, firstNewline);
        const std::string importFixture = work + "/import.txt";
        writeAll(importFixture, std::string(kDictHeader) +
                                    "\n你好\tnihao\n世界\tshijie\n新词\txinci\n"
                                    "坏行无制表符\n");
        const std::string target = work + "/import-target.txt";
        writeAll(target, "你好\tnihao\n");
        std::ostringstream importOut;
        std::ostringstream importErr;
        const int importCode =
            dictImport(target, importFixture, importOut, importErr, false);
        harness.check("export 与 import",
                      exportCode == kExitOk && exportOut.str().rfind(
                                                   "entries=2 file=", 0) == 0 &&
                          exportErr.str().empty() &&
                          header == kDictHeader &&
                          importCode == kExitOk && importErr.str().empty() &&
                          importOut.str() ==
                              "added=2 skipped=1 bad=1\n" &&
                          readAll(target) ==
                              "你好\tnihao\n世界\tshijie\n新词\txinci\n",
                      exportOut.str() + importOut.str());
    }

    // 5. 坏拼音退 1 且不建文件
    {
        const std::string badFile = work + "/bad-pinyin.txt";
        std::ostringstream out;
        std::ostringstream err;
        const int code = dictAdd(badFile, "你好", "ni'hao", out, err, false);
        std::error_code existsEc;
        const bool exists = std::filesystem::exists(badFile, existsEc);
        harness.check("bad pinyin",
                      code == kExitFail && out.str().empty() &&
                          err.str().rfind("词或拼音不合法: ", 0) == 0 &&
                          !exists,
                      out.str() + err.str());
    }

    // 6. remove 命中与未命中
    {
        const std::string file = work + "/remove.txt";
        writeAll(file, "你好\tnihao\n世界\tshijie\n");
        std::ostringstream hitOut;
        std::ostringstream hitErr;
        const int hitCode =
            dictRemove(file, "世界", "shijie", hitOut, hitErr, false);
        std::ostringstream missOut;
        std::ostringstream missErr;
        const int missCode =
            dictRemove(file, "不存在", "", missOut, missErr, false);
        harness.check("remove 命中与未命中",
                      hitCode == kExitOk && hitOut.str() == "removed=1\n" &&
                          hitErr.str().empty() && missCode == kExitNotFound &&
                          missOut.str().empty() &&
                          readAll(file) == "你好\tnihao\n",
                      hitOut.str() + hitErr.str() + missOut.str() + missErr.str());
    }

    // 7. --path 优先于 --data-dir
    {
        const std::string dataDir = home + "/priority-dir";
        std::filesystem::create_directories(dataDir, ec);
        const std::string explicitPath = work + "/priority-path.txt";
        std::string chosen = explicitPath;
        std::ostringstream resolveErr;
        const int resolveCode = resolvePath(chosen, dataDir, resolveErr);
        std::ostringstream out;
        std::ostringstream err;
        const int addCode =
            dictAdd(chosen, "优先", "youxian", out, err, false);
        std::error_code dataEc;
        const bool dataWritten =
            std::filesystem::exists(dataDir + "/userdict.txt", dataEc);
        harness.check("--path 优先于 --data-dir",
                      resolveCode == kExitOk && chosen == explicitPath &&
                          resolveErr.str().empty() && addCode == kExitOk &&
                          readAll(explicitPath) == "优先\tyouxian\n" &&
                          !dataWritten,
                      resolveErr.str() + out.str() + err.str());
    }

    // 8. 默认路径落在临时 HOME 内
    {
        const std::string defaultPath = huixin::defaultUserDictPath();
        const bool ok = defaultPath.rfind(home + "/", 0) == 0 &&
                        defaultPath != home + "/work/userdict.txt";
        harness.check("默认路径走临时目录", ok, defaultPath);
    }

    // 9. list --quiet 文本只输出总计行，旧口径不变
    {
        const std::string fixture = work + "/quiet-list.txt";
        writeAll(fixture, "你好\tnihao\n坏行无制表符\n");
        std::ostringstream quietOut;
        std::ostringstream quietErr;
        const int quietCode = dictList(fixture, quietOut, quietErr, true);
        std::ostringstream plainOut;
        std::ostringstream plainErr;
        const int plainCode = dictList(fixture, plainOut, plainErr);
        harness.check("list --quiet 文本只输出总计行",
                      quietCode == kExitOk && plainCode == kExitOk &&
                          quietErr.str().empty() && plainErr.str().empty() &&
                          quietOut.str() == "total=1 bad=1\n" &&
                          plainOut.str() == "你好\tnihao\ntotal=1 bad=1\n",
                      quietOut.str() + plainOut.str() + quietErr.str() +
                          plainErr.str());
    }

    // 10. list --quiet 缺文件与只有坏行
    {
        std::ostringstream out;
        std::ostringstream err;
        const int code = dictList(work + "/quiet-missing.txt", out, err, true);
        const std::string fixture = work + "/quiet-bad.txt";
        writeAll(fixture, "坏1\n坏2\n");
        std::ostringstream badOut;
        std::ostringstream badErr;
        const int badCode = dictList(fixture, badOut, badErr, true);
        harness.check("list --quiet 缺文件与只有坏行",
                      code == kExitOk && err.str().empty() &&
                          out.str() == "total=0 bad=0\n" &&
                          badCode == kExitOk && badErr.str().empty() &&
                          badOut.str() == "total=0 bad=2\n",
                      out.str() + badOut.str() + err.str() + badErr.str());
    }

    // 11. list --quiet 子进程参数面
    {
        const std::string dir = work + "/quiet-cli";
        std::filesystem::create_directories(dir, ec);
        const std::string fixture = dir + "/list.txt";
        writeAll(fixture, "你好\tnihao\n坏行无制表符\n");
        const std::string addTarget = dir + "/add-target.txt";
        std::error_code exEc;
        std::filesystem::remove(addTarget, exEc);
        const std::string self =
            std::filesystem::read_symlink("/proc/self/exe", exEc).string();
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
        const auto runCli = [&](const std::string &args,
                                const std::string &tag, std::string &outText,
                                std::string &errText, int &code) {
            const std::string outFile = dir + "/" + tag + ".out";
            const std::string errFile = dir + "/" + tag + ".err";
            const std::string rcFile = dir + "/" + tag + ".rc";
            std::error_code rmEc;
            std::filesystem::remove(outFile, rmEc);
            std::filesystem::remove(errFile, rmEc);
            std::filesystem::remove(rcFile, rmEc);
            const std::string cmd = shellQuote(self) + " " + args + " > " +
                                    shellQuote(outFile) + " 2> " +
                                    shellQuote(errFile) + "; echo $? > " +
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
        std::string q1Out;
        std::string q1Err;
        int q1Code = -1;
        const bool q1Ok = runCli("list --quiet --path " + shellQuote(fixture),
                                 "q1", q1Out, q1Err, q1Code);
        std::string q2Out;
        std::string q2Err;
        int q2Code = -1;
        const bool q2Ok =
            runCli("list --quiet --quiet --path " + shellQuote(fixture),
                   "q2", q2Out, q2Err, q2Code);
        std::string q3Out;
        std::string q3Err;
        int q3Code = -1;
        const bool q3Ok = runCli(
            "list --path " + shellQuote(fixture) + " --quiet", "q3", q3Out,
            q3Err, q3Code);
        std::string jsonOut;
        std::string jsonErr;
        int jsonCode = -1;
        const bool jsonOk =
            runCli("list --json --path " + shellQuote(fixture), "json",
                   jsonOut, jsonErr, jsonCode);
        std::string jsonQuietOut;
        std::string jsonQuietErr;
        int jsonQuietCode = -1;
        const bool jsonQuietOk =
            runCli("list --json --quiet --path " + shellQuote(fixture),
                   "jsonquiet", jsonQuietOut, jsonQuietErr, jsonQuietCode);
        std::string addOut;
        std::string addErr;
        int addCode = -1;
        const bool addOk = runCli(
            "add 新词 xinci --quiet --path " + shellQuote(addTarget), "addquiet",
            addOut, addErr, addCode);
        std::string eqOut;
        std::string eqErr;
        int eqCode = -1;
        const bool eqOk =
            runCli("list --quiet=1 --path " + shellQuote(fixture), "quieteq",
                   eqOut, eqErr, eqCode);
        const bool addCreated = std::filesystem::exists(addTarget, exEc);
        const std::string wantJson =
            "{\"entries\":[{\"word\":\"你好\",\"pinyin\":\"nihao\"}],"
            "\"total\":1,\"bad\":1}\n";
        harness.check(
            "list --quiet 子进程参数面",
            q1Ok && q2Ok && q3Ok && jsonOk && jsonQuietOk && addOk && eqOk &&
                q1Code == kExitOk && q1Out == "total=1 bad=1\n" &&
                q1Err.empty() && q2Code == kExitOk && q2Out == q1Out &&
                q2Err.empty() && q3Code == kExitOk && q3Out == q1Out &&
                q3Err.empty() && jsonCode == kExitOk && jsonOut == wantJson &&
                jsonErr.empty() && jsonQuietCode == kExitOk &&
                jsonQuietOut == jsonOut && jsonQuietErr.empty() &&
                addCode == kExitUsage && addOut.empty() && !addErr.empty() &&
                !addCreated && eqCode == kExitUsage && eqOut.empty() &&
                !eqErr.empty(),
            q1Out + q2Out + q3Out + jsonOut + jsonQuietOut + addOut + addErr +
                eqOut + eqErr);
    }

    // 12. --version --json 输出裸版本号单行 JSON 且不建目录
    {
        std::error_code txEc;
        const std::string root = work + "/version-json-empty";
        std::filesystem::create_directories(root, txEc);
        const std::string conf = root + "/conf";
        const std::string data = root + "/data";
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
        const std::string textLine = "huixin-dict " + ver + "\n";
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
        expect("json-list-version", "--json list --version", kExitOk,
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
        harness.check("--version --json 输出裸版本号单行 JSON 且不建目录", ok,
                      detail);
        std::filesystem::remove_all(root, txEc);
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
            std::cout << "huixin-dict " << HUIXIN_VERSION << '\n';
        }
        return kExitOk;
    }
    if (argc < 2) {
        usage(std::cerr);
        return kExitUsage;
    }
    const std::string command = argv[1];
    if (command == "--help" || command == "-h") {
        usage(std::cout);
        return kExitOk;
    }
    if (command == "--selftest") {
        return selftest();
    }
    // --path / --data-dir / --json 可出现在任意位置；先摘掉它们和值。
    std::string path;
    std::string dataDir;
    bool json = false;
    bool quiet = false;
    std::vector<std::string> args;
    for (int i = 2; i < argc; ++i) {
        const std::string arg = argv[i];
        if (arg == "--json") {
            json = true;
        } else if (arg == "--quiet") {
            quiet = true;
        } else if (arg == "--path") {
            if (i + 1 >= argc) {
                usage(std::cerr);
                return kExitUsage;
            }
            path = argv[++i];
        } else if (arg.rfind("--path=", 0) == 0) {
            path = arg.substr(7);
        } else if (arg == "--data-dir") {
            if (i + 1 >= argc || argv[i + 1][0] == '\0') {
                usage(std::cerr);
                return kExitUsage;
            }
            dataDir = argv[++i];
        } else if (arg.rfind("--data-dir=", 0) == 0) {
            dataDir = arg.substr(11);
            if (dataDir.empty()) {
                usage(std::cerr);
                return kExitUsage;
            }
        } else {
            args.push_back(arg);
        }
    }
    if (quiet && command != "list") {
        usage(std::cerr);
        return kExitUsage;
    }
    if (resolvePath(path, dataDir, std::cerr) != kExitOk) {
        return kExitFail;
    }

    if (command == "list") {
        if (!args.empty()) {
            usage(std::cerr);
            return kExitUsage;
        }
        if (json) {
            return dictListJson(path, std::cout, std::cerr);
        }
        return dictList(path, std::cout, std::cerr, quiet);
    }
    if (command == "add") {
        if (args.size() != 2) {
            usage(std::cerr);
            return kExitUsage;
        }
        return dictAdd(path, args[0], args[1], std::cout, std::cerr, json);
    }
    if (command == "remove") {
        if (args.size() != 1 && args.size() != 2) {
            usage(std::cerr);
            return kExitUsage;
        }
        return dictRemove(path, args[0], args.size() == 2 ? args[1] : "",
                          std::cout, std::cerr, json);
    }
    if (command == "export") {
        if (args.size() != 1) {
            usage(std::cerr);
            return kExitUsage;
        }
        return dictExport(path, args[0], std::cout, std::cerr, json);
    }
    if (command == "import") {
        if (args.size() != 1) {
            usage(std::cerr);
            return kExitUsage;
        }
        return dictImport(path, args[0], std::cout, std::cerr, json);
    }
    usage(std::cerr);
    return kExitUsage;
}
