// huixin-custom：三张用户表（表情 / 符号 / 颜文字）的导出与导入。
// export [--out <目录>] 把三张表打成一个可拷贝目录包，带版本号与 manifest（行数、sha256）。
// import <包> [--prefer local|new] 校验 manifest/sha256 后合并进用户表目录；
//   默认同键以新包为准，导入成功后沿现有重载路径请求输入法重载。
// 不碰网络，按键路径无关；退出码：0 成功，1 读写失败，2 用法错误，3 校验不匹配。

#include "core/platform.h"

#include <algorithm>
#include <cerrno>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <iostream>
#include <iterator>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

#include <pwd.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#ifndef HUIXIN_VERSION
#define HUIXIN_VERSION "0.0.0"
#endif

namespace {

constexpr int kExitOk = 0;
constexpr int kExitFail = 1;
constexpr int kExitUsage = 2;
constexpr int kExitMismatch = 3;

constexpr const char *kManifestName = "manifest.tsv";
constexpr const char *kManifestHeader = "# huixin-custom-manifest v1";
const char *const kTableNames[] = {
    "emoji-user.tsv",
    "symbols-user.tsv",
    "kaomoji-user.tsv",
};

void usage(std::ostream &out) {
    out << "用法: huixin-custom <子命令> [参数]\n"
           "  export [--out <目录>] [--tables-dir <目录>] [--json]\n"
           "                             把三张用户表导出为目录包（默认 ./huixin-custom-<版本>）；\n"
           "                             包内 manifest.tsv 记录格式版本、应用版本、三张表的行数与 sha256\n"
           "  import <包> [--prefer local|new] [--tables-dir <目录>] [--no-reload] [--reload] [--json]\n"
           "                             校验 manifest.tsv 与每张表的 sha256、行数后导入；\n"
           "                             --prefer new（默认）同键以新包为准，--prefer local 保留本地；\n"
           "                             导入后走现有重载路径（显式 --tables-dir 时默认不触发）\n"
           "  --version                  打版本号（配合 --json 输出单行 JSON {\"version\":\"…\"}）\n"
           "  --selftest                 在临时目录里跑内置自检\n"
           "  --tables-dir <目录>        覆盖用户表目录（缺省 $XDG_CONFIG_HOME/huixin）\n"
           "  -h, --help                 显示本帮助\n"
           "退出码: 0 成功，1 读写失败，2 用法错误，3 manifest/sha256 不匹配\n";
}

// ---- SHA-256：只依赖标准库 ----

class Sha256 {
public:
    Sha256() { reset(); }

    void reset() {
        state_[0] = 0x6a09e667;
        state_[1] = 0xbb67ae85;
        state_[2] = 0x3c6ef372;
        state_[3] = 0xa54ff53a;
        state_[4] = 0x510e527f;
        state_[5] = 0x9b05688c;
        state_[6] = 0x1f83d9ab;
        state_[7] = 0x5be0cd19;
        buffered_ = 0;
        length_ = 0;
    }

    void update(const std::string &text) {
        for (const char ch : text) {
            buffer_[buffered_++] = static_cast<std::uint8_t>(ch);
            if (buffered_ == 64) {
                compress();
                buffered_ = 0;
            }
        }
        length_ += text.size();
    }

    std::string hex() {
        const std::uint64_t bits = length_ * 8;
        buffer_[buffered_++] = 0x80;
        if (buffered_ > 56) {
            while (buffered_ < 64) {
                buffer_[buffered_++] = 0;
            }
            compress();
            buffered_ = 0;
        }
        while (buffered_ < 56) {
            buffer_[buffered_++] = 0;
        }
        for (int i = 7; i >= 0; --i) {
            buffer_[buffered_++] = static_cast<std::uint8_t>(bits >> (i * 8));
        }
        compress();
        char out[65];
        for (int i = 0; i < 8; ++i) {
            std::snprintf(out + i * 8, 9, "%08x", state_[i]);
        }
        return out;
    }

private:
    static std::uint32_t rotr(std::uint32_t value, int bits) {
        return (value >> bits) | (value << (32 - bits));
    }

