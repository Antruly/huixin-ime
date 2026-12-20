// huixin-typos：用户敲错表的命令行入口。
// list / add / remove / prune，默认位置 <数据根>/learning/typos.tsv，
// 可用 --path 覆盖。
// 退出码：0 成功，1 IO 失败，2 用法错误，4 找不到条目。

#include "core/platform.h"

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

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
#include <unordered_map>
#include <utility>
#include <vector>

namespace {

constexpr int kExitOk = 0;
constexpr int kExitFail = 1;
constexpr int kExitUsage = 2;
constexpr int kExitNotFound = 4;

void usage(std::ostream &out) {
    out << "用法: huixin-typos <子命令> [参数]\n"
           "  --version                  打版本号（配合 --json 输出单行 JSON {\"version\":\"…\"}）\n"
           "  --selftest                 在临时目录里跑内置自检\n"
           "  list [--json]              列全部条目，末尾 total=<n> bad=<m>\n"
           "  add <from> <to> [--json]   新增或原地改一条；同值已存在则不动\n"
           "  remove <from> [--json]     删掉该 from 的全部条目\n"
           "  prune [--json]             清掉坏行与重复 from，保留最后一条；无改动不写盘\n"
           "  --path <文件>              覆盖默认位置 <数据根>/learning/typos.tsv\n"
           "  --data-dir <目录>          等价于 <目录>/learning/typos.tsv（--path 优先）\n"
           "  --json                     单行 JSON 输出（各子命令）\n"
           "退出码: 0 成功，1 IO 失败，2 用法错误，4 找不到条目\n";
}

/// 只认 a–z，与引擎 parseTypoLine() 同口径。
bool isLetters(std::string_view text) {
    if (text.empty()) {
        return false;
    }
    for (const char c : text) {
        if (c < 'a' || c > 'z') {
            return false;
        }
    }
    return true;
}

enum class LineKind { Skip, Bad, Entry };

/// 与引擎 parseTypoLine() 同口径：去行尾 \r 与空格，跳过空行与 # 注释，
/// 按第一个 \t 拆两列，两列都只收非空 a–z。
LineKind parseTypoLine(std::string_view line, std::string &from,
                       std::string &to) {
    while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) {
        line.remove_suffix(1);
    }
    if (line.empty() || line.front() == '#') {
        return LineKind::Skip;
    }
    const auto tab = line.find('\t');
    if (tab == std::string_view::npos) {
        return LineKind::Bad;
    }
    from = std::string(line.substr(0, tab));
    to = std::string(line.substr(tab + 1));
    return isLetters(from) && isLetters(to) ? LineKind::Entry : LineKind::Bad;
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
        reason = "打不开用户敲错表: " + path;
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

/// 同目录临时文件 + rename 覆盖；失败清理临时文件，原文件不动。
bool writeDocumentAtomic(const std::string &path, const Document &doc,
                         std::string &reason) {
    const std::filesystem::path target(path);
    const std::filesystem::path parent = target.parent_path();
    std::error_code ec;
    if (!parent.empty()) {
        std::filesystem::create_directories(parent, ec);
        if (ec) {
            reason = "建不了敲错表目录: " + parent.string();
            return false;
        }
    }

    std::string content;
    for (std::size_t i = 0; i < doc.lines.size(); ++i) {
        content += doc.lines[i];
        if (i + 1 < doc.lines.size() || doc.finalNewline) {
            content += '\n';
        }
    }

    std::string tmpl = path + ".tmp.XXXXXX";
    std::vector<char> buffer(tmpl.begin(), tmpl.end());
    buffer.push_back('\0');
    const int fd = ::mkstemp(buffer.data());
    if (fd < 0) {
        reason = "建不了临时文件: " + path + ": " + std::strerror(errno);
        return false;
    }
    const std::string tempPath(buffer.data());

    mode_t mode = 0644;
    struct stat existing {};
    if (::stat(path.c_str(), &existing) == 0) {
        mode = existing.st_mode & 07777;
    }
    (void)::fchmod(fd, mode);

    std::size_t written = 0;
    bool ok = true;
    while (written < content.size()) {
        const ssize_t n =
            ::write(fd, content.data() + written, content.size() - written);
        if (n < 0) {
            if (errno == EINTR) {
                continue;
            }
            ok = false;
            break;
        }
        written += static_cast<std::size_t>(n);
    }
    if (ok && ::close(fd) != 0) {
        ok = false;
    } else if (!ok) {
        (void)::close(fd);
    }
    if (!ok) {
        const int saved = errno;
        ::unlink(tempPath.c_str());
        reason = "写用户敲错表失败: " + path + ": " + std::strerror(saved);
        return false;
    }
    if (::rename(tempPath.c_str(), path.c_str()) != 0) {
        const int saved = errno;
        ::unlink(tempPath.c_str());
        reason = "改名失败: " + path + ": " + std::strerror(saved);
        return false;
    }
    return true;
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

int typosList(const std::string &path, std::ostream &out, std::ostream &err,
              bool json) {
    Document doc;
    std::string reason;
    if (!readDocument(path, doc, reason)) {
        err << reason << '\n';
        return kExitFail;
    }
    if (json) {
        out << "{\"path\":";
        writeJsonString(path, out);
        out << ",\"entries\":[";
    }
    std::size_t total = 0;
    std::size_t bad = 0;
    for (const auto &line : doc.lines) {
        std::string from;
        std::string to;
        switch (parseTypoLine(line, from, to)) {
            case LineKind::Entry:
                if (json) {
                    if (total > 0) {
                        out << ',';
                    }
                    out << "{\"from\":";
                    writeJsonString(from, out);
                    out << ",\"to\":";
                    writeJsonString(to, out);
                    out << '}';
                } else {
                    out << from << '\t' << to << '\n';
                }
                ++total;
                break;
            case LineKind::Bad:
                ++bad;
                break;
            case LineKind::Skip:
                break;
        }
    }
    if (json) {
        out << "],\"total\":" << total << ",\"bad\":" << bad << "}\n";
    } else {
        out << "total=" << total << " bad=" << bad << '\n';
    }
    return kExitOk;
}

int typosAdd(const std::string &path, const std::string &from,
             const std::string &to, std::ostream &out, std::ostream &err,
             bool json) {
    if (!isLetters(from) || !isLetters(to)) {
        err << "敲错映射不合法: " << from << '\t' << to << '\n';
        return kExitUsage;
    }
    Document doc;
    std::string reason;
    if (!readDocument(path, doc, reason)) {
        err << reason << '\n';
        return kExitFail;
    }
    bool hasFrom = false;
    bool hasSame = false;
    for (const auto &line : doc.lines) {
        std::string existingFrom;
        std::string existingTo;
        if (parseTypoLine(line, existingFrom, existingTo) ==
                LineKind::Entry &&
            existingFrom == from) {
            hasFrom = true;
            if (existingTo == to) {
                hasSame = true;
            }
        }
    }
    bool changed = false;
    if (!hasSame) {
        const std::string row = from + '\t' + to;
        if (hasFrom) {
            for (auto &line : doc.lines) {
                std::string existingFrom;
                std::string existingTo;
                if (parseTypoLine(line, existingFrom, existingTo) ==
                        LineKind::Entry &&
                    existingFrom == from) {
                    line = row;
                }
            }
        } else {
            doc.lines.push_back(row);
            doc.finalNewline = true;
        }
        changed = true;
        if (!writeDocumentAtomic(path, doc, reason)) {
            err << reason << '\n';
            return kExitFail;
        }
    }
    if (json) {
        out << "{\"path\":";
        writeJsonString(path, out);
        out << ",\"from\":";
        writeJsonString(from, out);
        out << ",\"to\":";
        writeJsonString(to, out);
        out << ",\"changed\":" << (changed ? "true" : "false") << "}\n";
    } else {
        out << "changed=" << (changed ? 1 : 0) << " from=" << from
            << " to=" << to << '\n';
    }
    return kExitOk;
}

int typosRemove(const std::string &path, const std::string &from,
                std::ostream &out, std::ostream &err, bool json) {
    if (!isLetters(from)) {
        err << "from 不合法: " << from << '\n';
        return kExitUsage;
    }
    Document doc;
    std::string reason;
    if (!readDocument(path, doc, reason)) {
        err << reason << '\n';
        return kExitFail;
    }
    std::size_t removed = 0;
    auto iter = doc.lines.begin();
    while (iter != doc.lines.end()) {
        std::string existingFrom;
        std::string existingTo;
        if (parseTypoLine(*iter, existingFrom, existingTo) ==
                LineKind::Entry &&
            existingFrom == from) {
            iter = doc.lines.erase(iter);
            ++removed;
        } else {
            ++iter;
        }
    }
    if (removed == 0) {
        if (json) {
            out << "{\"from\":";
            writeJsonString(from, out);
            out << ",\"removed\":false}\n";
        } else {
            out << "removed=0 from=" << from << '\n';
        }
        return kExitNotFound;
    }
    if (!writeDocumentAtomic(path, doc, reason)) {
        err << reason << '\n';
        return kExitFail;
    }
    if (json) {
        out << "{\"from\":";
        writeJsonString(from, out);
        out << ",\"removed\":true}\n";
    } else {
        out << "removed=1 from=" << from << '\n';
    }
    return kExitOk;
}

int typosPrune(const std::string &path, std::ostream &out, std::ostream &err,
               bool json) {
    Document doc;
    std::string reason;
    if (!readDocument(path, doc, reason)) {
        err << reason << '\n';
        return kExitFail;
    }
    // 先记下每个 from 最后一次出现的行号。
    std::unordered_map<std::string, std::size_t> lastIndex;
    for (std::size_t i = 0; i < doc.lines.size(); ++i) {
        std::string from;
        std::string to;
        if (parseTypoLine(doc.lines[i], from, to) == LineKind::Entry) {
            lastIndex[from] = i;
        }
    }
    std::vector<std::string> kept;
    kept.reserve(doc.lines.size());
    std::size_t badRemoved = 0;
    std::size_t dupRemoved = 0;
    std::size_t total = 0;
    for (std::size_t i = 0; i < doc.lines.size(); ++i) {
        std::string from;
        std::string to;
        switch (parseTypoLine(doc.lines[i], from, to)) {
            case LineKind::Skip:
                kept.push_back(doc.lines[i]);
                break;
            case LineKind::Bad:
                ++badRemoved;
                break;
            case LineKind::Entry:
                if (lastIndex[from] == i) {
                    kept.push_back(doc.lines[i]);
                    ++total;
                } else {
                    ++dupRemoved;
                }
                break;
        }
    }
    const bool changed = badRemoved != 0 || dupRemoved != 0;
    if (changed) {
        doc.lines = std::move(kept);
        if (!writeDocumentAtomic(path, doc, reason)) {
            err << reason << '\n';
            return kExitFail;
        }
    }
    if (json) {
        out << "{\"path\":";
        writeJsonString(path, out);
        out << ",\"changed\":" << (changed ? "true" : "false")
            << ",\"bad_removed\":" << badRemoved
            << ",\"dup_removed\":" << dupRemoved << ",\"total\":" << total
            << "}\n";
    } else {
        out << "changed=" << (changed ? 1 : 0) << " bad_removed=" << badRemoved
            << " dup_removed=" << dupRemoved << " total=" << total << '\n';
    }
    return kExitOk;
}

/// 从子命令后的参数里摘出 --path / --data-dir / --json，其余进 args。
int parseOptions(const std::vector<std::string> &tokens, std::string &path,
                 std::string &dataDir, bool &json,
                 std::vector<std::string> &args, std::ostream &err) {
    for (std::size_t i = 0; i < tokens.size(); ++i) {
        const std::string &arg = tokens[i];
        if (arg == "--json") {
            json = true;
        } else if (arg == "--path") {
            if (i + 1 >= tokens.size() || tokens[i + 1].empty()) {
                usage(err);
                return kExitUsage;
            }
            path = tokens[++i];
        } else if (arg.rfind("--path=", 0) == 0) {
            path = arg.substr(7);
            if (path.empty()) {
                usage(err);
                return kExitUsage;
            }
        } else if (arg == "--data-dir") {
            if (i + 1 >= tokens.size() || tokens[i + 1].empty()) {
                usage(err);
                return kExitUsage;
            }
            dataDir = tokens[++i];
        } else if (arg.rfind("--data-dir=", 0) == 0) {
            dataDir = arg.substr(11);
            if (dataDir.empty()) {
                usage(err);
                return kExitUsage;
            }
        } else {
            args.push_back(arg);
        }
    }
    return kExitOk;
}

/// 校验路径参数并确定最终表路径；--path 优先于 --data-dir。
int resolvePath(std::string &path, const std::string &explicitPath,
                const std::string &dataDir, std::ostream &err) {
    if (!explicitPath.empty()) {
        path = explicitPath;
        return kExitOk;
    }
    std::string root = dataDir;
    if (root.empty()) {
        root = huixin::platform::dataDir();
    }
    if (root.empty()) {
        err << "找不到用户数据目录：给 --data-dir\n";
        return kExitFail;
    }
    path = (std::filesystem::path(root) / "learning" / "typos.tsv").string();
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

bool hasTempLeftover(const std::string &dir) {
    std::error_code ec;
    if (!std::filesystem::exists(dir, ec)) {
        return false;
    }
    for (const auto &entry : std::filesystem::directory_iterator(dir, ec)) {
        if (entry.path().filename().string().find(".tmp") !=
            std::string::npos) {
            return true;
        }
    }
    return false;
}

int selftest() {
    std::error_code ec;
    const auto tempBase = std::filesystem::temp_directory_path(ec).string();
    if (ec) {
        std::cerr << "拿不到临时目录\n";
        return kExitFail;
    }
    std::string tmpl = tempBase + "/huixin-typos-selftest-XXXXXX";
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

    // 1. 缺文件 list 文本且不建目录
    {
        const std::string dir = work + "/missing-dir";
        const std::string path = dir + "/learning/typos.tsv";
        std::ostringstream out;
        std::ostringstream err;
        const int code = typosList(path, out, err, false);
        std::error_code exEc;
        const bool dirExists = std::filesystem::exists(dir, exEc);
        harness.check("缺文件 list 文本且不建目录",
                      code == kExitOk && err.str().empty() &&
                          out.str() == "total=0 bad=0\n" && !dirExists,
                      out.str() + err.str() + (dirExists ? "dir-created" : ""));
    }

    // 2. 缺文件 list JSON 且不建目录
    {
        const std::string dir = work + "/missing-json-dir";
        const std::string path = dir + "/learning/typos.tsv";
        std::ostringstream out;
        std::ostringstream err;
        const int code = typosList(path, out, err, true);
        std::error_code exEc;
        const bool dirExists = std::filesystem::exists(dir, exEc);
        const std::string want =
            "{\"path\":\"" + path +
            "\",\"entries\":[],\"total\":0,\"bad\":0}\n";
        harness.check("缺文件 list JSON 且不建目录",
                      code == kExitOk && err.str().empty() &&
                          out.str() == want && !dirExists,
                      out.str() + err.str());
    }

    // 3. add 首次创建 learning/ 并写出一行
    const std::string root = home + "/data-root";
    const std::string table = root + "/learning/typos.tsv";
    {
        std::ostringstream out;
        std::ostringstream err;
        const int code =
            typosAdd(table, "nihoa", "nihao", out, err, false);
        std::error_code exEc;
        const bool learned =
            std::filesystem::is_directory(root + "/learning", exEc);
        harness.check("add 首次创建 learning/ 并写出一行",
                      code == kExitOk && err.str().empty() &&
                          out.str() == "changed=1 from=nihoa to=nihao\n" &&
                          readAll(table) == "nihoa\tnihao\n" && learned &&
                          !hasTempLeftover(root + "/learning"),
                      out.str() + err.str() + readAll(table));
    }

    // 4. 同值再 add 为 changed=0 且字节不变
    {
        const std::string before = readAll(table);
        std::ostringstream out;
        std::ostringstream err;
        const int code =
            typosAdd(table, "nihoa", "nihao", out, err, true);
        const std::string want =
            "{\"path\":\"" + table +
            "\",\"from\":\"nihoa\",\"to\":\"nihao\",\"changed\":false}\n";
        harness.check("同值再 add 为 changed=0 且字节不变",
                      code == kExitOk && err.str().empty() &&
                          out.str() == want && readAll(table) == before,
                      out.str() + err.str());
    }

    // 5. 改值 add 原地替换
    {
        const std::string file = work + "/replace/typos.tsv";
        writeAll(file, "alpha\tbeta\ngamma\tdelta\nomega\tzeta");
        std::ostringstream out;
        std::ostringstream err;
        const int code =
            typosAdd(file, "gamma", "epsilon", out, err, false);
        harness.check("改值 add 原地替换",
                      code == kExitOk && err.str().empty() &&
                          out.str() == "changed=1 from=gamma to=epsilon\n" &&
                          readAll(file) ==
                              "alpha\tbeta\ngamma\tepsilon\nomega\tzeta" &&
                          !hasTempLeftover(work + "/replace"),
                      out.str() + err.str() + readAll(file));
    }

    // 6. 注释、空行、坏行原样保留（追加与删除）
    {
        const std::string dir = work + "/fixture";
        const std::string file = dir + "/typos.tsv";
        const std::string body =
            "# 用户敲错表\n"
            "\n"
            "nihoa\tnihao\n"
            "坏行没有制表符\n"
            "bad\tBad!\n"
            "  \n"
            "alpha\tbeta\n";
        writeAll(file, body);
        std::ostringstream addOut;
        std::ostringstream addErr;
        const int addCode =
            typosAdd(file, "newword", "newto", addOut, addErr, false);
        const std::string appended = body + "newword\tnewto\n";
        const bool appendKept = readAll(file) == appended;
        std::ostringstream rmOut;
        std::ostringstream rmErr;
        const int rmCode =
            typosRemove(file, "alpha", rmOut, rmErr, false);
        const std::string afterRemove =
            "# 用户敲错表\n"
            "\n"
            "nihoa\tnihao\n"
            "坏行没有制表符\n"
            "bad\tBad!\n"
            "  \n"
            "newword\tnewto\n";
        std::ostringstream listOut;
        std::ostringstream listErr;
        const int listCode = typosList(file, listOut, listErr, false);
        harness.check(
            "注释、空行、坏行原样保留",
            addCode == kExitOk && addErr.str().empty() && appendKept &&
                readAll(file) == afterRemove &&
                rmCode == kExitOk && rmErr.str().empty() &&
                rmOut.str() == "removed=1 from=alpha\n" &&
                listCode == kExitOk && listErr.str().empty() &&
                listOut.str() ==
                    "nihoa\tnihao\nnewword\tnewto\ntotal=2 bad=2\n" &&
                !hasTempLeftover(dir),
            addOut.str() + addErr.str() + rmOut.str() + rmErr.str() +
                listOut.str());
    }

    // 7. 原文件末尾没有换行时先补一个 \n
    {
        const std::string file = work + "/no-newline/typos.tsv";
        writeAll(file, "alpha\tbeta");
        std::ostringstream out;
        std::ostringstream err;
        const int code =
            typosAdd(file, "gamma", "delta", out, err, false);
        harness.check("末尾无换行时先补 \\n",
                      code == kExitOk && err.str().empty() &&
                          readAll(file) == "alpha\tbeta\ngamma\tdelta\n",
                      out.str() + err.str() + readAll(file));
    }

    // 8. remove 命中后条目消失，多行同 from 一并删除
    {
        const std::string file = work + "/remove/typos.tsv";
        writeAll(file, "nihoa\tnihao\nalpha\tbeta\nnihoa\tnihoo\n");
        std::ostringstream out;
        std::ostringstream err;
        const int code = typosRemove(file, "nihoa", out, err, false);
        harness.check("remove 命中后条目消失",
                      code == kExitOk && err.str().empty() &&
                          out.str() == "removed=1 from=nihoa\n" &&
                          readAll(file) == "alpha\tbeta\n" &&
                          !hasTempLeftover(work + "/remove"),
                      out.str() + err.str() + readAll(file));
    }

    // 9. remove 未命中退 4 且不写盘
    {
        const std::string file = work + "/miss/typos.tsv";
        writeAll(file, "alpha\tbeta\n");
        const std::string before = readAll(file);
        std::ostringstream out;
        std::ostringstream err;
        const int code = typosRemove(file, "zzzz", out, err, true);
        const std::string want =
            "{\"from\":\"zzzz\",\"removed\":false}\n";
        harness.check("remove 未命中退 4 且不写盘",
                      code == kExitNotFound && err.str().empty() &&
                          out.str() == want && readAll(file) == before,
                      out.str() + err.str());
    }

    // 10. remove 命中 JSON 形状
    {
        const std::string file = work + "/remove-json/typos.tsv";
        writeAll(file, "alpha\tbeta\n");
        std::ostringstream out;
        std::ostringstream err;
        const int code = typosRemove(file, "alpha", out, err, true);
        harness.check("remove 命中 JSON 形状",
                      code == kExitOk && err.str().empty() &&
                          out.str() ==
                              "{\"from\":\"alpha\",\"removed\":true}\n" &&
                          readAll(file).empty(),
                      out.str() + err.str());
    }

    // 11. 非法 from / to 退 2，不写盘、不建目录
    {
        const std::string dir = work + "/invalid";
        const std::string file = dir + "/learning/typos.tsv";
        std::ostringstream o1;
        std::ostringstream e1;
        const int c1 = typosAdd(file, "NI", "nihao", o1, e1, false);
        std::ostringstream o2;
        std::ostringstream e2;
        const int c2 = typosAdd(file, "ni", "你好", o2, e2, false);
        std::ostringstream o3;
        std::ostringstream e3;
        const int c3 = typosAdd(file, "", "nihao", o3, e3, false);
        std::ostringstream o4;
        std::ostringstream e4;
        const int c4 = typosRemove(file, "", o4, e4, false);
        std::error_code exEc;
        const bool dirExists = std::filesystem::exists(dir, exEc);
        harness.check("非法 from / to 退 2",
                      c1 == kExitUsage && o1.str().empty() &&
                          !e1.str().empty() && c2 == kExitUsage &&
                          o2.str().empty() && !e2.str().empty() &&
                          c3 == kExitUsage && o3.str().empty() &&
                          !e3.str().empty() && c4 == kExitUsage &&
                          o4.str().empty() && !e4.str().empty() && !dirExists,
                      e1.str() + e2.str() + e3.str() + e4.str());
    }

    // 12. --data-dir 优先于环境变量，默认路径落临时目录
    {
        std::string chosen;
        std::ostringstream resolveErr;
        const int code =
            resolvePath(chosen, "", root, resolveErr);
        const std::string environmentDefault =
            huixin::platform::dataDir() + "/learning/typos.tsv";
        const bool envOk =
            environmentDefault.rfind(home + "/", 0) == 0;
        harness.check("--data-dir 优先且默认走临时目录",
                      code == kExitOk && resolveErr.str().empty() &&
                          chosen == table && envOk,
                      chosen + " " + environmentDefault);
    }

    // 13. add --json 形状
    {
        const std::string file = work + "/add-json/typos.tsv";
        std::ostringstream out;
        std::ostringstream err;
        const int code =
            typosAdd(file, "nihoa", "nihao", out, err, true);
        const std::string want =
            "{\"path\":\"" + file +
            "\",\"from\":\"nihoa\",\"to\":\"nihao\",\"changed\":true}\n";
        harness.check("add --json 形状",
                      code == kExitOk && err.str().empty() &&
                          out.str() == want &&
                          !hasTempLeftover(work + "/add-json"),
                      out.str() + err.str());
    }

    // 14. 缺文件 prune 文本且不建目录
    {
        const std::string dir = work + "/missing-prune-dir";
        const std::string path = dir + "/learning/typos.tsv";
        std::ostringstream out;
        std::ostringstream err;
        const int code = typosPrune(path, out, err, false);
        std::error_code exEc;
        const bool dirExists = std::filesystem::exists(dir, exEc);
        harness.check("缺文件 prune 文本且不建目录",
                      code == kExitOk && err.str().empty() &&
                          out.str() ==
                              "changed=0 bad_removed=0 dup_removed=0 total=0\n" &&
                          !dirExists,
                      out.str() + err.str() +
                          (dirExists ? "dir-created" : ""));
    }

    // 15. prune 坏行与重复夹具
    {
        const std::string dir = work + "/prune";
        const std::string file = dir + "/typos.tsv";
        writeAll(file,
                 "# 注释\n"
                 "nihoa\tnihao\n"
                 "坏行没有制表符\n"
                 "alpha\tbeta\n"
                 "\n"
                 "nihoa\tnihaoa\n"
                 "bad\tBad!\n");
        std::ostringstream out;
        std::ostringstream err;
        const int code = typosPrune(file, out, err, false);
        const std::string wantBody =
            "# 注释\nalpha\tbeta\n\nnihoa\tnihaoa\n";
        harness.check("prune 坏行与重复夹具",
                      code == kExitOk && err.str().empty() &&
                          out.str() ==
                              "changed=1 bad_removed=2 dup_removed=1 total=2\n" &&
                          readAll(file) == wantBody &&
                          !hasTempLeftover(dir),
                      out.str() + err.str() + readAll(file));
    }

    // 16. prune 无改动时不写盘
    {
        const std::string file = work + "/prune-nochange/typos.tsv";
        writeAll(file, "# 注释\n\nalpha\tbeta\n");
        const std::string before = readAll(file);
        std::ostringstream out;
        std::ostringstream err;
        const int code = typosPrune(file, out, err, false);
        harness.check("prune 无改动不写盘",
                      code == kExitOk && err.str().empty() &&
                          out.str() ==
                              "changed=0 bad_removed=0 dup_removed=0 total=1\n" &&
                          readAll(file) == before,
                      out.str() + err.str());
    }

    // 17. prune --json 形状
    {
        const std::string file = work + "/prune-json/typos.tsv";
        writeAll(file,
                 "坏行没有制表符\n"
                 "nihoa\tnihao\n"
                 "nihoa\tnihaoa\n");
        std::ostringstream out;
        std::ostringstream err;
        const int code = typosPrune(file, out, err, true);
        const std::string want =
            "{\"path\":\"" + file +
            "\",\"changed\":true,\"bad_removed\":1,\"dup_removed\":1,"
            "\"total\":1}\n";
        harness.check("prune --json 形状",
                      code == kExitOk && err.str().empty() &&
                          out.str() == want &&
                          readAll(file) == "nihoa\tnihaoa\n" &&
                          !hasTempLeftover(work + "/prune-json"),
                      out.str() + err.str());
    }

    // 18. prune 保留原文件末尾无换行
    {
        const std::string file = work + "/prune-no-newline/typos.tsv";
        writeAll(file, "alpha\tbeta\n坏行没有制表符");
        std::ostringstream out;
        std::ostringstream err;
        const int code = typosPrune(file, out, err, false);
        harness.check("prune 末尾无换行不补 \\n",
                      code == kExitOk && err.str().empty() &&
                          out.str() ==
                              "changed=1 bad_removed=1 dup_removed=0 total=1\n" &&
                          readAll(file) == "alpha\tbeta" &&
                          !hasTempLeftover(work + "/prune-no-newline"),
                      out.str() + err.str() + readAll(file));
    }

    // 19. --path 优先于 --data-dir，且直接作为表文件路径
    {
        const std::string chosenPath = work + "/custom/t.tsv";
        const std::string otherRoot = work + "/other-root";
        const auto parseResolve = [&](const std::vector<std::string> &tokens,
                                      std::string &resolved, int &code) {
            std::string parsedPath;
            std::string parsedDataDir;
            bool parsedJson = false;
            std::vector<std::string> parsedArgs;
            std::ostringstream parseErr;
            const int parseCode =
                parseOptions(tokens, parsedPath, parsedDataDir, parsedJson,
                             parsedArgs, parseErr);
            std::ostringstream resolveErr;
            const int resolveCode = resolvePath(
                resolved, parsedPath, parsedDataDir, resolveErr);
            code = parseCode == kExitOk ? resolveCode : parseCode;
            return parseCode == kExitOk && parseErr.str().empty() &&
                   parsedArgs.empty() && parsedDataDir == otherRoot &&
                   resolveCode == kExitOk && resolveErr.str().empty();
        };
        std::string spaced;
        std::string equals;
        int spacedCode = -1;
        int equalsCode = -1;
        const bool spacedOk =
            parseResolve({"--data-dir", otherRoot, "--path", chosenPath},
                         spaced, spacedCode);
        const bool equalsOk = parseResolve(
            {"--path=" + chosenPath, "--data-dir=" + otherRoot}, equals,
            equalsCode);
        harness.check("--path 优先于 --data-dir",
                      spacedOk && equalsOk && spacedCode == kExitOk &&
                          equalsCode == kExitOk && spaced == chosenPath &&
                          equals == chosenPath,
                      spaced + " " + equals);
    }

    // 20. --path 空值或缺少值退 2
    {
        const auto usageError = [](const std::vector<std::string> &tokens) {
            std::string parsedPath;
            std::string parsedDataDir;
            bool parsedJson = false;
            std::vector<std::string> parsedArgs;
            std::ostringstream parseErr;
            const int code =
                parseOptions(tokens, parsedPath, parsedDataDir, parsedJson,
                             parsedArgs, parseErr);
            return code == kExitUsage &&
                   parseErr.str().find("用法") != std::string::npos;
        };
        const bool emptyEquals = usageError({"--path="});
        const bool missingValue = usageError({"--path"});
        const bool emptyValue = usageError({"--path", ""});
        harness.check("--path 空值或缺少值退 2",
                      emptyEquals && missingValue && emptyValue,
                      std::string("emptyEq=") + (emptyEquals ? "1" : "0") +
                          " missing=" + (missingValue ? "1" : "0") +
                          " emptyArg=" + (emptyValue ? "1" : "0"));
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
            std::cout << "huixin-typos " << HUIXIN_VERSION << '\n';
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
    // --path / --data-dir / --json 可出现在子命令之后任意位置。
    std::vector<std::string> tokens;
    tokens.reserve(argc > 2 ? static_cast<std::size_t>(argc - 2) : 0);
    for (int i = 2; i < argc; ++i) {
        tokens.emplace_back(argv[i]);
    }
    std::string explicitPath;
    std::string dataDir;
    bool json = false;
    std::vector<std::string> args;
    if (parseOptions(tokens, explicitPath, dataDir, json, args,
                     std::cerr) != kExitOk) {
        return kExitUsage;
    }
    std::string path;
    if (resolvePath(path, explicitPath, dataDir, std::cerr) != kExitOk) {
        return kExitFail;
    }

    if (command == "list") {
        if (!args.empty()) {
            usage(std::cerr);
            return kExitUsage;
        }
        return typosList(path, std::cout, std::cerr, json);
    }
    if (command == "add") {
        if (args.size() != 2) {
            usage(std::cerr);
            return kExitUsage;
        }
        return typosAdd(path, args[0], args[1], std::cout, std::cerr, json);
    }
    if (command == "remove") {
        if (args.size() != 1) {
            usage(std::cerr);
            return kExitUsage;
        }
        return typosRemove(path, args[0], std::cout, std::cerr, json);
    }
    if (command == "prune") {
        if (!args.empty()) {
            usage(std::cerr);
            return kExitUsage;
        }
        return typosPrune(path, std::cout, std::cerr, json);
    }
    usage(std::cerr);
    return kExitUsage;
}