    void compress() {
        static const std::uint32_t k[64] = {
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
        std::uint32_t w[64];
        for (int i = 0; i < 16; ++i) {
            w[i] = (static_cast<std::uint32_t>(buffer_[i * 4]) << 24) |
                   (static_cast<std::uint32_t>(buffer_[i * 4 + 1]) << 16) |
                   (static_cast<std::uint32_t>(buffer_[i * 4 + 2]) << 8) |
                   static_cast<std::uint32_t>(buffer_[i * 4 + 3]);
        }
        for (int i = 16; i < 64; ++i) {
            const std::uint32_t s0 =
                rotr(w[i - 15], 7) ^ rotr(w[i - 15], 18) ^ (w[i - 15] >> 3);
            const std::uint32_t s1 =
                rotr(w[i - 2], 17) ^ rotr(w[i - 2], 19) ^ (w[i - 2] >> 10);
            w[i] = w[i - 16] + s0 + w[i - 7] + s1;
        }
        std::uint32_t a = state_[0];
        std::uint32_t b = state_[1];
        std::uint32_t c = state_[2];
        std::uint32_t d = state_[3];
        std::uint32_t e = state_[4];
        std::uint32_t f = state_[5];
        std::uint32_t g = state_[6];
        std::uint32_t h = state_[7];
        for (int i = 0; i < 64; ++i) {
            const std::uint32_t s1 = rotr(e, 6) ^ rotr(e, 11) ^ rotr(e, 25);
            const std::uint32_t ch = (e & f) ^ (~e & g);
            const std::uint32_t temp1 = h + s1 + ch + k[i] + w[i];
            const std::uint32_t s0 = rotr(a, 2) ^ rotr(a, 13) ^ rotr(a, 22);
            const std::uint32_t maj = (a & b) ^ (a & c) ^ (b & c);
            const std::uint32_t temp2 = s0 + maj;
            h = g;
            g = f;
            f = e;
            e = d + temp1;
            d = c;
            c = b;
            b = a;
            a = temp1 + temp2;
        }
        state_[0] += a;
        state_[1] += b;
        state_[2] += c;
        state_[3] += d;
        state_[4] += e;
        state_[5] += f;
        state_[6] += g;
        state_[7] += h;
    }

    std::uint32_t state_[8];
    std::uint8_t buffer_[64];
    std::size_t buffered_ = 0;
    std::uint64_t length_ = 0;
};

std::string sha256Hex(const std::string &raw) {
    Sha256 hash;
    hash.update(raw);
    return hash.hex();
}

std::string trim(std::string_view text) {
    std::size_t begin = 0;
    std::size_t end = text.size();
    while (begin < end && (text[begin] == ' ' || text[begin] == '\t' ||
                           text[begin] == '\r' || text[begin] == '\n')) {
        ++begin;
    }
    while (end > begin && (text[end - 1] == ' ' || text[end - 1] == '\t' ||
                           text[end - 1] == '\r' || text[end - 1] == '\n')) {
        --end;
    }
    return std::string(text.substr(begin, end - begin));
}

std::vector<std::string> splitLines(std::string_view text) {
    std::vector<std::string> lines;
    std::string::size_type start = 0;
    while (start < text.size()) {
        const auto newline = text.find('\n', start);
        const auto end =
            newline == std::string_view::npos ? text.size() : newline;
        std::string line(text.substr(start, end - start));
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        lines.push_back(std::move(line));
        if (newline == std::string_view::npos) {
            break;
        }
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
            fields.push_back(line.substr(start));
            break;
        }
        fields.push_back(line.substr(start, tab - start));
        start = tab + 1;
    }
    return fields;
}

bool isDataLine(const std::string &line) {
    const std::string t = trim(line);
    return !t.empty() && t.front() != '#';
}

std::size_t countDataLines(std::string_view text) {
    std::size_t count = 0;
    for (const auto &line : splitLines(text)) {
        if (isDataLine(line)) {
            ++count;
        }
    }
    return count;
}

bool isHex64(std::string_view text) {
    if (text.size() != 64) {
        return false;
    }
    for (const char c : text) {
        if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) {
            return false;
        }
    }
    return true;
}

bool parseCount(std::string_view text, std::size_t &out) {
    if (text.empty()) {
        return false;
    }
    std::size_t value = 0;
    for (const char c : text) {
        if (c < '0' || c > '9') {
            return false;
        }
        value = value * 10 + static_cast<std::size_t>(c - '0');
        if (value > 1000000000u) {
            return false;
        }
    }
    out = value;
    return true;
}

std::string jsonEscape(std::string_view text) {
    std::string out;
    for (const char c : text) {
        switch (c) {
        case '\\':
            out += "\\\\";
            break;
        case '"':
            out += "\\\"";
            break;
        case '\n':
            out += "\\n";
            break;
        case '\r':
            out += "\\r";
            break;
        case '\t':
            out += "\\t";
            break;
        default:
            if (static_cast<unsigned char>(c) < 0x20) {
                char buf[8];
                std::snprintf(buf, sizeof(buf), "\\u%04x",
                              static_cast<unsigned int>(
                                  static_cast<unsigned char>(c)));
                out += buf;
            } else {
                out.push_back(c);
            }
        }
    }
    return out;
}

bool readOptional(const std::string &path, std::string &out,
                  std::string &reason) {
    out.clear();
    std::error_code ec;
    const auto status = std::filesystem::symlink_status(path, ec);
    if (ec == std::errc::no_such_file_or_directory) {
        return true;
    }
    if (ec) {
        reason = "读不了: " + path;
        return false;
    }
    if (status.type() == std::filesystem::file_type::not_found) {
        return true;
    }
    if (std::filesystem::is_symlink(status)) {
        reason = "拒绝符号链接: " + path;
        return false;
    }
    if (!std::filesystem::is_regular_file(status)) {
        reason = "不是普通文件: " + path;
        return false;
    }
    std::ifstream input(path, std::ios::in | std::ios::binary);
    if (!input) {
        reason = "读不了: " + path;
        return false;
    }
    out.assign((std::istreambuf_iterator<char>(input)),
               std::istreambuf_iterator<char>());
    if (input.bad()) {
        reason = "读不了: " + path;
        return false;
    }
    return true;
}

bool writeAtomic(const std::string &path, const std::string &content,
                 std::string &reason) {
    const std::filesystem::path target(path);
    std::error_code ec;
    if (!target.parent_path().empty()) {
        std::filesystem::create_directories(target.parent_path(), ec);
        if (ec) {
            reason = "建不了目录: " + target.parent_path().string();
            return false;
        }
    }
    const std::string tmp = path + ".tmp";
    {
        std::ofstream out(tmp, std::ios::out | std::ios::trunc |
                                  std::ios::binary);
        if (!out) {
            reason = "写不进: " + path;
            return false;
        }
        out.write(content.data(), static_cast<std::streamsize>(content.size()));
        out.flush();
        if (!out) {
            out.close();
            std::error_code removeEc;
            std::filesystem::remove(tmp, removeEc);
            reason = "写不进: " + path;
            return false;
        }
    }
    std::filesystem::rename(tmp, path, ec);
    if (ec) {
        std::error_code removeEc;
        std::filesystem::remove(tmp, removeEc);
        reason = "改名失败: " + path;
        return false;
    }
    return true;
}

bool executableOnPath(std::string_view name, std::string_view pathEnv) {
    std::string_view::size_type start = 0;
    for (;;) {
        const auto colon = pathEnv.find(':', start);
        const std::string_view dir =
            colon == std::string_view::npos ? pathEnv.substr(start)
                                            : pathEnv.substr(start, colon - start);
        const std::string full =
            dir.empty() ? std::string(name)
                        : std::string(dir) + "/" + std::string(name);
        struct stat info {};
        if (::stat(full.c_str(), &info) == 0 && S_ISREG(info.st_mode) &&
            ::access(full.c_str(), X_OK) == 0) {
            return true;
        }
        if (colon == std::string_view::npos) {
            return false;
        }
        start = colon + 1;
    }
}

std::vector<std::string> reloadCommand(std::string_view pathEnv) {
    if (executableOnPath("dbus-send", pathEnv)) {
        return {"dbus-send",
                "--session",
                "--type=method_call",
                "--dest=org.fcitx.Fcitx5",
                "/controller",
                "org.fcitx.Fcitx.Controller1.ReloadAddonConfig",
                "string:huixin"};
    }
    if (executableOnPath("fcitx5-remote", pathEnv)) {
        return {"fcitx5-remote", "-r"};
    }
    return {};
}

std::string runReload(bool enabled) {
    if (!enabled) {
        return "skip";
    }
    const char *pathEnv = std::getenv("PATH");
    const auto argv = reloadCommand(pathEnv ? pathEnv : "");
    if (argv.empty()) {
        return "skip";
    }
    std::vector<char *> raw;
    raw.reserve(argv.size() + 1);
    for (const auto &arg : argv) {
        raw.push_back(const_cast<char *>(arg.c_str()));
    }
    raw.push_back(nullptr);
    const pid_t pid = ::fork();
    if (pid < 0) {
        return "fail";
    }
    if (pid == 0) {
        ::execvp(raw[0], raw.data());
        ::_exit(127);
    }
    int status = 0;
    while (::waitpid(pid, &status, 0) < 0) {
        if (errno != EINTR) {
            return "fail";
        }
    }
    if (!WIFEXITED(status) || WEXITSTATUS(status) != 0) {
        return "fail";
    }
    return "ok";
}

std::string resolveTablesDir(const std::string &overrideDir) {
    if (!overrideDir.empty()) {
        return overrideDir;
    }
    return huixin::platform::configDir();
}

struct PackageManifestEntry {
    std::size_t lines = 0;
    std::string sha256;
    bool present = false;
};

struct PackageManifest {
    std::string version;
    std::map<std::string, PackageManifestEntry> entries;
};

bool parseManifest(const std::string &raw, PackageManifest &manifest,
                   std::string &reason) {
    manifest = PackageManifest{};
    const auto lines = splitLines(raw);
    if (lines.empty()) {
        reason = "manifest 为空";
        return false;
    }
    if (trim(lines.front()) != kManifestHeader) {
        reason = "manifest 头行不是 " + std::string(kManifestHeader);
        return false;
    }
    for (std::size_t i = 1; i < lines.size(); ++i) {
        const std::string line = trim(lines[i]);
        if (line.empty() || line.front() == '#') {
            continue;
        }
        const auto fields = splitTabs(line);
        if (fields.size() == 2 && fields[0] == "version") {
            if (manifest.version.empty()) {
                manifest.version = trim(fields[1]);
            }
            continue;
        }
        if (fields.size() != 3) {
            reason = "manifest 行格式不对: " + line;
            return false;
        }
        const std::string name = trim(fields[0]);
        bool known = false;
        for (const char *expected : kTableNames) {
            if (name == expected) {
                known = true;
                break;
            }
        }
        if (!known) {
            reason = "manifest 出现未知表: " + name;
            return false;
        }
        PackageManifestEntry entry;
        entry.present = true;
        std::size_t count = 0;
        if (!parseCount(trim(fields[1]), count)) {
            reason = "manifest 行数不合法: " + name;
            return false;
        }
        entry.lines = count;
        entry.sha256 = trim(fields[2]);
        if (!isHex64(entry.sha256)) {
            reason = "manifest sha256 不合法: " + name;
            return false;
        }
        if (manifest.entries.count(name) != 0) {
            reason = "manifest 表重复: " + name;
            return false;
        }
        manifest.entries[name] = entry;
    }
    if (manifest.version.empty()) {
        reason = "manifest 缺 version 行";
        return false;
    }
    for (const char *name : kTableNames) {
        if (manifest.entries.count(name) == 0) {
            reason = "manifest 缺表: " + std::string(name);
            return false;
        }
    }
    return true;
}

std::string tableKey(const std::string &tableName, const std::string &line) {
    const auto fields = splitTabs(trim(line));
    if (tableName == "kaomoji-user.tsv") {
        if (fields.size() >= 2) {
            const std::string text = trim(fields[1]);
            if (!text.empty()) {
                return text;
            }
        }
        return "raw:" + trim(line);
    }
    if (!fields.empty()) {
        const std::string alias = trim(fields[0]);
        if (!alias.empty()) {
            return alias;
        }
    }
    return "raw:" + trim(line);
}

std::vector<std::string> dataLines(const std::string &tableName,
                                   const std::string &raw) {
    std::vector<std::string> out;
    for (const auto &line : splitLines(raw)) {
        if (!isDataLine(line)) {
            continue;
        }
        out.push_back(trim(line));
    }
    (void)tableName;
    return out;
}

std::vector<std::string> commentLines(const std::string &raw) {
    std::vector<std::string> out;
    for (const auto &line : splitLines(raw)) {
        const std::string t = trim(line);
        if (!t.empty() && t.front() == '#') {
            out.push_back(t);
        }
    }
    return out;
}

/// 把新表合并进本地表；本地没有数据行时直接采用新文件原始字节，保证往返一致。
std::string mergeTable(const std::string &tableName, const std::string &local,
                       const std::string &incoming, bool preferLocal) {
    const auto localLines = dataLines(tableName, local);
    if (local.empty()) {
        return incoming;
    }
    if (localLines.empty()) {
        std::string out;
        for (const auto &comment : commentLines(local)) {
            out += comment;
            out += '\n';
        }
        out += incoming;
        return out;
    }
    const auto newLines = dataLines(tableName, incoming);
    std::string out;
    for (const auto &comment : commentLines(local)) {
        out += comment;
        out += '\n';
    }
    if (preferLocal) {
        std::set<std::string> localKeys;
        for (const auto &line : localLines) {
            out += line;
            out += '\n';
            localKeys.insert(tableKey(tableName, line));
        }
        std::set<std::string> emitted;
        for (const auto &line : newLines) {
            const std::string key = tableKey(tableName, line);
            if (localKeys.count(key) != 0 || !emitted.insert(key).second) {
                continue;
            }
            out += line;
            out += '\n';
        }
        return out;
    }
    std::map<std::string, std::string> newByKey;
    std::vector<std::string> newOrder;
    for (const auto &line : newLines) {
        const std::string key = tableKey(tableName, line);
        if (newByKey.count(key) == 0) {
            newOrder.push_back(key);
        }
        newByKey[key] = line;
    }
    std::set<std::string> emitted;
    for (const auto &key : newOrder) {
        out += newByKey[key];
        out += '\n';
        emitted.insert(key);
    }
    for (const auto &line : localLines) {
        const std::string key = tableKey(tableName, line);
        if (newByKey.count(key) != 0 || !emitted.insert(key).second) {
            continue;
        }
        out += line;
        out += '\n';
    }
    return out;
}

struct ExportResult {
    std::string outDir;
    std::size_t rows[3] = {0, 0, 0};
    bool ok = false;
};

bool exportPackage(const std::string &tablesDir, const std::string &outDir,
                   bool explicitTablesDir, ExportResult &result,
                   std::string &reason) {
    if (tablesDir.empty()) {
        reason = "找不到用户表目录，请给 --tables-dir";
        return false;
    }
    if (outDir.empty()) {
        reason = "导出目录为空";
        return false;
    }
    std::string raw[3];
    std::string manifest = std::string(kManifestHeader) + "\n";
    manifest += "version\t" + std::string(HUIXIN_VERSION) + "\n";
    for (std::size_t i = 0; i < 3; ++i) {
        const std::string path =
            (std::filesystem::path(tablesDir) / kTableNames[i]).string();
        if (!readOptional(path, raw[i], reason)) {
            return false;
        }
        const std::size_t lines = countDataLines(raw[i]);
        result.rows[i] = lines;
        manifest += std::string(kTableNames[i]) + "\t" +
            std::to_string(lines) + "\t" + sha256Hex(raw[i]) + "\n";
    }
    std::error_code ec;
    const std::filesystem::path out(outDir);
    const auto status = std::filesystem::symlink_status(out, ec);
    if (ec && ec != std::errc::no_such_file_or_directory) {
        reason = "读不了导出目录: " + outDir;
        return false;
    }
    const bool existed = !ec && status.type() != std::filesystem::file_type::not_found;
    if (existed) {
        if (std::filesystem::is_symlink(status) ||
            !std::filesystem::is_directory(status)) {
            reason = "导出目标不是目录: " + outDir;
            return false;
        }
        if (!std::filesystem::is_empty(out, ec) || ec) {
            reason = "导出目录非空: " + outDir;
            return false;
        }
    } else {
        std::filesystem::create_directories(out, ec);
        if (ec) {
            reason = "建不了导出目录: " + outDir;
            return false;
        }
    }
    bool writeOk = true;
    for (std::size_t i = 0; i < 3 && writeOk; ++i) {
        const std::string path = (out / kTableNames[i]).string();
        writeOk = writeAtomic(path, raw[i], reason);
    }
    if (writeOk) {
        writeOk = writeAtomic((out / kManifestName).string(), manifest, reason);
    }
    if (!writeOk) {
        std::error_code removeEc;
        if (!existed) {
            std::filesystem::remove_all(out, removeEc);
        }
        return false;
    }
    (void)explicitTablesDir;
    result.outDir = outDir;
    result.ok = true;
    return true;
}

struct ImportResult {
    std::string tablesDir;
    std::size_t rows[3] = {0, 0, 0};
    bool changed[3] = {false, false, false};
    std::string reload = "skip";
    bool ok = false;
};

bool defaultUserLocation() {
    const char *xdgConfig = std::getenv("XDG_CONFIG_HOME");
    if (xdgConfig != nullptr && *xdgConfig != '\0') {
        return false;
    }
    const char *home = std::getenv("HOME");
    const struct passwd *pw = ::getpwuid(::getuid());
    if (home == nullptr || *home == '\0' || pw == nullptr ||
        pw->pw_dir == nullptr) {
        return false;
    }
    return std::strcmp(home, pw->pw_dir) == 0;
}

bool importPackage(const std::string &pkgDir, const std::string &tablesDir,
                   bool preferLocal, bool allowReload, bool explicitTablesDir,
                   ImportResult &result, std::string &reason,
                   bool forceReload = false) {
    if (tablesDir.empty()) {
        reason = "找不到用户表目录，请给 --tables-dir";
        return false;
    }
    if (pkgDir.empty()) {
        reason = "包目录为空";
        return false;
    }
    std::string manifestRaw;
    if (!readOptional((std::filesystem::path(pkgDir) / kManifestName).string(),
                      manifestRaw, reason)) {
        return false;
    }
    if (manifestRaw.empty()) {
        reason = "包缺 manifest.tsv: " + pkgDir;
        return false;
    }
    PackageManifest manifest;
    if (!parseManifest(manifestRaw, manifest, reason)) {
        return false;
    }
    std::string raw[3];
    for (std::size_t i = 0; i < 3; ++i) {
        const std::string path =
            (std::filesystem::path(pkgDir) / kTableNames[i]).string();
        if (!readOptional(path, raw[i], reason)) {
            return false;
        }
        const auto it = manifest.entries.find(kTableNames[i]);
        if (it == manifest.entries.end() || !it->second.present) {
            reason = "manifest 缺表: " + std::string(kTableNames[i]);
            return false;
        }
        const std::string actualSha = sha256Hex(raw[i]);
        if (actualSha != it->second.sha256) {
            reason = "sha256 不匹配: " + std::string(kTableNames[i]);
            return false;
        }
        const std::size_t actualLines = countDataLines(raw[i]);
        if (actualLines != it->second.lines) {
            reason = "行数不匹配: " + std::string(kTableNames[i]);
            return false;
        }
    }

    // 校验全部通过后才写盘。
    for (std::size_t i = 0; i < 3; ++i) {
        const std::string localPath =
            (std::filesystem::path(tablesDir) / kTableNames[i]).string();
        std::string local;
        if (!readOptional(localPath, local, reason)) {
            return false;
        }
        const std::string merged =
            mergeTable(kTableNames[i], local, raw[i], preferLocal);
        if (merged != local) {
            if (!writeAtomic(localPath, merged, reason)) {
                return false;
            }
            result.changed[i] = true;
        }
        result.rows[i] = countDataLines(merged);
    }
    result.tablesDir = tablesDir;
    result.ok = true;
    const bool autoReload = allowReload &&
        (forceReload || (!explicitTablesDir && defaultUserLocation()));
    result.reload = runReload(autoReload);
    return true;
}

struct Harness {
    int total = 0;
    int pass = 0;
    int fail = 0;

    void check(const std::string &name, bool ok,
               const std::string &detail = {}) {
        ++total;
        if (ok) {
            ++pass;
            std::cout << "PASS\t" << name;
        } else {
            ++fail;
            std::cout << "FAIL\t" << name;
        }
        if (!detail.empty()) {
            std::cout << '\t' << detail;
        }
        std::cout << '\n';
    }
};

bool writeText(const std::string &path, const std::string &content) {
    std::string reason;
    return writeAtomic(path, content, reason);
}

std::string readText(const std::string &path) {
    std::string out;
    std::string reason;
    if (!readOptional(path, out, reason)) {
        return {};
    }
    return out;
}

int selftest() {
    std::error_code ec;
    const auto tempBase = std::filesystem::temp_directory_path(ec);
    if (ec) {
        std::cerr << "拿不到临时目录\n";
        return kExitFail;
    }
    std::string tmpl = (tempBase / "huixin-custom-selftest-XXXXXX").string();
    std::vector<char> buffer(tmpl.begin(), tmpl.end());
    buffer.push_back('\0');
    if (::mkdtemp(buffer.data()) == nullptr) {
        std::cerr << "建不了临时目录: " << std::strerror(errno) << '\n';
        return kExitFail;
    }
    const std::string work(buffer.data());
    Harness harness;

    // 1. SHA-256 已知向量
    {
        const std::string emptySha = sha256Hex("");
        const std::string abcSha = sha256Hex("abc");
        const bool ok =
            emptySha ==
                "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855" &&
            abcSha ==
                "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad";
        harness.check("sha256 已知向量", ok, emptySha + " " + abcSha);
    }

    const std::string srcDir = work + "/tables-src";
    const std::string pkgDir = work + "/package";
    const std::string emojiRaw = "# 表情用户表\nwx\t😊\t微笑\nxy\t😄\t大笑\n";
    const std::string symbolsRaw = "s1\t， 。 ？\t标点\n";
    const std::string kaomojiRaw = "开心\t(＾▽＾)\n生气\t(╯°□°）╯\n";
    const bool fixtureOk =
        writeText(srcDir + "/emoji-user.tsv", emojiRaw) &&
        writeText(srcDir + "/symbols-user.tsv", symbolsRaw) &&
        writeText(srcDir + "/kaomoji-user.tsv", kaomojiRaw);
    ExportResult exported;
    std::string reason;
    const bool exportOk = fixtureOk &&
        exportPackage(srcDir, pkgDir, true, exported, reason);
    std::string manifest;
    {
        reason.clear();
        const std::string mpath = pkgDir + "/" + kManifestName;
        std::string mread;
        const bool readOk = readOptional(mpath, mread, reason);
        manifest = mread;
        const bool manifestOk = readOk &&
            manifest.find(std::string(kManifestHeader) + "\n") == 0 &&
            manifest.find("version\t" + std::string(HUIXIN_VERSION) + "\n") !=
                std::string::npos &&
            manifest.find("emoji-user.tsv\t2\t") != std::string::npos &&
            manifest.find("symbols-user.tsv\t1\t") != std::string::npos &&
            manifest.find("kaomoji-user.tsv\t2\t") != std::string::npos;
        harness.check(
            "export 生成目录包与 manifest",
            exportOk && manifestOk && exported.rows[0] == 2 &&
                exported.rows[1] == 1 && exported.rows[2] == 2,
            "out=" + pkgDir + " rows=" + std::to_string(exported.rows[0]) +
                "/" + std::to_string(exported.rows[1]) + "/" +
                std::to_string(exported.rows[2]) + " reason=" + reason);
    }

    // 2. 导出 → 清空 → 导入，行数与内容逐字节一致
    {
        const std::string dstDir = work + "/tables-clear";
        writeText(dstDir + "/emoji-user.tsv", emojiRaw);
        writeText(dstDir + "/symbols-user.tsv", symbolsRaw);
        writeText(dstDir + "/kaomoji-user.tsv", kaomojiRaw);
        std::error_code clearEc;
        std::filesystem::remove_all(dstDir, clearEc);
        ImportResult imported;
        reason.clear();
        const bool importOk = importPackage(pkgDir, dstDir, false, false,
                                            true, imported, reason);
        const bool contentOk =
            readText(dstDir + "/emoji-user.tsv") == emojiRaw &&
            readText(dstDir + "/symbols-user.tsv") == symbolsRaw &&
            readText(dstDir + "/kaomoji-user.tsv") == kaomojiRaw &&
            countDataLines(readText(dstDir + "/emoji-user.tsv")) == 2 &&
            countDataLines(readText(dstDir + "/symbols-user.tsv")) == 1 &&
            countDataLines(readText(dstDir + "/kaomoji-user.tsv")) == 2;
        harness.check(
            "导出清空导入往返一致", importOk && contentOk &&
                imported.rows[0] == 2 && imported.rows[1] == 1 &&
                imported.rows[2] == 2,
            "rows=" + std::to_string(imported.rows[0]) + "/" +
                std::to_string(imported.rows[1]) + "/" +
                std::to_string(imported.rows[2]) + " same=" +
                (contentOk ? "1" : "0") + " reason=" + reason);
    }

    // 3. 冲突策略：默认新包覆盖同键并保留本地独有条目；--prefer local 保本地
    {
        const std::string mergeDir = work + "/tables-merge";
        writeText(mergeDir + "/emoji-user.tsv",
                  "wx\t😐\t本地改\nlocal\t🦊\t本地独有\n");
        writeText(mergeDir + "/symbols-user.tsv", symbolsRaw);
        writeText(mergeDir + "/kaomoji-user.tsv", kaomojiRaw);
        ImportResult newResult;
        reason.clear();
        const bool newOk = importPackage(pkgDir, mergeDir, false, false,
                                         true, newResult, reason);
        const std::string emojiAfterNew =
            readText(mergeDir + "/emoji-user.tsv");
        const std::string kaomojiAfterNew =
            readText(mergeDir + "/kaomoji-user.tsv");
        const bool newContentOk =
            emojiAfterNew.find("wx\t😊\t微笑\n") != std::string::npos &&
            emojiAfterNew.find("wx\t😐\t本地改") == std::string::npos &&
            emojiAfterNew.find("local\t🦊\t本地独有\n") != std::string::npos;
        const std::string localDir = work + "/tables-local";
        writeText(localDir + "/emoji-user.tsv",
                  "wx\t😐\t本地改\nlocal\t🦊\t本地独有\n");
        writeText(localDir + "/symbols-user.tsv", symbolsRaw);
        writeText(localDir + "/kaomoji-user.tsv", kaomojiRaw);
        ImportResult localResult;
        reason.clear();
        const bool localOk = importPackage(pkgDir, localDir, true, false,
                                           true, localResult, reason);
        const std::string emojiAfterLocal =
            readText(localDir + "/emoji-user.tsv");
        const bool localContentOk =
            emojiAfterLocal.find("wx\t😐\t本地改\n") != std::string::npos &&
            emojiAfterLocal.find("wx\t😊\t微笑") == std::string::npos &&
            emojiAfterLocal.find("local\t🦊\t本地独有\n") != std::string::npos &&
            readText(localDir + "/kaomoji-user.tsv") == kaomojiRaw;
        harness.check("import 冲突策略 prefer=new/local",
                      newOk && newContentOk && localOk && localContentOk,
                      "new=" + std::string(newContentOk ? "ok" : "bad") +
                          " local=" +
                          std::string(localContentOk ? "ok" : "bad") +
                          " reason=" + reason);
    }

    // 4. sha256 不匹配时拒绝，不改目标文件
    {
        const std::string badPkg = work + "/package-bad-sha";
        std::error_code copyEc;
        std::filesystem::copy(pkgDir, badPkg, copyEc);
        std::string tampered = readText(badPkg + "/emoji-user.tsv");
        tampered += "evil\t😈\t篡改\n";
        const bool tamperWrite = writeText(badPkg + "/emoji-user.tsv", tampered);
        const std::string targetDir = work + "/tables-reject";
        writeText(targetDir + "/emoji-user.tsv", "keep\t🦄\t保留\n");
        ImportResult rejected;
        reason.clear();
        const bool importOk = importPackage(badPkg, targetDir, false, false,
                                            true, rejected, reason);
        const bool targetUnchanged =
            readText(targetDir + "/emoji-user.tsv") == "keep\t🦄\t保留\n" &&
            readText(targetDir + "/symbols-user.tsv").empty() &&
            readText(targetDir + "/kaomoji-user.tsv").empty();
        harness.check("sha256 不匹配时拒绝",
                      !copyEc && tamperWrite && !importOk && targetUnchanged &&
                          reason.find("sha256 不匹配") != std::string::npos,
                      "reason=" + reason + " unchanged=" +
                          (targetUnchanged ? "1" : "0"));
    }

    // 5. manifest 缺表/坏头拒绝
    {
        const std::string badPkg = work + "/package-bad-manifest";
        std::error_code copyEc;
        std::filesystem::copy(pkgDir, badPkg, copyEc);
        writeText(badPkg + "/" + kManifestName, "# wrong header\n");
        ImportResult rejected;
        reason.clear();
        const bool importOk = importPackage(badPkg, work + "/tables-bad",
                                            false, false, true, rejected,
                                            reason);
        harness.check("manifest 不合法时拒绝",
                      !copyEc && !importOk && !reason.empty(),
                      "reason=" + reason);
    }

    std::error_code removeEc;
    std::filesystem::remove_all(work, removeEc);
    std::cout << "total=" << harness.total << " pass=" << harness.pass
              << " fail=" << harness.fail << '\n';
    return harness.fail == 0 ? kExitOk : kExitFail;
}

struct ImportOptions {
    std::string packageDir;
    std::string tablesDir;
    bool explicitTablesDir = false;
    bool preferLocal = false;
    bool noReload = false;
    bool forceReload = false;
    bool json = false;
};

} // namespace

int main(int argc, char **argv) {
    bool hasVersion = false;
    bool hasJson = false;
    bool hasSelftest = false;
    bool hasHelp = false;
    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        if (arg == "--version") {
            hasVersion = true;
        } else if (arg == "--json") {
            hasJson = true;
        } else if (arg == "--selftest") {
            hasSelftest = true;
        } else if (arg == "--help" || arg == "-h") {
            hasHelp = true;
        }
    }
    if (hasVersion) {
        if (hasJson) {
            std::cout << "{\"version\":\"" << HUIXIN_VERSION << "\"}\n";
        } else {
            std::cout << "huixin-custom " << HUIXIN_VERSION << '\n';
        }
        return kExitOk;
    }
    if (argc < 2) {
        usage(std::cerr);
        return kExitUsage;
    }
    if (hasHelp) {
        usage(std::cout);
        return kExitOk;
    }
    if (hasSelftest) {
        if (argc != 2) {
            usage(std::cerr);
            return kExitUsage;
        }
        return selftest();
    }
    const std::string command = argv[1];
    if (command == "export") {
        std::string outDir;
        std::string tablesDir;
        bool explicitTablesDir = false;
        bool json = false;
        for (int i = 2; i < argc; ++i) {
            const std::string arg = argv[i];
            if (arg == "--out") {
                if (i + 1 >= argc) {
                    usage(std::cerr);
                    return kExitUsage;
                }
                outDir = argv[++i];
            } else if (arg.rfind("--out=", 0) == 0) {
                outDir = arg.substr(6);
            } else if (arg == "--tables-dir") {
                if (i + 1 >= argc) {
                    usage(std::cerr);
                    return kExitUsage;
                }
                tablesDir = argv[++i];
                explicitTablesDir = true;
            } else if (arg.rfind("--tables-dir=", 0) == 0) {
                tablesDir = arg.substr(13);
                explicitTablesDir = true;
            } else if (arg == "--json") {
                json = true;
            } else {
                usage(std::cerr);
                return kExitUsage;
            }
        }
        if (outDir.empty()) {
            outDir = std::string("./huixin-custom-") + HUIXIN_VERSION;
        }
        if (!explicitTablesDir) {
            tablesDir = resolveTablesDir({});
        }
        ExportResult result;
        std::string reason;
        if (!exportPackage(tablesDir, outDir, explicitTablesDir, result,
                           reason)) {
            std::cerr << "error=" << reason << '\n';
            return kExitFail;
        }
        if (json) {
            std::cout << "{\"ok\":true,\"dir\":\""
                      << jsonEscape(result.outDir) << "\",\"version\":\""
                      << HUIXIN_VERSION << "\",\"emoji\":"
                      << result.rows[0] << ",\"symbols\":" << result.rows[1]
                      << ",\"kaomoji\":" << result.rows[2] << ",\"total\":"
                      << (result.rows[0] + result.rows[1] + result.rows[2])
                      << "}\n";
        } else {
            std::cout << "exported=3 emoji=" << result.rows[0]
                      << " symbols=" << result.rows[1]
                      << " kaomoji=" << result.rows[2]
                      << " total="
                      << (result.rows[0] + result.rows[1] + result.rows[2])
                      << " dir=" << result.outDir << " version="
                      << HUIXIN_VERSION << '\n';
        }
        return kExitOk;
    }
    if (command == "import") {
        ImportOptions opts;
        bool havePackage = false;
        for (int i = 2; i < argc; ++i) {
            const std::string arg = argv[i];
            if (arg == "--prefer") {
                if (i + 1 >= argc) {
                    usage(std::cerr);
                    return kExitUsage;
                }
                const std::string value = argv[++i];
                if (value == "local") {
                    opts.preferLocal = true;
                } else if (value == "new") {
                    opts.preferLocal = false;
                } else {
                    usage(std::cerr);
                    return kExitUsage;
                }
            } else if (arg.rfind("--prefer=", 0) == 0) {
                const std::string value = arg.substr(9);
                if (value == "local") {
                    opts.preferLocal = true;
                } else if (value == "new") {
                    opts.preferLocal = false;
                } else {
                    usage(std::cerr);
                    return kExitUsage;
                }
            } else if (arg == "--tables-dir") {
                if (i + 1 >= argc) {
                    usage(std::cerr);
                    return kExitUsage;
                }
                opts.tablesDir = argv[++i];
                opts.explicitTablesDir = true;
            } else if (arg.rfind("--tables-dir=", 0) == 0) {
                opts.tablesDir = arg.substr(13);
                opts.explicitTablesDir = true;
            } else if (arg == "--no-reload") {
                opts.noReload = true;
            } else if (arg == "--reload") {
                opts.forceReload = true;
            } else if (arg == "--json") {
                opts.json = true;
            } else if (arg.empty() || arg[0] == '-') {
                usage(std::cerr);
                return kExitUsage;
            } else if (havePackage) {
                usage(std::cerr);
                return kExitUsage;
            } else {
                opts.packageDir = arg;
                havePackage = true;
            }
        }
        if (!havePackage) {
            usage(std::cerr);
            return kExitUsage;
        }
        if (!opts.explicitTablesDir) {
            opts.tablesDir = resolveTablesDir({});
        }
        const bool allowReload = !opts.noReload;
        ImportResult result;
        std::string reason;
        if (!importPackage(opts.packageDir, opts.tablesDir,
                           opts.preferLocal, allowReload,
                           opts.explicitTablesDir, result, reason,
                           opts.forceReload)) {
            std::cerr << "error=" << reason << '\n';
            const bool manifestProblem =
                reason.find("sha256") != std::string::npos ||
                reason.find("manifest") != std::string::npos ||
                reason.find("行数") != std::string::npos;
            return manifestProblem ? kExitMismatch : kExitFail;
        }
        if (result.reload == "fail") {
            std::cerr << "warning=重载命令执行失败；请重启输入法\n";
        }
        if (opts.json) {
            std::cout << "{\"ok\":true,\"imported\":3,\"emoji\":"
                      << result.rows[0] << ",\"symbols\":" << result.rows[1]
                      << ",\"kaomoji\":" << result.rows[2] << ",\"total\":"
                      << (result.rows[0] + result.rows[1] + result.rows[2])
                      << ",\"prefer\":\""
                      << (opts.preferLocal ? "local" : "new")
                      << "\",\"dir\":\"" << jsonEscape(result.tablesDir)
                      << "\",\"reload\":\"" << result.reload << "\"}\n";
        } else {
            std::cout << "imported=3 emoji=" << result.rows[0]
                      << " symbols=" << result.rows[1]
                      << " kaomoji=" << result.rows[2] << " total="
                      << (result.rows[0] + result.rows[1] + result.rows[2])
                      << " prefer=" << (opts.preferLocal ? "local" : "new")
                      << " dir=" << result.tablesDir << " reload="
                      << result.reload << '\n';
        }
        return kExitOk;
    }
    usage(std::cerr);
    return kExitUsage;
}
