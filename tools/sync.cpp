// huixin-sync：学习权重导出、配对码与校验拉取。
// code <导出文件> 算整份文件原始字节的 SHA-256 与 6 位配对码；
// pack <导出文件> [--data-dir <根>] 从数据根导出并给出配对码；
// bundle <导出文件> [--data-dir <根>] 把权重、用户词库与敲错表打成一个包；
// unbundle <导出文件> --code <6位> [--data-dir <根>] 验码后整份导入；
// pull <导出文件> --code <6位> [--data-dir <根>] 验码后才导入。
// 不建 socket、不调网络接口。
// 退出码：0 成功，1 读写失败，2 用法错误或头行不对，3 配对码不匹配。

#include "core/global_learner.h"
#include "core/platform.h"

#include <algorithm>
#include <cerrno>
#include <chrono>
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
#include <sys/wait.h>
#include <system_error>
#include <utility>
#include <vector>

namespace {

constexpr int kExitOk = 0;
constexpr int kExitFail = 1;
constexpr int kExitUsage = 2;
constexpr int kExitMismatch = 3;

/// 学习权重导出文件的头行，与 huixin-settings learn export 一致。
constexpr const char *kWeightsHeader = "# huixin-weights v1";
/// 整份学习数据包的头行与三段段名，顺序固定：weights、userdict、typos。
constexpr const char *kBundleHeader = "# huixin-bundle v1";
constexpr const char *kWeightsSection = "## weights";
constexpr const char *kUserdictSection = "## userdict";
constexpr const char *kTyposSection = "## typos";
constexpr const char *kEmojiUserSection = "## emoji_user";
constexpr const char *kSymbolsUserSection = "## symbols_user";
constexpr const char *kKaomojiUserSection = "## kaomoji_user";
constexpr const char *kCustomTableNames[] = {
    "emoji-user.tsv", "symbols-user.tsv", "kaomoji-user.tsv"};

void usage(std::ostream &out) {
    out << "用法: huixin-sync <子命令> [参数]\n"
           "  --version                  打版本号（配合 --json 输出单行 JSON {\"version\":\"…\"}）\n"
           "  --json                     配合 --version 输出单行 JSON；各子命令的 --json 见下\n"
           "  --selftest                 在临时目录里跑内置自检\n"
           "  code <导出文件> [--json]   算整份文件原始字节的配对码与 SHA-256；--json 输出单行 JSON\n"
           "  pack <导出文件> [--from-backup <配对码>|latest] [--json] [--data-dir <根>] [--verify]\n"
           "                             从数据根导出权重并给出配对码与摘要；--from-backup 从指定快照或修改时间最新一份的 weights.tsv 导出权重；--verify 仅快照模式：写文件前按快照内三份表重算配对码并与目录名比较，不一致退 3、不写盘；--json 输出单行 JSON\n"
           "  bundle <导出文件> [--from-backup <配对码>|latest] [--json] [--data-dir <根>] [--tables-dir <目录>] [--verify]\n"
           "                             从数据根导出权重、用户词库、敲错表与三张自定义用户表；--from-backup 从指定快照导出而不是当前学习表；latest 取修改时间最新一份快照；--verify 仅快照模式：输出/写文件前按快照内三份表重算配对码并与目录名比较，不一致退 3、不写盘；--json 输出单行 JSON\n"
           "  pull <导出文件> --code <6位> | --from-backup <配对码>|latest [--json] [--data-dir <根>] [--tables-dir <目录>] [--backup] [--keep <N>] [--quiet] [--verify]\n"
           "                             验配对码后把权重合并进数据根；--from-backup 直接从指定快照或修改时间最新一份合并权重，不读导出文件、默认不校验快照码；--verify 仅快照模式：导入前按快照内三份表重算配对码并与目录名比较，不一致退 3、不写盘；--backup 导入前先给当前学习表打一份快照（新码取当前表，不写源快照），输出 backup= 行/键；--keep 仅与 --backup 同用：打完备份后只留最近 N 份（含新备份）；--json 输出单行 JSON；--quiet 配合 --backup：文本只输出一行汇总（added=… merged=… bad=… backup=… …）\n"
           "  unbundle <导出文件> --code <6位> | --from-backup <配对码>|latest [--json] [--data-dir <根>] [--tables-dir <目录>] [--backup] [--keep <N>] [--quiet] [--verify]\n"
           "                             验配对码后合并权重并追加用户词库、敲错表与三张自定义用户表；--from-backup 直接从指定快照或修改时间最新一份整份导入，不读导出文件、默认不校验快照码；--verify 仅快照模式：导入前按快照内三份表重算配对码并与目录名比较，不一致退 3、不写盘；--backup 导入前先给当前学习表打一份快照（新码取当前表，不写源快照），输出 backup= 行/键；--keep 仅与 --backup 同用：打完备份后只留最近 N 份（含新备份）；--json 输出单行 JSON；--quiet 配合 --backup：文本只输出一行汇总（weights_added=… weights_merged=… weights_bad=… userdict_added=… typos_added=… backup=… …）\n"
           "  diff [<导出文件> --code <6位> | --from-backup <配对码>|latest] [--json] [--data-dir <根>] [--list] [--quiet] [--verify]\n"
           "                             验配对码后预览会新增/变化多少条，只读不写盘；--from-backup 直接对照指定快照或修改时间最新一份，不读导出文件、不校验快照码；--verify 仅快照模式：输出/写文件前按快照内三份表重算配对码并与目录名比较，不一致退 3、不写盘；--list 逐条列出明细；--json 输出单行 JSON；--list 与 --json 可同用：JSON 在六个计数键后追加 items 数组（逐条明细，顺序与文本 --list 一致）；--quiet 配合 --list：文本只保留计数行、JSON 省略 items 数组\n"
           "  backup [--json] [--dry-run] [--keep <N>] [--quiet] [--data-dir <根>]\n"
           "                             给当前三份学习表打一份快照到 learning/backups/<配对码>/；--dry-run 只预览不写盘；--keep 打完快照后只留最近 N 份（含新快照）；--json 输出单行 JSON；--quiet 配合 --keep：文本只输出一行汇总（code=… files=… bytes=… kept=… removed=…）\n"
           "  backups [--detail] [--json] [--quiet] [--data-dir <根>]\n"
           "                             列出 learning/backups/ 下的快照配对码（字典序）；--detail 逐份列出快照内 weights.tsv / userdict.txt / typos.tsv 的存在份数与总字节；--quiet 只输出汇总（文本一行 backups=… latest=…，JSON 省略 codes 数组，带 --detail 时也不带 items 数组）；--json 输出单行 JSON\n"
           "  restore [<配对码> | --latest] [--json] [--dry-run] [--verify] [--backup] [--exact] [--keep <N>] [--data-dir <根>]\n"
           "                             把该快照里的学习表原样复制回数据根；--latest 不带码时取修改时间最新一份；--dry-run 只预览不写盘；--verify 还原前按快照内三份表重算配对码，不匹配退 3 不写盘；--backup 覆盖前先给当前学习表打快照；--exact 把快照里没有的学习表从数据根删掉；--keep 仅与 --backup 同用：还原前打完备份后只留最近 N 份（含新备份）；--json 输出单行 JSON\n"
           "  verify [<配对码> | --latest | --all] [--json] [--quiet] [--data-dir <根>]\n"
           "                             只读校验快照内容与配对码是否一致（按备份内三份表重算码）；--latest 取最新一份；--all 逐份校验全部快照并汇总（任一不匹配退 3）；--quiet 仅与 --all 同用：只输出汇总（文本一行 snapshots=… ok=… bad=…，JSON 省略 results 数组）；--json 输出单行 JSON\n"
           "  prune [--json] [--keep <N>] [--dry-run] [--quiet] [--data-dir <根>]\n"
           "                             按快照修改时间只留最近 N 份快照（默认 3），其余删除；--dry-run 只预览不删；--quiet 只输出汇总（文本一行 kept=… removed=…，JSON 用 removed_count 计数替代 removed 数组）；--json 输出单行 JSON\n"
           "  status [--json] [--strict] [--quiet] [--data-dir <根>]\n"
           "                             只读汇总权重、抑制、用户词库、敲错表条数与快照数，并校验最新快照配对码（latest_ok）；--json 输出单行 JSON；--strict 在 latest_ok 为假时退 3（输出照常不变）；--quiet 只输出汇总（文本一行 weights=… suppressions=… userdict=… typos=… backups=… latest=… latest_ok=0|1）\n"
           "  --data-dir <目录>          覆盖默认数据根（缺省平台数据目录）\n"
           "退出码: 0 成功，1 读写失败，2 用法错误或头行不对，3 配对码不匹配\n";
}

// ---- SHA-256：只依赖标准库，不 shell 出去调外部命令 ----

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

enum class LoadStatus { Ok, IoError, BadHeader };

/// 整份读入原始字节，再按 learnImport 同口径校验头行（去 BOM、容忍行尾 \r）。
/// raw 保持原始字节不动；body 是头行之后的内容。
LoadStatus loadExport(const std::string &file, std::string &raw,
                      std::string &body, std::string &reason,
                      std::initializer_list<std::string_view> headers) {
    std::error_code existsEc;
    if (!std::filesystem::exists(file, existsEc)) {
        reason = "文件不存在: " + file;
        return LoadStatus::IoError;
    }
    std::ifstream input(file, std::ios::in | std::ios::binary);
    if (!input) {
        reason = "读不了: " + file;
        return LoadStatus::IoError;
    }
    raw.assign((std::istreambuf_iterator<char>(input)),
               std::istreambuf_iterator<char>());
    if (input.bad()) {
        reason = "读不了: " + file;
        return LoadStatus::IoError;
    }
    std::string_view text = raw;
    if (text.rfind("\xEF\xBB\xBF", 0) == 0) {
        text.remove_prefix(3);
    }
    const auto newline = text.find('\n');
    std::string_view header =
        newline == std::string_view::npos ? text : text.substr(0, newline);
    if (!header.empty() && header.back() == '\r') {
        header.remove_suffix(1);
    }
    bool headerOk = false;
    for (const auto accepted : headers) {
        if (header == accepted) {
            headerOk = true;
            break;
        }
    }
    if (!headerOk) {
        reason = "头行不是 ";
        bool firstHeader = true;
        for (const auto accepted : headers) {
            if (!firstHeader) {
                reason += " 或 ";
            }
            reason += accepted;
            firstHeader = false;
        }
        reason += ": " + file;
        return LoadStatus::BadHeader;
    }
    const auto bodyStart = newline == std::string_view::npos ? text.size()
                                                             : newline + 1;
    body.assign(text.substr(bodyStart));
    return LoadStatus::Ok;
}

struct PackageDigest {
    std::string sha256;
    std::string code;
};

/// 配对码与 code 子命令共用的唯一算法：整份原始字节的 SHA-256，
/// 前 4 字节大端 uint32 对 1000000 取模，左补 0 成 6 位。
PackageDigest digestOf(const std::string &raw) {
    Sha256 hash;
    hash.update(raw);
    PackageDigest result;
    result.sha256 = hash.hex();
    std::uint32_t head = 0;
    for (int i = 0; i < 8; ++i) {
        const char ch = result.sha256[i];
        const std::uint32_t nibble = (ch >= '0' && ch <= '9')
                                         ? static_cast<std::uint32_t>(ch - '0')
                                         : static_cast<std::uint32_t>(ch - 'a' + 10);
        head = (head << 4) | nibble;
    }
    char buffer[8];
    std::snprintf(buffer, sizeof(buffer), "%06u", head % 1000000u);
    result.code = buffer;
    return result;
}

bool isSixDigits(std::string_view text) {
    if (text.size() != 6) {
        return false;
    }
    for (const char ch : text) {
        if (ch < '0' || ch > '9') {
            return false;
        }
    }
    return true;
}

int runCode(const std::string &file, bool json, std::ostream &out,
            std::ostream &err) {
    std::string raw;
    std::string body;
    std::string reason;
    switch (loadExport(file, raw, body, reason,
                       {kWeightsHeader, kBundleHeader})) {
        case LoadStatus::IoError:
            err << reason << '\n';
            return kExitFail;
        case LoadStatus::BadHeader:
            err << reason << '\n';
            return kExitUsage;
        case LoadStatus::Ok:
            break;
    }
    const PackageDigest digest = digestOf(raw);
    if (json) {
        out << "{\"code\":\"" << digest.code << "\",\"sha256\":\""
            << digest.sha256 << "\",\"bytes\":" << raw.size() << "}\n";
    } else {
        out << "code=" << digest.code << " sha256=" << digest.sha256
            << " bytes=" << raw.size() << '\n';
    }
    return kExitOk;
}

std::string resolveRoot(const std::string &dataDir, bool hasDataDir,
                        std::ostream &err) {
    const std::string root = hasDataDir ? dataDir : huixin::platform::dataDir();
    if (root.empty()) {
        err << "找不到数据目录：给 --data-dir\n";
        return {};
    }
    return root;
}

/// 打开数据根的学习表并导入一段权重正文；pull 与 unbundle 共用这一份。
int importWeights(const std::string &root, const std::string &body,
                  huixin::GlobalLearner::ImportStats &stats,
                  std::ostream &err) {
    huixin::LearnConfig config;
    config.dir = root;
    config.enabled = true;
    huixin::GlobalLearner learner(config);
    if (!learner.enabled()) {
        err << "学习数据打不开: " << root << '\n';
        return kExitFail;
    }
    stats = learner.load(body);
    return kExitOk;
}

/// 把数据根里已有的三份学习表原样复制到 learning/backups/<code>/。
int backupLearningTables(const std::string &root, const std::string &code,
                         std::ostream &err) {
    const std::filesystem::path rootPath(root);
    const std::filesystem::path backupDir =
        rootPath / "learning" / "backups" / code;
    std::error_code ec;
    std::filesystem::create_directories(backupDir, ec);
    if (ec) {
        err << "备份失败: " << backupDir.string() << '\n';
        return kExitFail;
    }
    const std::pair<std::filesystem::path, std::filesystem::path> tables[] = {
        {rootPath / "learning" / "weights.tsv", backupDir / "weights.tsv"},
        {rootPath / "userdict.txt", backupDir / "userdict.txt"},
        {rootPath / "learning" / "typos.tsv", backupDir / "typos.tsv"},
    };
    for (const auto &table : tables) {
        const auto &src = table.first;
        const auto &dst = table.second;
        std::error_code existsEc;
        const bool srcExists = std::filesystem::exists(src, existsEc);
        if (existsEc) {
            err << "备份失败: " << src.string() << '\n';
            return kExitFail;
        }
        if (!srcExists) {
            continue;
        }
        std::error_code copyEc;
        std::filesystem::copy_file(
            src, dst, std::filesystem::copy_options::overwrite_existing,
            copyEc);
        if (copyEc) {
            err << "备份失败: " << dst.string() << '\n';
            return kExitFail;
        }
    }
    return kExitOk;
}

std::string readAll(const std::string &path);

/// 快照模式导入前给当前学习表打一份快照，新码取当前三份表原始字节。
int backupCurrentTables(const std::string &root, bool backup,
                        const std::string &sourceCode,
                        std::string &backupCode, std::ostream &err) {
    backupCode.clear();
    if (!backup) {
        return kExitOk;
    }
    const std::filesystem::path rootPath(root);
    const std::filesystem::path tables[] = {
        rootPath / "learning" / "weights.tsv",
        rootPath / "userdict.txt",
        rootPath / "learning" / "typos.tsv",
    };
    std::string material;
    std::size_t files = 0;
    for (const auto &table : tables) {
        std::error_code existsEc;
        const bool exists = std::filesystem::exists(table, existsEc);
        if (existsEc) {
            err << "备份失败: " << table.string() << '\n';
            return kExitFail;
        }
        if (exists) {
            ++files;
        }
        material += readAll(table.string());
    }
    if (files == 0) {
        err << "没有可备份的学习表: " << root << '\n';
        return kExitFail;
    }
    backupCode = digestOf(material).code;
    // 新码与源快照码相同则不写源快照目录。
    if (backupCode == sourceCode) {
        return kExitOk;
    }
    return backupLearningTables(root, backupCode, err);
}

/// 快照模式 --verify：按快照内三份表原始字节重算配对码。
int verifyBackupTables(const std::filesystem::path &backupPath,
                       const std::string &code, std::ostream &err) {
    const std::filesystem::path tables[] = {
        backupPath / "weights.tsv",
        backupPath / "userdict.txt",
        backupPath / "typos.tsv",
    };
    std::string material;
    std::size_t files = 0;
    for (const auto &table : tables) {
        std::error_code existsEc;
        const bool exists = std::filesystem::exists(table, existsEc);
        if (existsEc) {
            err << "校验失败: " << table.string() << '\n';
            return kExitFail;
        }
        if (exists) {
            material += readAll(table.string());
            ++files;
        }
    }
    if (files == 0) {
        return kExitOk;
    }
    if (digestOf(material).code != code) {
        err << "配对码不匹配\n";
        return kExitMismatch;
    }
    return kExitOk;
}

int pruneBackups(const std::filesystem::path &backupsDir, int keep,
                 bool dryRun, std::size_t &kept,
                 std::vector<std::string> &removed, std::ostream &err);

std::vector<std::string> splitLines(std::string_view text);

struct CustomTableSections {
    std::string bodies[3];
    std::size_t counts[3] = {0, 0, 0};

    bool any() const { return counts[0] + counts[1] + counts[2] > 0; }
};

struct BundleSections {
    std::string weights;
    std::string userdict;
    std::string typos;
    std::string emojiUser;
    std::string symbolsUser;
    std::string kaomojiUser;

    CustomTableSections custom() const {
        CustomTableSections out;
        const std::string *bodies[3] = {&emojiUser, &symbolsUser,
                                        &kaomojiUser};
        for (std::size_t i = 0; i < 3; ++i) {
            std::size_t count = 0;
            for (const auto &line : splitLines(*bodies[i])) {
                if (!line.empty() && line.front() != '#') {
                    ++count;
                }
            }
            out.counts[i] = count;
            out.bodies[i] = *bodies[i];
        }
        return out;
    }
};

bool isBundleRaw(const std::string &raw);
BundleSections parseBundleBody(std::string_view body);
int appendUniqueLines(const std::string &path, std::string_view segment,
                      std::size_t &added, std::ostream &err);
std::string resolveTablesDir(const std::string &root, bool hasDataDir,
                             const std::string &overrideDir);
int appendCustomTables(const std::string &tablesDir,
                       const CustomTableSections &custom,
                       std::size_t added[3], std::ostream &err);

int runPull(const std::string &file, const std::string &code,
            const std::string &dataDir, bool hasDataDir, bool backup,
            bool json, std::ostream &out, std::ostream &err,
            int keep = 0, bool quiet = false,
            const std::string &tablesDirOverride = {}) {
    if (!isSixDigits(code)) {
        usage(err);
        return kExitUsage;
    }
    std::string raw;
    std::string body;
    std::string reason;
    switch (loadExport(file, raw, body, reason,
                       {kWeightsHeader, kBundleHeader})) {
        case LoadStatus::IoError:
            err << reason << '\n';
            return kExitFail;
        case LoadStatus::BadHeader:
            err << reason << '\n';
            return kExitUsage;
        case LoadStatus::Ok:
            break;
    }
    const PackageDigest digest = digestOf(raw);
    if (digest.code != code) {
        err << "配对码不匹配\n";
        return kExitMismatch;
    }
    const std::string root = resolveRoot(dataDir, hasDataDir, err);
    if (root.empty()) {
        return kExitFail;
    }
    if (backup && backupLearningTables(root, code, err) != kExitOk) {
        return kExitFail;
    }
    const bool bundle = isBundleRaw(raw);
    BundleSections sections;
    std::string weightsBody = body;
    if (bundle) {
        sections = parseBundleBody(body);
        weightsBody = sections.weights;
    }
    huixin::GlobalLearner::ImportStats stats;
    if (importWeights(root, weightsBody, stats, err) != kExitOk) {
        return kExitFail;
    }
    std::size_t userdictAdded = 0;
    std::size_t typosAdded = 0;
    std::size_t customAdded[3] = {0, 0, 0};
    bool hasCustom = false;
    if (bundle) {
        const CustomTableSections custom = sections.custom();
        hasCustom = custom.any();
        if (appendUniqueLines(
                (std::filesystem::path(root) / "userdict.txt").string(),
                sections.userdict, userdictAdded, err) != kExitOk) {
            return kExitFail;
        }
        if (appendUniqueLines(
                (std::filesystem::path(root) / "learning" / "typos.tsv")
                    .string(),
                sections.typos, typosAdded, err) != kExitOk) {
            return kExitFail;
        }
        const std::string tablesDir =
            resolveTablesDir(root, hasDataDir, tablesDirOverride);
        if (custom.any() &&
            appendCustomTables(tablesDir, custom, customAdded, err) !=
                kExitOk) {
            return kExitFail;
        }
    }
    std::size_t kept = 0;
    std::vector<std::string> pruned;
    if (backup && keep > 0) {
        const std::filesystem::path backupsDir =
            std::filesystem::path(root) / "learning" / "backups";
        if (pruneBackups(backupsDir, keep, false, kept, pruned, err) !=
            kExitOk) {
            return kExitFail;
        }
    }
    if (json) {
        out << "{\"added\":" << stats.added << ",\"merged\":" << stats.merged
            << ",\"bad\":" << stats.bad;
        if (hasCustom) {
            out << ",\"emoji_user_added\":" << customAdded[0]
                << ",\"symbols_user_added\":" << customAdded[1]
                << ",\"kaomoji_user_added\":" << customAdded[2];
        }
        if (backup) {
            out << ",\"backup\":\"learning/backups/" << code << "\"";
        }
        if (backup && keep > 0) {
            out << ",\"keep\":" << keep << ",\"kept\":" << kept
                << ",\"pruned\":" << pruned.size();
        }
        out << "}\n";
    } else if (backup && quiet) {
        out << "added=" << stats.added << " merged=" << stats.merged
            << " bad=" << stats.bad;
        if (hasCustom) {
            out << " emoji_user_added=" << customAdded[0]
                << " symbols_user_added=" << customAdded[1]
                << " kaomoji_user_added=" << customAdded[2];
        }
        out << " backup=learning/backups/" << code;
        if (keep > 0) {
            out << " kept=" << kept << " pruned=" << pruned.size();
        }
        out << '\n';
    } else {
        out << "added=" << stats.added << " merged=" << stats.merged
            << " bad=" << stats.bad;
        if (hasCustom) {
            out << " emoji_user_added=" << customAdded[0]
                << " symbols_user_added=" << customAdded[1]
                << " kaomoji_user_added=" << customAdded[2];
        }
        out << '\n';
        if (backup) {
            out << "backup=learning/backups/" << code;
            if (keep > 0) {
                out << " kept=" << kept << " pruned=" << pruned.size();
            }
            out << '\n';
        }
    }
    (void)userdictAdded;
    (void)typosAdded;
    return kExitOk;
}

/// 数非空行，与 learn export 的 entries= 同口径。
std::size_t countDataLines(std::string_view text) {
    std::size_t count = 0;
    std::string::size_type start = 0;
    while (start < text.size()) {
        const auto newline = text.find('\n', start);
        const auto end = newline == std::string_view::npos ? text.size()
                                                           : newline;
        if (end > start) {
            ++count;
        }
        if (newline == std::string_view::npos) {
            break;
        }
        start = newline + 1;
    }
    return count;
}

/// 按 \n 拆行，去掉行尾 \r；末尾换行不额外产出一行空行。
std::vector<std::string> splitLines(std::string_view text) {
    std::vector<std::string> lines;
    std::string::size_type start = 0;
    while (start < text.size()) {
        const auto newline = text.find('\n', start);
        const auto end =
            newline == std::string_view::npos ? text.size() : newline;
        std::string_view line = text.substr(start, end - start);
        if (!line.empty() && line.back() == '\r') {
            line.remove_suffix(1);
        }
        lines.emplace_back(line);
        if (newline == std::string_view::npos) {
            break;
        }
        start = newline + 1;
    }
    return lines;
}

/// 段体只留非空且不以 # 开头的行，每行补一个 \n。
std::string filterSectionLines(std::string_view text, std::size_t &count) {
    std::string out;
    count = 0;
    for (const auto &line : splitLines(text)) {
        if (line.empty() || line.front() == '#') {
            continue;
        }
        out += line;
        out += '\n';
        ++count;
    }
    return out;
}

bool writeFileAtomic(const std::string &file, const std::string &content,
                     std::ostream &err) {
    const std::string tmp = file + ".tmp";
    {
        std::ofstream stream(tmp, std::ios::out | std::ios::trunc |
                                      std::ios::binary);
        if (!stream) {
            err << "写不进: " << tmp << '\n';
            return false;
        }
        stream << content;
        stream.flush();
        if (!stream) {
            stream.close();
            std::error_code removeEc;
            std::filesystem::remove(tmp, removeEc);
            err << "写不进: " << tmp << '\n';
            return false;
        }
    }
    std::error_code ec;
    std::filesystem::rename(tmp, file, ec);
    if (ec) {
        std::error_code ignored;
        std::filesystem::remove(tmp, ignored);
        err << "改名失败: " << file << ": " << ec.message() << '\n';
        return false;
    }
    return true;
}

/// 读可选数据文件：不存在算空串，存在但读不了算失败。
bool readOptionalFile(const std::string &path, std::string &out,
                      std::string &reason) {
    out.clear();
    std::error_code ec;
    const bool exists = std::filesystem::exists(path, ec);
    if (ec) {
        reason = "读不了: " + path;
        return false;
    }
    if (!exists) {
        return true;
    }
    if (!std::filesystem::is_regular_file(path, ec) || ec) {
        reason = "读不了: " + path;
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

int appendUniqueLines(const std::string &path, std::string_view segment,
                      std::size_t &added, std::ostream &err);

/// 三张自定义用户表的同步目录：显式 --tables-dir 优先；
/// 给了 --data-dir 时用该根，便于自检与隔离同步包；缺省走 <configDir()>/huixin。
std::string resolveTablesDir(const std::string &root, bool hasDataDir,
                             const std::string &overrideDir) {
    if (!overrideDir.empty()) {
        return overrideDir;
    }
    if (hasDataDir) {
        return root;
    }
    return huixin::platform::configDir();
}

bool loadCustomTableSections(const std::string &tablesDir,
                             CustomTableSections &out,
                             std::string &reason) {
    out = CustomTableSections{};
    if (tablesDir.empty()) {
        return true;
    }
    for (std::size_t i = 0; i < 3; ++i) {
        std::string raw;
        const std::string path =
            (std::filesystem::path(tablesDir) / kCustomTableNames[i]).string();
        if (!readOptionalFile(path, raw, reason)) {
            return false;
        }
        out.bodies[i] = filterSectionLines(raw, out.counts[i]);
    }
    return true;
}

void appendCustomSections(std::string &content,
                          const CustomTableSections &custom) {
    static const char *const kHeaders[] = {
        kEmojiUserSection, kSymbolsUserSection, kKaomojiUserSection};
    for (std::size_t i = 0; i < 3; ++i) {
        if (custom.counts[i] == 0) {
            continue;
        }
        content += kHeaders[i];
        content += '\n';
        content += custom.bodies[i];
    }
}

/// 把三张自定义表按整行去重追加进目标目录；返回每张表新增行数。
int appendCustomTables(const std::string &tablesDir,
                       const CustomTableSections &custom,
                       std::size_t added[3], std::ostream &err) {
    added[0] = 0;
    added[1] = 0;
    added[2] = 0;
    if (!custom.any()) {
        return kExitOk;
    }
    if (tablesDir.empty()) {
        err << "找不到用户表目录：给 --tables-dir\n";
        return kExitFail;
    }
    for (std::size_t i = 0; i < 3; ++i) {
        if (custom.counts[i] == 0) {
            continue;
        }
        const std::string path =
            (std::filesystem::path(tablesDir) / kCustomTableNames[i]).string();
        if (appendUniqueLines(path, custom.bodies[i], added[i], err) !=
            kExitOk) {
            return kExitFail;
        }
    }
    return kExitOk;
}

int runPack(const std::string &file, const std::string &dataDir,
            bool hasDataDir, bool json, std::ostream &out,
            std::ostream &err) {
    const std::string root = resolveRoot(dataDir, hasDataDir, err);
    if (root.empty()) {
        return kExitFail;
    }
    huixin::LearnConfig config;
    config.dir = root;
    config.enabled = true;
    huixin::GlobalLearner learner(config);
    if (!learner.enabled()) {
        err << "学习数据打不开: " << root << '\n';
        return kExitFail;
    }
    const std::string body = learner.dump();
    const std::string content = std::string(kWeightsHeader) + "\n" + body;
    if (!writeFileAtomic(file, content, err)) {
        return kExitFail;
    }
    std::string raw;
    std::string readBody;
    std::string reason;
    switch (loadExport(file, raw, readBody, reason, {kWeightsHeader})) {
        case LoadStatus::IoError:
            err << reason << '\n';
            return kExitFail;
        case LoadStatus::BadHeader:
            err << reason << '\n';
            return kExitUsage;
        case LoadStatus::Ok:
            break;
    }
    const PackageDigest digest = digestOf(raw);
    if (json) {
        out << "{\"code\":\"" << digest.code << "\",\"sha256\":\""
            << digest.sha256 << "\",\"bytes\":" << raw.size()
            << ",\"entries\":" << countDataLines(readBody) << "}\n";
    } else {
        out << "code=" << digest.code << " sha256=" << digest.sha256
            << " bytes=" << raw.size()
            << " entries=" << countDataLines(readBody) << '\n';
    }
    return kExitOk;
}

int runBundle(const std::string &file, const std::string &dataDir,
              bool hasDataDir, bool json, std::ostream &out,
              std::ostream &err, const std::string &tablesDirOverride = {}) {
    const std::string root = resolveRoot(dataDir, hasDataDir, err);
    if (root.empty()) {
        return kExitFail;
    }
    huixin::LearnConfig config;
    config.dir = root;
    config.enabled = true;
    huixin::GlobalLearner learner(config);
    if (!learner.enabled()) {
        err << "学习数据打不开: " << root << '\n';
        return kExitFail;
    }
    std::string userdictRaw;
    std::string typosRaw;
    std::string reason;
    if (!readOptionalFile((std::filesystem::path(root) / "userdict.txt").string(),
                          userdictRaw, reason) ||
        !readOptionalFile(
            (std::filesystem::path(root) / "learning" / "typos.tsv").string(),
            typosRaw, reason)) {
        err << reason << '\n';
        return kExitFail;
    }
    std::string weightsBody = learner.dump();
    const std::size_t weightsCount = countDataLines(weightsBody);
    if (!weightsBody.empty() && weightsBody.back() != '\n') {
        weightsBody += '\n';
    }
    std::size_t userdictCount = 0;
    std::size_t typosCount = 0;
    const std::string userdictBody =
        filterSectionLines(userdictRaw, userdictCount);
    const std::string typosBody = filterSectionLines(typosRaw, typosCount);
    const std::string tablesDir =
        resolveTablesDir(root, hasDataDir, tablesDirOverride);
    CustomTableSections custom;
    if (!loadCustomTableSections(tablesDir, custom, reason)) {
        err << reason << '\n';
        return kExitFail;
    }
    std::string content;
    content += kBundleHeader;
    content += '\n';
    content += kWeightsSection;
    content += '\n';
    content += weightsBody;
    content += kUserdictSection;
    content += '\n';
    content += userdictBody;
    content += kTyposSection;
    content += '\n';
    content += typosBody;
    appendCustomSections(content, custom);
    if (!writeFileAtomic(file, content, err)) {
        return kExitFail;
    }
    std::string raw;
    std::string readBody;
    switch (loadExport(file, raw, readBody, reason, {kBundleHeader})) {
        case LoadStatus::IoError:
            err << reason << '\n';
            return kExitFail;
        case LoadStatus::BadHeader:
            err << reason << '\n';
            return kExitUsage;
        case LoadStatus::Ok:
            break;
    }
    const PackageDigest digest = digestOf(raw);
    const std::size_t customTotal =
        custom.counts[0] + custom.counts[1] + custom.counts[2];
    if (json) {
        out << "{\"code\":\"" << digest.code << "\",\"sha256\":\""
            << digest.sha256 << "\",\"bytes\":" << raw.size()
            << ",\"entries\":"
            << (weightsCount + userdictCount + typosCount + customTotal)
            << ",\"weights\":" << weightsCount
            << ",\"userdict\":" << userdictCount
            << ",\"typos\":" << typosCount;
        if (custom.any()) {
            out << ",\"emoji_user\":" << custom.counts[0]
                << ",\"symbols_user\":" << custom.counts[1]
                << ",\"kaomoji_user\":" << custom.counts[2];
        }
        out << "}\n";
    } else {
        out << "code=" << digest.code << " sha256=" << digest.sha256
            << " bytes=" << raw.size()
            << " entries="
            << (weightsCount + userdictCount + typosCount + customTotal)
            << " weights=" << weightsCount << " userdict=" << userdictCount
            << " typos=" << typosCount;
        if (custom.any()) {
            out << " emoji_user=" << custom.counts[0]
                << " symbols_user=" << custom.counts[1]
                << " kaomoji_user=" << custom.counts[2];
        }
        out << '\n';
    }
    return kExitOk;
}

/// 快照目录：名字恰为 6 位数字的直接子目录。
struct SnapshotEntry {
    std::string code;
    std::filesystem::file_time_type time;
};

/// 扫描 backupsDir，按修改时间降序、同时间码字典序升序排好。
std::vector<SnapshotEntry> collectSnapshots(
    const std::filesystem::path &backupsDir);

/// 从快照的 weights.tsv 读权重并合并进当前数据根，不写快照目录。
int runPullFromBackup(const std::string &backupCode,
                      const std::string &dataDir, bool hasDataDir, bool backup,
                      bool verify, bool json, std::ostream &out,
                      std::ostream &err, int keep = 0, bool quiet = false) {
    if (backupCode != "latest" && !isSixDigits(backupCode)) {
        usage(err);
        return kExitUsage;
    }
    const std::string root = resolveRoot(dataDir, hasDataDir, err);
    if (root.empty()) {
        return kExitFail;
    }
    std::string code = backupCode;
    if (backupCode == "latest") {
        const std::vector<SnapshotEntry> snapshots = collectSnapshots(
            std::filesystem::path(root) / "learning" / "backups");
        if (snapshots.empty()) {
            err << "没有可合并的快照: learning/backups\n";
            return kExitFail;
        }
        code = snapshots.front().code;
    }
    const std::filesystem::path backupPath =
        std::filesystem::path(root) / "learning" / "backups" / code;
    const std::string backupRel = "learning/backups/" + code;
    std::error_code ec;
    if (!std::filesystem::is_directory(backupPath, ec) || ec) {
        err << "备份不存在: " << backupRel << '\n';
        return kExitFail;
    }
    const std::filesystem::path weightsPath = backupPath / "weights.tsv";
    std::error_code existsEc;
    const bool weightsExists = std::filesystem::exists(weightsPath, existsEc);
    if (existsEc) {
        err << "读不了: " << weightsPath.string() << '\n';
        return kExitFail;
    }
    if (!weightsExists) {
        err << "备份里没有权重表: " << backupRel << '\n';
        return kExitFail;
    }
    std::string weightsRaw;
    std::string reason;
    if (!readOptionalFile(weightsPath.string(), weightsRaw, reason)) {
        err << reason << '\n';
        return kExitFail;
    }
    if (verify) {
        const int verifyRc = verifyBackupTables(backupPath, code, err);
        if (verifyRc != kExitOk) {
            return verifyRc;
        }
    }
    std::string newBackupCode;
    if (backupCurrentTables(root, backup, code, newBackupCode, err) !=
        kExitOk) {
        return kExitFail;
    }
    std::size_t weightsCount = 0;
    const std::string body = filterSectionLines(weightsRaw, weightsCount);
    huixin::GlobalLearner::ImportStats stats;
    if (importWeights(root, body, stats, err) != kExitOk) {
        return kExitFail;
    }
    std::size_t kept = 0;
    std::vector<std::string> pruned;
    if (backup && keep > 0 && !newBackupCode.empty()) {
        const std::filesystem::path backupsDir =
            std::filesystem::path(root) / "learning" / "backups";
        if (pruneBackups(backupsDir, keep, false, kept, pruned, err) !=
            kExitOk) {
            return kExitFail;
        }
    }
    if (json) {
        out << "{\"added\":" << stats.added << ",\"merged\":" << stats.merged
            << ",\"bad\":" << stats.bad;
        if (backup) {
            out << ",\"backup\":\"learning/backups/" << newBackupCode << "\"";
        }
        if (backup && keep > 0) {
            out << ",\"keep\":" << keep << ",\"kept\":" << kept
                << ",\"pruned\":" << pruned.size();
        }
        out << "}\n";
    } else if (backup && quiet) {
        out << "added=" << stats.added << " merged=" << stats.merged
            << " bad=" << stats.bad << " backup=learning/backups/"
            << newBackupCode;
        if (keep > 0) {
            out << " kept=" << kept << " pruned=" << pruned.size();
        }
        out << '\n';
    } else {
        out << "added=" << stats.added << " merged=" << stats.merged
            << " bad=" << stats.bad << '\n';
        if (backup) {
            out << "backup=learning/backups/" << newBackupCode;
            if (keep > 0) {
                out << " kept=" << kept << " pruned=" << pruned.size();
            }
            out << '\n';
        }
    }
    return kExitOk;
}

/// pull 命令行分派：文件模式或 --from-backup 快照模式。
int runPullCommand(const std::vector<std::string> &args, std::ostream &out,
                   std::ostream &err) {
    std::string file;
    bool haveFile = false;
    bool haveCode = false;
    std::string code;
    bool haveDataDir = false;
    std::string dataDir;
    bool backup = false;
    bool verify = false;
    bool json = false;
    bool quiet = false;
    int keep = 0;
    bool haveFromBackup = false;
    std::string fromBackup;
    std::string tablesDir;
    for (std::size_t i = 0; i < args.size(); ++i) {
        const std::string &arg = args[i];
        bool isKeep = false;
        std::string keepRaw;
        if (arg == "--code") {
            if (i + 1 >= args.size()) {
                usage(err);
                return kExitUsage;
            }
            code = args[++i];
            haveCode = true;
        } else if (arg.rfind("--code=", 0) == 0) {
            code = arg.substr(7);
            haveCode = true;
        } else if (arg == "--from-backup") {
            if (i + 1 >= args.size()) {
                usage(err);
                return kExitUsage;
            }
            fromBackup = args[++i];
            haveFromBackup = true;
        } else if (arg.rfind("--from-backup=", 0) == 0) {
            fromBackup = arg.substr(14);
            haveFromBackup = true;
        } else if (arg == "--data-dir") {
            if (i + 1 >= args.size()) {
                usage(err);
                return kExitUsage;
            }
            dataDir = args[++i];
            haveDataDir = true;
        } else if (arg.rfind("--data-dir=", 0) == 0) {
            dataDir = arg.substr(11);
            haveDataDir = true;
        } else if (arg == "--tables-dir") {
            if (i + 1 >= args.size()) {
                usage(err);
                return kExitUsage;
            }
            tablesDir = args[++i];
        } else if (arg.rfind("--tables-dir=", 0) == 0) {
            tablesDir = arg.substr(13);
        } else if (arg == "--keep") {
            if (i + 1 >= args.size()) {
                usage(err);
                return kExitUsage;
            }
            keepRaw = args[++i];
            isKeep = true;
        } else if (arg.rfind("--keep=", 0) == 0) {
            keepRaw = arg.substr(7);
            isKeep = true;
        } else if (arg == "--backup") {
            backup = true;
        } else if (arg == "--verify") {
            verify = true;
        } else if (arg == "--json") {
            json = true;
        } else if (arg == "--quiet") {
            quiet = true;
        } else if (arg.empty() || arg[0] == '-') {
            usage(err);
            return kExitUsage;
        } else if (haveFile) {
            usage(err);
            return kExitUsage;
        } else {
            file = arg;
            haveFile = true;
        }
        if (isKeep) {
            if (keepRaw.empty()) {
                usage(err);
                return kExitUsage;
            }
            long long value = 0;
            bool digitsOk = true;
            for (char c : keepRaw) {
                if (c < '0' || c > '9') {
                    digitsOk = false;
                    break;
                }
                value = value * 10 + (c - '0');
                if (value > 2147483647LL) {
                    digitsOk = false;
                    break;
                }
            }
            if (!digitsOk || value < 1) {
                usage(err);
                return kExitUsage;
            }
            keep = static_cast<int>(value);
        }
    }
    if (keep > 0 && !backup) {
        usage(err);
        return kExitUsage;
    }
    if (haveFromBackup) {
        if (haveFile || haveCode) {
            usage(err);
            return kExitUsage;
        }
        if (fromBackup != "latest" && !isSixDigits(fromBackup)) {
            usage(err);
            return kExitUsage;
        }
        return runPullFromBackup(fromBackup, dataDir, haveDataDir, backup,
                                 verify, json, out, err, keep, quiet);
    }
    if (verify) {
        usage(err);
        return kExitUsage;
    }
    if (!haveFile || !haveCode || !isSixDigits(code)) {
        usage(err);
        return kExitUsage;
    }
    return runPull(file, code, dataDir, haveDataDir, backup, json, out, err,
                   keep, quiet, tablesDir);
}

/// 从 learning/backups/<码>/ 或最新快照读 weights.tsv 导出权重文件。
int runPackFromBackup(const std::string &file, const std::string &backupCode,
                      const std::string &dataDir, bool hasDataDir, bool json,
                      bool latest, bool verify, std::ostream &out,
                      std::ostream &err) {
    if (!latest && !isSixDigits(backupCode)) {
        usage(err);
        return kExitUsage;
    }
    const std::string root = resolveRoot(dataDir, hasDataDir, err);
    if (root.empty()) {
        return kExitFail;
    }
    std::string code = backupCode;
    if (latest) {
        const std::vector<SnapshotEntry> snapshots = collectSnapshots(
            std::filesystem::path(root) / "learning" / "backups");
        if (snapshots.empty()) {
            err << "没有可导出的快照: learning/backups\n";
            return kExitFail;
        }
        code = snapshots.front().code;
    }
    const std::filesystem::path backupPath =
        std::filesystem::path(root) / "learning" / "backups" / code;
    const std::string backupRel = "learning/backups/" + code;
    std::error_code ec;
    if (!std::filesystem::is_directory(backupPath, ec) || ec) {
        err << "备份不存在: " << backupRel << '\n';
        return kExitFail;
    }
    const std::filesystem::path weightsPath = backupPath / "weights.tsv";
    std::error_code existsEc;
    const bool weightsExists = std::filesystem::exists(weightsPath, existsEc);
    if (existsEc) {
        err << "读不了: " << weightsPath.string() << '\n';
        return kExitFail;
    }
    if (!weightsExists) {
        err << "快照里没有 weights.tsv: " << backupRel << '\n';
        return kExitFail;
    }
    std::string weightsRaw;
    std::string reason;
    if (!readOptionalFile(weightsPath.string(), weightsRaw, reason)) {
        err << reason << '\n';
        return kExitFail;
    }
    if (verify) {
        const int verifyRc = verifyBackupTables(backupPath, code, err);
        if (verifyRc != kExitOk) {
            return verifyRc;
        }
    }
    std::size_t weightsCount = 0;
    const std::string body = filterSectionLines(weightsRaw, weightsCount);
    const std::string content = std::string(kWeightsHeader) + "\n" + body;
    if (!writeFileAtomic(file, content, err)) {
        return kExitFail;
    }
    std::string raw;
    std::string readBody;
    switch (loadExport(file, raw, readBody, reason, {kWeightsHeader})) {
        case LoadStatus::IoError:
            err << reason << '\n';
            return kExitFail;
        case LoadStatus::BadHeader:
            err << reason << '\n';
            return kExitUsage;
        case LoadStatus::Ok:
            break;
    }
    const PackageDigest digest = digestOf(raw);
    if (json) {
        out << "{\"code\":\"" << digest.code << "\",\"sha256\":\""
            << digest.sha256 << "\",\"bytes\":" << raw.size()
            << ",\"entries\":" << countDataLines(readBody)
            << ",\"from_backup\":\"" << code << "\"}\n";
    } else {
        out << "code=" << digest.code << " sha256=" << digest.sha256
            << " bytes=" << raw.size()
            << " entries=" << countDataLines(readBody)
            << " from_backup=" << code << '\n';
    }
    return kExitOk;
}

/// pack 命令行分派：解析参数后走当前数据根或指定快照。
int runPackCommand(const std::vector<std::string> &args, std::ostream &out,
                   std::ostream &err) {
    std::string file;
    bool haveFile = false;
    bool haveDataDir = false;
    std::string dataDir;
    bool json = false;
    bool verify = false;
    bool haveFromBackup = false;
    std::string fromBackup;
    for (std::size_t i = 0; i < args.size(); ++i) {
        const std::string &arg = args[i];
        if (arg == "--data-dir") {
            if (i + 1 >= args.size()) {
                usage(err);
                return kExitUsage;
            }
            dataDir = args[++i];
            haveDataDir = true;
        } else if (arg.rfind("--data-dir=", 0) == 0) {
            dataDir = arg.substr(11);
            haveDataDir = true;
        } else if (arg == "--from-backup") {
            if (i + 1 >= args.size()) {
                usage(err);
                return kExitUsage;
            }
            fromBackup = args[++i];
            haveFromBackup = true;
        } else if (arg.rfind("--from-backup=", 0) == 0) {
            fromBackup = arg.substr(14);
            haveFromBackup = true;
        } else if (arg == "--json") {
            json = true;
        } else if (arg == "--verify") {
            verify = true;
        } else if (arg.empty() || arg[0] == '-') {
            usage(err);
            return kExitUsage;
        } else if (haveFile) {
            usage(err);
            return kExitUsage;
        } else {
            file = arg;
            haveFile = true;
        }
    }
    if (!haveFile) {
        usage(err);
        return kExitUsage;
    }
    if (haveFromBackup && fromBackup != "latest" &&
        !isSixDigits(fromBackup)) {
        usage(err);
        return kExitUsage;
    }
    if (haveFromBackup) {
        return runPackFromBackup(file, fromBackup, dataDir, haveDataDir, json,
                                 fromBackup == "latest", verify, out, err);
    }
    if (verify) {
        usage(err);
        return kExitUsage;
    }
    return runPack(file, dataDir, haveDataDir, json, out, err);
}

/// 从 learning/backups/<码>/ 或最新快照读三份表导出，不读也不改当前学习表。
int runBundleFromBackup(const std::string &file,
                        const std::string &backupCode,
                        const std::string &dataDir, bool hasDataDir, bool json,
                        bool latest, bool verify, std::ostream &out,
                        std::ostream &err,
                        const std::string &tablesDirOverride = {}) {
    if (!latest && !isSixDigits(backupCode)) {
        usage(err);
        return kExitUsage;
    }
    const std::string root = resolveRoot(dataDir, hasDataDir, err);
    if (root.empty()) {
        return kExitFail;
    }
    std::string code = backupCode;
    if (latest) {
        const std::vector<SnapshotEntry> snapshots = collectSnapshots(
            std::filesystem::path(root) / "learning" / "backups");
        if (snapshots.empty()) {
            err << "没有可导出的快照: learning/backups\n";
            return kExitFail;
        }
        code = snapshots.front().code;
    }
    const std::filesystem::path backupPath =
        std::filesystem::path(root) / "learning" / "backups" / code;
    const std::string backupRel = "learning/backups/" + code;
    std::error_code ec;
    if (!std::filesystem::is_directory(backupPath, ec) || ec) {
        err << "备份不存在: " << backupRel << '\n';
        return kExitFail;
    }
    const std::filesystem::path weightsPath = backupPath / "weights.tsv";
    const std::filesystem::path userdictPath = backupPath / "userdict.txt";
    const std::filesystem::path typosPath = backupPath / "typos.tsv";
    std::error_code existsEc;
    const bool weightsExists = std::filesystem::exists(weightsPath, existsEc);
    if (existsEc) {
        err << "读不了: " << weightsPath.string() << '\n';
        return kExitFail;
    }
    const bool userdictExists = std::filesystem::exists(userdictPath, existsEc);
    if (existsEc) {
        err << "读不了: " << userdictPath.string() << '\n';
        return kExitFail;
    }
    const bool typosExists = std::filesystem::exists(typosPath, existsEc);
    if (existsEc) {
        err << "读不了: " << typosPath.string() << '\n';
        return kExitFail;
    }
    if (!weightsExists && !userdictExists && !typosExists) {
        err << "没有可导出的学习表: " << backupRel << '\n';
        return kExitFail;
    }
    std::string weightsRaw;
    std::string userdictRaw;
    std::string typosRaw;
    std::string reason;
    if (!readOptionalFile(weightsPath.string(), weightsRaw, reason) ||
        !readOptionalFile(userdictPath.string(), userdictRaw, reason) ||
        !readOptionalFile(typosPath.string(), typosRaw, reason)) {
        err << reason << '\n';
        return kExitFail;
    }
    if (verify) {
        const int verifyRc = verifyBackupTables(backupPath, code, err);
        if (verifyRc != kExitOk) {
            return verifyRc;
        }
    }
    std::size_t weightsCount = 0;
    std::size_t userdictCount = 0;
    std::size_t typosCount = 0;
    const std::string weightsBody =
        filterSectionLines(weightsRaw, weightsCount);
    const std::string userdictBody =
        filterSectionLines(userdictRaw, userdictCount);
    const std::string typosBody = filterSectionLines(typosRaw, typosCount);
    const std::string tablesDir =
        resolveTablesDir(root, hasDataDir, tablesDirOverride);
    CustomTableSections custom;
    if (!loadCustomTableSections(tablesDir, custom, reason)) {
        err << reason << '\n';
        return kExitFail;
    }
    std::string content;
    content += kBundleHeader;
    content += '\n';
    content += kWeightsSection;
    content += '\n';
    content += weightsBody;
    content += kUserdictSection;
    content += '\n';
    content += userdictBody;
    content += kTyposSection;
    content += '\n';
    content += typosBody;
    appendCustomSections(content, custom);
    if (!writeFileAtomic(file, content, err)) {
        return kExitFail;
    }
    std::string raw;
    std::string readBody;
    switch (loadExport(file, raw, readBody, reason, {kBundleHeader})) {
        case LoadStatus::IoError:
            err << reason << '\n';
            return kExitFail;
        case LoadStatus::BadHeader:
            err << reason << '\n';
            return kExitUsage;
        case LoadStatus::Ok:
            break;
    }
    const PackageDigest digest = digestOf(raw);
    const std::size_t customTotal =
        custom.counts[0] + custom.counts[1] + custom.counts[2];
    if (json) {
        out << "{\"code\":\"" << digest.code << "\",\"sha256\":\""
            << digest.sha256 << "\",\"bytes\":" << raw.size()
            << ",\"entries\":"
            << (weightsCount + userdictCount + typosCount + customTotal)
            << ",\"weights\":" << weightsCount
            << ",\"userdict\":" << userdictCount
            << ",\"typos\":" << typosCount;
        if (custom.any()) {
            out << ",\"emoji_user\":" << custom.counts[0]
                << ",\"symbols_user\":" << custom.counts[1]
                << ",\"kaomoji_user\":" << custom.counts[2];
        }
        out << ",\"from_backup\":\"" << code << "\"}\n";
    } else {
        out << "code=" << digest.code << " sha256=" << digest.sha256
            << " bytes=" << raw.size()
            << " entries="
            << (weightsCount + userdictCount + typosCount + customTotal)
            << " weights=" << weightsCount << " userdict=" << userdictCount
            << " typos=" << typosCount;
        if (custom.any()) {
            out << " emoji_user=" << custom.counts[0]
                << " symbols_user=" << custom.counts[1]
                << " kaomoji_user=" << custom.counts[2];
        }
        out << " from_backup=" << code << '\n';
    }
    return kExitOk;
}

/// bundle 命令行分派：解析参数后走当前表或指定快照。
int runBundleCommand(const std::vector<std::string> &args, std::ostream &out,
                     std::ostream &err) {
    std::string file;
    bool haveFile = false;
    bool haveDataDir = false;
    std::string dataDir;
    std::string tablesDir;
    bool json = false;
    bool verify = false;
    bool haveFromBackup = false;
    std::string fromBackup;
    for (std::size_t i = 0; i < args.size(); ++i) {
        const std::string &arg = args[i];
        if (arg == "--data-dir") {
            if (i + 1 >= args.size()) {
                usage(err);
                return kExitUsage;
            }
            dataDir = args[++i];
            haveDataDir = true;
        } else if (arg.rfind("--data-dir=", 0) == 0) {
            dataDir = arg.substr(11);
            haveDataDir = true;
        } else if (arg == "--tables-dir") {
            if (i + 1 >= args.size()) {
                usage(err);
                return kExitUsage;
            }
            tablesDir = args[++i];
        } else if (arg.rfind("--tables-dir=", 0) == 0) {
            tablesDir = arg.substr(13);
        } else if (arg == "--from-backup") {
            if (i + 1 >= args.size()) {
                usage(err);
                return kExitUsage;
            }
            fromBackup = args[++i];
            haveFromBackup = true;
        } else if (arg.rfind("--from-backup=", 0) == 0) {
            fromBackup = arg.substr(14);
            haveFromBackup = true;
        } else if (arg == "--json") {
            json = true;
        } else if (arg == "--verify") {
            verify = true;
        } else if (arg.empty() || arg[0] == '-') {
            usage(err);
            return kExitUsage;
        } else if (haveFile) {
            usage(err);
            return kExitUsage;
        } else {
            file = arg;
            haveFile = true;
        }
    }
    if (!haveFile) {
        usage(err);
        return kExitUsage;
    }
    if (haveFromBackup && fromBackup != "latest" &&
        !isSixDigits(fromBackup)) {
        usage(err);
        return kExitUsage;
    }
    if (haveFromBackup) {
        return runBundleFromBackup(file, fromBackup, dataDir, haveDataDir, json,
                                   fromBackup == "latest", verify, out, err,
                                   tablesDir);
    }
    if (verify) {
        usage(err);
        return kExitUsage;
    }
    return runBundle(file, dataDir, haveDataDir, json, out, err, tablesDir);
}

BundleSections parseBundleBody(std::string_view body) {
    BundleSections sections;
    int current = -1;
    for (const auto &line : splitLines(body)) {
        if (line == kWeightsSection) {
            current = 0;
            continue;
        }
        if (line == kUserdictSection) {
            current = 1;
            continue;
        }
        if (line == kTyposSection) {
            current = 2;
            continue;
        }
        if (line == kEmojiUserSection) {
            current = 3;
            continue;
        }
        if (line == kSymbolsUserSection) {
            current = 4;
            continue;
        }
        if (line == kKaomojiUserSection) {
            current = 5;
            continue;
        }
        std::string *target = nullptr;
        if (current == 0) {
            target = &sections.weights;
        } else if (current == 1) {
            target = &sections.userdict;
        } else if (current == 2) {
            target = &sections.typos;
        } else if (current == 3) {
            target = &sections.emojiUser;
        } else if (current == 4) {
            target = &sections.symbolsUser;
        } else if (current == 5) {
            target = &sections.kaomojiUser;
        }
        if (target == nullptr || line.empty()) {
            continue;
        }
        *target += line;
        *target += '\n';
    }
    return sections;
}

/// 把一段条目按整行去重追加进目标文件；非空且不以 # 开头的行才算条目。
int appendUniqueLines(const std::string &path, std::string_view segment,
                      std::size_t &added, std::ostream &err) {
    added = 0;
    std::string existing;
    std::string reason;
    if (!readOptionalFile(path, existing, reason)) {
        err << reason << '\n';
        return kExitFail;
    }
    std::set<std::string> seen;
    for (const auto &line : splitLines(existing)) {
        if (!line.empty()) {
            seen.insert(line);
        }
    }
    std::string addition;
    for (const auto &line : splitLines(segment)) {
        if (line.empty() || line.front() == '#') {
            continue;
        }
        if (!seen.insert(line).second) {
            continue;
        }
        addition += line;
        addition += '\n';
        ++added;
    }
    if (addition.empty()) {
        return kExitOk;
    }
    const std::filesystem::path target(path);
    std::error_code ec;
    if (!target.parent_path().empty()) {
        std::filesystem::create_directories(target.parent_path(), ec);
        if (ec) {
            err << "写不进: " << path << '\n';
            return kExitFail;
        }
    }
    std::ofstream stream(path, std::ios::out | std::ios::app | std::ios::binary);
    if (!stream) {
        err << "写不进: " << path << '\n';
        return kExitFail;
    }
    if (!existing.empty() && existing.back() != '\n') {
        stream << '\n';
    }
    stream << addition;
    stream.flush();
    if (!stream) {
        err << "写不进: " << path << '\n';
        return kExitFail;
    }
    return kExitOk;
}

int runUnbundle(const std::string &file, const std::string &code,
                const std::string &dataDir, bool hasDataDir, bool backup,
                bool json, std::ostream &out, std::ostream &err,
                int keep = 0, bool quiet = false,
                const std::string &tablesDirOverride = {}) {
    if (!isSixDigits(code)) {
        usage(err);
        return kExitUsage;
    }
    std::string raw;
    std::string body;
    std::string reason;
    switch (loadExport(file, raw, body, reason, {kBundleHeader})) {
        case LoadStatus::IoError:
            err << reason << '\n';
            return kExitFail;
        case LoadStatus::BadHeader:
            err << reason << '\n';
            return kExitUsage;
        case LoadStatus::Ok:
            break;
    }
    const PackageDigest digest = digestOf(raw);
    if (digest.code != code) {
        err << "配对码不匹配\n";
        return kExitMismatch;
    }
    const std::string root = resolveRoot(dataDir, hasDataDir, err);
    if (root.empty()) {
        return kExitFail;
    }
    if (backup && backupLearningTables(root, code, err) != kExitOk) {
        return kExitFail;
    }
    const BundleSections sections = parseBundleBody(body);
    huixin::GlobalLearner::ImportStats stats;
    if (importWeights(root, sections.weights, stats, err) != kExitOk) {
        return kExitFail;
    }
    std::size_t userdictAdded = 0;
    std::size_t typosAdded = 0;
    if (appendUniqueLines(
            (std::filesystem::path(root) / "userdict.txt").string(),
            sections.userdict, userdictAdded, err) != kExitOk) {
        return kExitFail;
    }
    if (appendUniqueLines(
            (std::filesystem::path(root) / "learning" / "typos.tsv").string(),
            sections.typos, typosAdded, err) != kExitOk) {
        return kExitFail;
    }
    const std::string tablesDir =
        resolveTablesDir(root, hasDataDir, tablesDirOverride);
    const CustomTableSections custom = sections.custom();
    std::size_t customAdded[3] = {0, 0, 0};
    if (custom.any() &&
        appendCustomTables(tablesDir, custom, customAdded, err) !=
            kExitOk) {
        return kExitFail;
    }
    std::size_t kept = 0;
    std::vector<std::string> pruned;
    if (backup && keep > 0) {
        const std::filesystem::path backupsDir =
            std::filesystem::path(root) / "learning" / "backups";
        if (pruneBackups(backupsDir, keep, false, kept, pruned, err) !=
            kExitOk) {
            return kExitFail;
        }
    }
    const bool hasCustom = custom.any();
    if (json) {
        out << "{\"weights_added\":" << stats.added
            << ",\"weights_merged\":" << stats.merged
            << ",\"weights_bad\":" << stats.bad
            << ",\"userdict_added\":" << userdictAdded
            << ",\"typos_added\":" << typosAdded;
        if (hasCustom) {
            out << ",\"emoji_user_added\":" << customAdded[0]
                << ",\"symbols_user_added\":" << customAdded[1]
                << ",\"kaomoji_user_added\":" << customAdded[2];
        }
        if (backup) {
            out << ",\"backup\":\"learning/backups/" << code << "\"";
        }
        if (backup && keep > 0) {
            out << ",\"keep\":" << keep << ",\"kept\":" << kept
                << ",\"pruned\":" << pruned.size();
        }
        out << "}\n";
        return kExitOk;
    }
    out << "weights_added=" << stats.added
        << " weights_merged=" << stats.merged
        << " weights_bad=" << stats.bad
        << " userdict_added=" << userdictAdded
        << " typos_added=" << typosAdded;
    if (hasCustom) {
        out << " emoji_user_added=" << customAdded[0]
            << " symbols_user_added=" << customAdded[1]
            << " kaomoji_user_added=" << customAdded[2];
    }
    if (backup && quiet) {
        out << " backup=learning/backups/" << code;
        if (keep > 0) {
            out << " kept=" << kept << " pruned=" << pruned.size();
        }
        out << '\n';
        return kExitOk;
    }
    out << '\n';
    if (backup) {
        out << "backup=learning/backups/" << code;
        if (keep > 0) {
            out << " kept=" << kept << " pruned=" << pruned.size();
        }
        out << '\n';
    }
    return kExitOk;
}

/// 从 learning/backups/<码>/ 或最新快照整份导入三份表，不写快照目录。
int runUnbundleFromBackup(const std::string &backupCode,
                          const std::string &dataDir, bool hasDataDir,
                          bool backup, bool verify, bool json,
                          std::ostream &out, std::ostream &err,
                          int keep = 0, bool quiet = false) {
    if (backupCode != "latest" && !isSixDigits(backupCode)) {
        usage(err);
        return kExitUsage;
    }
    const std::string root = resolveRoot(dataDir, hasDataDir, err);
    if (root.empty()) {
        return kExitFail;
    }
    std::string code = backupCode;
    if (backupCode == "latest") {
        const std::vector<SnapshotEntry> snapshots = collectSnapshots(
            std::filesystem::path(root) / "learning" / "backups");
        if (snapshots.empty()) {
            err << "没有可导入的快照: learning/backups\n";
            return kExitFail;
        }
        code = snapshots.front().code;
    }
    const std::filesystem::path backupPath =
        std::filesystem::path(root) / "learning" / "backups" / code;
    const std::string backupRel = "learning/backups/" + code;
    std::error_code ec;
    if (!std::filesystem::is_directory(backupPath, ec) || ec) {
        err << "备份不存在: " << backupRel << '\n';
        return kExitFail;
    }
    const std::filesystem::path weightsPath = backupPath / "weights.tsv";
    const std::filesystem::path userdictPath = backupPath / "userdict.txt";
    const std::filesystem::path typosPath = backupPath / "typos.tsv";
    std::error_code existsEc;
    const bool weightsExists = std::filesystem::exists(weightsPath, existsEc);
    if (existsEc) {
        err << "读不了: " << weightsPath.string() << '\n';
        return kExitFail;
    }
    const bool userdictExists =
        std::filesystem::exists(userdictPath, existsEc);
    if (existsEc) {
        err << "读不了: " << userdictPath.string() << '\n';
        return kExitFail;
    }
    const bool typosExists = std::filesystem::exists(typosPath, existsEc);
    if (existsEc) {
        err << "读不了: " << typosPath.string() << '\n';
        return kExitFail;
    }
    if (!weightsExists && !userdictExists && !typosExists) {
        err << "没有可导入的学习表: " << backupRel << '\n';
        return kExitFail;
    }
    std::string weightsRaw;
    std::string userdictRaw;
    std::string typosRaw;
    std::string reason;
    if (!readOptionalFile(weightsPath.string(), weightsRaw, reason) ||
        !readOptionalFile(userdictPath.string(), userdictRaw, reason) ||
        !readOptionalFile(typosPath.string(), typosRaw, reason)) {
        err << reason << '\n';
        return kExitFail;
    }
    if (verify) {
        const int verifyRc = verifyBackupTables(backupPath, code, err);
        if (verifyRc != kExitOk) {
            return verifyRc;
        }
    }
    std::string newBackupCode;
    if (backupCurrentTables(root, backup, code, newBackupCode, err) !=
        kExitOk) {
        return kExitFail;
    }
    std::size_t weightsCount = 0;
    std::size_t userdictCount = 0;
    std::size_t typosCount = 0;
    const std::string weightsBody =
        filterSectionLines(weightsRaw, weightsCount);
    const std::string userdictBody =
        filterSectionLines(userdictRaw, userdictCount);
    const std::string typosBody = filterSectionLines(typosRaw, typosCount);
    huixin::GlobalLearner::ImportStats stats;
    if (importWeights(root, weightsBody, stats, err) != kExitOk) {
        return kExitFail;
    }
    std::size_t userdictAdded = 0;
    std::size_t typosAdded = 0;
    if (appendUniqueLines(
            (std::filesystem::path(root) / "userdict.txt").string(),
            userdictBody, userdictAdded, err) != kExitOk) {
        return kExitFail;
    }
    if (appendUniqueLines(
            (std::filesystem::path(root) / "learning" / "typos.tsv").string(),
            typosBody, typosAdded, err) != kExitOk) {
        return kExitFail;
    }
    std::size_t kept = 0;
    std::vector<std::string> pruned;
    if (backup && keep > 0 && !newBackupCode.empty()) {
        const std::filesystem::path backupsDir =
            std::filesystem::path(root) / "learning" / "backups";
        if (pruneBackups(backupsDir, keep, false, kept, pruned, err) !=
            kExitOk) {
            return kExitFail;
        }
    }
    if (json) {
        out << "{\"weights_added\":" << stats.added
            << ",\"weights_merged\":" << stats.merged
            << ",\"weights_bad\":" << stats.bad
            << ",\"userdict_added\":" << userdictAdded
            << ",\"typos_added\":" << typosAdded;
        if (backup) {
            out << ",\"backup\":\"learning/backups/" << newBackupCode << "\"";
        }
        if (backup && keep > 0) {
            out << ",\"keep\":" << keep << ",\"kept\":" << kept
                << ",\"pruned\":" << pruned.size();
        }
        out << "}\n";
        return kExitOk;
    }
    out << "weights_added=" << stats.added
        << " weights_merged=" << stats.merged
        << " weights_bad=" << stats.bad
        << " userdict_added=" << userdictAdded
        << " typos_added=" << typosAdded;
    if (backup && quiet) {
        out << " backup=learning/backups/" << newBackupCode;
        if (keep > 0) {
            out << " kept=" << kept << " pruned=" << pruned.size();
        }
        out << '\n';
        return kExitOk;
    }
    out << '\n';
    if (backup) {
        out << "backup=learning/backups/" << newBackupCode;
        if (keep > 0) {
            out << " kept=" << kept << " pruned=" << pruned.size();
        }
        out << '\n';
    }
    return kExitOk;
}

/// unbundle 命令行分派：文件模式或 --from-backup 快照模式。
int runUnbundleCommand(const std::vector<std::string> &args,
                       std::ostream &out, std::ostream &err) {
    std::string file;
    bool haveFile = false;
    bool haveCode = false;
    std::string code;
    bool haveDataDir = false;
    std::string dataDir;
    bool backup = false;
    bool verify = false;
    bool json = false;
    bool quiet = false;
    int keep = 0;
    bool haveFromBackup = false;
    std::string fromBackup;
    std::string tablesDir;
    for (std::size_t i = 0; i < args.size(); ++i) {
        const std::string &arg = args[i];
        bool isKeep = false;
        std::string keepRaw;
        if (arg == "--code") {
            if (i + 1 >= args.size()) {
                usage(err);
                return kExitUsage;
            }
            code = args[++i];
            haveCode = true;
        } else if (arg.rfind("--code=", 0) == 0) {
            code = arg.substr(7);
            haveCode = true;
        } else if (arg == "--from-backup") {
            if (i + 1 >= args.size()) {
                usage(err);
                return kExitUsage;
            }
            fromBackup = args[++i];
            haveFromBackup = true;
        } else if (arg.rfind("--from-backup=", 0) == 0) {
            fromBackup = arg.substr(14);
            haveFromBackup = true;
        } else if (arg == "--data-dir") {
            if (i + 1 >= args.size()) {
                usage(err);
                return kExitUsage;
            }
            dataDir = args[++i];
            haveDataDir = true;
        } else if (arg.rfind("--data-dir=", 0) == 0) {
            dataDir = arg.substr(11);
            haveDataDir = true;
        } else if (arg == "--tables-dir") {
            if (i + 1 >= args.size()) {
                usage(err);
                return kExitUsage;
            }
            tablesDir = args[++i];
        } else if (arg.rfind("--tables-dir=", 0) == 0) {
            tablesDir = arg.substr(13);
        } else if (arg == "--keep") {
            if (i + 1 >= args.size()) {
                usage(err);
                return kExitUsage;
            }
            keepRaw = args[++i];
            isKeep = true;
        } else if (arg.rfind("--keep=", 0) == 0) {
            keepRaw = arg.substr(7);
            isKeep = true;
        } else if (arg == "--backup") {
            backup = true;
        } else if (arg == "--verify") {
            verify = true;
        } else if (arg == "--json") {
            json = true;
        } else if (arg == "--quiet") {
            quiet = true;
        } else if (arg.empty() || arg[0] == '-') {
            usage(err);
            return kExitUsage;
        } else if (haveFile) {
            usage(err);
            return kExitUsage;
        } else {
            file = arg;
            haveFile = true;
        }
        if (isKeep) {
            if (keepRaw.empty()) {
                usage(err);
                return kExitUsage;
            }
            long long value = 0;
            bool digitsOk = true;
            for (char c : keepRaw) {
                if (c < '0' || c > '9') {
                    digitsOk = false;
                    break;
                }
                value = value * 10 + (c - '0');
                if (value > 2147483647LL) {
                    digitsOk = false;
                    break;
                }
            }
            if (!digitsOk || value < 1) {
                usage(err);
                return kExitUsage;
            }
            keep = static_cast<int>(value);
        }
    }
    if (keep > 0 && !backup) {
        usage(err);
        return kExitUsage;
    }
    if (haveFromBackup) {
        if (haveFile || haveCode) {
            usage(err);
            return kExitUsage;
        }
        if (fromBackup != "latest" && !isSixDigits(fromBackup)) {
            usage(err);
            return kExitUsage;
        }
        return runUnbundleFromBackup(fromBackup, dataDir, haveDataDir, backup,
                                     verify, json, out, err, keep, quiet);
    }
    if (verify) {
        usage(err);
        return kExitUsage;
    }
    if (!haveFile || !haveCode || !isSixDigits(code)) {
        usage(err);
        return kExitUsage;
    }
    return runUnbundle(file, code, dataDir, haveDataDir, backup, json, out,
                       err, keep, quiet, tablesDir);
}

/// 权重行按 tab 切列，保留空列。
std::vector<std::string> splitTabFields(const std::string &line) {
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

/// 去键分隔符：与 parseRowLocked 同款去 `'`，另去弯撇 `’`。
std::string stripDiffSeparators(std::string_view text) {
    std::string out;
    out.reserve(text.size());
    for (std::size_t i = 0; i < text.size(); ++i) {
        if (text[i] == '\'') {
            continue;
        }
        if (i + 2 < text.size() &&
            static_cast<unsigned char>(text[i]) == 0xE2 &&
            static_cast<unsigned char>(text[i + 1]) == 0x80 &&
            static_cast<unsigned char>(text[i + 2]) == 0x99) {
            i += 2;
            continue;
        }
        out.push_back(text[i]);
    }
    return out;
}

struct DiffWeightRow {
    std::string pattern;
    std::string target;
    double w = 0.0;
    std::size_t nEff = 0;
    std::size_t sessions = 0;
    std::size_t picks = 0;
    std::string source;
};

/// 与 GlobalLearner::parseRowLocked 同口径解析一行权重。
bool parseDiffWeightRow(const std::string &line, DiffWeightRow &row) {
    const auto fields = splitTabFields(line);
    if (fields.size() != 8 && fields.size() != 9) {
        return false;
    }
    row = DiffWeightRow{};
    row.pattern = stripDiffSeparators(fields[0]);
    row.target = fields[1];
    try {
        row.w = std::stod(fields[2]);
        row.nEff = static_cast<std::size_t>(std::stoull(fields[3]));
        row.sessions = static_cast<std::size_t>(std::stoull(fields[4]));
        if (fields.size() == 9) {
            row.picks = static_cast<std::size_t>(std::stoull(fields[8]));
        }
    } catch (...) {
        return false;
    }
    row.source = fields[7];
    return !row.pattern.empty() && !row.target.empty() && row.w > 0.0;
}

struct LocalWeightRow {
    double w = 0.0;
    std::size_t nEff = 0;
    std::size_t sessions = 0;
    std::size_t picks = 0;
};

using LocalWeightTable = std::map<std::string, LocalWeightRow>;

bool isBundleRaw(const std::string &raw) {
    std::string_view text = raw;
    if (text.rfind("\xEF\xBB\xBF", 0) == 0) {
        text.remove_prefix(3);
    }
    const auto newline = text.find('\n');
    std::string_view header =
        newline == std::string_view::npos ? text : text.substr(0, newline);
    if (!header.empty() && header.back() == '\r') {
        header.remove_suffix(1);
    }
    return header == kBundleHeader;
}

/// 只读加载本地权重表；根不存在或文件缺失按空表算，不建目录。
void loadLocalWeightTables(const std::string &root, LocalWeightTable &entries,
                           LocalWeightTable &suppressions) {
    namespace fs = std::filesystem;
    const fs::path weights = fs::path(root) / "learning" / "weights.tsv";
    std::error_code mainEc;
    const bool mainExists = fs::exists(weights, mainEc) && !mainEc;
    std::error_code bakEc;
    const bool bakExists =
        fs::exists(weights.string() + ".bak", bakEc) && !bakEc;
    if (!mainExists && !bakExists) {
        return;
    }
    huixin::LearnConfig config;
    config.dir = root;
    config.enabled = true;
    huixin::GlobalLearner learner(config);
    if (!learner.enabled()) {
        return;
    }
    std::map<std::string, std::size_t> entryPicks;
    std::map<std::string, std::size_t> suppressPicks;
    for (const auto &line : splitLines(learner.dump())) {
        if (line.empty() || line.front() == '#') {
            continue;
        }
        const auto fields = splitTabFields(line);
        if (fields.size() < 9) {
            continue;
        }
        std::size_t picks = 0;
        try {
            picks = static_cast<std::size_t>(std::stoull(fields[8]));
        } catch (...) {
            continue;
        }
        const std::string key =
            stripDiffSeparators(fields[0]) + "\t" + fields[1];
        const bool suppressRow =
            std::string_view(fields[7]) ==
            huixin::GlobalLearner::kSuppressSource;
        auto &table = suppressRow ? suppressPicks : entryPicks;
        auto [it, fresh] = table.emplace(key, picks);
        if (!fresh && picks > it->second) {
            it->second = picks;
        }
    }
    const auto pickOf = [](const std::map<std::string, std::size_t> &picks,
                           const std::string &key) {
        const auto it = picks.find(key);
        return it == picks.end() ? std::size_t{0} : it->second;
    };
    for (const auto &record : learner.listEntries()) {
        const std::string key =
            stripDiffSeparators(record.pattern) + "\t" + record.target;
        entries[key] = LocalWeightRow{record.w, record.nEff, record.sessions,
                                      pickOf(entryPicks, key)};
    }
    for (const auto &record : learner.listSuppressions()) {
        const std::string key =
            stripDiffSeparators(record.pattern) + "\t" + record.target;
        suppressions[key] = LocalWeightRow{
            record.w, record.nEff, record.sessions, pickOf(suppressPicks, key)};
    }
}

/// 只读统计一段条目会新增多少行：与目标文件已有整行及段内前行去重。
int countSegmentAdded(const std::string &path, std::string_view segment,
                      std::size_t &added, std::ostream &err,
                      std::vector<std::string> *outLines = nullptr) {
    added = 0;
    std::string existing;
    std::string reason;
    if (!readOptionalFile(path, existing, reason)) {
        err << reason << '\n';
        return kExitFail;
    }
    std::set<std::string> seen;
    for (const auto &line : splitLines(existing)) {
        if (!line.empty()) {
            seen.insert(line);
        }
    }
    for (const auto &line : splitLines(segment)) {
        if (line.empty() || line.front() == '#') {
            continue;
        }
        if (!seen.insert(line).second) {
            continue;
        }
        ++added;
        if (outLines != nullptr) {
            outLines->push_back(line);
        }
    }
    return kExitOk;
}

/// JSON 字符串转义（不含两侧引号）：常见控制字符两字符转义，其余 <0x20 用 \u00XX。
std::string jsonEscape(std::string_view text) {
    std::string out;
    out.reserve(text.size() + 8);
    for (const char ch : text) {
        const unsigned char byte = static_cast<unsigned char>(ch);
        switch (byte) {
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
                if (byte < 0x20) {
                    char buf[8];
                    std::snprintf(buf, sizeof(buf), "\\u%04X",
                                  static_cast<unsigned int>(byte));
                    out += buf;
                } else {
                    out.push_back(ch);
                }
                break;
        }
    }
    return out;
}

std::string weightJsonItem(const char *op, const DiffWeightRow &row,
                           const char *wText) {
    return std::string("{\"kind\":\"weight\",\"op\":\"") + op +
           "\",\"pattern\":\"" + jsonEscape(row.pattern) +
           "\",\"target\":\"" + jsonEscape(row.target) + "\",\"w\":\"" +
           wText + "\",\"source\":\"" + jsonEscape(row.source) + "\"}";
}

/// 按已解析的三节内容对照当前数据根统计差异，只读不写。
int runDiffContent(const std::string &root, bool bundle,
                   const BundleSections &sections,
                   const std::string &weightsBody, bool list, bool json,
                   std::ostream &out, std::ostream &err, bool quiet = false) {
    LocalWeightTable entries;
    LocalWeightTable suppressions;
    loadLocalWeightTables(root, entries, suppressions);

    std::size_t weightsAdded = 0;
    std::size_t weightsChanged = 0;
    std::size_t weightsSame = 0;
    std::size_t weightsBad = 0;
    std::vector<std::string> weightLines;
    std::vector<std::string> jsonItems;
    for (const auto &line : splitLines(weightsBody)) {
        if (line.empty() || line.front() == '#') {
            continue;
        }
        DiffWeightRow row;
        if (!parseDiffWeightRow(line, row)) {
            ++weightsBad;
            continue;
        }
        const bool suppressRow =
            std::string_view(row.source) ==
            huixin::GlobalLearner::kSuppressSource;
        if (suppressRow && row.w < huixin::GlobalLearner::kSuppressFloor) {
            continue;
        }
        const LocalWeightTable &table = suppressRow ? suppressions : entries;
        const auto iter = table.find(row.pattern + "\t" + row.target);
        if (iter == table.end()) {
            ++weightsAdded;
            if (list) {
                char wbuf[32];
                std::snprintf(wbuf, sizeof(wbuf), "%.4f", row.w);
                weightLines.push_back("+weight " + row.pattern + " -> " +
                                      row.target + " w=" + wbuf + " " +
                                      row.source);
                if (json) {
                    jsonItems.push_back(weightJsonItem("add", row, wbuf));
                }
            }
            continue;
        }
        const LocalWeightRow &local = iter->second;
        if (row.w > local.w || row.nEff > local.nEff ||
            row.sessions > local.sessions || row.picks > local.picks) {
            ++weightsChanged;
            if (list) {
                char wbuf[32];
                std::snprintf(wbuf, sizeof(wbuf), "%.4f", row.w);
                weightLines.push_back("~weight " + row.pattern + " -> " +
                                      row.target + " w=" + wbuf + " " +
                                      row.source);
                if (json) {
                    jsonItems.push_back(weightJsonItem("changed", row, wbuf));
                }
            }
        } else {
            ++weightsSame;
        }
    }
    std::size_t userdictAdded = 0;
    std::size_t typosAdded = 0;
    std::vector<std::string> userdictLines;
    std::vector<std::string> typosLines;
    if (bundle) {
        if (countSegmentAdded(
                (std::filesystem::path(root) / "userdict.txt").string(),
                sections.userdict, userdictAdded, err,
                list ? &userdictLines : nullptr) != kExitOk) {
            return kExitFail;
        }
        if (countSegmentAdded(
                (std::filesystem::path(root) / "learning" / "typos.tsv")
                    .string(),
                sections.typos, typosAdded, err,
                list ? &typosLines : nullptr) != kExitOk) {
            return kExitFail;
        }
    }
    if (json) {
        out << "{\"weights_added\":" << weightsAdded
            << ",\"weights_changed\":" << weightsChanged
            << ",\"weights_same\":" << weightsSame
            << ",\"weights_bad\":" << weightsBad
            << ",\"userdict_added\":" << userdictAdded
            << ",\"typos_added\":" << typosAdded;
        if (list && !quiet) {
            out << ",\"items\":[";
            bool first = true;
            for (const auto &item : jsonItems) {
                if (!first) {
                    out << ',';
                }
                first = false;
                out << item;
            }
            for (const auto &line : userdictLines) {
                if (!first) {
                    out << ',';
                }
                first = false;
                out << "{\"kind\":\"userdict\",\"op\":\"add\",\"line\":\""
                    << jsonEscape(line) << "\"}";
            }
            for (const auto &line : typosLines) {
                if (!first) {
                    out << ',';
                }
                first = false;
                out << "{\"kind\":\"typos\",\"op\":\"add\",\"line\":\""
                    << jsonEscape(line) << "\"}";
            }
            out << ']';
        }
        out << "}\n";
    } else {
        out << "weights_added=" << weightsAdded
            << " weights_changed=" << weightsChanged
            << " weights_same=" << weightsSame << " weights_bad=" << weightsBad
            << " userdict_added=" << userdictAdded
            << " typos_added=" << typosAdded << '\n';
        if (list && !quiet) {
            for (const auto &line : weightLines) {
                out << line << '\n';
            }
            for (const auto &line : userdictLines) {
                out << "+userdict " << line << '\n';
            }
            for (const auto &line : typosLines) {
                out << "+typos " << line << '\n';
            }
        }
    }
    return kExitOk;
}

int runDiff(const std::string &file, const std::string &code,
            const std::string &dataDir, bool hasDataDir, bool list, bool json,
            std::ostream &out, std::ostream &err, bool quiet = false) {
    if (!isSixDigits(code)) {
        usage(err);
        return kExitUsage;
    }
    std::string raw;
    std::string body;
    std::string reason;
    switch (loadExport(file, raw, body, reason,
                       {kWeightsHeader, kBundleHeader})) {
        case LoadStatus::IoError:
            err << reason << '\n';
            return kExitFail;
        case LoadStatus::BadHeader:
            err << reason << '\n';
            return kExitUsage;
        case LoadStatus::Ok:
            break;
    }
    const PackageDigest digest = digestOf(raw);
    if (digest.code != code) {
        err << "配对码不匹配\n";
        return kExitMismatch;
    }
    const std::string root = resolveRoot(dataDir, hasDataDir, err);
    if (root.empty()) {
        return kExitFail;
    }
    const bool bundle = isBundleRaw(raw);
    BundleSections sections;
    std::string weightsBody;
    if (bundle) {
        sections = parseBundleBody(body);
        weightsBody = sections.weights;
    } else {
        weightsBody = body;
    }
    return runDiffContent(root, bundle, sections, weightsBody, list, json, out,
                          err, quiet);
}

/// 从快照直接对照当前数据根预览差异，不写盘、不校验快照码。
int runDiffFromBackup(const std::string &backupCode,
                      const std::string &dataDir, bool hasDataDir, bool list,
                      bool json, bool verify, std::ostream &out,
                      std::ostream &err, bool quiet = false) {
    if (backupCode != "latest" && !isSixDigits(backupCode)) {
        usage(err);
        return kExitUsage;
    }
    const std::string root = resolveRoot(dataDir, hasDataDir, err);
    if (root.empty()) {
        return kExitFail;
    }
    std::string code = backupCode;
    if (backupCode == "latest") {
        const std::vector<SnapshotEntry> snapshots = collectSnapshots(
            std::filesystem::path(root) / "learning" / "backups");
        if (snapshots.empty()) {
            err << "没有可对照的快照: learning/backups\n";
            return kExitFail;
        }
        code = snapshots.front().code;
    }
    const std::filesystem::path backupPath =
        std::filesystem::path(root) / "learning" / "backups" / code;
    const std::string backupRel = "learning/backups/" + code;
    std::error_code ec;
    if (!std::filesystem::is_directory(backupPath, ec) || ec) {
        err << "备份不存在: " << backupRel << '\n';
        return kExitFail;
    }
    const std::filesystem::path weightsPath = backupPath / "weights.tsv";
    const std::filesystem::path userdictPath = backupPath / "userdict.txt";
    const std::filesystem::path typosPath = backupPath / "typos.tsv";
    std::error_code existsEc;
    const bool weightsExists = std::filesystem::exists(weightsPath, existsEc);
    if (existsEc) {
        err << "读不了: " << weightsPath.string() << '\n';
        return kExitFail;
    }
    const bool userdictExists = std::filesystem::exists(userdictPath, existsEc);
    if (existsEc) {
        err << "读不了: " << userdictPath.string() << '\n';
        return kExitFail;
    }
    const bool typosExists = std::filesystem::exists(typosPath, existsEc);
    if (existsEc) {
        err << "读不了: " << typosPath.string() << '\n';
        return kExitFail;
    }
    if (!weightsExists && !userdictExists && !typosExists) {
        err << "备份里没有学习表: " << backupRel << '\n';
        return kExitFail;
    }
    std::string weightsRaw;
    std::string userdictRaw;
    std::string typosRaw;
    std::string reason;
    if (!readOptionalFile(weightsPath.string(), weightsRaw, reason) ||
        !readOptionalFile(userdictPath.string(), userdictRaw, reason) ||
        !readOptionalFile(typosPath.string(), typosRaw, reason)) {
        err << reason << '\n';
        return kExitFail;
    }
    if (verify) {
        const int verifyRc = verifyBackupTables(backupPath, code, err);
        if (verifyRc != kExitOk) {
            return verifyRc;
        }
    }
    std::size_t weightsCount = 0;
    std::size_t userdictCount = 0;
    std::size_t typosCount = 0;
    BundleSections sections;
    sections.weights = filterSectionLines(weightsRaw, weightsCount);
    sections.userdict = filterSectionLines(userdictRaw, userdictCount);
    sections.typos = filterSectionLines(typosRaw, typosCount);
    return runDiffContent(root, true, sections, sections.weights, list, json,
                          out, err, quiet);
}

/// diff 命令行分派：文件模式或 --from-backup 快照模式。
int runDiffCommand(const std::vector<std::string> &args, std::ostream &out,
                   std::ostream &err) {
    std::string file;
    bool haveFile = false;
    bool haveCode = false;
    std::string code;
    bool haveDataDir = false;
    std::string dataDir;
    bool list = false;
    bool json = false;
    bool quiet = false;
    bool verify = false;
    bool haveFromBackup = false;
    std::string fromBackup;
    for (std::size_t i = 0; i < args.size(); ++i) {
        const std::string &arg = args[i];
        if (arg == "--code") {
            if (i + 1 >= args.size()) {
                usage(err);
                return kExitUsage;
            }
            code = args[++i];
            haveCode = true;
        } else if (arg.rfind("--code=", 0) == 0) {
            code = arg.substr(7);
            haveCode = true;
        } else if (arg == "--from-backup") {
            if (i + 1 >= args.size()) {
                usage(err);
                return kExitUsage;
            }
            fromBackup = args[++i];
            haveFromBackup = true;
        } else if (arg.rfind("--from-backup=", 0) == 0) {
            fromBackup = arg.substr(14);
            haveFromBackup = true;
        } else if (arg == "--data-dir") {
            if (i + 1 >= args.size()) {
                usage(err);
                return kExitUsage;
            }
            dataDir = args[++i];
            haveDataDir = true;
        } else if (arg.rfind("--data-dir=", 0) == 0) {
            dataDir = arg.substr(11);
            haveDataDir = true;
        } else if (arg == "--list") {
            list = true;
        } else if (arg == "--json") {
            json = true;
        } else if (arg == "--quiet") {
            quiet = true;
        } else if (arg == "--verify") {
            verify = true;
        } else if (arg.empty() || arg[0] == '-') {
            usage(err);
            return kExitUsage;
        } else if (haveFile) {
            usage(err);
            return kExitUsage;
        } else {
            file = arg;
            haveFile = true;
        }
    }
    if (haveFromBackup) {
        if (haveFile || haveCode) {
            usage(err);
            return kExitUsage;
        }
        if (fromBackup != "latest" && !isSixDigits(fromBackup)) {
            usage(err);
            return kExitUsage;
        }
        return runDiffFromBackup(fromBackup, dataDir, haveDataDir, list, json,
                                 verify, out, err, quiet);
    }
    if (verify) {
        usage(err);
        return kExitUsage;
    }
    if (!haveFile || !haveCode || !isSixDigits(code)) {
        usage(err);
        return kExitUsage;
    }
    return runDiff(file, code, dataDir, haveDataDir, list, json, out, err,
                   quiet);
}

std::string readAll(const std::string &path);

int pruneBackups(const std::filesystem::path &backupsDir, int keep,
                 bool dryRun, std::size_t &kept,
                 std::vector<std::string> &removed, std::ostream &err);

/// 给当前三份学习表打一份快照，码取三份原始字节按固定顺序拼接后的摘要。
int runBackup(const std::string &dataDir, bool hasDataDir, bool json,
              bool dryRun, int keep, std::ostream &out, std::ostream &err,
              bool quiet = false) {
    if (keep > 0 && dryRun) {
        return kExitUsage;
    }
    const std::string root = resolveRoot(dataDir, hasDataDir, err);
    if (root.empty()) {
        return kExitFail;
    }
    const std::filesystem::path rootPath(root);
    const std::filesystem::path tables[] = {
        rootPath / "learning" / "weights.tsv",
        rootPath / "userdict.txt",
        rootPath / "learning" / "typos.tsv",
    };
    std::string material;
    std::size_t files = 0;
    for (const auto &table : tables) {
        std::error_code existsEc;
        const bool exists = std::filesystem::exists(table, existsEc);
        if (existsEc) {
            err << "备份失败: " << table.string() << '\n';
            return kExitFail;
        }
        if (exists) {
            ++files;
        }
        material += readAll(table.string());
    }
    if (files == 0) {
        err << "没有可备份的学习表: " << root << '\n';
        return kExitFail;
    }
    const std::string code = digestOf(material).code;
    if (!dryRun && backupLearningTables(root, code, err) != kExitOk) {
        return kExitFail;
    }
    std::size_t kept = 0;
    std::vector<std::string> removed;
    if (keep > 0) {
        const std::filesystem::path backupsDir =
            rootPath / "learning" / "backups";
        if (pruneBackups(backupsDir, keep, false, kept, removed, err) !=
            kExitOk) {
            return kExitFail;
        }
    }
    if (json) {
        out << "{\"code\":\"" << code << "\",\"files\":" << files
            << ",\"bytes\":" << material.size();
        if (dryRun) {
            out << ",\"dry_run\":true}\n";
        } else {
            out << ",\"path\":\"learning/backups/" << code << '"';
            if (keep > 0) {
                out << ",\"keep\":" << keep << ",\"kept\":" << kept
                    << ",\"removed\":" << removed.size();
            }
            out << "}\n";
        }
    } else {
        out << "code=" << code << " files=" << files
            << " bytes=" << material.size();
        if (keep > 0) {
            if (quiet) {
                out << " kept=" << kept << " removed=" << removed.size()
                    << '\n';
            } else {
                out << '\n';
                out << "kept=" << kept
                    << " removed=" << removed.size() << '\n';
            }
        } else {
            out << '\n';
        }
    }
    return kExitOk;
}

/// 扫描 backupsDir，按修改时间降序、同时间码字典序升序排好。
std::vector<SnapshotEntry> collectSnapshots(
    const std::filesystem::path &backupsDir) {
    std::vector<SnapshotEntry> snapshots;
    std::error_code dirEc;
    if (!std::filesystem::is_directory(backupsDir, dirEc) || dirEc) {
        return snapshots;
    }
    std::error_code iterEc;
    std::filesystem::directory_iterator iter(backupsDir, iterEc);
    const std::filesystem::directory_iterator end;
    while (!iterEc && iter != end) {
        const std::filesystem::path entryPath = iter->path();
        const std::string name = entryPath.filename().string();
        std::error_code typeEc;
        const bool isDir = iter->is_directory(typeEc) && !typeEc;
        if (isDir && isSixDigits(name)) {
            std::error_code timeEc;
            auto time = std::filesystem::last_write_time(entryPath, timeEc);
            if (timeEc) {
                time = std::filesystem::file_time_type::min();
            }
            snapshots.push_back({name, time});
        }
        iter.increment(iterEc);
    }
    std::sort(snapshots.begin(), snapshots.end(),
              [](const SnapshotEntry &a, const SnapshotEntry &b) {
                  if (a.time != b.time) {
                      return a.time > b.time;
                  }
                  return a.code < b.code;
              });
    return snapshots;
}

/// 按修改时间只留最近 keep 份快照目录，其余删掉；只认 6 位数字目录。
int pruneBackups(const std::filesystem::path &backupsDir, int keep,
                 bool dryRun, std::size_t &kept,
                 std::vector<std::string> &removed, std::ostream &err) {
    kept = 0;
    removed.clear();
    if (keep <= 0) {
        return kExitUsage;
    }
    const std::vector<SnapshotEntry> snapshots = collectSnapshots(backupsDir);
    const std::size_t keepCount =
        snapshots.size() < static_cast<std::size_t>(keep)
            ? snapshots.size()
            : static_cast<std::size_t>(keep);
    for (std::size_t i = keepCount; i < snapshots.size(); ++i) {
        const std::string &code = snapshots[i].code;
        if (!dryRun) {
            std::error_code removeEc;
            std::filesystem::remove_all(backupsDir / code, removeEc);
            if (removeEc) {
                err << "删除失败: learning/backups/" << code << '\n';
                return kExitFail;
            }
        }
        removed.push_back(code);
    }
    std::sort(removed.begin(), removed.end());
    kept = keepCount;
    return kExitOk;
}

struct SnapshotStats {
    int files = 0;
    std::uintmax_t bytes = 0;
};

/// 统计一份快照里三份学习表的存在份数与总字节。
SnapshotStats measureSnapshotStats(const std::filesystem::path &dir) {
    static const char *const kTables[] = {"weights.tsv", "userdict.txt",
                                          "typos.tsv"};
    SnapshotStats stats;
    for (const char *name : kTables) {
        const std::filesystem::path tablePath = dir / name;
        std::error_code typeEc;
        if (!std::filesystem::is_regular_file(tablePath, typeEc) || typeEc) {
            continue;
        }
        std::error_code sizeEc;
        const std::uintmax_t size =
            std::filesystem::file_size(tablePath, sizeEc);
        if (sizeEc) {
            continue;
        }
        ++stats.files;
        stats.bytes += size;
    }
    return stats;
}

/// 列出 learning/backups/ 下名字恰为 6 位数字的快照目录。
int runBackups(const std::string &dataDir, bool hasDataDir, bool json,
               std::ostream &out, std::ostream &err, bool detail = false,
               bool quiet = false) {
    const std::string root = resolveRoot(dataDir, hasDataDir, err);
    if (root.empty()) {
        return kExitFail;
    }
    const std::filesystem::path backupsDir =
        std::filesystem::path(root) / "learning" / "backups";
    const std::vector<SnapshotEntry> snapshots = collectSnapshots(backupsDir);
    if (json) {
        const std::string latest =
            snapshots.empty() ? std::string("-") : snapshots.front().code;
        if (quiet) {
            out << "{\"backups\":" << snapshots.size() << ",\"latest\":\""
                << latest << "\"}\n";
            return kExitOk;
        }
        std::vector<std::string> codes;
        codes.reserve(snapshots.size());
        for (const auto &snapshot : snapshots) {
            codes.push_back(snapshot.code);
        }
        std::sort(codes.begin(), codes.end());
        out << "{\"backups\":" << codes.size() << ",\"latest\":\"" << latest
            << "\",\"codes\":[";
        for (size_t i = 0; i < codes.size(); ++i) {
            if (i > 0) {
                out << ',';
            }
            out << '"' << codes[i] << '"';
        }
        out << "]";
        if (detail) {
            out << ",\"items\":[";
            for (size_t i = 0; i < codes.size(); ++i) {
                if (i > 0) {
                    out << ',';
                }
                const SnapshotStats stats =
                    measureSnapshotStats(backupsDir / codes[i]);
                out << "{\"code\":\"" << codes[i] << "\",\"files\":"
                    << stats.files << ",\"bytes\":" << stats.bytes << '}';
            }
            out << "]";
        }
        out << "}\n";
        return kExitOk;
    }
    if (quiet) {
        const std::string latest =
            snapshots.empty() ? std::string("-") : snapshots.front().code;
        out << "backups=" << snapshots.size() << " latest=" << latest << '\n';
        return kExitOk;
    }
    if (snapshots.empty()) {
        return kExitOk;
    }
    std::vector<std::string> codes;
    codes.reserve(snapshots.size());
    for (const auto &snapshot : snapshots) {
        codes.push_back(snapshot.code);
    }
    std::sort(codes.begin(), codes.end());
    for (const auto &code : codes) {
        if (detail) {
            const SnapshotStats stats = measureSnapshotStats(backupsDir / code);
            out << code << " files=" << stats.files << " bytes=" << stats.bytes
                << '\n';
        } else {
            out << code << '\n';
        }
    }
    return kExitOk;
}

/// 解析 backups 子命令参数。
int runBackupsCommand(const std::vector<std::string> &args,
                      std::ostream &out, std::ostream &err) {
    bool haveDataDir = false;
    bool json = false;
    bool detail = false;
    bool quiet = false;
    std::string dataDir;
    for (size_t i = 0; i < args.size(); ++i) {
        const std::string &arg = args[i];
        if (arg == "--json") {
            json = true;
        } else if (arg == "--detail") {
            detail = true;
        } else if (arg == "--quiet") {
            quiet = true;
        } else if (arg == "--data-dir") {
            if (i + 1 >= args.size()) {
                usage(err);
                return kExitUsage;
            }
            dataDir = args[++i];
            haveDataDir = true;
        } else if (arg.rfind("--data-dir=", 0) == 0) {
            dataDir = arg.substr(11);
            haveDataDir = true;
        } else {
            usage(err);
            return kExitUsage;
        }
    }
    return runBackups(dataDir, haveDataDir, json, out, err, detail, quiet);
}

/// 把 learning/backups/<code>/ 里存在的学习表原样复制回数据根。
int runRestore(const std::string &code, const std::string &dataDir,
               bool hasDataDir, bool dryRun, bool verify, bool backup,
               bool exact, bool json, std::ostream &out, std::ostream &err,
               int keep = 0) {
    if (!isSixDigits(code)) {
        usage(err);
        return kExitUsage;
    }
    const std::string root = resolveRoot(dataDir, hasDataDir, err);
    if (root.empty()) {
        return kExitFail;
    }
    const std::filesystem::path rootPath(root);
    const std::filesystem::path backupDir =
        rootPath / "learning" / "backups" / code;
    std::error_code dirEc;
    const bool backupExists =
        std::filesystem::is_directory(backupDir, dirEc);
    if (!backupExists || dirEc) {
        err << "备份不存在: learning/backups/" << code << '\n';
        return kExitFail;
    }
    if (verify) {
        const std::filesystem::path verifyTables[] = {
            backupDir / "weights.tsv",
            backupDir / "userdict.txt",
            backupDir / "typos.tsv",
        };
        std::string material;
        std::size_t files = 0;
        for (const auto &table : verifyTables) {
            std::error_code existsEc;
            const bool exists = std::filesystem::exists(table, existsEc);
            if (existsEc) {
                err << "校验失败: " << table.string() << '\n';
                return kExitFail;
            }
            if (exists) {
                material += readAll(table.string());
                ++files;
            }
        }
        const std::string recomputed =
            files == 0 ? std::string("-") : digestOf(material).code;
        if (files == 0 || recomputed != code) {
            err << "配对码不匹配: learning/backups/" << code
                << " 重算=" << recomputed << '\n';
            return kExitMismatch;
        }
    }
    std::string backupCode = "-";
    if (backup) {
        const std::filesystem::path currentTables[] = {
            rootPath / "learning" / "weights.tsv",
            rootPath / "userdict.txt",
            rootPath / "learning" / "typos.tsv",
        };
        std::string material;
        std::size_t files = 0;
        for (const auto &table : currentTables) {
            std::error_code existsEc;
            const bool exists = std::filesystem::exists(table, existsEc);
            if (existsEc) {
                err << "备份失败: " << table.string() << '\n';
                return kExitFail;
            }
            if (exists) {
                ++files;
            }
            material += readAll(table.string());
        }
        if (files > 0) {
            backupCode = digestOf(material).code;
            if (!dryRun &&
                backupLearningTables(root, backupCode, err) != kExitOk) {
                return kExitFail;
            }
        }
    }
    const std::pair<std::filesystem::path, std::filesystem::path> tables[] = {
        {backupDir / "weights.tsv", rootPath / "learning" / "weights.tsv"},
        {backupDir / "userdict.txt", rootPath / "userdict.txt"},
        {backupDir / "typos.tsv", rootPath / "learning" / "typos.tsv"},
    };
    int copied = 0;
    for (const auto &table : tables) {
        const auto &src = table.first;
        const auto &dst = table.second;
        std::error_code existsEc;
        const bool srcExists = std::filesystem::exists(src, existsEc);
        if (existsEc || !srcExists) {
            continue;
        }
        if (!dryRun) {
            std::error_code parentEc;
            std::filesystem::create_directories(dst.parent_path(), parentEc);
            if (parentEc) {
                err << "恢复失败: " << dst.string() << '\n';
                return kExitFail;
            }
            std::error_code copyEc;
            std::filesystem::copy_file(
                src, dst, std::filesystem::copy_options::overwrite_existing,
                copyEc);
            if (copyEc) {
                err << "恢复失败: " << dst.string() << '\n';
                return kExitFail;
            }
        }
        ++copied;
    }
    int removed = 0;
    if (exact) {
        const std::pair<std::filesystem::path, std::filesystem::path>
            exactTables[] = {
                {backupDir / "weights.tsv",
                 rootPath / "learning" / "weights.tsv"},
                {backupDir / "userdict.txt", rootPath / "userdict.txt"},
                {backupDir / "typos.tsv", rootPath / "learning" / "typos.tsv"},
            };
        for (const auto &table : exactTables) {
            std::error_code snapEc;
            const bool snapExists =
                std::filesystem::exists(table.first, snapEc);
            if (snapEc || snapExists) {
                continue;
            }
            std::error_code liveEc;
            const bool liveExists =
                std::filesystem::exists(table.second, liveEc);
            if (liveEc || !liveExists) {
                continue;
            }
            if (!dryRun) {
                std::error_code removeEc;
                std::filesystem::remove(table.second, removeEc);
                if (removeEc) {
                    err << "删除多余学习表失败: " << table.second.string()
                        << '\n';
                    return kExitFail;
                }
            }
            ++removed;
        }
    }
    std::size_t kept = 0;
    std::vector<std::string> pruned;
    if (backup && keep > 0 && !dryRun && backupCode != "-") {
        const std::filesystem::path backupsDir =
            rootPath / "learning" / "backups";
        if (pruneBackups(backupsDir, keep, false, kept, pruned, err) !=
            kExitOk) {
            return kExitFail;
        }
    }
    if (json) {
        out << "{\"code\":\"" << code << "\",\"files\":" << copied
            << ",\"dry_run\":" << (dryRun ? "true" : "false");
        if (backup) {
            out << ",\"backup\":\"" << backupCode << "\"";
        }
        if (exact) {
            out << ",\"removed\":" << removed;
        }
        if (backup && keep > 0) {
            out << ",\"keep\":" << keep << ",\"kept\":" << kept
                << ",\"pruned\":" << pruned.size();
        }
        out << "}\n";
    } else {
        out << "restored=learning/backups/" << code << " files=" << copied;
        if (backup) {
            out << " backup=" << backupCode;
        }
        if (exact) {
            out << " removed=" << removed;
        }
        if (backup && keep > 0) {
            out << " kept=" << kept << " pruned=" << pruned.size();
        }
        out << '\n';
    }
    return kExitOk;
}

/// 取修改时间最新的快照还原。
int runRestoreLatest(const std::string &dataDir, bool hasDataDir, bool dryRun,
                     bool verify, bool backup, bool exact, bool json,
                     std::ostream &out, std::ostream &err, int keep = 0) {
    const std::string root = resolveRoot(dataDir, hasDataDir, err);
    if (root.empty()) {
        return kExitFail;
    }
    const std::filesystem::path backupsDir =
        std::filesystem::path(root) / "learning" / "backups";
    const std::vector<SnapshotEntry> snapshots = collectSnapshots(backupsDir);
    if (snapshots.empty()) {
        err << "没有可还原的快照: learning/backups\n";
        return kExitFail;
    }
    return runRestore(snapshots.front().code, dataDir, hasDataDir, dryRun,
                      verify, backup, exact, json, out, err, keep);
}


/// 只读校验快照内容与配对码是否一致。
int runVerify(const std::string &code, bool latest,
              const std::string &dataDir, bool hasDataDir, bool json,
              std::ostream &out, std::ostream &err) {
    const std::string root = resolveRoot(dataDir, hasDataDir, err);
    if (root.empty()) {
        return kExitFail;
    }
    const std::filesystem::path backupsDir =
        std::filesystem::path(root) / "learning" / "backups";
    std::string dirCode = code;
    if (latest) {
        const std::vector<SnapshotEntry> snapshots =
            collectSnapshots(backupsDir);
        if (snapshots.empty()) {
            err << "没有可检验的快照: learning/backups\n";
            return kExitFail;
        }
        dirCode = snapshots.front().code;
    } else {
        if (!isSixDigits(code)) {
            usage(err);
            return kExitUsage;
        }
        std::error_code dirEc;
        const bool backupExists =
            std::filesystem::is_directory(backupsDir / code, dirEc);
        if (!backupExists || dirEc) {
            err << "备份不存在: learning/backups/" << code << '\n';
            return kExitFail;
        }
    }
    const std::filesystem::path backupDir = backupsDir / dirCode;
    const std::filesystem::path tables[] = {
        backupDir / "weights.tsv",
        backupDir / "userdict.txt",
        backupDir / "typos.tsv",
    };
    std::string material;
    std::size_t files = 0;
    for (const auto &table : tables) {
        std::error_code existsEc;
        const bool exists = std::filesystem::exists(table, existsEc);
        if (existsEc) {
            err << "校验失败: " << table.string() << '\n';
            return kExitFail;
        }
        if (exists) {
            material += readAll(table.string());
            ++files;
        }
    }
    if (files == 0) {
        err << "备份里没有学习表: learning/backups/" << dirCode << '\n';
        return kExitFail;
    }
    const std::string recomputed = digestOf(material).code;
    const bool match = (recomputed == dirCode);
    if (json) {
        out << "{\"backup\":\"" << dirCode << "\",\"code\":\""
            << recomputed << "\",\"files\":" << files
            << ",\"bytes\":" << material.size()
            << ",\"match\":" << (match ? "true" : "false") << "}\n";
    } else {
        out << "backup=" << dirCode << " code=" << recomputed
            << " files=" << files << " bytes=" << material.size()
            << " match=" << (match ? 1 : 0) << '\n';
    }
    return match ? kExitOk : kExitMismatch;
}

/// 只读校验全部快照并汇总。
int runVerifyAll(const std::string &dataDir, bool hasDataDir, bool json,
                 std::ostream &out, std::ostream &err, bool quiet = false) {
    const std::string root = resolveRoot(dataDir, hasDataDir, err);
    if (root.empty()) {
        return kExitFail;
    }
    const std::filesystem::path backupsDir =
        std::filesystem::path(root) / "learning" / "backups";
    const std::vector<SnapshotEntry> snapshots = collectSnapshots(backupsDir);
    if (snapshots.empty()) {
        err << "没有可检验的快照: learning/backups\n";
        return kExitFail;
    }
    struct VerifyAllResult {
        std::string backup;
        std::string code;
        std::size_t files = 0;
        std::size_t bytes = 0;
        bool match = false;
    };
    std::vector<VerifyAllResult> results;
    results.reserve(snapshots.size());
    std::size_t ok = 0;
    std::size_t bad = 0;
    for (const auto &snapshot : snapshots) {
        const std::filesystem::path backupDir = backupsDir / snapshot.code;
        const std::filesystem::path tables[] = {
            backupDir / "weights.tsv",
            backupDir / "userdict.txt",
            backupDir / "typos.tsv",
        };
        std::string material;
        std::size_t files = 0;
        for (const auto &table : tables) {
            std::error_code existsEc;
            const bool exists = std::filesystem::exists(table, existsEc);
            if (existsEc) {
                err << "校验失败: " << table.string() << '\n';
                return kExitFail;
            }
            if (exists) {
                material += readAll(table.string());
                ++files;
            }
        }
        VerifyAllResult result;
        result.backup = snapshot.code;
        result.files = files;
        result.bytes = material.size();
        if (files == 0) {
            result.code = "-";
            result.bytes = 0;
            result.match = false;
        } else {
            result.code = digestOf(material).code;
            result.match = (result.code == snapshot.code);
        }
        if (result.match) {
            ++ok;
        } else {
            ++bad;
        }
        results.push_back(std::move(result));
    }
    if (json) {
        if (quiet) {
            out << "{\"snapshots\":" << results.size() << ",\"ok\":" << ok
                << ",\"bad\":" << bad << "}\n";
        } else {
            out << "{\"snapshots\":" << results.size() << ",\"ok\":" << ok
                << ",\"bad\":" << bad << ",\"results\":[";
            for (std::size_t i = 0; i < results.size(); ++i) {
                if (i != 0) {
                    out << ',';
                }
                out << "{\"backup\":\"" << results[i].backup
                    << "\",\"code\":\"" << results[i].code
                    << "\",\"files\":" << results[i].files
                    << ",\"bytes\":" << results[i].bytes << ",\"match\":"
                    << (results[i].match ? "true" : "false") << '}';
            }
            out << "]}\n";
        }
    } else {
        if (!quiet) {
            for (const auto &result : results) {
                out << "backup=" << result.backup << " code=" << result.code
                    << " files=" << result.files << " bytes=" << result.bytes
                    << " match=" << (result.match ? 1 : 0) << '\n';
            }
        }
        out << "snapshots=" << results.size() << " ok=" << ok
            << " bad=" << bad << '\n';
    }
    return bad == 0 ? kExitOk : kExitMismatch;
}

/// 解析 verify 子命令参数并分派。
int dispatchVerify(int argc, char **argv, std::ostream &out,
                   std::ostream &err) {
    std::string code;
    bool haveCode = false;
    bool latest = false;
    bool all = false;
    bool haveDataDir = false;
    bool json = false;
    bool quiet = false;
    std::string dataDir;
    for (int i = 2; i < argc; ++i) {
        const std::string arg = argv[i];
        if (arg == "--json") {
            json = true;
        } else if (arg == "--quiet") {
            quiet = true;
        } else if (arg == "--latest") {
            latest = true;
        } else if (arg == "--all") {
            all = true;
        } else if (arg == "--data-dir") {
            if (i + 1 >= argc) {
                usage(err);
                return kExitUsage;
            }
            dataDir = argv[++i];
            haveDataDir = true;
        } else if (arg.rfind("--data-dir=", 0) == 0) {
            dataDir = arg.substr(11);
            haveDataDir = true;
        } else if (!arg.empty() && arg[0] == '-') {
            usage(err);
            return kExitUsage;
        } else if (haveCode) {
            usage(err);
            return kExitUsage;
        } else {
            code = arg;
            haveCode = true;
        }
    }
    const int modeCount = int(all) + int(latest) + int(haveCode);
    if (modeCount != 1 || (!all && !latest && !isSixDigits(code)) ||
        (quiet && !all)) {
        usage(err);
        return kExitUsage;
    }
    if (all) {
        return runVerifyAll(dataDir, haveDataDir, json, out, err, quiet);
    }
    if (latest) {
        return runVerify(std::string(), true, dataDir, haveDataDir, json, out,
                         err);
    }
    return runVerify(code, false, dataDir, haveDataDir, json, out, err);
}

/// 按快照目录修改时间只留最近 keep 份，其余删掉。
int runPrune(int keep, const std::string &dataDir, bool hasDataDir,
             bool dryRun, bool json, std::ostream &out, std::ostream &err,
             bool quiet = false) {
    if (keep <= 0) {
        usage(err);
        return kExitUsage;
    }
    const std::string root = resolveRoot(dataDir, hasDataDir, err);
    if (root.empty()) {
        return kExitFail;
    }
    const std::filesystem::path backupsDir =
        std::filesystem::path(root) / "learning" / "backups";
    std::size_t kept = 0;
    std::vector<std::string> removed;
    if (pruneBackups(backupsDir, keep, dryRun, kept, removed, err) !=
        kExitOk) {
        return kExitFail;
    }
    if (json) {
        if (quiet) {
            out << "{\"keep\":" << keep << ",\"kept\":" << kept
                << ",\"removed_count\":" << removed.size() << "}\n";
            return kExitOk;
        }
        out << "{\"keep\":" << keep << ",\"kept\":" << kept
            << ",\"removed\":[";
        for (std::size_t i = 0; i < removed.size(); ++i) {
            if (i != 0) {
                out << ',';
            }
            out << '"' << removed[i] << '"';
        }
        out << "]}\n";
        return kExitOk;
    }
    if (!quiet) {
        for (const auto &code : removed) {
            out << "removed=" << code << '\n';
        }
    }
    out << "kept=" << kept << " removed=" << removed.size() << '\n';
    return kExitOk;
}

/// 解析 prune 子命令参数并分派。
int dispatchPrune(int argc, char **argv, std::ostream &out,
                  std::ostream &err) {
    int keep = 3;
    bool haveDataDir = false;
    bool dryRun = false;
    bool json = false;
    bool quiet = false;
    std::string dataDir;
    for (int i = 2; i < argc; ++i) {
        const std::string arg = argv[i];
        bool isKeep = false;
        std::string keepRaw;
        if (arg == "--dry-run") {
            dryRun = true;
        } else if (arg == "--json") {
            json = true;
        } else if (arg == "--quiet") {
            quiet = true;
        } else if (arg == "--keep") {
            if (i + 1 >= argc) {
                usage(err);
                return kExitUsage;
            }
            keepRaw = argv[++i];
            isKeep = true;
        } else if (arg.rfind("--keep=", 0) == 0) {
            keepRaw = arg.substr(7);
            isKeep = true;
        } else if (arg == "--data-dir") {
            if (i + 1 >= argc) {
                usage(err);
                return kExitUsage;
            }
            dataDir = argv[++i];
            haveDataDir = true;
        } else if (arg.rfind("--data-dir=", 0) == 0) {
            dataDir = arg.substr(11);
            haveDataDir = true;
        } else {
            usage(err);
            return kExitUsage;
        }
        if (isKeep) {
            if (keepRaw.empty()) {
                usage(err);
                return kExitUsage;
            }
            long long value = 0;
            bool digitsOk = true;
            for (char c : keepRaw) {
                if (c < '0' || c > '9') {
                    digitsOk = false;
                    break;
                }
                value = value * 10 + (c - '0');
                if (value > 2147483647LL) {
                    digitsOk = false;
                    break;
                }
            }
            if (!digitsOk || value < 1) {
                usage(err);
                return kExitUsage;
            }
            keep = static_cast<int>(value);
        }
    }
    return runPrune(keep, dataDir, haveDataDir, dryRun, json, out, err, quiet);
}

/// 只读汇总权重、抑制、用户词库、敲错表条数与快照；校验最新快照配对码。不建目录、不写盘。
int runStatus(const std::string &dataDir, bool hasDataDir, bool json,
              bool strict, std::ostream &out, std::ostream &err,
              bool quiet = false) {
    const std::string root = resolveRoot(dataDir, hasDataDir, err);
    if (root.empty()) {
        return kExitFail;
    }
    std::string userdictRaw;
    std::string typosRaw;
    std::string reason;
    if (!readOptionalFile(
            (std::filesystem::path(root) / "userdict.txt").string(),
            userdictRaw, reason) ||
        !readOptionalFile(
            (std::filesystem::path(root) / "learning" / "typos.tsv").string(),
            typosRaw, reason)) {
        err << reason << '\n';
        return kExitFail;
    }
    LocalWeightTable entries;
    LocalWeightTable suppressions;
    loadLocalWeightTables(root, entries, suppressions);
    std::size_t userdictCount = 0;
    std::size_t typosCount = 0;
    filterSectionLines(userdictRaw, userdictCount);
    filterSectionLines(typosRaw, typosCount);
    const std::filesystem::path backupsDir =
        std::filesystem::path(root) / "learning" / "backups";
    const std::vector<SnapshotEntry> snapshots = collectSnapshots(backupsDir);
    const std::string latest =
        snapshots.empty() ? std::string("-") : snapshots.front().code;
    bool latestOk = false;
    if (!snapshots.empty()) {
        const std::filesystem::path backupDir = backupsDir / latest;
        const std::filesystem::path tables[] = {
            backupDir / "weights.tsv",
            backupDir / "userdict.txt",
            backupDir / "typos.tsv",
        };
        std::string material;
        std::size_t files = 0;
        for (const auto &table : tables) {
            std::error_code existsEc;
            const bool exists = std::filesystem::exists(table, existsEc);
            if (existsEc || !exists) {
                continue;
            }
            material += readAll(table.string());
            ++files;
        }
        if (files > 0) {
            latestOk = digestOf(material).code == latest;
        }
    }
    if (json) {
        out << "{\"weights\":" << entries.size()
            << ",\"suppressions\":" << suppressions.size()
            << ",\"userdict\":" << userdictCount
            << ",\"typos\":" << typosCount
            << ",\"backups\":" << snapshots.size()
            << ",\"latest\":\"" << latest << "\",\"latest_ok\":"
            << (latestOk ? "true" : "false") << "}\n";
    } else if (quiet) {
        out << "weights=" << entries.size()
            << " suppressions=" << suppressions.size()
            << " userdict=" << userdictCount
            << " typos=" << typosCount
            << " backups=" << snapshots.size()
            << " latest=" << latest
            << " latest_ok=" << (latestOk ? 1 : 0) << '\n';
    } else {
        out << "weights=" << entries.size() << '\n';
        out << "suppressions=" << suppressions.size() << '\n';
        out << "userdict=" << userdictCount << '\n';
        out << "typos=" << typosCount << '\n';
        out << "backups=" << snapshots.size() << '\n';
        out << "latest=" << latest << '\n';
        out << "latest_ok=" << (latestOk ? 1 : 0) << '\n';
    }
    if (strict && !latestOk) {
        return kExitMismatch;
    }
    return kExitOk;
}

/// 解析 status 子命令参数。
int runStatusCommand(const std::vector<std::string> &args,
                     std::ostream &out, std::ostream &err) {
    bool haveDataDir = false;
    bool json = false;
    bool strict = false;
    bool quiet = false;
    std::string dataDir;
    for (size_t i = 0; i < args.size(); ++i) {
        const std::string &arg = args[i];
        if (arg == "--json") {
            json = true;
        } else if (arg == "--strict") {
            strict = true;
        } else if (arg == "--quiet") {
            quiet = true;
        } else if (arg == "--data-dir") {
            if (i + 1 >= args.size()) {
                usage(err);
                return kExitUsage;
            }
            dataDir = args[++i];
            haveDataDir = true;
        } else if (arg.rfind("--data-dir=", 0) == 0) {
            dataDir = arg.substr(11);
            haveDataDir = true;
        } else {
            usage(err);
            return kExitUsage;
        }
    }
    return runStatus(dataDir, haveDataDir, json, strict, out, err, quiet);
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

bool writeAll(const std::string &path, const std::string &content) {
    const std::filesystem::path target(path);
    std::error_code ec;
    if (!target.parent_path().empty()) {
        std::filesystem::create_directories(target.parent_path(), ec);
        if (ec) {
            return false;
        }
    }
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    if (!out) {
        return false;
    }
    out << content;
    return out.good();
}

std::map<std::string, std::string> snapshotRoot(const std::string &root) {
    std::map<std::string, std::string> files;
    std::error_code ec;
    if (!std::filesystem::is_directory(root, ec) || ec) {
        return files;
    }
    for (const auto &entry :
         std::filesystem::recursive_directory_iterator(root, ec)) {
        if (ec) {
            break;
        }
        if (!entry.is_regular_file(ec) || ec) {
            continue;
        }
        const auto rel = std::filesystem::relative(entry.path(), root, ec);
        if (ec) {
            continue;
        }
        files[rel.generic_string()] = readAll(entry.path().string());
    }
    return files;
}

// ---- pull --quiet 自检辅助 ----

std::string pullQuietPickOld(int n, const std::string &avoidA,
                             const std::string &avoidB) {
    std::string c = "61000" + std::to_string(n);
    if (c == avoidA || c == avoidB) {
        c = "96" + c.substr(2);
    }
    return c;
}

bool setupPullQuietRoot(const std::string &root,
                        const std::string &liveWeights,
                        const std::string &liveUserdict,
                        const std::string &liveTypos,
                        const std::string &old1, const std::string &old2,
                        const std::string &old3) {
    const std::string backupsDir = root + "/learning/backups";
    const bool wrote =
        writeAll(root + "/learning/weights.tsv", liveWeights) &&
        writeAll(root + "/userdict.txt", liveUserdict) &&
        writeAll(root + "/learning/typos.tsv", liveTypos) &&
        writeAll(backupsDir + "/" + old1 + "/weights.tsv", "# old1\n") &&
        writeAll(backupsDir + "/" + old2 + "/weights.tsv", "# old2\n") &&
        writeAll(backupsDir + "/" + old3 + "/weights.tsv", "# old3\n") &&
        writeAll(backupsDir + "/notes/keep.txt", "keep me\n");
    const auto base = std::filesystem::file_time_type::clock::now() -
        std::chrono::duration_cast<
            std::filesystem::file_time_type::duration>(
            std::chrono::hours(10));
    std::error_code timeEc;
    std::filesystem::last_write_time(backupsDir + "/" + old1, base, timeEc);
    std::filesystem::last_write_time(
        backupsDir + "/" + old2, base + std::chrono::hours(1), timeEc);
    std::filesystem::last_write_time(
        backupsDir + "/" + old3, base + std::chrono::hours(2), timeEc);
    return wrote && !timeEc;
}

std::set<std::string> pullQuietBackupNames(const std::string &root) {
    std::set<std::string> names;
    std::error_code ec;
    std::filesystem::directory_iterator it(
        root + "/learning/backups", ec);
    const std::filesystem::directory_iterator end;
    while (!ec && it != end) {
        names.insert(it->path().filename().string());
        it.increment(ec);
    }
    return names;
}

bool setupPullQuietSnapshotRoot(const std::string &root,
                                const std::string &snapCode,
                                const std::string &snapWeights,
                                const std::string &liveWeights,
                                const std::string &liveUserdict,
                                const std::string &liveTypos,
                                const std::string &old2,
                                const std::string &old3,
                                const std::string &old4) {
    const std::string backupsDir = root + "/learning/backups";
    const bool wrote =
        writeAll(root + "/learning/weights.tsv", liveWeights) &&
        writeAll(root + "/userdict.txt", liveUserdict) &&
        writeAll(root + "/learning/typos.tsv", liveTypos) &&
        writeAll(backupsDir + "/" + snapCode + "/weights.tsv", snapWeights) &&
        writeAll(backupsDir + "/" + old2 + "/weights.tsv", "# old2\n") &&
        writeAll(backupsDir + "/" + old3 + "/weights.tsv", "# old3\n") &&
        writeAll(backupsDir + "/" + old4 + "/weights.tsv", "# old4\n");
    const auto base = std::filesystem::file_time_type::clock::now() -
        std::chrono::duration_cast<
            std::filesystem::file_time_type::duration>(
            std::chrono::hours(10));
    std::error_code timeEc;
    std::filesystem::last_write_time(backupsDir + "/" + old2, base, timeEc);
    std::filesystem::last_write_time(
        backupsDir + "/" + old3, base + std::chrono::hours(1), timeEc);
    std::filesystem::last_write_time(
        backupsDir + "/" + old4, base + std::chrono::hours(2), timeEc);
    std::filesystem::last_write_time(
        backupsDir + "/" + snapCode, base + std::chrono::hours(3), timeEc);
    return wrote && !timeEc;
}

bool selftestPullQuietText(const std::string &work, std::string &detail) {
    const std::string row =
        "pqw\t安静\t0.5000\t3\t2\t2026-01-01T00:00:00\t"
        "2026-01-02T00:00:00\tselect\t0\n";
    const std::string exportContent = std::string(kWeightsHeader) + "\n" + row;
    const std::string exportPath = work + "/pull-quiet-text-export.txt";
    const std::string exportCode = digestOf(exportContent).code;
    const bool wroteExport = writeAll(exportPath, exportContent);
    const std::string liveWeights = "# live b241 w\n";
    const std::string liveUserdict = "b241u\t现行词\n";
    const std::string liveTypos = "b241t\t现行错\n";
    const std::string old1 = pullQuietPickOld(1, exportCode, "");
    const std::string old2 = pullQuietPickOld(2, exportCode, "");
    const std::string old3 = pullQuietPickOld(3, exportCode, "");
    const std::string root = work + "/pull-quiet-text-root";
    const std::string baseRoot = work + "/pull-quiet-text-base-root";
    const bool fixtureOk = wroteExport &&
        setupPullQuietRoot(root, liveWeights, liveUserdict, liveTypos, old1,
                           old2, old3) &&
        setupPullQuietRoot(baseRoot, liveWeights, liveUserdict, liveTypos,
                           old1, old2, old3);
    std::ostringstream out;
    std::ostringstream err;
    std::ostringstream baseOut;
    std::ostringstream baseErr;
    const int rc = runPull(exportPath, exportCode, root, true, true, false,
                           out, err, 2, true);
    const int baseRc = runPull(exportPath, exportCode, baseRoot, true, true,
                               false, baseOut, baseErr, 2, false);
    const std::string text = out.str();
    const std::string baseText = baseOut.str();
    std::string joined = baseText;
    const auto firstNl = joined.find('\n');
    if (firstNl != std::string::npos) {
        joined[firstNl] = ' ';
    }
    const std::string expected = "added=1 merged=0 bad=0 backup=learning/backups/" +
        exportCode + " kept=2 pruned=2\n";
    const auto names = pullQuietBackupNames(root);
    const auto baseNames = pullQuietBackupNames(baseRoot);
    const std::set<std::string> expectedNames = {exportCode, old3, "notes"};
    const bool bytesSame =
        readAll(root + "/learning/weights.tsv") ==
            readAll(baseRoot + "/learning/weights.tsv") &&
        readAll(root + "/userdict.txt") == liveUserdict &&
        readAll(baseRoot + "/userdict.txt") == liveUserdict &&
        readAll(root + "/learning/typos.tsv") == liveTypos &&
        readAll(baseRoot + "/learning/typos.tsv") == liveTypos &&
        readAll(root + "/learning/weights.tsv").find("pqw\t安静\t") !=
            std::string::npos;
    const bool oldGone =
        !std::filesystem::exists(root + "/learning/backups/" + old1) &&
        !std::filesystem::exists(root + "/learning/backups/" + old2) &&
        !std::filesystem::exists(baseRoot + "/learning/backups/" + old1) &&
        !std::filesystem::exists(baseRoot + "/learning/backups/" + old2);
    const bool ok = fixtureOk && rc == kExitOk && err.str().empty() &&
        baseRc == kExitOk && baseErr.str().empty() &&
        splitLines(baseText).size() == 2 && text == expected &&
        text == joined && text.back() == '\n' &&
        splitLines(text).size() == 1 && names == expectedNames &&
        baseNames == expectedNames && bytesSame && oldGone &&
        readAll(root + "/learning/backups/notes/keep.txt") == "keep me\n";
    if (!ok) {
        detail = "rc=" + std::to_string(rc) + " baseRc=" +
            std::to_string(baseRc) + " out=" + text + " baseOut=" + baseText +
            " err=" + err.str() + " baseErr=" + baseErr.str();
    }
    return ok;
}

bool selftestPullQuietNoBackupJson(const std::string &work,
                                   std::string &detail) {
    const std::string row =
        "pqj\t安静json\t0.5000\t3\t2\t2026-01-01T00:00:00\t"
        "2026-01-02T00:00:00\tselect\t0\n";
    const std::string exportContent = std::string(kWeightsHeader) + "\n" + row;
    const std::string exportPath = work + "/pull-quiet-json-export.txt";
    const std::string exportCode = digestOf(exportContent).code;
    const bool wroteExport = writeAll(exportPath, exportContent);
    const std::string liveWeights = "# live b241 json w\n";
    const std::string liveUserdict = "b241ju\t现行词\n";
    const std::string liveTypos = "b241jt\t现行错\n";
    const std::string old1 = pullQuietPickOld(1, exportCode, "");
    const std::string old2 = pullQuietPickOld(2, exportCode, "");
    const std::string old3 = pullQuietPickOld(3, exportCode, "");
    struct QuietCase {
        const char *label;
        bool backup;
        bool json;
        int keep;
    };
    const QuietCase cases[] = {
        {"text-no-backup", false, false, 0},
        {"json-backup-keep2", true, true, 2},
        {"json-no-backup", false, true, 0},
    };
    bool ok = wroteExport;
    for (std::size_t idx = 0; idx < 3; ++idx) {
        const std::string rootA = work + "/pull-quiet-case-" +
            std::to_string(idx) + "-quiet";
        const std::string rootB = work + "/pull-quiet-case-" +
            std::to_string(idx) + "-plain";
        const bool fixtures = setupPullQuietRoot(
            rootA, liveWeights, liveUserdict, liveTypos, old1, old2, old3) &&
            setupPullQuietRoot(rootB, liveWeights, liveUserdict, liveTypos,
                               old1, old2, old3);
        std::ostringstream qOut;
        std::ostringstream qErr;
        std::ostringstream pOut;
        std::ostringstream pErr;
        const int qRc = runPull(exportPath, exportCode, rootA, true,
                                cases[idx].backup, cases[idx].json, qOut, qErr,
                                cases[idx].keep, true);
        const int pRc = runPull(exportPath, exportCode, rootB, true,
                                cases[idx].backup, cases[idx].json, pOut, pErr,
                                cases[idx].keep, false);
        const std::string qText = qOut.str();
        const std::string pText = pOut.str();
        const bool oneLine = !qText.empty() &&
            qText.find('\n') == qText.size() - 1;
        const bool caseOk = fixtures && qRc == kExitOk && pRc == kExitOk &&
            qErr.str().empty() && pErr.str().empty() && qText == pText &&
            oneLine;
        if (!caseOk) {
            ok = false;
            detail += std::string(" ") + cases[idx].label + ":qRc=" +
                std::to_string(qRc) + ",pRc=" + std::to_string(pRc) +
                ",q=" + qText + ",p=" + pText +
                ",qErr=" + qErr.str() + ",pErr=" + pErr.str();
        }
    }
    return ok;
}

void runPullQuietSnapPair(const std::string &rootQ, const std::string &rootP,
                          const std::string &snapCode,
                          const std::string &snapWeights,
                          const std::string &liveWeights,
                          const std::string &liveUserdict,
                          const std::string &liveTypos,
                          const std::string &old2, const std::string &old3,
                          const std::string &old4, bool backup, bool json,
                          bool verify, int keep, std::string &qText,
                          std::string &qErr, int &qRc, std::string &pText,
                          std::string &pErr, int &pRc, bool &fixtureOk) {
    fixtureOk = setupPullQuietSnapshotRoot(
        rootQ, snapCode, snapWeights, liveWeights, liveUserdict, liveTypos,
        old2, old3, old4) &&
        setupPullQuietSnapshotRoot(rootP, snapCode, snapWeights, liveWeights,
                                   liveUserdict, liveTypos, old2, old3, old4);
    std::ostringstream qo;
    std::ostringstream qe;
    std::ostringstream po;
    std::ostringstream pe;
    qRc = runPullFromBackup(snapCode, rootQ, true, backup, verify, json, qo,
                            qe, keep, true);
    pRc = runPullFromBackup(snapCode, rootP, true, backup, verify, json, po,
                            pe, keep, false);
    qText = qo.str();
    qErr = qe.str();
    pText = po.str();
    pErr = pe.str();
}

bool selftestPullQuietFromBackup(const std::string &work,
                                 std::string &detail) {
    const std::string snapRow =
        "pqsnap\t快照安静\t0.4000\t2\t1\t2026-01-01T00:00:00\t"
        "2026-01-02T00:00:00\tselect\t0\n";
    const std::string snapWeights =
        std::string(kWeightsHeader) + "\n" + snapRow;
    const std::string snapCode = digestOf(snapWeights).code;
    const std::string liveWeights = "# live b241 snap w\n";
    const std::string liveUserdict = "b241su\t现行词\n";
    const std::string liveTypos = "b241st\t现行错\n";
    const std::string newCode =
        digestOf(liveWeights + liveUserdict + liveTypos).code;
    const std::string old2 = pullQuietPickOld(2, snapCode, newCode);
    const std::string old3 = pullQuietPickOld(3, snapCode, newCode);
    const std::string old4 = pullQuietPickOld(4, snapCode, newCode);
    bool ok = true;
    const std::string textQ = work + "/pull-quiet-snap-text-q";
    const std::string textP = work + "/pull-quiet-snap-text-p";
    std::string qText;
    std::string qErr;
    std::string pText;
    std::string pErr;
    int qRc = -1;
    int pRc = -1;
    bool fixtureOk = false;
    runPullQuietSnapPair(textQ, textP, snapCode, snapWeights, liveWeights,
                         liveUserdict, liveTypos, old2, old3, old4, true,
                         false, false, 2, qText, qErr, qRc, pText, pErr, pRc,
                         fixtureOk);
    if (!fixtureOk || qRc != kExitOk || pRc != kExitOk || !qErr.empty() ||
        !pErr.empty()) {
        ok = false;
        detail += " text:fixture=" + std::string(fixtureOk ? "true" : "false") +
            ",qRc=" + std::to_string(qRc) + ",pRc=" + std::to_string(pRc) +
            ",qErr=" + qErr + ",pErr=" + pErr;
    }
    std::string joined = pText;
    const auto firstNl = joined.find('\n');
    if (firstNl != std::string::npos) {
        joined[firstNl] = ' ';
    }
    const std::string expectedText = "added=1 merged=0 bad=0 backup=learning/backups/" +
        newCode + " kept=2 pruned=3\n";
    const auto textNames = pullQuietBackupNames(textQ);
    const auto textBaseNames = pullQuietBackupNames(textP);
    const std::set<std::string> expectedNames = {newCode, snapCode};
    if (splitLines(pText).size() != 2 || qText != expectedText ||
        qText != joined || qText.empty() || qText.back() != '\n' ||
        splitLines(qText).size() != 1 || textNames != expectedNames ||
        textBaseNames != expectedNames) {
        ok = false;
        detail += " textShape:q=" + qText + ",p=" + pText;
    }
    const std::string noBackupQ = work + "/pull-quiet-snap-nobackup-q";
    const std::string noBackupP = work + "/pull-quiet-snap-nobackup-p";
    std::string nbQText;
    std::string nbQErr;
    std::string nbPText;
    std::string nbPErr;
    int nbQRc = -1;
    int nbPRc = -1;
    bool nbFixture = false;
    runPullQuietSnapPair(noBackupQ, noBackupP, snapCode, snapWeights,
                         liveWeights, liveUserdict, liveTypos, old2, old3,
                         old4, false, false, false, 0, nbQText, nbQErr,
                         nbQRc, nbPText, nbPErr, nbPRc, nbFixture);
    if (!nbFixture || nbQRc != kExitOk || nbPRc != kExitOk ||
        !nbQErr.empty() || !nbPErr.empty() || nbQText != nbPText ||
        nbQText != "added=1 merged=0 bad=0\n" ||
        splitLines(nbQText).size() != 1) {
        ok = false;
        detail += " noBackup:q=" + nbQText + ",p=" + nbPText;
    }
    const std::string jsonQ = work + "/pull-quiet-snap-json-q";
    const std::string jsonP = work + "/pull-quiet-snap-json-p";
    std::string jQText;
    std::string jQErr;
    std::string jPText;
    std::string jPErr;
    int jQRc = -1;
    int jPRc = -1;
    bool jFixture = false;
    runPullQuietSnapPair(jsonQ, jsonP, snapCode, snapWeights, liveWeights,
                         liveUserdict, liveTypos, old2, old3, old4, true,
                         true, false, 2, jQText, jQErr, jQRc, jPText, jPErr,
                         jPRc, jFixture);
    const std::string expectedJson =
        "{\"added\":1,\"merged\":0,\"bad\":0,\"backup\":"
        "\"learning/backups/" + newCode +
        "\",\"keep\":2,\"kept\":2,\"pruned\":3}\n";
    if (!jFixture || jQRc != kExitOk || jPRc != kExitOk || !jQErr.empty() ||
        !jPErr.empty() || jQText != jPText || jQText != expectedJson ||
        splitLines(jQText).size() != 1) {
        ok = false;
        detail += " json:q=" + jQText + ",p=" + jPText;
    }
    const std::string verifyQ = work + "/pull-quiet-snap-verify-q";
    const std::string verifyP = work + "/pull-quiet-snap-verify-p";
    std::string vQText;
    std::string vQErr;
    std::string vPText;
    std::string vPErr;
    int vQRc = -1;
    int vPRc = -1;
    bool vFixture = false;
    runPullQuietSnapPair(verifyQ, verifyP, snapCode, snapWeights, liveWeights,
                         liveUserdict, liveTypos, old2, old3, old4, true,
                         false, true, 2, vQText, vQErr, vQRc, vPText, vPErr,
                         vPRc, vFixture);
    if (!vFixture || vQRc != kExitOk || vPRc != kExitOk || !vQErr.empty() ||
        !vPErr.empty() || vQText != qText || splitLines(vQText).size() != 1) {
        ok = false;
        detail += " verify:q=" + vQText + ",plainQuery=" + pText +
            ",nonQuietVerify=" + vPText + ",qErr=" + vQErr;
    }
    const std::string tamperRoot = work + "/pull-quiet-snap-tamper";
    const bool tamperFixture = setupPullQuietSnapshotRoot(
        tamperRoot, snapCode, snapWeights, liveWeights, liveUserdict,
        liveTypos, old2, old3, old4) &&
        writeAll(tamperRoot + "/learning/backups/" + snapCode + "/weights.tsv",
                 "# tampered b241\n");
    const std::string liveWBefore = readAll(tamperRoot + "/learning/weights.tsv");
    const std::string liveUBefore = readAll(tamperRoot + "/userdict.txt");
    const std::string liveTBefore = readAll(tamperRoot + "/learning/typos.tsv");
    const auto backupsBefore = pullQuietBackupNames(tamperRoot);
    std::ostringstream tOut;
    std::ostringstream tErr;
    const int tRc = runPullFromBackup(snapCode, tamperRoot, true, true, true,
                                      false, tOut, tErr, 2, true);
    const bool tablesSame =
        readAll(tamperRoot + "/learning/weights.tsv") == liveWBefore &&
        readAll(tamperRoot + "/userdict.txt") == liveUBefore &&
        readAll(tamperRoot + "/learning/typos.tsv") == liveTBefore &&
        pullQuietBackupNames(tamperRoot) == backupsBefore;
    if (!tamperFixture || tRc != kExitMismatch || !tOut.str().empty() ||
        tErr.str().empty() || !tablesSame) {
        ok = false;
        detail += " tamper:rc=" + std::to_string(tRc) + ",out=" + tOut.str() +
            ",err=" + tErr.str();
    }
    return ok;
}

bool selftestPullQuietArgs(const std::string &work, std::string &detail) {
    const std::string row =
        "pqa\t安静参数\t0.5000\t3\t2\t2026-01-01T00:00:00\t"
        "2026-01-02T00:00:00\tselect\t0\n";
    const std::string exportContent = std::string(kWeightsHeader) + "\n" + row;
    const std::string exportPath = work + "/pull-quiet-args-export.txt";
    const std::string exportCode = digestOf(exportContent).code;
    const bool wroteExport = writeAll(exportPath, exportContent);
    const std::string liveWeights = "# live b241 arg w\n";
    const std::string liveUserdict = "b241au\t现行词\n";
    const std::string liveTypos = "b241at\t现行错\n";
    const std::string old1 = pullQuietPickOld(1, exportCode, "");
    const std::string old2 = pullQuietPickOld(2, exportCode, "");
    const std::string old3 = pullQuietPickOld(3, exportCode, "");
    const std::vector<std::string> roots = {
        work + "/pull-quiet-args-single", work + "/pull-quiet-args-double",
        work + "/pull-quiet-args-first", work + "/pull-quiet-args-plain",
        work + "/pull-quiet-args-bad", work + "/pull-quiet-args-nobackup-q",
        work + "/pull-quiet-args-nobackup-p",
        work + "/pull-quiet-args-keep-nobackup"};
    bool ok = wroteExport;
    for (const auto &root : roots) {
        if (!setupPullQuietRoot(root, liveWeights, liveUserdict, liveTypos,
                                old1, old2, old3)) {
            ok = false;
            detail += " fixture failed:" + root;
        }
    }
    const std::string expectedOne = "added=1 merged=0 bad=0 backup=learning/backups/" +
        exportCode + " kept=2 pruned=2\n";
    const std::string expectedTwo =
        "added=1 merged=0 bad=0\nbackup=learning/backups/" + exportCode +
        " kept=2 pruned=2\n";
    std::ostringstream singleOut;
    std::ostringstream singleErr;
    const int singleRc = runPullCommand(
        {exportPath, "--code", exportCode, "--backup", "--keep", "2",
         "--quiet", "--data-dir", roots[0]},
        singleOut, singleErr);
    const bool singleOk = singleRc == kExitOk && singleErr.str().empty() &&
        singleOut.str() == expectedOne && singleOut.str().back() == '\n' &&
        singleOut.str().find('\n') == singleOut.str().size() - 1;
    if (!singleOk) {
        ok = false;
        detail += " single:rc=" + std::to_string(singleRc) + ",out=" +
            singleOut.str() + ",err=" + singleErr.str();
    }
    const auto badBefore = snapshotRoot(roots[4]);
    std::ostringstream badOut;
    std::ostringstream badErr;
    const int badRc = runPullCommand(
        {exportPath, "--code", exportCode, "--backup", "--quiet=1",
         "--data-dir", roots[4]},
        badOut, badErr);
    const auto badAfter = snapshotRoot(roots[4]);
    const bool badOk = badRc == kExitUsage && badOut.str().empty() &&
        !badErr.str().empty() && badBefore == badAfter;
    if (!badOk) {
        ok = false;
        detail += " bad:rc=" + std::to_string(badRc) + ",out=" +
            badOut.str() + ",errLen=" + std::to_string(badErr.str().size());
    }
    std::ostringstream doubleOut;
    std::ostringstream doubleErr;
    const int doubleRc = runPullCommand(
        {exportPath, "--code", exportCode, "--backup", "--keep", "2",
         "--quiet", "--quiet", "--data-dir", roots[1]},
        doubleOut, doubleErr);
    const bool doubleOk = doubleRc == kExitOk && doubleErr.str().empty() &&
        doubleOut.str() == singleOut.str();
    if (!doubleOk) {
        ok = false;
        detail += " double:rc=" + std::to_string(doubleRc) + ",out=" +
            doubleOut.str();
    }
    std::ostringstream firstOut;
    std::ostringstream firstErr;
    const int firstRc = runPullCommand(
        {exportPath, "--code", exportCode, "--quiet", "--backup", "--keep",
         "2", "--data-dir", roots[2]},
        firstOut, firstErr);
    const bool firstOk = firstRc == kExitOk && firstErr.str().empty() &&
        firstOut.str() == singleOut.str();
    if (!firstOk) {
        ok = false;
        detail += " first:rc=" + std::to_string(firstRc) + ",out=" +
            firstOut.str();
    }
    std::ostringstream plainOut;
    std::ostringstream plainErr;
    const int plainRc = runPullCommand(
        {exportPath, "--code", exportCode, "--backup", "--keep", "2",
         "--data-dir", roots[3]},
        plainOut, plainErr);
    const bool plainOk = plainRc == kExitOk && plainErr.str().empty() &&
        plainOut.str() == expectedTwo && plainOut.str() != expectedOne &&
        splitLines(plainOut.str()).size() == 2;
    if (!plainOk) {
        ok = false;
        detail += " plain:rc=" + std::to_string(plainRc) + ",out=" +
            plainOut.str();
    }
    std::ostringstream nbQOut;
    std::ostringstream nbQErr;
    const int nbQRc = runPullCommand(
        {exportPath, "--code", exportCode, "--quiet", "--data-dir", roots[5]},
        nbQOut, nbQErr);
    std::ostringstream nbPOut;
    std::ostringstream nbPErr;
    const int nbPRc = runPullCommand(
        {exportPath, "--code", exportCode, "--data-dir", roots[6]},
        nbPOut, nbPErr);
    const bool nbOk = nbQRc == kExitOk && nbPRc == kExitOk &&
        nbQErr.str().empty() && nbPErr.str().empty() &&
        nbQOut.str() == nbPOut.str() && nbQOut.str() == "added=1 merged=0 bad=0\n";
    if (!nbOk) {
        ok = false;
        detail += " nobackup:qRc=" + std::to_string(nbQRc) + ",pRc=" +
            std::to_string(nbPRc) + ",q=" + nbQOut.str() + ",p=" +
            nbPOut.str();
    }
    const auto keepBefore = snapshotRoot(roots[7]);
    std::ostringstream keepOut;
    std::ostringstream keepErr;
    const int keepRc = runPullCommand(
        {exportPath, "--code", exportCode, "--keep", "2", "--quiet",
         "--data-dir", roots[7]},
        keepOut, keepErr);
    const auto keepAfter = snapshotRoot(roots[7]);
    const bool keepOk = keepRc == kExitUsage && keepOut.str().empty() &&
        !keepErr.str().empty() && keepBefore == keepAfter;
    if (!keepOk) {
        ok = false;
        detail += " keep-nobackup:rc=" + std::to_string(keepRc) + ",out=" +
            keepOut.str();
    }
    return ok;
}

// ---- unbundle --quiet 自检辅助 ----

bool makeUnbundleQuietExport(const std::string &work, const std::string &tag,
                             std::string &exportPath,
                             std::string &exportCode) {
    const std::string srcRoot = work + "/" + tag + "-src";
    exportPath = work + "/" + tag + "-export.txt";
    const std::string srcWeights =
        std::string(kWeightsHeader) + "\n"
        "ubq\t安静权\t0.5000\t3\t2\t2026-01-01T00:00:00\t"
        "2026-01-02T00:00:00\tselect\t0\n";
    const bool srcOk =
        writeAll(srcRoot + "/learning/weights.tsv", srcWeights) &&
        writeAll(srcRoot + "/userdict.txt", "ubqu\t导出词\n") &&
        writeAll(srcRoot + "/learning/typos.tsv", "ubqt\t导出错\n");
    std::ostringstream bundleOut;
    std::ostringstream bundleErr;
    const int rc = runBundle(exportPath, srcRoot, true, false, bundleOut,
                             bundleErr);
    if (!srcOk || rc != kExitOk || !bundleErr.str().empty()) {
        return false;
    }
    exportCode = digestOf(readAll(exportPath)).code;
    return true;
}

std::size_t countNewlines(const std::string &text) {
    std::size_t count = 0;
    for (char ch : text) {
        if (ch == '\n') {
            ++count;
        }
    }
    return count;
}

bool setupUnbundleQuietSnapshotRoot(const std::string &root,
                                    const std::string &snapCode,
                                    const std::string &snapWeights,
                                    const std::string &snapUserdict,
                                    const std::string &snapTypos,
                                    const std::string &liveWeights,
                                    const std::string &liveUserdict,
                                    const std::string &liveTypos,
                                    const std::string &old2,
                                    const std::string &old3,
                                    const std::string &old4) {
    const std::string backupsDir = root + "/learning/backups";
    const std::string snapDir = backupsDir + "/" + snapCode;
    const bool wrote =
        writeAll(root + "/learning/weights.tsv", liveWeights) &&
        writeAll(root + "/userdict.txt", liveUserdict) &&
        writeAll(root + "/learning/typos.tsv", liveTypos) &&
        writeAll(snapDir + "/weights.tsv", snapWeights) &&
        writeAll(snapDir + "/userdict.txt", snapUserdict) &&
        writeAll(snapDir + "/typos.tsv", snapTypos) &&
        writeAll(backupsDir + "/" + old2 + "/weights.tsv", "# old2\n") &&
        writeAll(backupsDir + "/" + old3 + "/weights.tsv", "# old3\n") &&
        writeAll(backupsDir + "/" + old4 + "/weights.tsv", "# old4\n");
    const auto base = std::filesystem::file_time_type::clock::now() -
        std::chrono::duration_cast<
            std::filesystem::file_time_type::duration>(
            std::chrono::hours(10));
    std::error_code timeEc;
    std::filesystem::last_write_time(backupsDir + "/" + old2, base, timeEc);
    std::filesystem::last_write_time(
        backupsDir + "/" + old3, base + std::chrono::hours(1), timeEc);
    std::filesystem::last_write_time(
        backupsDir + "/" + old4, base + std::chrono::hours(2), timeEc);
    std::filesystem::last_write_time(
        snapDir, base + std::chrono::hours(3), timeEc);
    return wrote && !timeEc;
}

bool selftestUnbundleQuietText(const std::string &work, std::string &detail) {
    const std::string tag = "unbundle-quiet-text";
    std::string exportPath;
    std::string exportCode;
    const bool exportOk =
        makeUnbundleQuietExport(work, tag, exportPath, exportCode);
    const std::string liveWeights = "# live b242 w\n";
    const std::string liveUserdict = "b242u\t现行词\n";
    const std::string liveTypos = "b242t\t现行错\n";
    const std::string old1 = pullQuietPickOld(1, exportCode, "");
    const std::string old2 = pullQuietPickOld(2, exportCode, "");
    const std::string old3 = pullQuietPickOld(3, exportCode, "");
    const std::string root = work + "/" + tag + "-root";
    const std::string baseRoot = work + "/" + tag + "-base-root";
    const bool fixtureOk = exportOk &&
        setupPullQuietRoot(root, liveWeights, liveUserdict, liveTypos, old1,
                           old2, old3) &&
        setupPullQuietRoot(baseRoot, liveWeights, liveUserdict, liveTypos,
                           old1, old2, old3);
    std::ostringstream out;
    std::ostringstream err;
    std::ostringstream baseOut;
    std::ostringstream baseErr;
    const int rc = runUnbundle(exportPath, exportCode, root, true, true,
                               false, out, err, 2, true);
    const int baseRc = runUnbundle(exportPath, exportCode, baseRoot, true,
                                   true, false, baseOut, baseErr, 2, false);
    const std::string text = out.str();
    const std::string baseText = baseOut.str();
    std::string joined = baseText;
    const auto firstNl = joined.find('\n');
    if (firstNl != std::string::npos) {
        joined[firstNl] = ' ';
    }
    const std::string expected =
        "weights_added=1 weights_merged=0 weights_bad=0 userdict_added=1 "
        "typos_added=1 backup=learning/backups/" + exportCode +
        " kept=2 pruned=2\n";
    const auto names = pullQuietBackupNames(root);
    const auto baseNames = pullQuietBackupNames(baseRoot);
    const std::set<std::string> expectedNames = {exportCode, old3, "notes"};
    const std::string expUserdict = liveUserdict + "ubqu\t导出词\n";
    const std::string expTypos = liveTypos + "ubqt\t导出错\n";
    const std::string rootWeights = readAll(root + "/learning/weights.tsv");
    const std::string baseRawWeights =
        readAll(baseRoot + "/learning/weights.tsv");
    const bool tablesOk =
        rootWeights == baseRawWeights &&
        rootWeights.find("ubq\t安静权\t") != std::string::npos &&
        readAll(root + "/userdict.txt") == expUserdict &&
        readAll(baseRoot + "/userdict.txt") == expUserdict &&
        readAll(root + "/learning/typos.tsv") == expTypos &&
        readAll(baseRoot + "/learning/typos.tsv") == expTypos &&
        !std::filesystem::exists(root + "/learning/backups/" + old1) &&
        !std::filesystem::exists(root + "/learning/backups/" + old2);
    const bool ok = fixtureOk && rc == kExitOk && err.str().empty() &&
        baseRc == kExitOk && baseErr.str().empty() &&
        countNewlines(text) == 1 && splitLines(text).size() == 1 &&
        splitLines(baseText).size() == 2 && text == expected &&
        text == joined && names == expectedNames && baseNames == expectedNames &&
        tablesOk;
    if (!ok) {
        detail = "rc=" + std::to_string(rc) + " baseRc=" +
            std::to_string(baseRc) + " out=" + text + " baseOut=" + baseText +
            " err=" + err.str() + " baseErr=" + baseErr.str() +
            " namesEq=" + (names == baseNames ? "true" : "false") +
            " tablesOk=" + (tablesOk ? "true" : "false");
    }
    return ok;
}

bool selftestUnbundleQuietNoBackupJson(const std::string &work,
                                       std::string &detail) {
    const std::string tag = "unbundle-quiet-json";
    std::string exportPath;
    std::string exportCode;
    const bool exportOk =
        makeUnbundleQuietExport(work, tag, exportPath, exportCode);
    const std::string liveWeights = "# live b242 json w\n";
    const std::string liveUserdict = "b242ju\t现行词\n";
    const std::string liveTypos = "b242jt\t现行错\n";
    const std::string old1 = pullQuietPickOld(1, exportCode, "");
    const std::string old2 = pullQuietPickOld(2, exportCode, "");
    const std::string old3 = pullQuietPickOld(3, exportCode, "");
    const std::string jsonHead =
        "{\"weights_added\":1,\"weights_merged\":0,\"weights_bad\":0,"
        "\"userdict_added\":1,\"typos_added\":1";
    struct QuietCase {
        const char *label;
        bool backup;
        bool json;
        int keep;
        std::string expected;
    };
    const QuietCase cases[] = {
        {"text-no-backup", false, false, 0,
         "weights_added=1 weights_merged=0 weights_bad=0 userdict_added=1 "
         "typos_added=1\n"},
        {"json-backup-keep2", true, true, 2,
         jsonHead + ",\"backup\":\"learning/backups/" + exportCode +
             "\",\"keep\":2,\"kept\":2,\"pruned\":2}\n"},
        {"json-no-backup", false, true, 0, jsonHead + "}\n"},
    };
    bool ok = exportOk;
    for (std::size_t idx = 0; idx < 3; ++idx) {
        const std::string rootQ =
            work + "/" + tag + "-case-" + std::to_string(idx) + "-quiet";
        const std::string rootP =
            work + "/" + tag + "-case-" + std::to_string(idx) + "-plain";
        const bool fixtures =
            setupPullQuietRoot(rootQ, liveWeights, liveUserdict, liveTypos,
                               old1, old2, old3) &&
            setupPullQuietRoot(rootP, liveWeights, liveUserdict, liveTypos,
                               old1, old2, old3);
        std::ostringstream qOut;
        std::ostringstream qErr;
        std::ostringstream pOut;
        std::ostringstream pErr;
        const int qRc = runUnbundle(exportPath, exportCode, rootQ, true,
                                    cases[idx].backup, cases[idx].json, qOut,
                                    qErr, cases[idx].keep, true);
        const int pRc = runUnbundle(exportPath, exportCode, rootP, true,
                                    cases[idx].backup, cases[idx].json, pOut,
                                    pErr, cases[idx].keep, false);
        const std::string qText = qOut.str();
        const std::string pText = pOut.str();
        const bool oneLine =
            !qText.empty() && qText.find('\n') == qText.size() - 1;
        const bool caseOk = fixtures && qRc == kExitOk && pRc == kExitOk &&
            qErr.str().empty() && pErr.str().empty() && qText == pText &&
            qText == cases[idx].expected && oneLine;
        if (!caseOk) {
            ok = false;
            detail += std::string(" ") + cases[idx].label + ":qRc=" +
                std::to_string(qRc) + ",pRc=" + std::to_string(pRc) +
                ",q=" + qText + ",p=" + pText + ",want=" +
                cases[idx].expected + ",qErr=" + qErr.str() +
                ",pErr=" + pErr.str();
        }
    }
    return ok;
}

bool selftestUnbundleQuietFromBackup(const std::string &work,
                                     std::string &detail) {
    const std::string tag = "unbundle-quiet-snap";
    const std::string snapWeights =
        std::string(kWeightsHeader) + "\n"
        "ubs\t快照权\t0.4000\t2\t1\t2026-01-01T00:00:00\t"
        "2026-01-02T00:00:00\tselect\t0\n";
    const std::string snapUserdict = "ubsu\t快照词\n";
    const std::string snapTypos = "ubst\t快照错\n";
    const std::string snapCode =
        digestOf(snapWeights + snapUserdict + snapTypos).code;
    const std::string liveWeights = "# live b242 snap w\n";
    const std::string liveUserdict = "b242su\t现行词\n";
    const std::string liveTypos = "b242st\t现行错\n";
    const std::string newCode =
        digestOf(liveWeights + liveUserdict + liveTypos).code;
    const std::string old2 = pullQuietPickOld(2, snapCode, newCode);
    const std::string old3 = pullQuietPickOld(3, snapCode, newCode);
    const std::string old4 = pullQuietPickOld(4, snapCode, newCode);
    auto setupSnapRoot = [&](const std::string &root) {
        return setupUnbundleQuietSnapshotRoot(
            root, snapCode, snapWeights, snapUserdict, snapTypos,
            liveWeights, liveUserdict, liveTypos, old2, old3, old4);
    };
    auto runPair = [&](const std::string &label, bool backup, bool json,
                       bool verify, int keep, std::string &qOut,
                       std::string &qErr, int &qRc, std::string &pOut,
                       std::string &pErr, int &pRc, bool &fixtureOk) {
        const std::string rootQ = work + "/" + tag + "-" + label + "-q";
        const std::string rootP = work + "/" + tag + "-" + label + "-p";
        fixtureOk = setupSnapRoot(rootQ) && setupSnapRoot(rootP);
        std::ostringstream qo;
        std::ostringstream qe;
        std::ostringstream po;
        std::ostringstream pe;
        qRc = runUnbundleFromBackup(snapCode, rootQ, true, backup, verify,
                                    json, qo, qe, keep, true);
        pRc = runUnbundleFromBackup(snapCode, rootP, true, backup, verify,
                                    json, po, pe, keep, false);
        qOut = qo.str();
        qErr = qe.str();
        pOut = po.str();
        pErr = pe.str();
    };
    bool ok = true;
    std::string qText;
    std::string qErr;
    std::string pText;
    std::string pErr;
    int qRc = -1;
    int pRc = -1;
    bool fixtureOk = false;
    runPair("text", true, false, false, 2, qText, qErr, qRc, pText, pErr,
            pRc, fixtureOk);
    std::string joined = pText;
    const auto firstNl = joined.find('\n');
    if (firstNl != std::string::npos) {
        joined[firstNl] = ' ';
    }
    const std::string expectedText =
        "weights_added=1 weights_merged=0 weights_bad=0 userdict_added=1 "
        "typos_added=1 backup=learning/backups/" + newCode +
        " kept=2 pruned=3\n";
    const auto textNames = pullQuietBackupNames(work + "/" + tag + "-text-q");
    const auto textBaseNames =
        pullQuietBackupNames(work + "/" + tag + "-text-p");
    const std::set<std::string> expectedNames = {newCode, snapCode};
    if (!fixtureOk || qRc != kExitOk || pRc != kExitOk || !qErr.empty() ||
        !pErr.empty() || splitLines(pText).size() != 2 ||
        qText != expectedText || qText != joined ||
        countNewlines(qText) != 1 || splitLines(qText).size() != 1 ||
        textNames != expectedNames || textBaseNames != expectedNames) {
        ok = false;
        detail += " text:qRc=" + std::to_string(qRc) + ",pRc=" +
            std::to_string(pRc) + ",q=" + qText + ",p=" + pText +
            ",qErr=" + qErr + ",pErr=" + pErr;
    }
    std::string nbQText;
    std::string nbQErr;
    std::string nbPText;
    std::string nbPErr;
    int nbQRc = -1;
    int nbPRc = -1;
    bool nbFixture = false;
    runPair("nobackup", false, false, false, 0, nbQText, nbQErr, nbQRc,
            nbPText, nbPErr, nbPRc, nbFixture);
    if (!nbFixture || nbQRc != kExitOk || nbPRc != kExitOk ||
        !nbQErr.empty() || !nbPErr.empty() || nbQText != nbPText ||
        nbQText !=
            "weights_added=1 weights_merged=0 weights_bad=0 userdict_added=1 "
            "typos_added=1\n" ||
        splitLines(nbQText).size() != 1) {
        ok = false;
        detail += " nobackup:q=" + nbQText + ",p=" + nbPText +
            ",qErr=" + nbQErr;
    }
    std::string jQText;
    std::string jQErr;
    std::string jPText;
    std::string jPErr;
    int jQRc = -1;
    int jPRc = -1;
    bool jFixture = false;
    runPair("json", true, true, false, 2, jQText, jQErr, jQRc, jPText, jPErr,
            jPRc, jFixture);
    const std::string expectedJson =
        "{\"weights_added\":1,\"weights_merged\":0,\"weights_bad\":0,"
        "\"userdict_added\":1,\"typos_added\":1,\"backup\":"
        "\"learning/backups/" + newCode +
        "\",\"keep\":2,\"kept\":2,\"pruned\":3}\n";
    if (!jFixture || jQRc != kExitOk || jPRc != kExitOk || !jQErr.empty() ||
        !jPErr.empty() || jQText != jPText || jQText != expectedJson ||
        splitLines(jQText).size() != 1) {
        ok = false;
        detail += " json:q=" + jQText + ",p=" + jPText + ",qErr=" + jQErr;
    }
    std::string vQText;
    std::string vQErr;
    std::string vPText;
    std::string vPErr;
    int vQRc = -1;
    int vPRc = -1;
    bool vFixture = false;
    runPair("verify", true, false, true, 2, vQText, vQErr, vQRc, vPText, vPErr,
            vPRc, vFixture);
    if (!vFixture || vQRc != kExitOk || vPRc != kExitOk || !vQErr.empty() ||
        !vPErr.empty() || vQText != qText || countNewlines(vQText) != 1) {
        ok = false;
        detail += " verify:q=" + vQText + ",plainQuery=" + qText +
            ",qErr=" + vQErr;
    }
    const std::string tamperRoot = work + "/" + tag + "-tamper";
    const bool tamperFixture = setupSnapRoot(tamperRoot) &&
        writeAll(tamperRoot + "/learning/backups/" + snapCode + "/weights.tsv",
                 "# tampered b242\n");
    const std::string liveWBefore =
        readAll(tamperRoot + "/learning/weights.tsv");
    const std::string liveUBefore =
        readAll(tamperRoot + "/userdict.txt");
    const std::string liveTBefore =
        readAll(tamperRoot + "/learning/typos.tsv");
    const auto backupsBefore = pullQuietBackupNames(tamperRoot);
    std::ostringstream tOut;
    std::ostringstream tErr;
    const int tRc = runUnbundleFromBackup(snapCode, tamperRoot, true, true,
                                          true, false, tOut, tErr, 2, true);
    const bool tablesSame =
        readAll(tamperRoot + "/learning/weights.tsv") == liveWBefore &&
        readAll(tamperRoot + "/userdict.txt") == liveUBefore &&
        readAll(tamperRoot + "/learning/typos.tsv") == liveTBefore &&
        pullQuietBackupNames(tamperRoot) == backupsBefore;
    if (!tamperFixture || tRc != kExitMismatch || !tOut.str().empty() ||
        tErr.str().empty() || !tablesSame) {
        ok = false;
        detail += " tamper:rc=" + std::to_string(tRc) + ",out=" + tOut.str() +
            ",err=" + tErr.str() +
            ",tablesSame=" + (tablesSame ? "true" : "false");
    }
    return ok;
}

bool selftestUnbundleQuietArgs(const std::string &work, std::string &detail) {
    const std::string tag = "unbundle-quiet-args";
    std::string exportPath;
    std::string exportCode;
    const bool exportOk =
        makeUnbundleQuietExport(work, tag, exportPath, exportCode);
    const std::string liveWeights = "# live b242 arg w\n";
    const std::string liveUserdict = "b242au\t现行词\n";
    const std::string liveTypos = "b242at\t现行错\n";
    const std::string old1 = pullQuietPickOld(1, exportCode, "");
    const std::string old2 = pullQuietPickOld(2, exportCode, "");
    const std::string old3 = pullQuietPickOld(3, exportCode, "");
    const std::vector<std::string> roots = {
        work + "/" + tag + "-single", work + "/" + tag + "-double",
        work + "/" + tag + "-first", work + "/" + tag + "-plain",
        work + "/" + tag + "-bad", work + "/" + tag + "-nobackup-q",
        work + "/" + tag + "-nobackup-p", work + "/" + tag + "-keep-nobackup"};
    bool ok = exportOk;
    for (const auto &root : roots) {
        if (!setupPullQuietRoot(root, liveWeights, liveUserdict, liveTypos,
                                old1, old2, old3)) {
            ok = false;
            detail += " fixture failed:" + root;
        }
    }
    const std::string expectedOne =
        "weights_added=1 weights_merged=0 weights_bad=0 userdict_added=1 "
        "typos_added=1 backup=learning/backups/" + exportCode +
        " kept=2 pruned=2\n";
    const std::string expectedTwo =
        "weights_added=1 weights_merged=0 weights_bad=0 userdict_added=1 "
        "typos_added=1\nbackup=learning/backups/" + exportCode +
        " kept=2 pruned=2\n";
    const std::string expectedNoBackup =
        "weights_added=1 weights_merged=0 weights_bad=0 userdict_added=1 "
        "typos_added=1\n";
    std::ostringstream singleOut;
    std::ostringstream singleErr;
    const int singleRc = runUnbundleCommand(
        {exportPath, "--code", exportCode, "--backup", "--keep", "2",
         "--quiet", "--data-dir", roots[0]},
        singleOut, singleErr);
    const bool singleOk = singleRc == kExitOk && singleErr.str().empty() &&
        singleOut.str() == expectedOne &&
        singleOut.str().back() == '\n' &&
        singleOut.str().find('\n') == singleOut.str().size() - 1;
    if (!singleOk) {
        ok = false;
        detail += " single:rc=" + std::to_string(singleRc) + ",out=" +
            singleOut.str() + ",err=" + singleErr.str();
    }
    const auto badBefore = snapshotRoot(roots[4]);
    std::ostringstream badOut;
    std::ostringstream badErr;
    const int badRc = runUnbundleCommand(
        {exportPath, "--code", exportCode, "--backup", "--quiet=1",
         "--data-dir", roots[4]},
        badOut, badErr);
    const auto badAfter = snapshotRoot(roots[4]);
    const bool badOk = badRc == kExitUsage && badOut.str().empty() &&
        !badErr.str().empty() && badBefore == badAfter;
    if (!badOk) {
        ok = false;
        detail += " bad:rc=" + std::to_string(badRc) + ",out=" +
            badOut.str() + ",errLen=" + std::to_string(badErr.str().size());
    }
    std::ostringstream doubleOut;
    std::ostringstream doubleErr;
    const int doubleRc = runUnbundleCommand(
        {exportPath, "--code", exportCode, "--backup", "--keep", "2",
         "--quiet", "--quiet", "--data-dir", roots[1]},
        doubleOut, doubleErr);
    const bool doubleOk = doubleRc == kExitOk && doubleErr.str().empty() &&
        doubleOut.str() == singleOut.str();
    if (!doubleOk) {
        ok = false;
        detail += " double:rc=" + std::to_string(doubleRc) + ",out=" +
            doubleOut.str();
    }
    std::ostringstream firstOut;
    std::ostringstream firstErr;
    const int firstRc = runUnbundleCommand(
        {exportPath, "--code", exportCode, "--quiet", "--backup", "--keep",
         "2", "--data-dir", roots[2]},
        firstOut, firstErr);
    const bool firstOk = firstRc == kExitOk && firstErr.str().empty() &&
        firstOut.str() == singleOut.str();
    if (!firstOk) {
        ok = false;
        detail += " first:rc=" + std::to_string(firstRc) + ",out=" +
            firstOut.str();
    }
    std::ostringstream plainOut;
    std::ostringstream plainErr;
    const int plainRc = runUnbundleCommand(
        {exportPath, "--code", exportCode, "--backup", "--keep", "2",
         "--data-dir", roots[3]},
        plainOut, plainErr);
    const bool plainOk = plainRc == kExitOk && plainErr.str().empty() &&
        plainOut.str() == expectedTwo && plainOut.str() != expectedOne &&
        splitLines(plainOut.str()).size() == 2;
    if (!plainOk) {
        ok = false;
        detail += " plain:rc=" + std::to_string(plainRc) + ",out=" +
            plainOut.str();
    }
    std::ostringstream nbQOut;
    std::ostringstream nbQErr;
    const int nbQRc = runUnbundleCommand(
        {exportPath, "--code", exportCode, "--quiet", "--data-dir", roots[5]},
        nbQOut, nbQErr);
    std::ostringstream nbPOut;
    std::ostringstream nbPErr;
    const int nbPRc = runUnbundleCommand(
        {exportPath, "--code", exportCode, "--data-dir", roots[6]},
        nbPOut, nbPErr);
    const bool nbOk = nbQRc == kExitOk && nbPRc == kExitOk &&
        nbQErr.str().empty() && nbPErr.str().empty() &&
        nbQOut.str() == nbPOut.str() && nbQOut.str() == expectedNoBackup;
    if (!nbOk) {
        ok = false;
        detail += " nobackup:qRc=" + std::to_string(nbQRc) + ",pRc=" +
            std::to_string(nbPRc) + ",q=" + nbQOut.str() + ",p=" +
            nbPOut.str();
    }
    const auto keepBefore = snapshotRoot(roots[7]);
    std::ostringstream keepOut;
    std::ostringstream keepErr;
    const int keepRc = runUnbundleCommand(
        {exportPath, "--code", exportCode, "--keep", "2", "--quiet",
         "--data-dir", roots[7]},
        keepOut, keepErr);
    const auto keepAfter = snapshotRoot(roots[7]);
    const bool keepOk = keepRc == kExitUsage && keepOut.str().empty() &&
        !keepErr.str().empty() && keepBefore == keepAfter;
    if (!keepOk) {
        ok = false;
        detail += " keep-nobackup:rc=" + std::to_string(keepRc) + ",out=" +
            keepOut.str();
    }
    return ok;
}

bool selftestVersionJson(const std::string &work, std::string &detail) {
    std::string exe;
    std::error_code exeEc;
    exe = std::filesystem::read_symlink("/proc/self/exe", exeEc).string();
    if (exeEc) {
        exe.clear();
    }
    if (exe.empty()) {
        detail = "no-exe";
        return false;
    }
    std::error_code ec;
    const auto tempBase = std::filesystem::temp_directory_path(ec);
    if (ec) {
        detail = "no-tmp";
        return false;
    }
    std::string tmpl = (tempBase / "huixin-sync-version-XXXXXX").string();
    std::vector<char> buffer(tmpl.begin(), tmpl.end());
    buffer.push_back('\0');
    if (::mkdtemp(buffer.data()) == nullptr) {
        detail = "mkdtemp";
        return false;
    }
    const std::string root(buffer.data());
    const std::string conf = root + "/conf";
    const std::string data = root + "/data";
    auto exitIs = [](int sysRc, int want) {
        return sysRc != -1 && WIFEXITED(sysRc) &&
            WEXITSTATUS(sysRc) == want;
    };
    int seq = 0;
    auto runCli = [&](const std::string &args, std::string &out,
                      std::string &err, int &sysRc) {
        const std::string tag = std::to_string(++seq);
        const std::string outPath = work + "/version-json-" + tag + "-out.txt";
        const std::string errPath = work + "/version-json-" + tag + "-err.txt";
        const std::string cmd = "env XDG_CONFIG_HOME='" + conf +
            "' XDG_DATA_HOME='" + data + "' '" + exe + "' " + args +
            " > '" + outPath + "' 2> '" + errPath + "'";
        sysRc = std::system(cmd.c_str());
        out.clear();
        err.clear();
        std::error_code capEc;
        if (std::filesystem::exists(outPath, capEc)) {
            std::ifstream in(outPath, std::ios::binary);
            out.assign(std::istreambuf_iterator<char>(in),
                       std::istreambuf_iterator<char>());
        }
        if (std::filesystem::exists(errPath, capEc)) {
            std::ifstream in(errPath, std::ios::binary);
            err.assign(std::istreambuf_iterator<char>(in),
                       std::istreambuf_iterator<char>());
        }
    };
    const std::string ver = HUIXIN_VERSION;
    const std::string textLine = "huixin-sync " + ver + "\n";
    const std::string jsonLine = "{\"version\":\"" + ver + "\"}\n";
    bool ok = true;
    auto expect = [&](const std::string &label, const std::string &args,
                      int wantRc, const std::string &wantOut,
                      bool wantErrEmpty) {
        std::string out;
        std::string err;
        int sysRc = -1;
        runCli(args, out, err, sysRc);
        const bool pass = exitIs(sysRc, wantRc) && out == wantOut &&
            (wantErrEmpty ? err.empty() : !err.empty());
        if (!pass) {
            ok = false;
            detail += " " + label + ":rc=" + std::to_string(sysRc) +
                ",out=" + out + ",errlen=" + std::to_string(err.size());
        }
    };
    expect("version", "--version", kExitOk, textLine, true);
    expect("version-json", "--version --json", kExitOk, jsonLine, true);
    expect("json-version", "--json --version", kExitOk, jsonLine, true);
    expect("version-json-quiet", "--version --json --quiet",
           kExitOk, jsonLine, true);
    expect("json-diff-version", "--json diff --version",
           kExitOk, jsonLine, true);
    expect("version-json-eq", "--version --json=1",
           kExitOk, textLine, true);
    expect("version-eq", "--version=1", kExitUsage, "", false);
    std::error_code walkEc;
    for (std::filesystem::recursive_directory_iterator it(root, walkEc), end;
         !walkEc && it != end; it.increment(walkEc)) {
        ok = false;
        detail += " leftover=" + it->path().string();
    }
    if (walkEc) {
        ok = false;
        detail += " walk=" + walkEc.message();
    }
    std::filesystem::remove_all(root, ec);
    return ok;
}

int selftest() {
    std::error_code ec;
    const auto tempBase = std::filesystem::temp_directory_path(ec);
    if (ec) {
        std::cerr << "拿不到临时目录\n";
        return kExitFail;
    }
    std::string tmpl = (tempBase / "huixin-sync-selftest-XXXXXX").string();
    std::vector<char> buffer(tmpl.begin(), tmpl.end());
    buffer.push_back('\0');
    if (::mkdtemp(buffer.data()) == nullptr) {
        std::cerr << "建不了临时目录: " << std::strerror(errno) << '\n';
        return kExitFail;
    }
    const std::string work(buffer.data());
    const std::string exportFile = work + "/weights-export.txt";
    const std::string badFile = work + "/weights-bad.txt";
    const std::string dataRoot = work + "/data-root";
    const std::string fixtureBody =
        "nihao\t你好\t0.3000\t3\t2\t2026-01-01T00:00:00\t"
        "2026-01-02T00:00:00\tselect\t0\n"
        "shijie\t世界\t0.2000\t2\t1\t2026-01-01T00:00:00\t"
        "2026-01-02T00:00:00\tselect\t0\n"
        "broken-line\n";
    const bool fixturesOk =
        writeAll(exportFile, std::string(kWeightsHeader) + "\n" + fixtureBody) &&
        writeAll(badFile, std::string("# huixin-userdict v1\n") + fixtureBody);
    if (!fixturesOk) {
        std::cerr << "夹具写不进: " << work << '\n';
        std::filesystem::remove_all(work, ec);
        return kExitFail;
    }

    Harness harness;

    // 1. SHA-256 已知向量
    {
        Sha256 empty;
        empty.update("");
        Sha256 abc;
        abc.update("abc");
        const std::string emptyHex = empty.hex();
        const std::string abcHex = abc.hex();
        const bool ok =
            emptyHex ==
                "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855" &&
            abcHex ==
                "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad";
        harness.check("SHA-256 已知向量", ok, emptyHex + " " + abcHex);
    }

    // 2. 同一文件两次 code 输出相同，code= 后恰 6 位数字
    std::ostringstream firstOut;
    std::ostringstream firstErr;
    std::ostringstream secondOut;
    std::ostringstream secondErr;
    const int codeRc1 = runCode(exportFile, false, firstOut, firstErr);
    const int codeRc2 = runCode(exportFile, false, secondOut, secondErr);
    const std::string codeLine = firstOut.str();
    const bool codeShape = codeLine.rfind("code=", 0) == 0 &&
                           codeLine.size() > 11 &&
                           isSixDigits(std::string_view(codeLine).substr(5, 6)) &&
                           codeLine[11] == ' ';
    const std::string pairingCode =
        codeShape ? codeLine.substr(5, 6) : std::string("000000");
    {
        harness.check("code 两次一致",
                      codeRc1 == kExitOk && codeRc2 == kExitOk &&
                          firstErr.str().empty() && secondErr.str().empty() &&
                          codeLine == secondOut.str() && codeShape,
                      codeLine + secondOut.str());
    }

    // 3. 错码 pull 退 3，目标根下 learning/ 不存在
    {
        const std::string wrongCode =
            pairingCode == "000000" ? "000001" : "000000";
        std::ostringstream out;
        std::ostringstream err;
        const int rc =
            runPull(exportFile, wrongCode, dataRoot, true, false, false, out,
                    err);
        std::error_code existsEc;
        const bool learningExists = std::filesystem::exists(
            std::filesystem::path(dataRoot) / "learning", existsEc);
        harness.check("错码 pull 零写入",
                      rc == kExitMismatch && out.str().empty() &&
                          err.str().find("配对码不匹配") != std::string::npos &&
                          !learningExists,
                      "rc=" + std::to_string(rc) + " " + err.str());
    }

    // 4. 正码 pull 退 0，统计与夹具一致，weights.tsv 含预期行
    {
        std::ostringstream out;
        std::ostringstream err;
        const int rc =
            runPull(exportFile, pairingCode, dataRoot, true, false, false, out,
                    err);
        const std::string weights =
            readAll(dataRoot + "/learning/weights.tsv");
        const bool hasRows =
            weights.find("nihao\t你好\t") != std::string::npos &&
            weights.find("shijie\t世界\t") != std::string::npos;
        harness.check("正码 pull 导入",
                      rc == kExitOk && err.str().empty() &&
                          out.str() == "added=2 merged=0 bad=1\n" && hasRows,
                      "rc=" + std::to_string(rc) + " " + out.str() +
                          err.str() + weights);
    }

    // 5. 坏头行：code 与 pull 均退 2，目标根字节不变
    {
        const auto before = snapshotRoot(dataRoot);
        std::ostringstream codeOut;
        std::ostringstream codeErr;
        std::ostringstream pullOut;
        std::ostringstream pullErr;
        const int codeRc = runCode(badFile, false, codeOut, codeErr);
        const int pullRc = runPull(badFile, pairingCode, dataRoot, true, false,
                                   false, pullOut, pullErr);
        const auto after = snapshotRoot(dataRoot);
        harness.check("坏头行拒绝且不写",
                      codeRc == kExitUsage && codeOut.str().empty() &&
                          !codeErr.str().empty() && pullRc == kExitUsage &&
                          pullOut.str().empty() && !pullErr.str().empty() &&
                          before == after,
                      "codeRc=" + std::to_string(codeRc) +
                          " pullRc=" + std::to_string(pullRc));
    }

    // 6. pack 从 dataRoot 导出，摘要与 code 一致，再 pull 进空根
    {
        const std::string packedFile = work + "/packed.txt";
        const std::string emptyRoot = work + "/empty-root";
        std::ostringstream packOut;
        std::ostringstream packErr;
        const int packRc =
            runPack(packedFile, dataRoot, true, false, packOut, packErr);
        std::ostringstream codeOut;
        std::ostringstream codeErr;
        const int codeRc = runCode(packedFile, false, codeOut, codeErr);
        const std::string packLine = packOut.str();
        const std::string codeLine = codeOut.str();
        std::string codeText = codeLine;
        if (!codeText.empty() && codeText.back() == '\n') {
            codeText.pop_back();
        }
        const std::string expectedPack =
            codeText + " entries=2\n";
        const std::string packedRaw = readAll(packedFile);
        const bool headerOk =
            packedRaw.rfind(std::string(kWeightsHeader) + "\n", 0) == 0;
        std::ostringstream pullOut;
        std::ostringstream pullErr;
        int pullRc = kExitFail;
        if (packLine.size() > 5) {
            pullRc = runPull(packedFile, packLine.substr(5, 6), emptyRoot,
                             true, false, false, pullOut, pullErr);
        }
        harness.check("pack 导出并匹配 code",
                      packRc == kExitOk && packErr.str().empty() &&
                          codeRc == kExitOk && codeErr.str().empty() &&
                          codeLine.rfind("code=", 0) == 0 &&
                          packLine == expectedPack && headerOk &&
                          pullRc == kExitOk && pullErr.str().empty() &&
                          pullOut.str() == "added=2 merged=0 bad=0\n",
                      "packRc=" + std::to_string(packRc) + " pack=" +
                          packLine + " code=" + codeLine + " pullRc=" +
                          std::to_string(pullRc) + " pull=" + pullOut.str() +
                          pullErr.str());
    }

    // 7. pack 目标为已存在目录：退 1、stderr 非空、无 .tmp 残留
    {
        const std::string dirTarget = work + "/is-dir";
        std::error_code mkEc;
        std::filesystem::create_directories(dirTarget, mkEc);
        std::ostringstream out;
        std::ostringstream err;
        const int rc = runPack(dirTarget, dataRoot, true, false, out, err);
        const bool tmpLeft =
            std::filesystem::exists(dirTarget + ".tmp", mkEc);
        harness.check("pack 失败清 .tmp",
                      mkEc == std::error_code() && rc == kExitFail &&
                          out.str().empty() && !err.str().empty() && !tmpLeft,
                      "rc=" + std::to_string(rc) + " " + err.str());
    }

    // 8. bundle 导出三段，计数正确，摘要与 code 一致
    const std::string bundleFile = work + "/bundle.txt";
    const std::string unbundleRoot = work + "/unbundle-root";
    const bool bundleFixturesOk =
        writeAll(dataRoot + "/userdict.txt", "# 注释\n会心\thuixin\n") &&
        writeAll(dataRoot + "/learning/typos.tsv", "\nhuixn\t会心\n");
    if (!bundleFixturesOk) {
        std::cerr << "bundle 夹具写不进: " << work << '\n';
        std::filesystem::remove_all(work, ec);
        return kExitFail;
    }
    std::string bundleCode = "000000";
    {
        std::ostringstream out;
        std::ostringstream err;
        const int rc = runBundle(bundleFile, dataRoot, true, false, out, err);
        std::ostringstream codeOut;
        std::ostringstream codeErr;
        const int codeRc = runCode(bundleFile, false, codeOut, codeErr);
        const std::string bundleLine = out.str();
        std::string codeText = codeOut.str();
        if (!codeText.empty() && codeText.back() == '\n') {
            codeText.pop_back();
        }
        const auto entriesPos = bundleLine.find(" entries=");
        const bool prefixMatch =
            entriesPos != std::string::npos &&
            bundleLine.substr(0, entriesPos) == codeText;
        const bool countsOk =
            bundleLine.find(" entries=4 weights=2 userdict=1 typos=1\n") !=
            std::string::npos;
        const std::string raw = readAll(bundleFile);
        const auto weightsPos = raw.find(kWeightsSection);
        const auto userdictPos = raw.find(kUserdictSection);
        const auto typosPos = raw.find(kTyposSection);
        const bool orderOk =
            weightsPos != std::string::npos &&
            userdictPos != std::string::npos &&
            typosPos != std::string::npos && weightsPos < userdictPos &&
            userdictPos < typosPos;
        if (bundleLine.size() > 5) {
            bundleCode = bundleLine.substr(5, 6);
        }
        harness.check("bundle 导出三段且与 code 一致",
                      rc == kExitOk && err.str().empty() &&
                          codeRc == kExitOk && codeErr.str().empty() &&
                          raw.rfind(std::string(kBundleHeader) + "\n", 0) ==
                              0 &&
                          countsOk && prefixMatch && orderOk,
                      "rc=" + std::to_string(rc) + " out=" + bundleLine +
                          " code=" + codeOut.str() + " err=" + err.str());
    }

    // 9. 正码 unbundle 进空根，三份数据都落下
    {
        std::ostringstream out;
        std::ostringstream err;
        const int rc = runUnbundle(bundleFile, bundleCode, unbundleRoot, true,
                                   false, false, out, err);
        const std::string weights =
            readAll(unbundleRoot + "/learning/weights.tsv");
        const std::string userdict = readAll(unbundleRoot + "/userdict.txt");
        const std::string typos =
            readAll(unbundleRoot + "/learning/typos.tsv");
        const bool ok =
            rc == kExitOk && err.str().empty() &&
            out.str() ==
                "weights_added=2 weights_merged=0 weights_bad=0 "
                "userdict_added=1 typos_added=1\n" &&
            weights.find("nihao\t你好\t") != std::string::npos &&
            weights.find("shijie\t世界\t") != std::string::npos &&
            userdict.find("会心\thuixin") != std::string::npos &&
            typos.find("huixn\t会心") != std::string::npos;
        harness.check("正码 unbundle 整份导入", ok,
                      "rc=" + std::to_string(rc) + " out=" + out.str() +
                          " err=" + err.str() + " weights=" + weights +
                          " userdict=" + userdict + " typos=" + typos);
    }

    // 10. 第二次 unbundle 同根：不再新增，三份文件字节不变
    {
        const std::string weightsBefore =
            readAll(unbundleRoot + "/learning/weights.tsv");
        const std::string userdictBefore =
            readAll(unbundleRoot + "/userdict.txt");
        const std::string typosBefore =
            readAll(unbundleRoot + "/learning/typos.tsv");
        std::ostringstream out;
        std::ostringstream err;
        const int rc = runUnbundle(bundleFile, bundleCode, unbundleRoot, true,
                                   false, false, out, err);
        const std::string line = out.str();
        const bool countsOk =
            line.rfind("weights_added=0 ", 0) == 0 &&
            line.find(" userdict_added=0 ") != std::string::npos &&
            line.find(" typos_added=0\n") != std::string::npos;
        const bool unchanged =
            weightsBefore ==
                readAll(unbundleRoot + "/learning/weights.tsv") &&
            userdictBefore == readAll(unbundleRoot + "/userdict.txt") &&
            typosBefore == readAll(unbundleRoot + "/learning/typos.tsv");
        harness.check("重复 unbundle 不新增不改字节",
                      rc == kExitOk && err.str().empty() && countsOk &&
                          unchanged,
                      "rc=" + std::to_string(rc) + " out=" + line +
                          " err=" + err.str());
    }

    // 11. 错码 unbundle 退 3，目标根零写入
    {
        const auto before = snapshotRoot(unbundleRoot);
        const std::string wrongCode =
            bundleCode == "000000" ? "000001" : "000000";
        std::ostringstream out;
        std::ostringstream err;
        const int rc = runUnbundle(bundleFile, wrongCode, unbundleRoot, true,
                                   false, false, out, err);
        const auto after = snapshotRoot(unbundleRoot);
        harness.check("错码 unbundle 零写入",
                      rc == kExitMismatch && out.str().empty() &&
                          err.str().find("配对码不匹配") != std::string::npos &&
                          before == after,
                      "rc=" + std::to_string(rc) + " " + err.str());
    }

    // 12. diff 正码预测新增且零写入
    {
        const std::string diffPackFile = work + "/diff-pack.txt";
        const std::string diffRoot = work + "/diff-root";
        std::ostringstream packOut;
        std::ostringstream packErr;
        const int packRc =
            runPack(diffPackFile, dataRoot, true, false, packOut, packErr);
        std::ostringstream codeOut;
        std::ostringstream codeErr;
        const int codeRc = runCode(diffPackFile, false, codeOut, codeErr);
        const std::string packLine = packOut.str();
        std::string diffCode = "000000";
        if (packLine.size() > 5) {
            diffCode = packLine.substr(5, 6);
        }
        const auto entriesPos = packLine.find(" entries=");
        std::string entriesText;
        if (entriesPos != std::string::npos) {
            entriesText = packLine.substr(entriesPos + 9);
            if (!entriesText.empty() && entriesText.back() == '\n') {
                entriesText.pop_back();
            }
        }
        const auto before = snapshotRoot(diffRoot);
        std::ostringstream out;
        std::ostringstream err;
        const int rc = runDiff(diffPackFile, diffCode, diffRoot, true, false,
                               false, out, err);
        const auto after = snapshotRoot(diffRoot);
        std::error_code existsEc;
        const bool rootExists = std::filesystem::exists(diffRoot, existsEc);
        const std::string expected = "weights_added=" + entriesText +
                                     " weights_changed=0 weights_same=0 "
                                     "weights_bad=0 userdict_added=0 "
                                     "typos_added=0\n";
        harness.check("diff 正码预测新增且零写入",
                      packRc == kExitOk && packErr.str().empty() &&
                          codeRc == kExitOk && codeErr.str().empty() &&
                          !entriesText.empty() && rc == kExitOk &&
                          err.str().empty() && out.str() == expected &&
                          before == after && !rootExists,
                      "rc=" + std::to_string(rc) + " out=" + out.str() +
                          " err=" + err.str() + " expected=" + expected);
    }

    // 13. diff 错码退 3 且零写入
    {
        const std::string diffPackFile = work + "/diff-pack.txt";
        std::ostringstream codeOut;
        std::ostringstream codeErr;
        runCode(diffPackFile, false, codeOut, codeErr);
        const std::string codeLine = codeOut.str();
        const std::string rightCode =
            codeLine.size() >= 11 ? codeLine.substr(5, 6) : "000000";
        const std::string wrongCode =
            rightCode == "000000" ? "000001" : "000000";
        const auto before = snapshotRoot(dataRoot);
        std::ostringstream out;
        std::ostringstream err;
        const int rc = runDiff(diffPackFile, wrongCode, dataRoot, true, false,
                               false, out, err);
        const auto after = snapshotRoot(dataRoot);
        harness.check("diff 错码退 3 且零写入",
                      rc == kExitMismatch && out.str().empty() &&
                          err.str().find("配对码不匹配") != std::string::npos &&
                          before == after,
                      "rc=" + std::to_string(rc) + " out=" + out.str() +
                          " err=" + err.str());
    }

    // 14. diff bundle 三段计数
    {
        std::ostringstream existingOut;
        std::ostringstream existingErr;
        const int existingRc =
            runDiff(bundleFile, bundleCode, dataRoot, true, false, false,
                    existingOut, existingErr);
        const std::string existingExpected =
            "weights_added=0 weights_changed=0 weights_same=2 weights_bad=0 "
            "userdict_added=0 typos_added=0\n";
        const std::string diffBundleRoot = work + "/diff-bundle-root";
        const auto before = snapshotRoot(diffBundleRoot);
        std::ostringstream freshOut;
        std::ostringstream freshErr;
        const int freshRc = runDiff(bundleFile, bundleCode, diffBundleRoot,
                                    true, false, false, freshOut, freshErr);
        const auto after = snapshotRoot(diffBundleRoot);
        std::error_code existsEc;
        const bool rootExists =
            std::filesystem::exists(diffBundleRoot, existsEc);
        const std::string freshExpected =
            "weights_added=2 weights_changed=0 weights_same=0 weights_bad=0 "
            "userdict_added=1 typos_added=1\n";
        harness.check("diff bundle 三段计数",
                      existingRc == kExitOk && existingErr.str().empty() &&
                          existingOut.str() == existingExpected &&
                          freshRc == kExitOk && freshErr.str().empty() &&
                          freshOut.str() == freshExpected && before == after &&
                          !rootExists,
                      "existingRc=" + std::to_string(existingRc) +
                          " existing=" + existingOut.str() +
                          " existingErr=" + existingErr.str() +
                          " freshRc=" + std::to_string(freshRc) +
                          " fresh=" + freshOut.str() + " freshErr=" +
                          freshErr.str());
    }

    // 15. diff --list 明细与计数一致
    {
        const std::string diffPackFile = work + "/diff-pack.txt";
        const std::string diffRoot = work + "/diff-root";
        std::ostringstream codeOut;
        std::ostringstream codeErr;
        runCode(diffPackFile, false, codeOut, codeErr);
        const std::string codeLine = codeOut.str();
        const std::string diffCode =
            codeLine.size() >= 11 ? codeLine.substr(5, 6) : "000000";
        const auto before = snapshotRoot(diffRoot);
        std::ostringstream plainOut;
        std::ostringstream plainErr;
        std::ostringstream listOut;
        std::ostringstream listErr;
        const int plainRc = runDiff(diffPackFile, diffCode, diffRoot, true,
                                    false, false, plainOut, plainErr);
        const int listRc = runDiff(diffPackFile, diffCode, diffRoot, true,
                                   true, false, listOut, listErr);
        const auto after = snapshotRoot(diffRoot);
        std::error_code existsEc;
        const bool rootExists = std::filesystem::exists(diffRoot, existsEc);
        const std::string plain = plainOut.str();
        const std::string listed = listOut.str();
        std::size_t added = 0;
        const auto addedPos = plain.find("weights_added=");
        if (addedPos != std::string::npos) {
            added = std::stoull(plain.substr(addedPos + 14));
        }
        std::size_t weightLineCount = 0;
        for (const auto &line : splitLines(listed)) {
            if (line.rfind("+weight ", 0) == 0) {
                ++weightLineCount;
            }
        }
        harness.check(
            "diff --list 明细与计数一致",
            plainRc == kExitOk && plainErr.str().empty() &&
                listRc == kExitOk && listErr.str().empty() &&
                listed.rfind(plain, 0) == 0 &&
                listed.find("+weight nihao -> 你好 w=0.3000 select\n") !=
                    std::string::npos &&
                listed.find("+weight shijie -> 世界 w=0.2000 select\n") !=
                    std::string::npos &&
                added > 0 && weightLineCount == added && before == after &&
                !rootExists,
            "plainRc=" + std::to_string(plainRc) + " plain=" + plain +
                " listRc=" + std::to_string(listRc) + " list=" + listed +
                " plainErr=" + plainErr.str() + " listErr=" + listErr.str());
    }

    // 16. diff --list 错码无输出
    {
        const std::string diffPackFile = work + "/diff-pack.txt";
        std::ostringstream codeOut;
        std::ostringstream codeErr;
        runCode(diffPackFile, false, codeOut, codeErr);
        const std::string codeLine = codeOut.str();
        const std::string rightCode =
            codeLine.size() >= 11 ? codeLine.substr(5, 6) : "000000";
        const std::string wrongCode =
            rightCode == "000000" ? "000001" : "000000";
        const auto before = snapshotRoot(dataRoot);
        std::ostringstream out;
        std::ostringstream err;
        const int rc = runDiff(diffPackFile, wrongCode, dataRoot, true, true,
                               false, out, err);
        const auto after = snapshotRoot(dataRoot);
        harness.check("diff --list 错码无输出",
                      rc == kExitMismatch && out.str().empty() &&
                          err.str().find("配对码不匹配") != std::string::npos &&
                          before == after,
                      "rc=" + std::to_string(rc) + " out=" + out.str() +
                          " err=" + err.str());
    }

    // 17. diff --list bundle 两段明细
    {
        const std::string diffBundleRoot = work + "/diff-bundle-root";
        const auto freshBefore = snapshotRoot(diffBundleRoot);
        std::ostringstream freshOut;
        std::ostringstream freshErr;
        const int freshRc = runDiff(bundleFile, bundleCode, diffBundleRoot,
                                    true, true, false, freshOut, freshErr);
        const auto freshAfter = snapshotRoot(diffBundleRoot);
        const std::string fresh = freshOut.str();
        std::size_t weightLines = 0;
        std::size_t userdictLines = 0;
        std::size_t typosLines = 0;
        for (const auto &line : splitLines(fresh)) {
            if (line.rfind("+weight ", 0) == 0) {
                ++weightLines;
            } else if (line.rfind("+userdict ", 0) == 0) {
                ++userdictLines;
            } else if (line.rfind("+typos ", 0) == 0) {
                ++typosLines;
            }
        }
        const bool freshOk =
            freshRc == kExitOk && freshErr.str().empty() &&
            fresh.rfind("weights_added=2 ", 0) == 0 && weightLines == 2 &&
            userdictLines == 1 && typosLines == 1 &&
            fresh.find("+userdict 会心\thuixin\n") != std::string::npos &&
            fresh.find("+typos huixn\t会心\n") != std::string::npos &&
            freshBefore == freshAfter;
        const auto existingBefore = snapshotRoot(dataRoot);
        std::ostringstream existingOut;
        std::ostringstream existingErr;
        const int existingRc =
            runDiff(bundleFile, bundleCode, dataRoot, true, true, false,
                    existingOut, existingErr);
        const auto existingAfter = snapshotRoot(dataRoot);
        const std::string existing = existingOut.str();
        const auto existingLines = splitLines(existing);
        bool anyPlus = false;
        for (const auto &line : existingLines) {
            if (!line.empty() && line.front() == '+') {
                anyPlus = true;
            }
        }
        const bool existingOk =
            existingRc == kExitOk && existingErr.str().empty() &&
            existingLines.size() == 1 && !anyPlus &&
            existingBefore == existingAfter;
        harness.check(
            "diff --list bundle 两段明细", freshOk && existingOk,
            "freshRc=" + std::to_string(freshRc) + " fresh=" + fresh +
                " freshErr=" + freshErr.str() +
                " existingRc=" + std::to_string(existingRc) +
                " existing=" + existing +
                " existingErr=" + existingErr.str());
    }

    // 18. pull --backup 备份原内容
    const std::string pullBackupFile = work + "/pull-backup.txt";
    std::string pullBackupCode = "000000";
    {
        const bool pullBackupFixtureOk = writeAll(
            pullBackupFile,
            std::string(kWeightsHeader) + "\n" +
                "ceshi\t测试\t0.5000\t1\t0\t2026-01-01T00:00:00\t"
                "2026-01-02T00:00:00\tselect\t0\n");
        std::ostringstream fixtureCodeOut;
        std::ostringstream fixtureCodeErr;
        const int fixtureCodeRc =
            pullBackupFixtureOk
                ? runCode(pullBackupFile, false, fixtureCodeOut, fixtureCodeErr)
                : kExitFail;
        const std::string fixtureCodeLine = fixtureCodeOut.str();
        if (fixtureCodeLine.size() >= 11) {
            pullBackupCode = fixtureCodeLine.substr(5, 6);
        }
        const std::string oldWeights =
            readAll(dataRoot + "/learning/weights.tsv");
        const std::string oldUserdict = readAll(dataRoot + "/userdict.txt");
        const std::string oldTypos =
            readAll(dataRoot + "/learning/typos.tsv");
        std::ostringstream out;
        std::ostringstream err;
        const int rc = runPull(pullBackupFile, pullBackupCode, dataRoot, true,
                               true, false, out, err);
        const std::string backupDir =
            dataRoot + "/learning/backups/" + pullBackupCode;
        const std::string outText = out.str();
        const auto outLines = splitLines(outText);
        const std::string backupWeights = readAll(backupDir + "/weights.tsv");
        const std::string backupUserdict =
            readAll(backupDir + "/userdict.txt");
        const std::string backupTypos = readAll(backupDir + "/typos.tsv");
        const auto backupsBefore = snapshotRoot(dataRoot + "/learning/backups");
        std::ostringstream secondOut;
        std::ostringstream secondErr;
        const int secondRc = runPull(pullBackupFile, pullBackupCode, dataRoot,
                                     true, false, false, secondOut, secondErr);
        const auto backupsAfter = snapshotRoot(dataRoot + "/learning/backups");
        const auto secondLines = splitLines(secondOut.str());
        harness.check(
            "pull --backup 备份原内容",
            fixtureCodeRc == kExitOk && fixtureCodeErr.str().empty() &&
                rc == kExitOk && err.str().empty() && outLines.size() == 2 &&
                outLines[0].rfind("added=", 0) == 0 &&
                outLines[1] ==
                    "backup=learning/backups/" + pullBackupCode &&
                outText.back() == '\n' && backupWeights == oldWeights &&
                backupUserdict == oldUserdict && backupTypos == oldTypos &&
                secondRc == kExitOk && secondErr.str().empty() &&
                secondLines.size() == 1 &&
                secondLines[0].rfind("added=", 0) == 0 &&
                secondOut.str().find("backup=") == std::string::npos &&
                backupsBefore == backupsAfter,
            "rc=" + std::to_string(rc) + " out=" + outText + " err=" +
                err.str() + " secondRc=" + std::to_string(secondRc) +
                " secondOut=" + secondOut.str() + " secondErr=" +
                secondErr.str());
    }

    // 19. unbundle --backup 备份三份表
    {
        const std::string oldWeights =
            readAll(unbundleRoot + "/learning/weights.tsv");
        const std::string oldUserdict =
            readAll(unbundleRoot + "/userdict.txt");
        const std::string oldTypos =
            readAll(unbundleRoot + "/learning/typos.tsv");
        std::ostringstream out;
        std::ostringstream err;
        const int rc = runUnbundle(bundleFile, bundleCode, unbundleRoot, true,
                                   true, false, out, err);
        const std::string outText = out.str();
        const auto outLines = splitLines(outText);
        const std::string backupDir =
            unbundleRoot + "/learning/backups/" + bundleCode;
        const bool tablesOk =
            readAll(backupDir + "/weights.tsv") == oldWeights &&
            readAll(backupDir + "/userdict.txt") == oldUserdict &&
            readAll(backupDir + "/typos.tsv") == oldTypos;
        harness.check(
            "unbundle --backup 备份三份表",
            rc == kExitOk && err.str().empty() && outLines.size() == 2 &&
                outLines[0].rfind("weights_added=", 0) == 0 &&
                outLines[1] == "backup=learning/backups/" + bundleCode &&
                tablesOk,
            "rc=" + std::to_string(rc) + " out=" + outText + " err=" +
                err.str() + " tablesOk=" + (tablesOk ? "true" : "false"));
    }

    // 20. 不加 --backup 无 backups 目录
    {
        const std::string noBackupRoot = work + "/no-backup-root";
        std::ostringstream pullOut;
        std::ostringstream pullErr;
        const int pullRc = runPull(exportFile, pairingCode, noBackupRoot, true,
                                   false, false, pullOut, pullErr);
        std::ostringstream unbundleOut;
        std::ostringstream unbundleErr;
        const int unbundleRc =
            runUnbundle(bundleFile, bundleCode, noBackupRoot, true, false,
                        false, unbundleOut, unbundleErr);
        const auto pullLines = splitLines(pullOut.str());
        const auto unbundleLines = splitLines(unbundleOut.str());
        std::error_code existsEc;
        const bool backupsExists = std::filesystem::exists(
            std::filesystem::path(noBackupRoot) / "learning" / "backups",
            existsEc);
        harness.check(
            "不加 --backup 无 backups 目录",
            pullRc == kExitOk && pullErr.str().empty() &&
                pullLines.size() == 1 &&
                pullLines[0].rfind("added=", 0) == 0 &&
                pullOut.str().find("backup=") == std::string::npos &&
                unbundleRc == kExitOk && unbundleErr.str().empty() &&
                unbundleLines.size() == 1 &&
                unbundleLines[0].rfind("weights_added=", 0) == 0 &&
                unbundleOut.str().find("backup=") == std::string::npos &&
                !backupsExists && existsEc == std::error_code(),
            "pullRc=" + std::to_string(pullRc) + " pullOut=" + pullOut.str() +
                " pullErr=" + pullErr.str() +
                " unbundleRc=" + std::to_string(unbundleRc) +
                " unbundleOut=" + unbundleOut.str() +
                " unbundleErr=" + unbundleErr.str() +
                " backupsExists=" + (backupsExists ? "true" : "false"));
    }

    // 21. 错码 --backup 零写入
    {
        const auto before = snapshotRoot(dataRoot);
        std::string wrongCode = "000000";
        if (wrongCode == pairingCode || wrongCode == bundleCode) {
            wrongCode = "000001";
        }
        if (wrongCode == pairingCode || wrongCode == bundleCode) {
            wrongCode = "000002";
        }
        std::ostringstream pullOut;
        std::ostringstream pullErr;
        const int pullRc = runPull(pullBackupFile, wrongCode, dataRoot, true,
                                   true, false, pullOut, pullErr);
        std::ostringstream unbundleOut;
        std::ostringstream unbundleErr;
        const int unbundleRc =
            runUnbundle(bundleFile, wrongCode, dataRoot, true, true,
                        false, unbundleOut, unbundleErr);
        const auto after = snapshotRoot(dataRoot);
        std::error_code existsEc;
        const bool backupDirExists = std::filesystem::exists(
            std::filesystem::path(dataRoot) / "learning" / "backups" /
                wrongCode,
            existsEc);
        harness.check(
            "错码 --backup 零写入",
            pullRc == kExitMismatch && pullOut.str().empty() &&
                pullErr.str().find("配对码不匹配") != std::string::npos &&
                unbundleRc == kExitMismatch && unbundleOut.str().empty() &&
                unbundleErr.str().find("配对码不匹配") !=
                    std::string::npos &&
                before == after && !backupDirExists,
            "pullRc=" + std::to_string(pullRc) + " pullOut=" + pullOut.str() +
                " pullErr=" + pullErr.str() +
                " unbundleRc=" + std::to_string(unbundleRc) +
                " unbundleOut=" + unbundleOut.str() +
                " unbundleErr=" + unbundleErr.str() +
                " backupDirExists=" +
                (backupDirExists ? "true" : "false"));
    }

    // 22. backups 列出快照
    {
        const std::string backupListRoot = work + "/backup-list-root";
        std::ostringstream firstOut;
        std::ostringstream firstErr;
        const int firstRc = runPull(exportFile, pairingCode, backupListRoot,
                                    true, true, false, firstOut, firstErr);
        const std::string backupsPath =
            backupListRoot + "/learning/backups";
        const bool junkOk =
            writeAll(backupsPath + "/not-a-code.txt", "junk\n") &&
            std::filesystem::create_directories(backupsPath + "/123", ec);
        std::ostringstream secondOut;
        std::ostringstream secondErr;
        const int secondRc = runPull(pullBackupFile, pullBackupCode,
                                     backupListRoot, true, true, false,
                                     secondOut, secondErr);
        std::ostringstream listOut;
        std::ostringstream listErr;
        const int listRc =
            runBackups(backupListRoot, true, false, listOut, listErr);
        std::vector<std::string> expectedCodes = {pairingCode,
                                                   pullBackupCode};
        std::sort(expectedCodes.begin(), expectedCodes.end());
        std::string expectedList;
        for (const auto &code : expectedCodes) {
            expectedList += code + "\n";
        }
        const std::string cleanRoot = work + "/backup-list-clean-root";
        std::ostringstream cleanOut;
        std::ostringstream cleanErr;
        const int cleanRc =
            runBackups(cleanRoot, true, false, cleanOut, cleanErr);
        std::error_code cleanEc;
        const bool cleanBackupsExists = std::filesystem::exists(
            std::filesystem::path(cleanRoot) / "learning" / "backups",
            cleanEc);
        harness.check(
            "backups 列出快照",
            firstRc == kExitOk && firstErr.str().empty() && junkOk &&
                secondRc == kExitOk && secondErr.str().empty() &&
                listRc == kExitOk && listErr.str().empty() &&
                listOut.str() == expectedList && cleanRc == kExitOk &&
                cleanErr.str().empty() && cleanOut.str().empty() &&
                !cleanBackupsExists,
            "firstRc=" + std::to_string(firstRc) +
                " secondRc=" + std::to_string(secondRc) +
                " listRc=" + std::to_string(listRc) +
                " list=" + listOut.str() + " listErr=" + listErr.str() +
                " expected=" + expectedList +
                " cleanRc=" + std::to_string(cleanRc) +
                " cleanOut=" + cleanOut.str() +
                " cleanErr=" + cleanErr.str() +
                " cleanBackupsExists=" +
                (cleanBackupsExists ? "true" : "false"));
    }

    // 23. restore 还原三份表
    {
        const std::string backupDir =
            unbundleRoot + "/learning/backups/" + bundleCode;
        const std::string backupWeights = readAll(backupDir + "/weights.tsv");
        const std::string backupUserdict =
            readAll(backupDir + "/userdict.txt");
        const std::string backupTypos = readAll(backupDir + "/typos.tsv");
        const bool changedOk =
            writeAll(unbundleRoot + "/learning/weights.tsv",
                     "# changed weights\n") &&
            writeAll(unbundleRoot + "/userdict.txt", "changed-userdict\n") &&
            writeAll(unbundleRoot + "/learning/typos.tsv",
                     "changed-typos\n");
        std::ostringstream out;
        std::ostringstream err;
        const int rc = runRestore(bundleCode, unbundleRoot, true, false,
                                  false, false, false, false, out, err);
        const bool restoredOk =
            readAll(unbundleRoot + "/learning/weights.tsv") ==
                backupWeights &&
            readAll(unbundleRoot + "/userdict.txt") == backupUserdict &&
            readAll(unbundleRoot + "/learning/typos.tsv") == backupTypos;
        harness.check(
            "restore 还原三份表",
            changedOk && rc == kExitOk && err.str().empty() &&
                out.str() ==
                    "restored=learning/backups/" + bundleCode + " files=3\n" &&
                restoredOk,
            "rc=" + std::to_string(rc) + " out=" + out.str() + " err=" +
                err.str() + " changedOk=" + (changedOk ? "true" : "false") +
                " restoredOk=" + (restoredOk ? "true" : "false"));
    }

    // 24. restore 未知码退 1
    {
        const auto before = snapshotRoot(dataRoot);
        std::ostringstream out;
        std::ostringstream err;
        const int rc = runRestore("999999", dataRoot, true, false, false,
                                  false, false, false, out, err);
        const auto after = snapshotRoot(dataRoot);
        harness.check(
            "restore 未知码退 1",
            rc == kExitFail && out.str().empty() &&
                err.str() == "备份不存在: learning/backups/999999\n" &&
                before == after,
            "rc=" + std::to_string(rc) + " out=" + out.str() + " err=" +
                err.str());
    }

    // 25. restore 只还原快照里的文件
    {
        const std::string restorePartialRoot = work + "/restore-partial-root";
        const std::string partialWeights = std::string(kWeightsHeader) +
                                           "\npartial\t部分\t0.1000\t1\t0\t"
                                           "2026-01-01T00:00:00\t"
                                           "2026-01-02T00:00:00\tselect\t0\n";
        const bool partialFixtureOk =
            writeAll(restorePartialRoot + "/learning/weights.tsv",
                     partialWeights);
        std::ostringstream pullOut;
        std::ostringstream pullErr;
        const int pullRc = runPull(exportFile, pairingCode,
                                   restorePartialRoot, true, true, false,
                                   pullOut, pullErr);
        const std::string backupDir =
            restorePartialRoot + "/learning/backups/" + pairingCode;
        const std::string backupWeights = readAll(backupDir + "/weights.tsv");
        const std::string userdictSentinel = "sentinel-userdict\n";
        const std::string typosSentinel = "sentinel-typos\n";
        const bool sentinelsOk =
            writeAll(restorePartialRoot + "/userdict.txt",
                     userdictSentinel) &&
            writeAll(restorePartialRoot + "/learning/typos.tsv",
                     typosSentinel) &&
            writeAll(restorePartialRoot + "/learning/weights.tsv",
                     "# broken weights\n");
        std::ostringstream out;
        std::ostringstream err;
        const int rc = runRestore(pairingCode, restorePartialRoot, true,
                                  false, false, false, false, false, out, err);
        const bool filesOk =
            readAll(restorePartialRoot + "/learning/weights.tsv") ==
                backupWeights &&
            readAll(restorePartialRoot + "/userdict.txt") ==
                userdictSentinel &&
            readAll(restorePartialRoot + "/learning/typos.tsv") ==
                typosSentinel;
        harness.check(
            "restore 只还原快照里的文件",
            partialFixtureOk && pullRc == kExitOk && pullErr.str().empty() &&
                sentinelsOk && rc == kExitOk && err.str().empty() &&
                out.str() == "restored=learning/backups/" + pairingCode +
                                 " files=1\n" &&
                backupWeights == partialWeights && filesOk,
            "pullRc=" + std::to_string(pullRc) + " rc=" +
                std::to_string(rc) + " out=" + out.str() + " err=" +
                err.str() + " filesOk=" + (filesOk ? "true" : "false"));
    }

    // 26. prune 保留最新三份
    const std::string pruneRoot = work + "/prune-root";
    {
        const std::string backups = pruneRoot + "/learning/backups";
        const char *codes[] = {"111111", "222222", "333333", "444444",
                               "555555"};
        bool fixtureOk = true;
        const auto base = std::filesystem::file_time_type(
            std::chrono::duration_cast<
                std::filesystem::file_time_type::duration>(
                std::chrono::hours(100000)));
        for (int i = 0; i < 5; ++i) {
            const std::string dir = backups + "/" + codes[i];
            fixtureOk = fixtureOk &&
                        writeAll(dir + "/weights.tsv",
                                 std::string("# ") + codes[i] + "\n");
            std::error_code timeEc;
            std::filesystem::last_write_time(
                dir, base + std::chrono::hours(i), timeEc);
            if (timeEc) {
                fixtureOk = false;
            }
        }
        std::ostringstream out;
        std::ostringstream err;
        const int rc = runPrune(3, pruneRoot, true, false, false, out, err);
        std::error_code checkEc;
        const bool dirsOk =
            !std::filesystem::exists(backups + "/111111", checkEc) &&
            !std::filesystem::exists(backups + "/222222", checkEc) &&
            std::filesystem::is_directory(backups + "/333333", checkEc) &&
            std::filesystem::is_directory(backups + "/444444", checkEc) &&
            std::filesystem::is_directory(backups + "/555555", checkEc);
        const std::string expectedOut =
            "removed=111111\nremoved=222222\nkept=3 removed=2\n";
        harness.check(
            "prune 保留最新三份",
            fixtureOk && rc == kExitOk && err.str().empty() &&
                out.str() == expectedOut && dirsOk,
            "rc=" + std::to_string(rc) + " out=" + out.str() + " err=" +
                err.str() + " dirsOk=" + (dirsOk ? "true" : "false"));
    }

    // 27. prune 跳过非快照条目
    {
        const std::string backups = pruneRoot + "/learning/backups";
        const std::string notesContent = "keep me\n";
        const std::string notesPath = backups + "/notes.txt";
        const bool extraOk =
            writeAll(notesPath, notesContent) &&
            writeAll(backups + "/123/weights.tsv", "# three\n");
        std::ostringstream out;
        std::ostringstream err;
        const int rc = runPrune(1, pruneRoot, true, false, false, out, err);
        std::error_code checkEc;
        const bool remainOk =
            std::filesystem::is_directory(backups + "/555555", checkEc) &&
            !std::filesystem::exists(backups + "/333333", checkEc) &&
            !std::filesystem::exists(backups + "/444444", checkEc) &&
            std::filesystem::is_directory(backups + "/123", checkEc) &&
            std::filesystem::is_regular_file(notesPath, checkEc) &&
            readAll(notesPath) == notesContent;
        const std::string expectedOut =
            "removed=333333\nremoved=444444\nkept=1 removed=2\n";
        harness.check(
            "prune 跳过非快照条目",
            extraOk && rc == kExitOk && err.str().empty() &&
                out.str() == expectedOut && remainOk,
            "rc=" + std::to_string(rc) + " out=" + out.str() + " err=" +
                err.str() + " remainOk=" + (remainOk ? "true" : "false"));
    }

    // 28. prune 空根无目录
    {
        const std::string pruneEmptyRoot = work + "/prune-empty-root";
        std::ostringstream out;
        std::ostringstream err;
        const int rc = runPrune(3, pruneEmptyRoot, true, false, false, out, err);
        std::error_code checkEc;
        const bool backupsExists = std::filesystem::exists(
            pruneEmptyRoot + "/learning/backups", checkEc);
        harness.check(
            "prune 空根无目录",
            rc == kExitOk && err.str().empty() &&
                out.str() == "kept=0 removed=0\n" && !backupsExists,
            "rc=" + std::to_string(rc) + " out=" + out.str() + " err=" +
                err.str() + " backupsExists=" +
                (backupsExists ? "true" : "false"));
    }

    // 29. prune keep 非正退 2
    {
        const auto before = snapshotRoot(pruneRoot);
        std::ostringstream zeroOut;
        std::ostringstream zeroErr;
        const int zeroRc =
            runPrune(0, pruneRoot, true, false, false, zeroOut, zeroErr);
        std::ostringstream negOut;
        std::ostringstream negErr;
        const int negRc =
            runPrune(-1, pruneRoot, true, false, false, negOut, negErr);
        const auto after = snapshotRoot(pruneRoot);
        harness.check(
            "prune keep 非正退 2",
            zeroRc == kExitUsage && zeroOut.str().empty() &&
                !zeroErr.str().empty() && negRc == kExitUsage &&
                negOut.str().empty() && !negErr.str().empty() &&
                before == after,
            "zeroRc=" + std::to_string(zeroRc) + " zeroOut=" + zeroOut.str() +
                " zeroErr=" + zeroErr.str() +
                " negRc=" + std::to_string(negRc) + " negOut=" + negOut.str() +
                " negErr=" + negErr.str() +
                " same=" + (before == after ? "true" : "false"));
    }

    // 30. status 空根计数为零
    {
        const std::string statusEmptyRoot = work + "/status-empty-root";
        std::ostringstream out;
        std::ostringstream err;
        const int rc = runStatus(statusEmptyRoot, true, false, false, out, err);
        std::error_code checkEc;
        const bool learningExists =
            std::filesystem::exists(statusEmptyRoot + "/learning", checkEc);
        const std::string expectedOut =
            "weights=0\nsuppressions=0\nuserdict=0\ntypos=0\nbackups=0\n"
            "latest=-\nlatest_ok=0\n";
        harness.check(
            "status 空根计数为零",
            rc == kExitOk && err.str().empty() && out.str() == expectedOut &&
                !learningExists,
            "rc=" + std::to_string(rc) + " out=" + out.str() + " err=" +
                err.str() + " learningExists=" +
                (learningExists ? "true" : "false"));
    }

    // 31. status 权重与快照计数
    {
        const std::string statusRoot = work + "/status-root";
        const std::string weightsBody =
            std::string(kWeightsHeader) + "\n" +
            "nihao\t你好\t0.3000\t3\t2\t2026-01-01T00:00:00\t"
            "2026-01-02T00:00:00\tselect\t0\n"
            "shijie\t世界\t0.2000\t2\t1\t2026-01-01T00:00:00\t"
            "2026-01-02T00:00:00\tselect\t0\n"
            "nihao\t你号\t0.0500\t1\t1\t2026-01-01T00:00:00\t"
            "2026-01-02T00:00:00\tsuppress\t0\n";
        bool fixtureOk =
            writeAll(statusRoot + "/learning/weights.tsv", weightsBody);
        const std::string backups = statusRoot + "/learning/backups";
        const auto base = std::filesystem::file_time_type(
            std::chrono::duration_cast<
                std::filesystem::file_time_type::duration>(
                std::chrono::hours(100000)));
        const std::pair<const char *, int> snapshots[] = {
            {"111111", 0}, {"222222", 2}, {"333333", 1}};
        for (const auto &snap : snapshots) {
            const std::string dir = backups + "/" + snap.first;
            fixtureOk = fixtureOk &&
                        writeAll(dir + "/weights.tsv",
                                 std::string("# ") + snap.first + "\n");
            std::error_code timeEc;
            std::filesystem::last_write_time(
                dir, base + std::chrono::hours(snap.second), timeEc);
            if (timeEc) {
                fixtureOk = false;
            }
        }
        fixtureOk = fixtureOk &&
                    writeAll(backups + "/notes.txt", "keep me\n") &&
                    writeAll(backups + "/123/weights.tsv", "# three\n");
        const auto before = snapshotRoot(statusRoot);
        std::ostringstream out;
        std::ostringstream err;
        const int rc = runStatus(statusRoot, true, false, false, out, err);
        const auto after = snapshotRoot(statusRoot);
        const std::string expectedOut =
            "weights=2\nsuppressions=1\nuserdict=0\ntypos=0\nbackups=3\n"
            "latest=222222\nlatest_ok=0\n";
        harness.check(
            "status 权重与快照计数",
            fixtureOk && rc == kExitOk && err.str().empty() &&
                out.str() == expectedOut && before == after,
            "rc=" + std::to_string(rc) + " out=" + out.str() + " err=" +
                err.str() + " fixtureOk=" + (fixtureOk ? "true" : "false") +
                " same=" + (before == after ? "true" : "false"));
    }

    // 32. status 根为空退 1
    {
        std::ostringstream out;
        std::ostringstream err;
        const int rc = runStatus("", true, false, false, out, err);
        harness.check(
            "status 根为空退 1",
            rc == kExitFail && out.str().empty() &&
                err.str() == "找不到数据目录：给 --data-dir\n",
            "rc=" + std::to_string(rc) + " out=" + out.str() +
                " err=" + err.str());
    }

    // 33. status --json 空根计数为零
    {
        const std::string statusJsonEmptyRoot =
            work + "/status-json-empty-root";
        std::ostringstream out;
        std::ostringstream err;
        const int rc = runStatus(statusJsonEmptyRoot, true, true, false, out, err);
        std::error_code checkEc;
        const bool learningExists = std::filesystem::exists(
            statusJsonEmptyRoot + "/learning", checkEc);
        const std::string expectedOut =
            "{\"weights\":0,\"suppressions\":0,\"userdict\":0,\"typos\":0,"
            "\"backups\":0,\"latest\":\"-\",\"latest_ok\":false}\n";
        harness.check(
            "status --json 空根计数为零",
            rc == kExitOk && err.str().empty() && out.str() == expectedOut &&
                !learningExists,
            "rc=" + std::to_string(rc) + " out=" + out.str() + " err=" +
                err.str() + " learningExists=" +
                (learningExists ? "true" : "false"));
    }

    // 34. status --json 权重与快照计数
    {
        const std::string statusJsonRoot = work + "/status-json-root";
        const std::string weightsBody =
            std::string(kWeightsHeader) + "\n" +
            "nihao\t你好\t0.3000\t3\t2\t2026-01-01T00:00:00\t"
            "2026-01-02T00:00:00\tselect\t0\n"
            "nihao\t你号\t0.0500\t1\t1\t2026-01-01T00:00:00\t"
            "2026-01-02T00:00:00\tsuppress\t0\n";
        const std::string backups = statusJsonRoot + "/learning/backups";
        bool fixtureOk =
            writeAll(statusJsonRoot + "/learning/weights.tsv", weightsBody) &&
            writeAll(backups + "/444444/weights.tsv", "# 444444\n") &&
            writeAll(backups + "/notes.txt", "keep me\n") &&
            writeAll(backups + "/123/weights.tsv", "# three\n");
        const auto before = snapshotRoot(statusJsonRoot);
        std::ostringstream out;
        std::ostringstream err;
        const int rc = runStatus(statusJsonRoot, true, true, false, out, err);
        const auto after = snapshotRoot(statusJsonRoot);
        const std::string expectedOut =
            "{\"weights\":1,\"suppressions\":1,\"userdict\":0,\"typos\":0,"
            "\"backups\":1,\"latest\":\"444444\",\"latest_ok\":false}\n";
        harness.check(
            "status --json 权重与快照计数",
            fixtureOk && rc == kExitOk && err.str().empty() &&
                out.str() == expectedOut && before == after,
            "rc=" + std::to_string(rc) + " out=" + out.str() + " err=" +
                err.str() + " fixtureOk=" + (fixtureOk ? "true" : "false") +
                " same=" + (before == after ? "true" : "false"));
    }

    // 35. prune dry-run 只预览不删除
    const std::string pruneDryRoot = work + "/prune-dry-root";
    {
        const std::string backups = pruneDryRoot + "/learning/backups";
        const char *codes[] = {"111111", "222222", "333333", "444444"};
        bool fixtureOk = true;
        const auto base = std::filesystem::file_time_type(
            std::chrono::duration_cast<
                std::filesystem::file_time_type::duration>(
                std::chrono::hours(100000)));
        for (int i = 0; i < 4; ++i) {
            const std::string dir = backups + "/" + codes[i];
            fixtureOk = fixtureOk &&
                        writeAll(dir + "/weights.tsv",
                                 std::string("# ") + codes[i] + "\n");
            std::error_code timeEc;
            std::filesystem::last_write_time(
                dir, base + std::chrono::hours(i), timeEc);
            if (timeEc) {
                fixtureOk = false;
            }
        }
        const auto before = snapshotRoot(pruneDryRoot);
        std::ostringstream out;
        std::ostringstream err;
        const int rc = runPrune(2, pruneDryRoot, true, true, false, out, err);
        const auto after = snapshotRoot(pruneDryRoot);
        const std::string expectedOut =
            "removed=111111\nremoved=222222\nkept=2 removed=2\n";
        const bool same = before == after;
        harness.check(
            "prune dry-run 只预览不删除",
            fixtureOk && rc == kExitOk && err.str().empty() &&
                out.str() == expectedOut && same,
            "rc=" + std::to_string(rc) + " out=" + out.str() + " err=" +
                err.str() + " same=" + (same ? "true" : "false"));
    }

    // 36. prune dry-run 结果与真删一致
    {
        std::ostringstream realOut;
        std::ostringstream realErr;
        const int rc =
            runPrune(2, pruneDryRoot, true, false, false, realOut, realErr);
        std::error_code checkEc;
        const bool has333333 = std::filesystem::exists(
            pruneDryRoot + "/learning/backups/333333", checkEc);
        const bool has444444 = std::filesystem::exists(
            pruneDryRoot + "/learning/backups/444444", checkEc);
        const bool has111111 = std::filesystem::exists(
            pruneDryRoot + "/learning/backups/111111", checkEc);
        const bool has222222 = std::filesystem::exists(
            pruneDryRoot + "/learning/backups/222222", checkEc);
        const std::string expectedOut =
            "removed=111111\nremoved=222222\nkept=2 removed=2\n";
        harness.check(
            "prune dry-run 结果与真删一致",
            rc == kExitOk && realErr.str().empty() &&
                realOut.str() == expectedOut && has333333 && has444444 &&
                !has111111 && !has222222,
            "rc=" + std::to_string(rc) + " realOut=" + realOut.str() +
                " realErr=" + realErr.str() +
                " exists333333=" + (has333333 ? "true" : "false") +
                " exists444444=" + (has444444 ? "true" : "false") +
                " exists111111=" + (has111111 ? "true" : "false") +
                " exists222222=" + (has222222 ? "true" : "false"));
    }

    // 37. restore dry-run 只预览不写盘
    const std::string restoreDryRoot = work + "/restore-dry-root";
    {
        const bool fixtureOk =
            writeAll(restoreDryRoot + "/learning/backups/123456/weights.tsv",
                     "# snapshot weights\n") &&
            writeAll(restoreDryRoot + "/learning/backups/123456/userdict.txt",
                     "snapshot-userdict\n") &&
            writeAll(restoreDryRoot + "/learning/weights.tsv",
                     "# current weights\n") &&
            writeAll(restoreDryRoot + "/userdict.txt", "current-userdict\n") &&
            writeAll(restoreDryRoot + "/learning/typos.tsv",
                     "current-typos\n");
        const auto before = snapshotRoot(restoreDryRoot);
        std::ostringstream out;
        std::ostringstream err;
        const int rc = runRestore("123456", restoreDryRoot, true, true, false,
                                  false, false, false, out, err);
        const auto after = snapshotRoot(restoreDryRoot);
        const bool same = before == after;
        harness.check(
            "restore dry-run 只预览不写盘",
            fixtureOk && rc == kExitOk && err.str().empty() &&
                out.str() == "restored=learning/backups/123456 files=2\n" &&
                same,
            "rc=" + std::to_string(rc) + " out=" + out.str() + " err=" +
                err.str() + " same=" + (same ? "true" : "false"));
    }

    // 38. restore dry-run 结果与真还原一致
    {
        std::ostringstream realOut;
        std::ostringstream realErr;
        const int rc = runRestore("123456", restoreDryRoot, true, false,
                                  false, false, false, false, realOut, realErr);
        const bool weightsOk =
            readAll(restoreDryRoot + "/learning/weights.tsv") ==
            "# snapshot weights\n";
        const bool userdictOk =
            readAll(restoreDryRoot + "/userdict.txt") ==
            "snapshot-userdict\n";
        const bool typosOk =
            readAll(restoreDryRoot + "/learning/typos.tsv") ==
            "current-typos\n";
        harness.check(
            "restore dry-run 结果与真还原一致",
            rc == kExitOk && realErr.str().empty() &&
                realOut.str() ==
                    "restored=learning/backups/123456 files=2\n" &&
                weightsOk && userdictOk && typosOk,
            "rc=" + std::to_string(rc) + " realOut=" + realOut.str() +
                " realErr=" + realErr.str() +
                " weightsOk=" + (weightsOk ? "true" : "false") +
                " userdictOk=" + (userdictOk ? "true" : "false") +
                " typosOk=" + (typosOk ? "true" : "false"));
    }

    // 39. backups json 空根计数为零
    {
        const std::string backupsJsonEmptyRoot = work + "/backups-json-empty-root";
        std::ostringstream out;
        std::ostringstream err;
        const int rc = runBackups(backupsJsonEmptyRoot, true, true, out, err);
        harness.check(
            "backups json 空根计数为零",
            rc == kExitOk && err.str().empty() &&
                out.str() == "{\"backups\":0,\"latest\":\"-\",\"codes\":[]}\n",
            "rc=" + std::to_string(rc) + " out=" + out.str() + " err=" +
                err.str());
    }

    // 40. backups json 列出快照
    {
        const std::string backupsJsonRoot = work + "/backups-json-root";
        const std::string backupsDir = backupsJsonRoot + "/learning/backups";
        bool fixtureOk =
            writeAll(backupsDir + "/111111/weights.tsv", "# one\n") &&
            writeAll(backupsDir + "/222222/weights.tsv", "# two\n") &&
            writeAll(backupsDir + "/333333/weights.tsv", "# three\n") &&
            writeAll(backupsDir + "/123/weights.tsv", "# short\n") &&
            writeAll(backupsDir + "/notes.txt", "notes\n");
        const auto base = std::filesystem::file_time_type(
            std::chrono::duration_cast<
                std::filesystem::file_time_type::duration>(
                std::chrono::hours(100000)));
        const std::pair<const char *, int> times[] = {
            {"111111", 2}, {"222222", 0}, {"333333", 1}};
        for (const auto &entry : times) {
            std::error_code timeEc;
            std::filesystem::last_write_time(
                backupsDir + "/" + entry.first,
                base + std::chrono::hours(entry.second), timeEc);
            if (timeEc) {
                fixtureOk = false;
            }
        }
        const auto before = snapshotRoot(backupsJsonRoot);
        std::ostringstream out;
        std::ostringstream err;
        const int rc = runBackups(backupsJsonRoot, true, true, out, err);
        const auto after = snapshotRoot(backupsJsonRoot);
        const bool same = before == after;
        harness.check(
            "backups json 列出快照",
            fixtureOk && rc == kExitOk && err.str().empty() &&
                out.str() ==
                    "{\"backups\":3,\"latest\":\"111111\",\"codes\":"
                    "[\"111111\",\"222222\",\"333333\"]}\n" &&
                same,
            "rc=" + std::to_string(rc) + " out=" + out.str() + " err=" +
                err.str() + " fixtureOk=" + (fixtureOk ? "true" : "false") +
                " same=" + (same ? "true" : "false"));
    }

    // 41. prune json 空根计数为零
    {
        const std::string pruneJsonEmptyRoot = work + "/prune-json-empty-root";
        std::ostringstream out;
        std::ostringstream err;
        const int rc =
            runPrune(3, pruneJsonEmptyRoot, true, false, true, out, err);
        std::error_code checkEc;
        const bool backupsExists = std::filesystem::exists(
            pruneJsonEmptyRoot + "/learning/backups", checkEc);
        harness.check(
            "prune json 空根计数为零",
            rc == kExitOk && err.str().empty() &&
                out.str() == "{\"keep\":3,\"kept\":0,\"removed\":[]}\n" &&
                !backupsExists,
            "rc=" + std::to_string(rc) + " out=" + out.str() + " err=" +
                err.str() + " backupsExists=" +
                (backupsExists ? "true" : "false"));
    }

    // 42. prune json 列出删除项
    {
        const std::string pruneJsonRoot = work + "/prune-json-root";
        const std::string backupsDir = pruneJsonRoot + "/learning/backups";
        const char *codes[] = {"111111", "222222", "333333", "444444"};
        bool fixtureOk = true;
        const auto base = std::filesystem::file_time_type(
            std::chrono::duration_cast<
                std::filesystem::file_time_type::duration>(
                std::chrono::hours(100000)));
        for (int i = 0; i < 4; ++i) {
            const std::string dir = backupsDir + "/" + codes[i];
            fixtureOk = fixtureOk &&
                        writeAll(dir + "/weights.tsv",
                                 std::string("# ") + codes[i] + "\n");
            std::error_code timeEc;
            std::filesystem::last_write_time(
                dir, base + std::chrono::hours(i), timeEc);
            if (timeEc) {
                fixtureOk = false;
            }
        }
        fixtureOk =
            fixtureOk && writeAll(backupsDir + "/notes.txt", "notes\n") &&
            writeAll(backupsDir + "/123/weights.tsv", "# three\n");
        std::ostringstream out;
        std::ostringstream err;
        const int rc =
            runPrune(2, pruneJsonRoot, true, true, true, out, err);
        std::error_code checkEc;
        const bool dryAllPresent =
            std::filesystem::is_directory(backupsDir + "/111111", checkEc) &&
            std::filesystem::is_directory(backupsDir + "/222222", checkEc) &&
            std::filesystem::is_directory(backupsDir + "/333333", checkEc) &&
            std::filesystem::is_directory(backupsDir + "/444444", checkEc);
        const std::string expectedJson =
            "{\"keep\":2,\"kept\":2,\"removed\":[\"111111\",\"222222\"]}\n";
        const bool dryOk = fixtureOk && rc == kExitOk && err.str().empty() &&
                           out.str() == expectedJson && dryAllPresent;
        std::ostringstream realOut;
        std::ostringstream realErr;
        const int realRc =
            runPrune(2, pruneJsonRoot, true, false, true, realOut, realErr);
        const bool remainOk =
            !std::filesystem::exists(backupsDir + "/111111", checkEc) &&
            !std::filesystem::exists(backupsDir + "/222222", checkEc) &&
            std::filesystem::is_directory(backupsDir + "/333333", checkEc) &&
            std::filesystem::is_directory(backupsDir + "/444444", checkEc) &&
            std::filesystem::is_directory(backupsDir + "/123", checkEc) &&
            std::filesystem::is_regular_file(backupsDir + "/notes.txt",
                                             checkEc);
        harness.check(
            "prune json 列出删除项",
            dryOk && realRc == kExitOk && realErr.str().empty() &&
                realOut.str() == expectedJson && remainOk,
            "rc=" + std::to_string(rc) + " out=" + out.str() + " err=" +
                err.str() + " realRc=" + std::to_string(realRc) +
                " realOut=" + realOut.str() + " realErr=" + realErr.str() +
                " fixtureOk=" + (fixtureOk ? "true" : "false") +
                " dryAllPresent=" + (dryAllPresent ? "true" : "false") +
                " remainOk=" + (remainOk ? "true" : "false"));
    }

    // 43. restore json 列出还原份数
    {
        const std::string restoreJsonRoot = work + "/restore-json-root";
        const bool fixtureOk =
            writeAll(restoreJsonRoot +
                         "/learning/backups/123456/weights.tsv",
                     "backup-w\n") &&
            writeAll(restoreJsonRoot +
                         "/learning/backups/123456/userdict.txt",
                     "backup-u\n") &&
            writeAll(restoreJsonRoot + "/learning/weights.tsv",
                     "live-w\n") &&
            writeAll(restoreJsonRoot + "/userdict.txt", "live-u\n");
        std::ostringstream out;
        std::ostringstream err;
        const int rc = runRestore("123456", restoreJsonRoot, true, false,
                                  false, false, false, true, out, err);
        const bool restoredOk =
            readAll(restoreJsonRoot + "/learning/weights.tsv") ==
                "backup-w\n" &&
            readAll(restoreJsonRoot + "/userdict.txt") == "backup-u\n";
        harness.check(
            "restore json 列出还原份数",
            fixtureOk && rc == kExitOk && err.str().empty() &&
                out.str() ==
                    "{\"code\":\"123456\",\"files\":2,\"dry_run\":false}\n" &&
                restoredOk,
            "rc=" + std::to_string(rc) + " out=" + out.str() + " err=" +
                err.str() + " fixtureOk=" + (fixtureOk ? "true" : "false") +
                " restoredOk=" + (restoredOk ? "true" : "false"));
    }

    // 44. restore json dry-run 不写盘
    {
        const std::string restoreJsonDryRoot =
            work + "/restore-json-dry-root";
        const bool fixtureOk =
            writeAll(restoreJsonDryRoot +
                         "/learning/backups/654321/weights.tsv",
                     "snap-w\n") &&
            writeAll(restoreJsonDryRoot + "/learning/weights.tsv",
                     "live-w\n");
        std::ostringstream out;
        std::ostringstream err;
        const int rc = runRestore("654321", restoreJsonDryRoot, true, true,
                                  false, false, false, true, out, err);
        const bool unchanged =
            readAll(restoreJsonDryRoot + "/learning/weights.tsv") == "live-w\n";
        std::ostringstream badOut;
        std::ostringstream badErr;
        const int badRc = runRestore("999999", restoreJsonDryRoot, true, false,
                                     false, false, false, true, badOut, badErr);
        harness.check(
            "restore json dry-run 不写盘",
            fixtureOk && rc == kExitOk && err.str().empty() &&
                out.str() ==
                    "{\"code\":\"654321\",\"files\":1,\"dry_run\":true}\n" &&
                unchanged && badRc == kExitFail && badOut.str().empty() &&
                !badErr.str().empty(),
            "rc=" + std::to_string(rc) + " out=" + out.str() + " err=" +
                err.str() + " badRc=" + std::to_string(badRc) + " badOut=" +
                badOut.str() + " badErr=" + badErr.str() +
                " fixtureOk=" + (fixtureOk ? "true" : "false") +
                " unchanged=" + (unchanged ? "true" : "false"));
    }

    // 45. diff json 列出六项计数
    {
        const std::string diffJsonRoot = work + "/diff-json-root";
        std::ostringstream codeOut;
        std::ostringstream codeErr;
        runCode(exportFile, false, codeOut, codeErr);
        const std::string codeLine = codeOut.str();
        const std::string diffJsonCode =
            codeLine.size() >= 11 ? codeLine.substr(5, 6) : "000000";
        std::ostringstream out;
        std::ostringstream err;
        const int rc = runDiff(exportFile, diffJsonCode, diffJsonRoot, true,
                               false, true, out, err);
        std::error_code existsEc;
        const bool rootExists =
            std::filesystem::exists(diffJsonRoot, existsEc);
        const std::string expected =
            "{\"weights_added\":2,\"weights_changed\":0,\"weights_same\":0,"
            "\"weights_bad\":1,\"userdict_added\":0,\"typos_added\":0}\n";
        harness.check(
            "diff json 列出六项计数",
            rc == kExitOk && err.str().empty() && out.str() == expected &&
                !rootExists,
            "rc=" + std::to_string(rc) + " out=" + out.str() + " err=" +
                err.str() + " rootExists=" + (rootExists ? "true" : "false"));
    }

    // 46. diff json 错码零字节
    {
        const std::string diffJsonRoot = work + "/diff-json-root";
        std::ostringstream codeOut;
        std::ostringstream codeErr;
        runCode(exportFile, false, codeOut, codeErr);
        const std::string codeLine = codeOut.str();
        const std::string diffJsonCode =
            codeLine.size() >= 11 ? codeLine.substr(5, 6) : "000000";
        const std::string wrongCode =
            diffJsonCode == "000000" ? "000001" : "000000";
        std::ostringstream badOut;
        std::ostringstream badErr;
        const int rc = runDiff(exportFile, wrongCode, diffJsonRoot, true,
                               false, true, badOut, badErr);
        harness.check(
            "diff json 错码零字节",
            rc == kExitMismatch && badOut.str().empty() &&
                badErr.str().find("配对码不匹配") != std::string::npos,
            "rc=" + std::to_string(rc) + " badOut=" + badOut.str() +
                " badErr=" + badErr.str());
    }

    // 47. pull json 列出三项计数
    {
        const std::string pullJsonRoot = work + "/pull-json-root";
        std::ostringstream out;
        std::ostringstream err;
        const int rc = runPull(exportFile, pairingCode, pullJsonRoot, true,
                               false, true, out, err);
        const std::string weights =
            readAll(pullJsonRoot + "/learning/weights.tsv");
        const bool hasRows =
            weights.find("nihao\t你好\t") != std::string::npos;
        const std::string expected =
            "{\"added\":2,\"merged\":0,\"bad\":1}\n";
        harness.check(
            "pull json 列出三项计数",
            rc == kExitOk && err.str().empty() && out.str() == expected &&
                hasRows,
            "rc=" + std::to_string(rc) + " out=" + out.str() + " err=" +
                err.str());
    }

    // 48. pull json 备份列出快照码
    {
        const std::string pullJsonBackupRoot =
            work + "/pull-json-backup-root";
        std::ostringstream out;
        std::ostringstream err;
        const int rc = runPull(exportFile, pairingCode, pullJsonBackupRoot,
                               true, true, true, out, err);
        const bool exists = std::filesystem::exists(
            pullJsonBackupRoot + "/learning/backups/" + pairingCode);
        const std::string expected =
            "{\"added\":2,\"merged\":0,\"bad\":1,\"backup\":\"learning/"
            "backups/" +
            pairingCode + "\"}\n";
        harness.check(
            "pull json 备份列出快照码",
            rc == kExitOk && err.str().empty() && out.str() == expected &&
                exists,
            "rc=" + std::to_string(rc) + " out=" + out.str() + " err=" +
                err.str() + " exists=" + (exists ? "true" : "false"));
    }

    // 49. unbundle json 列出五项计数
    {
        const std::string unbundleJsonRoot =
            work + "/unbundle-json-root";
        std::ostringstream out;
        std::ostringstream err;
        const int rc = runUnbundle(bundleFile, bundleCode, unbundleJsonRoot,
                                   true, false, true, out, err);
        const std::string weights =
            readAll(unbundleJsonRoot + "/learning/weights.tsv");
        const std::string userdict =
            readAll(unbundleJsonRoot + "/userdict.txt");
        const std::string typos =
            readAll(unbundleJsonRoot + "/learning/typos.tsv");
        const bool hasRows =
            weights.find("nihao\t你好\t") != std::string::npos &&
            userdict.find("会心\thuixin") != std::string::npos &&
            typos.find("huixn\t会心") != std::string::npos;
        const std::string expected =
            "{\"weights_added\":2,\"weights_merged\":0,\"weights_bad\":0,"
            "\"userdict_added\":1,\"typos_added\":1}\n";
        harness.check(
            "unbundle json 列出五项计数",
            rc == kExitOk && err.str().empty() && out.str() == expected &&
                hasRows,
            "rc=" + std::to_string(rc) + " out=" + out.str() + " err=" +
                err.str());
    }

    // 50. unbundle json 备份列出快照码
    {
        const std::string unbundleJsonBackupRoot =
            work + "/unbundle-json-backup-root";
        std::ostringstream out;
        std::ostringstream err;
        const int rc = runUnbundle(bundleFile, bundleCode,
                                   unbundleJsonBackupRoot, true, true, true,
                                   out, err);
        const bool exists = std::filesystem::exists(
            unbundleJsonBackupRoot + "/learning/backups/" + bundleCode);
        const std::string expected =
            "{\"weights_added\":2,\"weights_merged\":0,\"weights_bad\":0,"
            "\"userdict_added\":1,\"typos_added\":1,\"backup\":\"learning/"
            "backups/" +
            bundleCode + "\"}\n";
        harness.check(
            "unbundle json 备份列出快照码",
            rc == kExitOk && err.str().empty() && out.str() == expected &&
                exists,
            "rc=" + std::to_string(rc) + " out=" + out.str() + " err=" +
                err.str() + " exists=" + (exists ? "true" : "false"));
    }

    // 51. bundle json 列出七项摘要
    {
        const std::string bundleJsonRoot = work + "/bundle-json-root";
        const bool jsonFixturesOk =
            writeAll(bundleJsonRoot + "/learning/weights.tsv",
                     std::string(kWeightsHeader) + "\n" + fixtureBody) &&
            writeAll(bundleJsonRoot + "/userdict.txt",
                     "# 注释\n会心\thuixin\n") &&
            writeAll(bundleJsonRoot + "/learning/typos.tsv",
                     "\nhuixn\t会心\n");
        const std::string bundleJsonFile = work + "/bundle-json.txt";
        std::ostringstream out;
        std::ostringstream err;
        const int rc =
            jsonFixturesOk
                ? runBundle(bundleJsonFile, bundleJsonRoot, true, true, out,
                            err)
                : kExitFail;
        const std::string raw = readAll(bundleJsonFile);
        const PackageDigest d = digestOf(raw);
        const std::string expected =
            "{\"code\":\"" + d.code + "\",\"sha256\":\"" + d.sha256 +
            "\",\"bytes\":" + std::to_string(raw.size()) +
            ",\"entries\":4,\"weights\":2,\"userdict\":1,\"typos\":1}\n";
        const std::string text = out.str();
        const std::size_t newlinePos = text.find('\n');
        const bool oneTrailingNewline =
            newlinePos != std::string::npos &&
            newlinePos == text.size() - 1 &&
            text.find('\n', newlinePos + 1) == std::string::npos;
        harness.check(
            "bundle json 列出七项摘要",
            jsonFixturesOk && rc == kExitOk && err.str().empty() &&
                text == expected && oneTrailingNewline &&
                raw.rfind(std::string(kBundleHeader) + "\n", 0) == 0,
            "rc=" + std::to_string(rc) + " out=" + text + " err=" +
                err.str() + " raw.size=" + std::to_string(raw.size()));
    }

    // 52. bundle json 目录目标零字节
    {
        const std::string dirTarget = work + "/is-dir";
        std::ostringstream out;
        std::ostringstream err;
        const int rc = runBundle(dirTarget, dataRoot, true, true, out, err);
        harness.check("bundle json 目录目标零字节",
                      rc == kExitFail && out.str().empty() &&
                          !err.str().empty(),
                      "rc=" + std::to_string(rc) + " out=" + out.str() +
                          " err=" + err.str());
    }

    // 53. pack json 列出四项摘要
    {
        const std::string packJsonRoot = work + "/pack-json-root";
        const bool jsonFixturesOk = writeAll(
            packJsonRoot + "/learning/weights.tsv",
            std::string(kWeightsHeader) + "\n" + fixtureBody);
        const std::string packJsonFile = work + "/pack-json.txt";
        std::ostringstream out;
        std::ostringstream err;
        const int rc =
            jsonFixturesOk
                ? runPack(packJsonFile, packJsonRoot, true, true, out, err)
                : kExitFail;
        const std::string raw = readAll(packJsonFile);
        const PackageDigest d = digestOf(raw);
        const std::string expected =
            "{\"code\":\"" + d.code + "\",\"sha256\":\"" + d.sha256 +
            "\",\"bytes\":" + std::to_string(raw.size()) +
            ",\"entries\":2}\n";
        const std::string text = out.str();
        const std::size_t newlinePos = text.find('\n');
        const bool oneTrailingNewline =
            newlinePos != std::string::npos &&
            newlinePos == text.size() - 1 &&
            text.find('\n', newlinePos + 1) == std::string::npos;
        harness.check(
            "pack json 列出四项摘要",
            jsonFixturesOk && rc == kExitOk && err.str().empty() &&
                text == expected && oneTrailingNewline &&
                raw.rfind(std::string(kWeightsHeader) + "\n", 0) == 0,
            "rc=" + std::to_string(rc) + " out=" + text + " err=" +
                err.str() + " raw.size=" + std::to_string(raw.size()));
    }

    // 54. pack json 目录目标零字节
    {
        const std::string dirTarget = work + "/is-dir";
        std::ostringstream out;
        std::ostringstream err;
        const int rc = runPack(dirTarget, dataRoot, true, true, out, err);
        harness.check("pack json 目录目标零字节",
                      rc == kExitFail && out.str().empty() &&
                          !err.str().empty(),
                      "rc=" + std::to_string(rc) + " out=" + out.str() +
                          " err=" + err.str());
    }

    // 55. code json 列出三项摘要
    {
        std::ostringstream out;
        std::ostringstream err;
        const int rc = runCode(exportFile, true, out, err);
        const std::string raw = readAll(exportFile);
        const PackageDigest d = digestOf(raw);
        const std::string expected =
            "{\"code\":\"" + d.code + "\",\"sha256\":\"" + d.sha256 +
            "\",\"bytes\":" + std::to_string(raw.size()) + "}\n";
        const std::string text = out.str();
        const std::size_t newlinePos = text.find('\n');
        const bool oneTrailingNewline =
            newlinePos != std::string::npos &&
            newlinePos == text.size() - 1 &&
            text.find('\n', newlinePos + 1) == std::string::npos;
        harness.check(
            "code json 列出三项摘要",
            rc == kExitOk && err.str().empty() && text == expected &&
                oneTrailingNewline &&
                raw.rfind(std::string(kWeightsHeader) + "\n", 0) == 0,
            "rc=" + std::to_string(rc) + " out=" + text + " err=" +
                err.str() + " raw.size=" + std::to_string(raw.size()));
    }

    // 56. code json 坏头行零字节
    {
        std::ostringstream out;
        std::ostringstream err;
        const int rc = runCode(badFile, true, out, err);
        harness.check("code json 坏头行零字节",
                      rc == kExitUsage && out.str().empty() &&
                          !err.str().empty(),
                      "rc=" + std::to_string(rc) + " out=" + out.str() +
                          " err=" + err.str());
    }

    // 57. backup 文本打快照并打印码
    const std::string backupRoot = work + "/backup-root";
    const std::string backupWeights =
        std::string(kWeightsHeader) + "\n" + fixtureBody;
    const std::string backupUserdict = "# 注释\n会心\thuixin\n";
    const std::string backupTypos = "\nhuixn\t会心\n";
    {
        const bool wrote =
            writeAll(backupRoot + "/learning/weights.tsv", backupWeights) &&
            writeAll(backupRoot + "/userdict.txt", backupUserdict) &&
            writeAll(backupRoot + "/learning/typos.tsv", backupTypos);
        const std::string material =
            readAll(backupRoot + "/learning/weights.tsv") +
            readAll(backupRoot + "/userdict.txt") +
            readAll(backupRoot + "/learning/typos.tsv");
        const std::string code = digestOf(material).code;
        const std::string expected = "code=" + code +
                                     " files=3 bytes=" +
                                     std::to_string(material.size()) + "\n";
        std::ostringstream out;
        std::ostringstream err;
        const int rc = runBackup(backupRoot, true, false, false, 0, out, err);
        const std::string copied =
            readAll(backupRoot + "/learning/backups/" + code +
                    "/weights.tsv");
        harness.check(
            "backup 文本打快照并打印码",
            wrote && rc == kExitOk && err.str().empty() &&
                out.str() == expected && copied == backupWeights,
            "rc=" + std::to_string(rc) + " out=" + out.str() + " err=" +
                err.str() + " copied=" + std::to_string(copied.size()));
    }

    // 58. backup json 列出四项摘要
    {
        const std::string material =
            readAll(backupRoot + "/learning/weights.tsv") +
            readAll(backupRoot + "/userdict.txt") +
            readAll(backupRoot + "/learning/typos.tsv");
        const std::string code = digestOf(material).code;
        const std::string expected =
            "{\"code\":\"" + code + "\",\"files\":3,\"bytes\":" +
            std::to_string(material.size()) + ",\"path\":\"learning/backups/" +
            code + "\"}\n";
        std::ostringstream out;
        std::ostringstream err;
        const int rc = runBackup(backupRoot, true, true, false, 0, out, err);
        const std::string text = out.str();
        const std::size_t newlinePos = text.find('\n');
        const bool oneTrailingNewline =
            newlinePos != std::string::npos &&
            newlinePos == text.size() - 1 &&
            text.find('\n', newlinePos + 1) == std::string::npos;
        harness.check(
            "backup json 列出四项摘要",
            rc == kExitOk && err.str().empty() && text == expected &&
                oneTrailingNewline,
            "rc=" + std::to_string(rc) + " out=" + text + " err=" +
                err.str());
    }

    // 59. backup 空根失败零字节
    {
        const std::string emptyRoot = work + "/backup-empty-root";
        std::error_code emptyEc;
        std::filesystem::create_directories(emptyRoot, emptyEc);
        std::ostringstream out;
        std::ostringstream err;
        const int rc = runBackup(emptyRoot, true, true, false, 0, out, err);
        std::error_code existsEc;
        const bool learningExists =
            std::filesystem::exists(emptyRoot + "/learning", existsEc);
        harness.check(
            "backup 空根失败零字节",
            !emptyEc && rc == kExitFail && out.str().empty() &&
                !err.str().empty() && !learningExists,
            "rc=" + std::to_string(rc) + " out=" + out.str() + " err=" +
                err.str());
    }

    // 60. restore --latest 选修改时间最新一份
    {
        const std::string root = work + "/restore-latest-root";
        const std::string backupsDir = root + "/learning/backups";
        bool fixtureOk =
            writeAll(root + "/learning/weights.tsv", "# current\n") &&
            writeAll(backupsDir + "/111111/weights.tsv", "# newest\n") &&
            writeAll(backupsDir + "/111111/userdict.txt", "newest\n") &&
            writeAll(backupsDir + "/222222/weights.tsv", "# older\n") &&
            writeAll(backupsDir + "/222222/userdict.txt", "older\n");
        const auto base = std::filesystem::file_time_type(
            std::chrono::duration_cast<
                std::filesystem::file_time_type::duration>(
                std::chrono::hours(100000)));
        std::error_code timeEc;
        std::filesystem::last_write_time(backupsDir + "/222222",
                                         base, timeEc);
        if (timeEc) {
            fixtureOk = false;
        }
        std::filesystem::last_write_time(backupsDir + "/111111",
                                         base + std::chrono::hours(1), timeEc);
        if (timeEc) {
            fixtureOk = false;
        }
        std::ostringstream out;
        std::ostringstream err;
        const int rc = runRestoreLatest(root, true, false, false, false, false,
                                        false, out, err);
        const bool restoredOk =
            readAll(root + "/learning/weights.tsv") == "# newest\n" &&
            readAll(root + "/userdict.txt") == "newest\n";
        harness.check(
            "restore --latest 选修改时间最新一份",
            fixtureOk && rc == kExitOk && err.str().empty() &&
                out.str() == "restored=learning/backups/111111 files=2\n" &&
                restoredOk,
            "rc=" + std::to_string(rc) + " out=" + out.str() + " err=" +
                err.str() + " fixtureOk=" + (fixtureOk ? "true" : "false") +
                " restoredOk=" + (restoredOk ? "true" : "false"));
    }

    // 61. restore --latest 无快照目录退 1 零字节不建目录
    {
        const std::string root = work + "/restore-latest-empty-root";
        std::error_code mkEc;
        std::filesystem::create_directories(root, mkEc);
        std::ostringstream out;
        std::ostringstream err;
        const int rc = runRestoreLatest(root, true, false, false, false, false,
                                        false, out, err);
        std::error_code existsEc;
        const bool learningExists =
            std::filesystem::exists(root + "/learning", existsEc);
        harness.check(
            "restore --latest 无快照目录退 1 零字节不建目录",
            !mkEc && rc == kExitFail && out.str().empty() &&
                err.str() == "没有可还原的快照: learning/backups\n" &&
                !learningExists,
            "rc=" + std::to_string(rc) + " out=" + out.str() + " err=" +
                err.str() + " learningExists=" +
                (learningExists ? "true" : "false"));
    }

    // 62. restore --latest 无合格快照目录退 1 零字节
    {
        const std::string root = work + "/restore-latest-invalid-root";
        const std::string backupsDir = root + "/learning/backups";
        const bool fixtureOk =
            writeAll(backupsDir + "/notes.txt", "notes\n") &&
            writeAll(backupsDir + "/123/weights.tsv", "# short\n");
        const auto before = snapshotRoot(root);
        std::ostringstream out;
        std::ostringstream err;
        const int rc = runRestoreLatest(root, true, false, false, false, false,
                                        false, out, err);
        const auto after = snapshotRoot(root);
        const bool same = before == after;
        harness.check(
            "restore --latest 无合格快照目录退 1 零字节",
            fixtureOk && rc == kExitFail && out.str().empty() &&
                err.str() == "没有可还原的快照: learning/backups\n" && same,
            "rc=" + std::to_string(rc) + " out=" + out.str() + " err=" +
                err.str() + " same=" + (same ? "true" : "false"));
    }

    // 63. restore --latest --dry-run 不写盘
    {
        const std::string root = work + "/restore-latest-dry-root";
        const std::string backupsDir = root + "/learning/backups";
        bool fixtureOk =
            writeAll(root + "/learning/weights.tsv", "# current\n") &&
            writeAll(backupsDir + "/111111/weights.tsv", "# newest\n") &&
            writeAll(backupsDir + "/222222/weights.tsv", "# older\n");
        const auto base = std::filesystem::file_time_type(
            std::chrono::duration_cast<
                std::filesystem::file_time_type::duration>(
                std::chrono::hours(100000)));
        std::error_code timeEc;
        std::filesystem::last_write_time(backupsDir + "/222222",
                                         base, timeEc);
        if (timeEc) {
            fixtureOk = false;
        }
        std::filesystem::last_write_time(backupsDir + "/111111",
                                         base + std::chrono::hours(1), timeEc);
        if (timeEc) {
            fixtureOk = false;
        }
        const auto before = snapshotRoot(root);
        std::ostringstream out;
        std::ostringstream err;
        const int rc = runRestoreLatest(root, true, true, false, false, false,
                                        false, out, err);
        const auto after = snapshotRoot(root);
        const bool same = before == after;
        const bool currentKept =
            readAll(root + "/learning/weights.tsv") == "# current\n";
        harness.check(
            "restore --latest --dry-run 不写盘",
            fixtureOk && rc == kExitOk && err.str().empty() &&
                out.str() == "restored=learning/backups/111111 files=1\n" &&
                same && currentKept,
            "rc=" + std::to_string(rc) + " out=" + out.str() + " err=" +
                err.str() + " same=" + (same ? "true" : "false") +
                " currentKept=" + (currentKept ? "true" : "false"));
    }

    // 64. backups json 的 latest 与 status json 一致
    {
        const std::string root = work + "/latest-agree-root";
        const std::string backupsDir = root + "/learning/backups";
        bool fixtureOk =
            writeAll(root + "/learning/weights.tsv", "# current\n") &&
            writeAll(backupsDir + "/111111/weights.tsv", "# one\n") &&
            writeAll(backupsDir + "/222222/weights.tsv", "# two\n") &&
            writeAll(backupsDir + "/333333/weights.tsv", "# three\n");
        const auto base = std::filesystem::file_time_type(
            std::chrono::duration_cast<
                std::filesystem::file_time_type::duration>(
                std::chrono::hours(100000)));
        const std::pair<const char *, int> times[] = {
            {"111111", 2}, {"222222", 0}, {"333333", 1}};
        for (const auto &entry : times) {
            std::error_code timeEc;
            std::filesystem::last_write_time(
                backupsDir + "/" + entry.first,
                base + std::chrono::hours(entry.second), timeEc);
            if (timeEc) {
                fixtureOk = false;
            }
        }
        std::ostringstream backupsOut;
        std::ostringstream backupsErr;
        const int backupsRc =
            runBackups(root, true, true, backupsOut, backupsErr);
        std::ostringstream statusOut;
        std::ostringstream statusErr;
        const int statusRc = runStatus(root, true, true, false, statusOut, statusErr);
        harness.check(
            "backups json 的 latest 与 status json 一致",
            fixtureOk && backupsRc == kExitOk && statusRc == kExitOk &&
                backupsErr.str().empty() && statusErr.str().empty() &&
                backupsOut.str().find("\"latest\":\"111111\"") !=
                    std::string::npos &&
                statusOut.str().find("\"latest\":\"111111\"") !=
                    std::string::npos,
            "backupsRc=" + std::to_string(backupsRc) +
                " backupsOut=" + backupsOut.str() +
                " statusRc=" + std::to_string(statusRc) +
                " statusOut=" + statusOut.str());
    }

    // 65. backup --dry-run 文本与真备份相同且不建目录
    {
        const std::string root = work + "/backup-dry-root";
        const std::string weights =
            std::string(kWeightsHeader) + "\n" + fixtureBody;
        const std::string userdict = "# 注释\n会心\thuixin\n";
        const std::string typos = "\nhuixn\t会心\n";
        const bool wrote =
            writeAll(root + "/learning/weights.tsv", weights) &&
            writeAll(root + "/userdict.txt", userdict) &&
            writeAll(root + "/learning/typos.tsv", typos);
        const std::string material =
            readAll(root + "/learning/weights.tsv") +
            readAll(root + "/userdict.txt") +
            readAll(root + "/learning/typos.tsv");
        const std::string code = digestOf(material).code;
        const std::string expected = "code=" + code + " files=3 bytes=" +
                                     std::to_string(material.size()) + "\n";
        const auto before = snapshotRoot(root);
        std::ostringstream out;
        std::ostringstream err;
        const int rc = runBackup(root, true, false, true, 0, out, err);
        const auto after = snapshotRoot(root);
        const bool same = before == after;
        std::error_code backupsEc;
        const bool backupsExists =
            std::filesystem::exists(root + "/learning/backups", backupsEc);
        harness.check(
            "backup --dry-run 文本与真备份相同且不建目录",
            wrote && rc == kExitOk && err.str().empty() &&
                out.str() == expected && same && !backupsExists,
            "rc=" + std::to_string(rc) + " out=" + out.str() + " err=" +
                err.str() + " same=" + (same ? "true" : "false") +
                " backupsExists=" + (backupsExists ? "true" : "false"));
    }

    // 66. backup --dry-run --json 单行 dry_run 且不写盘
    {
        const std::string root = work + "/backup-dry-json-root";
        const std::string weights =
            std::string(kWeightsHeader) + "\n" + fixtureBody;
        const std::string userdict = "# 注释\n会心\thuixin\n";
        const std::string typos = "\nhuixn\t会心\n";
        const bool wrote =
            writeAll(root + "/learning/weights.tsv", weights) &&
            writeAll(root + "/userdict.txt", userdict) &&
            writeAll(root + "/learning/typos.tsv", typos);
        const std::string material =
            readAll(root + "/learning/weights.tsv") +
            readAll(root + "/userdict.txt") +
            readAll(root + "/learning/typos.tsv");
        const std::string code = digestOf(material).code;
        const std::string expected =
            "{\"code\":\"" + code + "\",\"files\":3,\"bytes\":" +
            std::to_string(material.size()) + ",\"dry_run\":true}\n";
        const auto before = snapshotRoot(root);
        std::ostringstream out;
        std::ostringstream err;
        const int rc = runBackup(root, true, true, true, 0, out, err);
        const auto after = snapshotRoot(root);
        const bool same = before == after;
        std::error_code backupsEc;
        const bool backupsExists =
            std::filesystem::exists(root + "/learning/backups", backupsEc);
        harness.check(
            "backup --dry-run --json 单行 dry_run 且不写盘",
            wrote && rc == kExitOk && err.str().empty() &&
                out.str() == expected && same && !backupsExists,
            "rc=" + std::to_string(rc) + " out=" + out.str() + " err=" +
                err.str() + " same=" + (same ? "true" : "false") +
                " backupsExists=" + (backupsExists ? "true" : "false"));
    }

    // 67. backup --dry-run 空根失败零字节不建目录
    {
        const std::string root = work + "/backup-dry-empty-root";
        std::error_code emptyEc;
        std::filesystem::create_directories(root, emptyEc);
        std::ostringstream out;
        std::ostringstream err;
        const int rc = runBackup(root, true, false, true, 0, out, err);
        std::error_code existsEc;
        const bool learningExists =
            std::filesystem::exists(root + "/learning", existsEc);
        harness.check(
            "backup --dry-run 空根失败零字节不建目录",
            !emptyEc && rc == kExitFail && out.str().empty() &&
                !err.str().empty() && !learningExists,
            "rc=" + std::to_string(rc) + " out=" + out.str() + " err=" +
                err.str() + " learningExists=" +
                (learningExists ? "true" : "false"));
    }

    // 68. backup --dry-run 与真备份码和字节一致
    {
        const std::string root = work + "/backup-dry-consistent-root";
        const std::string weights =
            std::string(kWeightsHeader) + "\n" + fixtureBody;
        const std::string userdict = "# 注释\n会心\thuixin\n";
        const std::string typos = "\nhuixn\t会心\n";
        const bool wrote =
            writeAll(root + "/learning/weights.tsv", weights) &&
            writeAll(root + "/userdict.txt", userdict) &&
            writeAll(root + "/learning/typos.tsv", typos);
        const std::string material =
            readAll(root + "/learning/weights.tsv") +
            readAll(root + "/userdict.txt") +
            readAll(root + "/learning/typos.tsv");
        const std::string code = digestOf(material).code;
        const auto before = snapshotRoot(root);
        std::ostringstream dryOut;
        std::ostringstream dryErr;
        const int dryRc = runBackup(root, true, false, true, 0, dryOut, dryErr);
        const auto afterDry = snapshotRoot(root);
        std::error_code dryEc;
        const bool dryBackupsExists =
            std::filesystem::exists(root + "/learning/backups", dryEc);
        std::ostringstream realOut;
        std::ostringstream realErr;
        const int realRc = runBackup(root, true, false, false, 0, realOut, realErr);
        const std::string backupDir = root + "/learning/backups/" + code;
        const bool copiedOk =
            readAll(backupDir + "/weights.tsv") == weights &&
            readAll(backupDir + "/userdict.txt") == userdict &&
            readAll(backupDir + "/typos.tsv") == typos;
        harness.check(
            "backup --dry-run 与真备份码和字节一致",
            wrote && dryRc == kExitOk && realRc == kExitOk &&
                dryErr.str().empty() && realErr.str().empty() &&
                dryOut.str() == realOut.str() && before == afterDry &&
                !dryBackupsExists && copiedOk,
            "dryRc=" + std::to_string(dryRc) +
                " realRc=" + std::to_string(realRc) +
                " dryOut=" + dryOut.str() + " realOut=" + realOut.str() +
                " dryBackupsExists=" +
                (dryBackupsExists ? "true" : "false") +
                " copiedOk=" + (copiedOk ? "true" : "false"));
    }

    // 69. verify 正常快照匹配且只读
    {
        const std::string root = work + "/verify-basic-root";
        const std::string weights =
            std::string(kWeightsHeader) + "\n" + fixtureBody;
        const std::string userdict = "# 注释\n会心\thuixin\n";
        const std::string typos = "\nhuixn\t会心\n";
        const bool wrote =
            writeAll(root + "/learning/weights.tsv", weights) &&
            writeAll(root + "/userdict.txt", userdict) &&
            writeAll(root + "/learning/typos.tsv", typos);
        const std::string material =
            readAll(root + "/learning/weights.tsv") +
            readAll(root + "/userdict.txt") +
            readAll(root + "/learning/typos.tsv");
        const std::string code = digestOf(material).code;
        std::ostringstream backupOut;
        std::ostringstream backupErr;
        const int backupRc =
            runBackup(root, true, false, false, 0, backupOut, backupErr);
        const auto before = snapshotRoot(root);
        std::ostringstream out;
        std::ostringstream err;
        const int rc = runVerify(code, false, root, true, false, out, err);
        const auto after = snapshotRoot(root);
        const bool same = before == after;
        const std::string expected =
            "backup=" + code + " code=" + code + " files=3 bytes=" +
            std::to_string(material.size()) + " match=1\n";
        harness.check(
            "verify 正常快照匹配且只读",
            wrote && backupRc == kExitOk && backupErr.str().empty() &&
                rc == kExitOk && err.str().empty() &&
                out.str() == expected && same,
            "wrote=" + std::string(wrote ? "true" : "false") +
                " backupRc=" + std::to_string(backupRc) +
                " rc=" + std::to_string(rc) + " out=" + out.str() +
                " err=" + err.str() +
                " same=" + (same ? "true" : "false"));
    }

    // 70. verify --json 与篡改检测
    {
        const std::string root = work + "/verify-json-root";
        const std::string weights =
            std::string(kWeightsHeader) + "\n" + fixtureBody;
        const std::string userdict = "# 注释\n会心\thuixin\n";
        const std::string typos = "\nhuixn\t会心\n";
        const bool wrote =
            writeAll(root + "/learning/weights.tsv", weights) &&
            writeAll(root + "/userdict.txt", userdict) &&
            writeAll(root + "/learning/typos.tsv", typos);
        const std::string material =
            readAll(root + "/learning/weights.tsv") +
            readAll(root + "/userdict.txt") +
            readAll(root + "/learning/typos.tsv");
        const std::string code = digestOf(material).code;
        std::ostringstream backupOut;
        std::ostringstream backupErr;
        const int backupRc =
            runBackup(root, true, false, false, 0, backupOut, backupErr);
        const auto before = snapshotRoot(root);
        std::ostringstream jsonOut;
        std::ostringstream jsonErr;
        const int jsonRc =
            runVerify(code, false, root, true, true, jsonOut, jsonErr);
        const auto afterJson = snapshotRoot(root);
        const std::string expectedJson =
            "{\"backup\":\"" + code + "\",\"code\":\"" + code +
            "\",\"files\":3,\"bytes\":" +
            std::to_string(material.size()) + ",\"match\":true}\n";
        const std::string jsonText = jsonOut.str();
        const std::size_t jsonLines = static_cast<std::size_t>(
            std::count(jsonText.begin(), jsonText.end(), '\n'));
        const std::string backupDir = root + "/learning/backups/" + code;
        std::string tamperedWeights = weights;
        if (!tamperedWeights.empty()) {
            tamperedWeights[0] = tamperedWeights[0] == '#' ? '!' : '#';
        }
        const std::string tamperedCode =
            digestOf(tamperedWeights + userdict + typos).code;
        const bool tampered =
            writeAll(backupDir + "/weights.tsv", tamperedWeights);
        std::ostringstream badOut;
        std::ostringstream badErr;
        const int badRc =
            runVerify(code, false, root, true, false, badOut, badErr);
        const bool badOk = badRc == kExitMismatch && badErr.str().empty() &&
            badOut.str().find("match=0") != std::string::npos &&
            badOut.str().find("files=3") != std::string::npos &&
            badOut.str().find("code=" + tamperedCode) != std::string::npos &&
            tamperedCode != code;
        const bool restored = writeAll(backupDir + "/weights.tsv", weights);
        std::ostringstream okOut;
        std::ostringstream okErr;
        const int okRc =
            runVerify(code, false, root, true, false, okOut, okErr);
        const std::string expectedText =
            "backup=" + code + " code=" + code + " files=3 bytes=" +
            std::to_string(material.size()) + " match=1\n";
        harness.check(
            "verify --json 与篡改检测",
            wrote && backupRc == kExitOk && backupErr.str().empty() &&
                jsonRc == kExitOk && jsonErr.str().empty() &&
                jsonText == expectedJson && jsonLines == 1 &&
                before == afterJson && tampered && badOk && restored &&
                okRc == kExitOk && okErr.str().empty() &&
                okOut.str() == expectedText,
            "jsonRc=" + std::to_string(jsonRc) + " jsonOut=" + jsonText +
                " badRc=" + std::to_string(badRc) + " badOut=" +
                badOut.str() + " okRc=" + std::to_string(okRc) +
                " okOut=" + okOut.str() + " badErr=" + badErr.str() +
                " okErr=" + okErr.str());
    }

    // 71. verify --latest 与错误分支
    {
        const std::string root = work + "/verify-latest-root";
        const std::string backupsDir = root + "/learning/backups";
        const std::string oldContent = "# old\n";
        const std::string newContent = "# newest\n";
        const std::string oldCode = digestOf(oldContent).code;
        const std::string newCode = digestOf(newContent).code;
        bool fixtureOk =
            writeAll(backupsDir + "/" + oldCode + "/weights.tsv",
                     oldContent) &&
            writeAll(backupsDir + "/" + newCode + "/weights.tsv",
                     newContent) &&
            oldCode != newCode;
        const auto base = std::filesystem::file_time_type(
            std::chrono::duration_cast<
                std::filesystem::file_time_type::duration>(
                std::chrono::hours(100000)));
        std::error_code timeEc;
        std::filesystem::last_write_time(backupsDir + "/" + oldCode, base,
                                         timeEc);
        if (timeEc) {
            fixtureOk = false;
        }
        std::filesystem::last_write_time(
            backupsDir + "/" + newCode, base + std::chrono::hours(1), timeEc);
        if (timeEc) {
            fixtureOk = false;
        }
        const auto before = snapshotRoot(root);
        std::ostringstream latestOut;
        std::ostringstream latestErr;
        const int latestRc =
            runVerify(std::string(), true, root, true, false, latestOut,
                      latestErr);
        const auto after = snapshotRoot(root);
        const std::string expectedLatest =
            "backup=" + newCode + " code=" + newCode + " files=1 bytes=" +
            std::to_string(newContent.size()) + " match=1\n";
        const bool latestOk = latestRc == kExitOk &&
            latestErr.str().empty() &&
            latestOut.str() == expectedLatest && before == after;
        auto runVerifyCli = [](std::vector<std::string> args,
                               std::ostream &out, std::ostream &err) {
            args.insert(args.begin(), "verify");
            args.insert(args.begin(), "huixin-sync");
            std::vector<char *> argv;
            argv.reserve(args.size());
            for (auto &arg : args) {
                argv.push_back(arg.data());
            }
            return dispatchVerify(static_cast<int>(argv.size()), argv.data(),
                                  out, err);
        };
        std::ostringstream noArgsOut;
        std::ostringstream noArgsErr;
        const int noArgsRc = runVerifyCli({}, noArgsOut, noArgsErr);
        std::ostringstream bothOut;
        std::ostringstream bothErr;
        const int bothRc =
            runVerifyCli({newCode, "--latest"}, bothOut, bothErr);
        std::ostringstream abcOut;
        std::ostringstream abcErr;
        const int abcRc = runVerifyCli({"abc"}, abcOut, abcErr);
        const bool usageOk = noArgsRc == kExitUsage &&
            noArgsOut.str().empty() && bothRc == kExitUsage &&
            bothOut.str().empty() && abcRc == kExitUsage &&
            abcOut.str().empty();
        std::ostringstream missingOut;
        std::ostringstream missingErr;
        const int missingRc =
            runVerify("999999", false, root, true, false, missingOut,
                      missingErr);
        const bool missingOk = missingRc == kExitFail &&
            missingOut.str().empty() &&
            missingErr.str().find("备份不存在: learning/backups/") !=
                std::string::npos;
        const std::string emptyRoot = work + "/verify-empty-root";
        std::error_code mkEc;
        std::filesystem::create_directories(emptyRoot, mkEc);
        std::ostringstream emptyOut;
        std::ostringstream emptyErr;
        const int emptyRc =
            runVerify(std::string(), true, emptyRoot, true, false, emptyOut,
                      emptyErr);
        const bool emptyOk = !mkEc && emptyRc == kExitFail &&
            emptyOut.str().empty() &&
            emptyErr.str().find("没有可检验的快照") != std::string::npos;
        harness.check(
            "verify --latest 选最新且错误分支",
            fixtureOk && latestOk && usageOk && missingOk && emptyOk,
            "fixtureOk=" + std::string(fixtureOk ? "true" : "false") +
                " latestRc=" + std::to_string(latestRc) +
                " latestOut=" + latestOut.str() +
                " noArgsRc=" + std::to_string(noArgsRc) +
                " bothRc=" + std::to_string(bothRc) +
                " abcRc=" + std::to_string(abcRc) +
                " missingRc=" + std::to_string(missingRc) +
                " missingErr=" + missingErr.str() +
                " emptyRc=" + std::to_string(emptyRc) +
                " emptyErr=" + emptyErr.str());
    }

    // 72. verify 空快照目录失败零字节不写盘
    {
        const std::string root = work + "/verify-empty-snapshot-root";
        const std::string backupsDir = root + "/learning/backups";
        std::error_code mkEc;
        std::filesystem::create_directories(backupsDir + "/123456", mkEc);
        const auto before = snapshotRoot(root);
        std::ostringstream out;
        std::ostringstream err;
        const int rc =
            runVerify("123456", false, root, true, false, out, err);
        const auto after = snapshotRoot(root);
        const bool same = before == after;
        std::error_code dirEc;
        const bool dirStill =
            std::filesystem::is_directory(backupsDir + "/123456", dirEc);
        harness.check(
            "verify 空快照目录失败零字节且只读",
            !mkEc && rc == kExitFail && out.str().empty() &&
                err.str().find(
                    "备份里没有学习表: learning/backups/123456") !=
                    std::string::npos &&
                same && dirStill,
            "rc=" + std::to_string(rc) + " out=" + out.str() + " err=" +
                err.str() + " same=" + (same ? "true" : "false") +
                " dirStill=" + (dirStill ? "true" : "false"));
    }

    // 73. verify --all 两份正常快照逐份输出且只读
    {
        const std::string root = work + "/verify-all-basic-root";
        const std::string backupsDir = root + "/learning/backups";
        const std::string weightsA =
            std::string(kWeightsHeader) + "\n" + fixtureBody;
        const std::string weightsB =
            std::string(kWeightsHeader) + "\n" +
            "cihui\t词汇\t0.1000\t1\t1\t2026-01-01T00:00:00\t"
            "2026-01-02T00:00:00\tselect\t0\n";
        const std::string userdict = "# 注释\n会心\thuixin\n";
        const std::string typos = "\nhuixn\t会心\n";
        const std::string materialA = weightsA + userdict + typos;
        const std::string materialB = weightsB + userdict + typos;
        const std::string codeA = digestOf(materialA).code;
        const std::string codeB = digestOf(materialB).code;
        auto writeSnapshot = [](const std::string &dir,
                                const std::string &weights,
                                const std::string &dict,
                                const std::string &typo) {
            return writeAll(dir + "/weights.tsv", weights) &&
                writeAll(dir + "/userdict.txt", dict) &&
                writeAll(dir + "/typos.tsv", typo);
        };
        bool fixtureOk = codeA != codeB &&
            writeSnapshot(backupsDir + "/" + codeA, weightsA, userdict,
                          typos) &&
            writeSnapshot(backupsDir + "/" + codeB, weightsB, userdict,
                          typos);
        const auto base = std::filesystem::file_time_type(
            std::chrono::duration_cast<
                std::filesystem::file_time_type::duration>(
                std::chrono::hours(100000)));
        std::error_code timeEc;
        std::filesystem::last_write_time(backupsDir + "/" + codeA, base,
                                         timeEc);
        if (timeEc) {
            fixtureOk = false;
        }
        std::filesystem::last_write_time(backupsDir + "/" + codeB,
                                         base + std::chrono::hours(1), timeEc);
        if (timeEc) {
            fixtureOk = false;
        }
        const auto before = snapshotRoot(root);
        std::ostringstream out;
        std::ostringstream err;
        const int rc = runVerifyAll(root, true, false, out, err);
        const auto after = snapshotRoot(root);
        const bool same = before == after;
        const std::string expected =
            "backup=" + codeB + " code=" + codeB + " files=3 bytes=" +
            std::to_string(materialB.size()) + " match=1\n" +
            "backup=" + codeA + " code=" + codeA + " files=3 bytes=" +
            std::to_string(materialA.size()) + " match=1\n" +
            "snapshots=2 ok=2 bad=0\n";
        harness.check(
            "verify --all 两份正常快照且只读",
            fixtureOk && rc == kExitOk && err.str().empty() &&
                out.str() == expected && same,
            "rc=" + std::to_string(rc) + " out=" + out.str() +
                " err=" + err.str() + " same=" + (same ? "true" : "false"));
    }

    // 74. verify --all 篡改一份后 match=0 且恢复复验
    {
        const std::string root = work + "/verify-all-tamper-root";
        const std::string backupsDir = root + "/learning/backups";
        const std::string weightsA =
            std::string(kWeightsHeader) + "\n" + fixtureBody;
        const std::string weightsB =
            std::string(kWeightsHeader) + "\n" +
            "cihui\t词汇\t0.1000\t1\t1\t2026-01-01T00:00:00\t"
            "2026-01-02T00:00:00\tselect\t0\n";
        const std::string userdict = "# 注释\n会心\thuixin\n";
        const std::string typos = "\nhuixn\t会心\n";
        const std::string materialA = weightsA + userdict + typos;
        const std::string materialB = weightsB + userdict + typos;
        const std::string codeA = digestOf(materialA).code;
        const std::string codeB = digestOf(materialB).code;
        auto writeSnapshot = [](const std::string &dir,
                                const std::string &weights,
                                const std::string &dict,
                                const std::string &typo) {
            return writeAll(dir + "/weights.tsv", weights) &&
                writeAll(dir + "/userdict.txt", dict) &&
                writeAll(dir + "/typos.tsv", typo);
        };
        bool fixtureOk = codeA != codeB &&
            writeSnapshot(backupsDir + "/" + codeA, weightsA, userdict,
                          typos) &&
            writeSnapshot(backupsDir + "/" + codeB, weightsB, userdict,
                          typos);
        const auto base = std::filesystem::file_time_type(
            std::chrono::duration_cast<
                std::filesystem::file_time_type::duration>(
                std::chrono::hours(100000)));
        std::error_code timeEc;
        std::filesystem::last_write_time(backupsDir + "/" + codeA, base,
                                         timeEc);
        if (timeEc) {
            fixtureOk = false;
        }
        std::filesystem::last_write_time(backupsDir + "/" + codeB,
                                         base + std::chrono::hours(1), timeEc);
        if (timeEc) {
            fixtureOk = false;
        }
        std::string tamperedWeights = weightsA;
        if (!tamperedWeights.empty()) {
            tamperedWeights[0] = tamperedWeights[0] == '#' ? '!' : '#';
        }
        const std::string tamperedCode =
            digestOf(tamperedWeights + userdict + typos).code;
        const bool tampered = tamperedCode != codeA &&
            writeAll(backupsDir + "/" + codeA + "/weights.tsv",
                     tamperedWeights);
        std::ostringstream out;
        std::ostringstream err;
        const int rc = runVerifyAll(root, true, false, out, err);
        const std::string expected =
            "backup=" + codeB + " code=" + codeB + " files=3 bytes=" +
            std::to_string(materialB.size()) + " match=1\n" +
            "backup=" + codeA + " code=" + tamperedCode + " files=3 bytes=" +
            std::to_string(materialA.size()) + " match=0\n" +
            "snapshots=2 ok=1 bad=1\n";
        const bool badOk = rc == kExitMismatch && err.str().empty() &&
            out.str() == expected && tamperedCode != codeA;
        const bool restored =
            writeAll(backupsDir + "/" + codeA + "/weights.tsv", weightsA);
        std::ostringstream okOut;
        std::ostringstream okErr;
        const int okRc = runVerifyAll(root, true, false, okOut, okErr);
        const bool okOk = okRc == kExitOk && okErr.str().empty() &&
            okOut.str().find("snapshots=2 ok=2 bad=0\n") !=
                std::string::npos;
        harness.check(
            "verify --all 篡改一份退 3 恢复后复验",
            fixtureOk && tampered && badOk && restored && okOk,
            "rc=" + std::to_string(rc) + " out=" + out.str() +
                " err=" + err.str() + " okRc=" + std::to_string(okRc) +
                " okOut=" + okOut.str());
    }

    // 75. verify --all --json 与空快照目录
    {
        const std::string root = work + "/verify-all-json-root";
        const std::string backupsDir = root + "/learning/backups";
        const std::string weightsA =
            std::string(kWeightsHeader) + "\n" + fixtureBody;
        const std::string weightsB =
            std::string(kWeightsHeader) + "\n" +
            "cihui\t词汇\t0.1000\t1\t1\t2026-01-01T00:00:00\t"
            "2026-01-02T00:00:00\tselect\t0\n";
        const std::string userdict = "# 注释\n会心\thuixin\n";
        const std::string typos = "\nhuixn\t会心\n";
        const std::string materialA = weightsA + userdict + typos;
        const std::string materialB = weightsB + userdict + typos;
        const std::string codeA = digestOf(materialA).code;
        const std::string codeB = digestOf(materialB).code;
        auto writeSnapshot = [](const std::string &dir,
                                const std::string &weights,
                                const std::string &dict,
                                const std::string &typo) {
            return writeAll(dir + "/weights.tsv", weights) &&
                writeAll(dir + "/userdict.txt", dict) &&
                writeAll(dir + "/typos.tsv", typo);
        };
        std::error_code mkEc;
        std::filesystem::create_directories(backupsDir + "/123456", mkEc);
        bool fixtureOk = !mkEc && codeA != codeB &&
            writeSnapshot(backupsDir + "/" + codeA, weightsA, userdict,
                          typos) &&
            writeSnapshot(backupsDir + "/" + codeB, weightsB, userdict,
                          typos);
        const std::vector<SnapshotEntry> order =
            collectSnapshots(backupsDir);
        if (order.size() != 3) {
            fixtureOk = false;
        }
        std::string expectedJson =
            "{\"snapshots\":3,\"ok\":2,\"bad\":1,\"results\":[";
        for (std::size_t i = 0; i < order.size(); ++i) {
            if (i != 0) {
                expectedJson += ',';
            }
            if (order[i].code == "123456") {
                expectedJson +=
                    "{\"backup\":\"123456\",\"code\":\"-\",\"files\":0,"
                    "\"bytes\":0,\"match\":false}";
            } else if (order[i].code == codeA) {
                expectedJson += "{\"backup\":\"" + codeA + "\",\"code\":\"" +
                    codeA + "\",\"files\":3,\"bytes\":" +
                    std::to_string(materialA.size()) +
                    ",\"match\":true}";
            } else if (order[i].code == codeB) {
                expectedJson += "{\"backup\":\"" + codeB + "\",\"code\":\"" +
                    codeB + "\",\"files\":3,\"bytes\":" +
                    std::to_string(materialB.size()) +
                    ",\"match\":true}";
            } else {
                fixtureOk = false;
            }
        }
        expectedJson += "]}\n";
        const auto before = snapshotRoot(root);
        std::ostringstream jsonOut;
        std::ostringstream jsonErr;
        const int jsonRc = runVerifyAll(root, true, true, jsonOut, jsonErr);
        const auto after = snapshotRoot(root);
        const std::string jsonText = jsonOut.str();
        const std::size_t jsonLines = static_cast<std::size_t>(
            std::count(jsonText.begin(), jsonText.end(), '\n'));
        const bool jsonOk = jsonRc == kExitMismatch && jsonErr.str().empty() &&
            jsonLines == 1 && jsonText == expectedJson &&
            jsonText.find("\"snapshots\":3,\"ok\":2,\"bad\":1") !=
                std::string::npos &&
            jsonText.find(
                "{\"backup\":\"123456\",\"code\":\"-\",\"files\":0,"
                "\"bytes\":0,\"match\":false}") != std::string::npos;
        std::ostringstream textOut;
        std::ostringstream textErr;
        const int textRc = runVerifyAll(root, true, false, textOut, textErr);
        const bool textOk = textRc == kExitMismatch &&
            textErr.str().empty() &&
            textOut.str().find(
                "backup=123456 code=- files=0 bytes=0 match=0\n") !=
                std::string::npos &&
            textOut.str().find("snapshots=3 ok=2 bad=1\n") !=
                std::string::npos;
        harness.check(
            "verify --all --json 顺序与空快照目录",
            fixtureOk && jsonOk && textOk && before == after,
            "jsonRc=" + std::to_string(jsonRc) + " jsonOut=" + jsonText +
                " expected=" + expectedJson +
                " textRc=" + std::to_string(textRc) +
                " textOut=" + textOut.str() + " err=" + jsonErr.str() +
                textErr.str());
    }

    // 76. verify --all 参数互斥与空根
    {
        const std::string root = work + "/verify-all-args-root";
        std::error_code mkEc;
        std::filesystem::create_directories(root, mkEc);
        auto runVerifyCli = [](std::vector<std::string> args,
                               std::ostream &out, std::ostream &err) {
            args.insert(args.begin(), "verify");
            args.insert(args.begin(), "huixin-sync");
            std::vector<char *> argv;
            argv.reserve(args.size());
            for (auto &arg : args) {
                argv.push_back(arg.data());
            }
            return dispatchVerify(static_cast<int>(argv.size()), argv.data(),
                                  out, err);
        };
        std::ostringstream codeOut;
        std::ostringstream codeErr;
        const int codeRc = runVerifyCli(
            {"--all", "123456", "--data-dir", root}, codeOut, codeErr);
        std::ostringstream latestOut;
        std::ostringstream latestErr;
        const int latestRc = runVerifyCli(
            {"--all", "--latest", "--data-dir", root}, latestOut, latestErr);
        const bool usageOk = codeRc == kExitUsage && codeOut.str().empty() &&
            latestRc == kExitUsage && latestOut.str().empty();
        const auto before = snapshotRoot(root);
        std::ostringstream emptyOut;
        std::ostringstream emptyErr;
        const int emptyRc = runVerifyAll(root, true, false, emptyOut,
                                         emptyErr);
        const auto after = snapshotRoot(root);
        const bool emptyOk = !mkEc && emptyRc == kExitFail &&
            emptyOut.str().empty() &&
            emptyErr.str().find(
                "没有可检验的快照: learning/backups") != std::string::npos &&
            before == after;
        harness.check(
            "verify --all 参数互斥与空根",
            usageOk && emptyOk,
            "codeRc=" + std::to_string(codeRc) +
                " latestRc=" + std::to_string(latestRc) +
                " emptyRc=" + std::to_string(emptyRc) +
                " emptyOut=" + emptyOut.str() + " emptyErr=" + emptyErr.str());
    }

    // 77. restore --verify 正常快照校验通过并还原
    {
        const std::string root = work + "/restore-verify-ok-root";
        const std::string backupsDir = root + "/learning/backups";
        const std::string snapWeights =
            std::string(kWeightsHeader) +
            "\nrestore\t还原\t0.2000\t2\t1\t2026-01-01T00:00:00\t"
            "2026-01-02T00:00:00\tselect\t0\n";
        const std::string snapUserdict = "restore-userdict\t还原词\n";
        const std::string snapTypos = "restore-typo\t还原错\n";
        const std::string code =
            digestOf(snapWeights + snapUserdict + snapTypos).code;
        const std::string backupDir = backupsDir + "/" + code;
        const bool fixtureOk =
            writeAll(backupDir + "/weights.tsv", snapWeights) &&
            writeAll(backupDir + "/userdict.txt", snapUserdict) &&
            writeAll(backupDir + "/typos.tsv", snapTypos) &&
            writeAll(root + "/learning/weights.tsv", "# live weights\n") &&
            writeAll(root + "/userdict.txt", "live-userdict\n") &&
            writeAll(root + "/learning/typos.tsv", "live-typos\n");
        const auto before = snapshotRoot(root);
        std::ostringstream out;
        std::ostringstream err;
        const int rc = runRestore(code, root, true, false, true, false, false,
                                  false, out, err);
        const auto after = snapshotRoot(root);
        const bool restoredOk =
            readAll(root + "/learning/weights.tsv") == snapWeights &&
            readAll(root + "/userdict.txt") == snapUserdict &&
            readAll(root + "/learning/typos.tsv") == snapTypos;
        bool onlyTargets = after.size() == before.size();
        for (const auto &entry : before) {
            const auto it = after.find(entry.first);
            if (it == after.end()) {
                onlyTargets = false;
            } else if (entry.first != "learning/weights.tsv" &&
                       entry.first != "userdict.txt" &&
                       entry.first != "learning/typos.tsv" &&
                       it->second != entry.second) {
                onlyTargets = false;
            }
        }
        harness.check(
            "restore --verify 正常快照校验通过并还原",
            fixtureOk && rc == kExitOk && err.str().empty() &&
                out.str() ==
                    "restored=learning/backups/" + code + " files=3\n" &&
                restoredOk && onlyTargets &&
                after.count("learning/weights.tsv") &&
                after.at("learning/weights.tsv") == snapWeights &&
                after.count("userdict.txt") &&
                after.at("userdict.txt") == snapUserdict &&
                after.count("learning/typos.tsv") &&
                after.at("learning/typos.tsv") == snapTypos,
            "rc=" + std::to_string(rc) + " out=" + out.str() + " err=" +
                err.str() + " fixtureOk=" + (fixtureOk ? "true" : "false") +
                " restoredOk=" + (restoredOk ? "true" : "false") +
                " onlyTargets=" + (onlyTargets ? "true" : "false"));
    }

    // 78. restore --verify 篡改快照退 3 不写盘且不带 --verify 仍还原
    {
        const std::string root = work + "/restore-verify-tamper-root";
        const std::string backupsDir = root + "/learning/backups";
        const std::string snapWeights =
            std::string(kWeightsHeader) +
            "\ntamper\t篡改\t0.3000\t3\t2\t2026-01-01T00:00:00\t"
            "2026-01-02T00:00:00\tselect\t0\n";
        const std::string snapUserdict = "tamper-userdict\t篡改词\n";
        const std::string snapTypos = "tamper-typo\t篡改错\n";
        const std::string code =
            digestOf(snapWeights + snapUserdict + snapTypos).code;
        const std::string backupDir = backupsDir + "/" + code;
        const std::string tamperedWeights = "!" + snapWeights.substr(1);
        const bool fixtureOk =
            writeAll(backupDir + "/weights.tsv", snapWeights) &&
            writeAll(backupDir + "/userdict.txt", snapUserdict) &&
            writeAll(backupDir + "/typos.tsv", snapTypos) &&
            writeAll(root + "/learning/weights.tsv", "live-w\n") &&
            writeAll(root + "/userdict.txt", "live-u\n") &&
            writeAll(root + "/learning/typos.tsv", "live-t\n") &&
            writeAll(backupDir + "/weights.tsv", tamperedWeights);
        const auto before = snapshotRoot(root);
        std::ostringstream out;
        std::ostringstream err;
        const int rc = runRestore(code, root, true, false, true, false, false,
                                  false, out, err);
        const auto after = snapshotRoot(root);
        const bool mismatchOk =
            rc == kExitMismatch && out.str().empty() &&
            err.str().find("配对码不匹配: learning/backups/" + code +
                           " 重算=") == 0 &&
            before == after;
        std::ostringstream plainOut;
        std::ostringstream plainErr;
        const int plainRc = runRestore(code, root, true, false, false, false,
                                       false, false, plainOut, plainErr);
        const bool plainOk =
            plainRc == kExitOk &&
            plainOut.str() ==
                "restored=learning/backups/" + code + " files=3\n" &&
            plainErr.str().empty() &&
            readAll(root + "/learning/weights.tsv") == tamperedWeights &&
            readAll(root + "/userdict.txt") == snapUserdict &&
            readAll(root + "/learning/typos.tsv") == snapTypos;
        harness.check(
            "restore --verify 篡改快照退 3 不写盘且不带 --verify 仍还原",
            fixtureOk && mismatchOk && plainOk,
            "rc=" + std::to_string(rc) + " out=" + out.str() + " err=" +
                err.str() + " same=" + (before == after ? "true" : "false") +
                " plainRc=" + std::to_string(plainRc) +
                " plainOut=" + plainOut.str() +
                " plainErr=" + plainErr.str() +
                " fixtureOk=" + (fixtureOk ? "true" : "false"));
    }

    // 79. restore --verify 空快照目录退 3
    {
        const std::string root = work + "/restore-verify-empty-root";
        std::error_code mkEc;
        std::filesystem::create_directories(
            root + "/learning/backups/123456", mkEc);
        const bool fixtureOk =
            !mkEc &&
            writeAll(root + "/learning/weights.tsv", "live-w\n") &&
            writeAll(root + "/userdict.txt", "live-u\n") &&
            writeAll(root + "/learning/typos.tsv", "live-t\n");
        const auto before = snapshotRoot(root);
        std::ostringstream out;
        std::ostringstream err;
        const int rc = runRestore("123456", root, true, false, true, false,
                                  false, false, out, err);
        const auto after = snapshotRoot(root);
        harness.check(
            "restore --verify 空快照目录退 3",
            fixtureOk && rc == kExitMismatch && out.str().empty() &&
                err.str() ==
                    "配对码不匹配: learning/backups/123456 重算=-\n" &&
                before == after,
            "rc=" + std::to_string(rc) + " out=" + out.str() + " err=" +
                err.str() + " same=" + (before == after ? "true" : "false"));
    }

    // 80. restore --verify 与 --dry-run、--latest 组合
    {
        const std::string dryRoot = work + "/restore-verify-combo-dry-root";
        const std::string comboWeights =
            std::string(kWeightsHeader) +
            "\ncombo\t组合\t0.4000\t4\t3\t2026-01-01T00:00:00\t"
            "2026-01-02T00:00:00\tselect\t0\n";
        const std::string comboUserdict = "combo-userdict\t组合词\n";
        const std::string comboTypos = "combo-typo\t组合错\n";
        const std::string comboCode =
            digestOf(comboWeights + comboUserdict + comboTypos).code;
        const std::string comboDir =
            dryRoot + "/learning/backups/" + comboCode;
        const bool dryFixtureOk =
            writeAll(comboDir + "/weights.tsv", comboWeights) &&
            writeAll(comboDir + "/userdict.txt", comboUserdict) &&
            writeAll(comboDir + "/typos.tsv", comboTypos) &&
            writeAll(dryRoot + "/learning/weights.tsv", "live-w\n") &&
            writeAll(dryRoot + "/userdict.txt", "live-u\n") &&
            writeAll(dryRoot + "/learning/typos.tsv", "live-t\n");
        const auto dryBefore = snapshotRoot(dryRoot);
        std::ostringstream okOut;
        std::ostringstream okErr;
        const int okRc = runRestore(comboCode, dryRoot, true, true, true, false,
                                    false, true, okOut, okErr);
        const std::string expectedDryJson = "{\"code\":\"" + comboCode +
            "\",\"files\":3,\"dry_run\":true}\n";
        const bool okDryOk = okRc == kExitOk && okErr.str().empty() &&
            okOut.str() == expectedDryJson &&
            dryBefore == snapshotRoot(dryRoot);

        const std::string latestRoot =
            work + "/restore-verify-combo-latest-root";
        const std::string latestBackups = latestRoot + "/learning/backups";
        const std::string normalWeights =
            std::string(kWeightsHeader) +
            "\nnormal\t正常\t0.1000\t1\t0\t2026-01-01T00:00:00\t"
            "2026-01-02T00:00:00\tselect\t0\n";
        const std::string normalUserdict = "normal-userdict\t正常词\n";
        const std::string normalTypos = "normal-typo\t正常错\n";
        const std::string normalCode =
            digestOf(normalWeights + normalUserdict + normalTypos).code;
        const std::string tamperWeights =
            std::string(kWeightsHeader) +
            "\ntamper\t篡改\t0.5000\t5\t4\t2026-01-01T00:00:00\t"
            "2026-01-02T00:00:00\tselect\t0\n";
        const std::string tamperUserdict = "tamper-userdict\t篡改词\n";
        const std::string tamperTypos = "tamper-typo\t篡改错\n";
        const std::string tamperCode =
            digestOf(tamperWeights + tamperUserdict + tamperTypos).code;
        const std::string tamperDir = latestBackups + "/" + tamperCode;
        bool latestFixtureOk =
            writeAll(latestBackups + "/" + normalCode + "/weights.tsv",
                     normalWeights) &&
            writeAll(latestBackups + "/" + normalCode + "/userdict.txt",
                     normalUserdict) &&
            writeAll(latestBackups + "/" + normalCode + "/typos.tsv",
                     normalTypos) &&
            writeAll(tamperDir + "/weights.tsv",
                     "!" + tamperWeights.substr(1)) &&
            writeAll(tamperDir + "/userdict.txt", tamperUserdict) &&
            writeAll(tamperDir + "/typos.tsv", tamperTypos) &&
            writeAll(latestRoot + "/learning/weights.tsv", "live-w\n");
        const auto base = std::filesystem::file_time_type(
            std::chrono::duration_cast<
                std::filesystem::file_time_type::duration>(
                std::chrono::hours(100000)));
        std::error_code timeEc;
        std::filesystem::last_write_time(
            latestBackups + "/" + normalCode, base, timeEc);
        if (timeEc) {
            latestFixtureOk = false;
        }
        std::filesystem::last_write_time(
            tamperDir, base + std::chrono::hours(1), timeEc);
        if (timeEc) {
            latestFixtureOk = false;
        }
        const auto latestBefore = snapshotRoot(latestRoot);
        std::ostringstream tamperDryOut;
        std::ostringstream tamperDryErr;
        const int tamperDryRc = runRestore(tamperCode, latestRoot, true, true,
                                           true, false, false, false,
                                           tamperDryOut, tamperDryErr);
        const bool tamperDryOk =
            tamperDryRc == kExitMismatch && tamperDryOut.str().empty() &&
            tamperDryErr.str().find(
                "配对码不匹配: learning/backups/" + tamperCode + " 重算=") ==
                0 &&
            latestBefore == snapshotRoot(latestRoot);
        std::ostringstream latestOut;
        std::ostringstream latestErr;
        const int latestRc = runRestoreLatest(latestRoot, true, false, true,
                                              false, false, false, latestOut,
                                              latestErr);
        const bool latestOk =
            latestRc == kExitMismatch && latestOut.str().empty() &&
            latestErr.str().find(
                "配对码不匹配: learning/backups/" + tamperCode + " 重算=") ==
                0 &&
            latestBefore == snapshotRoot(latestRoot);
        harness.check(
            "restore --verify 与 --dry-run、--latest 组合",
            dryFixtureOk && okDryOk && latestFixtureOk && tamperDryOk &&
                latestOk,
            "okRc=" + std::to_string(okRc) + " okOut=" + okOut.str() +
                " okErr=" + okErr.str() +
                " tamperDryRc=" + std::to_string(tamperDryRc) +
                " tamperDryOut=" + tamperDryOut.str() +
                " tamperDryErr=" + tamperDryErr.str() +
                " latestRc=" + std::to_string(latestRc) +
                " latestOut=" + latestOut.str() +
                " latestErr=" + latestErr.str() +
                " dryFixtureOk=" + (dryFixtureOk ? "true" : "false") +
                " latestFixtureOk=" +
                (latestFixtureOk ? "true" : "false"));
    }

    // 81. restore --backup 正常快照：先给当前学习表打快照再还原
    {
        const std::string root = work + "/restore-backup-ok-root";
        const std::string backupsDir = root + "/learning/backups";
        const std::string snapWeights =
            std::string(kWeightsHeader) +
            "\nbackup\t快照\t0.2000\t2\t1\t2026-01-01T00:00:00\t"
            "2026-01-02T00:00:00\tselect\t0\n";
        const std::string snapUserdict = "snap-userdict\t快照词\n";
        const std::string snapTypos = "snap-typo\t快照错\n";
        const std::string snapCode =
            digestOf(snapWeights + snapUserdict + snapTypos).code;
        const std::string liveWeights =
            std::string(kWeightsHeader) +
            "\nlive\t当前\t0.3000\t3\t1\t2026-02-01T00:00:00\t"
            "2026-02-02T00:00:00\tselect\t0\n";
        const std::string liveUserdict = "live-userdict\t当前词\n";
        const std::string liveTypos = "live-typo\t当前错\n";
        const std::string liveCode =
            digestOf(liveWeights + liveUserdict + liveTypos).code;
        const std::string snapDir = backupsDir + "/" + snapCode;
        const std::string newDir = backupsDir + "/" + liveCode;
        const bool fixtureOk = liveCode != snapCode &&
            writeAll(snapDir + "/weights.tsv", snapWeights) &&
            writeAll(snapDir + "/userdict.txt", snapUserdict) &&
            writeAll(snapDir + "/typos.tsv", snapTypos) &&
            writeAll(root + "/learning/weights.tsv", liveWeights) &&
            writeAll(root + "/userdict.txt", liveUserdict) &&
            writeAll(root + "/learning/typos.tsv", liveTypos);
        const auto backupsBefore = snapshotRoot(backupsDir);
        std::ostringstream out;
        std::ostringstream err;
        const int rc = runRestore(snapCode, root, true, false, false, true,
                                  false, false, out, err);
        const auto backupsAfter = snapshotRoot(backupsDir);
        const bool newFilesOk =
            readAll(newDir + "/weights.tsv") == liveWeights &&
            readAll(newDir + "/userdict.txt") == liveUserdict &&
            readAll(newDir + "/typos.tsv") == liveTypos;
        const bool restoredOk =
            readAll(root + "/learning/weights.tsv") == snapWeights &&
            readAll(root + "/userdict.txt") == snapUserdict &&
            readAll(root + "/learning/typos.tsv") == snapTypos;
        const bool oldSnapOk =
            readAll(snapDir + "/weights.tsv") == snapWeights &&
            readAll(snapDir + "/userdict.txt") == snapUserdict &&
            readAll(snapDir + "/typos.tsv") == snapTypos;
        const bool extraEntriesOk =
            backupsAfter.size() == backupsBefore.size() + 3 &&
            backupsAfter.count(liveCode + "/weights.tsv") == 1 &&
            backupsAfter.count(liveCode + "/userdict.txt") == 1 &&
            backupsAfter.count(liveCode + "/typos.tsv") == 1;
        harness.check(
            "restore --backup 先打当前表快照再还原并附码",
            fixtureOk && rc == kExitOk && err.str().empty() &&
                out.str() == "restored=learning/backups/" + snapCode +
                    " files=3 backup=" + liveCode + "\n" &&
                newFilesOk && restoredOk && oldSnapOk && extraEntriesOk,
            "rc=" + std::to_string(rc) + " out=" + out.str() + " err=" +
                err.str() + " newFilesOk=" + (newFilesOk ? "true" : "false") +
                " restoredOk=" + (restoredOk ? "true" : "false") +
                " oldSnapOk=" + (oldSnapOk ? "true" : "false") +
                " extraEntriesOk=" + (extraEntriesOk ? "true" : "false"));
    }

    // 82. restore --backup --dry-run 只算码不写盘、不建备份目录
    {
        const std::string root = work + "/restore-backup-dry-root";
        const std::string backupsDir = root + "/learning/backups";
        const std::string snapWeights =
            std::string(kWeightsHeader) + "\ndry-snap\t快照\t0.1000\t1\t1\t"
            "2026-01-01T00:00:00\t2026-01-02T00:00:00\tselect\t0\n";
        const std::string snapUserdict = "dry-snap-u\t词\n";
        const std::string snapTypos = "dry-snap-t\t错\n";
        const std::string snapCode =
            digestOf(snapWeights + snapUserdict + snapTypos).code;
        const std::string liveWeights = "# live weights\n";
        const std::string liveUserdict = "live-u\n";
        const std::string liveTypos = "live-t\n";
        const std::string liveCode =
            digestOf(liveWeights + liveUserdict + liveTypos).code;
        const std::string snapDir = backupsDir + "/" + snapCode;
        const bool fixtureOk = liveCode != snapCode &&
            writeAll(snapDir + "/weights.tsv", snapWeights) &&
            writeAll(snapDir + "/userdict.txt", snapUserdict) &&
            writeAll(snapDir + "/typos.tsv", snapTypos) &&
            writeAll(root + "/learning/weights.tsv", liveWeights) &&
            writeAll(root + "/userdict.txt", liveUserdict) &&
            writeAll(root + "/learning/typos.tsv", liveTypos);
        const auto before = snapshotRoot(root);
        std::ostringstream textOut;
        std::ostringstream textErr;
        const int textRc = runRestore(snapCode, root, true, true, false, true,
                                      false, false, textOut, textErr);
        std::ostringstream jsonOut;
        std::ostringstream jsonErr;
        const int jsonRc = runRestore(snapCode, root, true, true, false, true,
                                      false, true, jsonOut, jsonErr);
        std::error_code existsEc;
        const bool newDirAbsent =
            !std::filesystem::exists(backupsDir + "/" + liveCode, existsEc) &&
            !existsEc;
        const std::string expectedJson = "{\"code\":\"" + snapCode +
            "\",\"files\":3,\"dry_run\":true,\"backup\":\"" + liveCode +
            "\"}\n";
        harness.check(
            "restore --backup --dry-run 只预览不写盘",
            fixtureOk && textRc == kExitOk && textErr.str().empty() &&
                textOut.str() == "restored=learning/backups/" + snapCode +
                    " files=3 backup=" + liveCode + "\n" &&
                jsonRc == kExitOk && jsonErr.str().empty() &&
                jsonOut.str() == expectedJson &&
                jsonOut.str().find("\"dry_run\":true") != std::string::npos &&
                jsonOut.str().find("\"backup\":\"" + liveCode + "\"") !=
                    std::string::npos &&
                newDirAbsent && before == snapshotRoot(root),
            "textRc=" + std::to_string(textRc) + " textOut=" + textOut.str() +
                " textErr=" + textErr.str() +
                " jsonRc=" + std::to_string(jsonRc) +
                " jsonOut=" + jsonOut.str() +
                " jsonErr=" + jsonErr.str() +
                " newDirAbsent=" + (newDirAbsent ? "true" : "false") +
                " same=" + (before == snapshotRoot(root) ? "true" : "false"));
    }

    // 83. 空数据根 restore --backup：跳过快照、码为 "-"，还原照常
    {
        const std::string snapWeights =
            std::string(kWeightsHeader) + "\nempty\t空\t0.1000\t1\t1\t"
            "2026-01-01T00:00:00\t2026-01-02T00:00:00\tselect\t0\n";
        const std::string snapUserdict = "empty-u\t词\n";
        const std::string snapTypos = "empty-t\t错\n";
        const std::string snapCode =
            digestOf(snapWeights + snapUserdict + snapTypos).code;
        auto initEmptyRoot = [&](const std::string &root) {
            const std::string snapDir =
                root + "/learning/backups/" + snapCode;
            return writeAll(snapDir + "/weights.tsv", snapWeights) &&
                writeAll(snapDir + "/userdict.txt", snapUserdict) &&
                writeAll(snapDir + "/typos.tsv", snapTypos);
        };
        const std::string textRoot = work + "/restore-backup-empty-text-root";
        const std::string jsonRoot = work + "/restore-backup-empty-json-root";
        const bool fixtureOk =
            initEmptyRoot(textRoot) && initEmptyRoot(jsonRoot);
        std::ostringstream textOut;
        std::ostringstream textErr;
        const int textRc = runRestore(snapCode, textRoot, true, false, false,
                                      true, false, false, textOut, textErr);
        const bool textRestoredOk =
            readAll(textRoot + "/learning/weights.tsv") == snapWeights &&
            readAll(textRoot + "/userdict.txt") == snapUserdict &&
            readAll(textRoot + "/learning/typos.tsv") == snapTypos;
        std::ostringstream jsonOut;
        std::ostringstream jsonErr;
        const int jsonRc = runRestore(snapCode, jsonRoot, true, false, false,
                                      true, false, true, jsonOut, jsonErr);
        const std::string expectedJson = "{\"code\":\"" + snapCode +
            "\",\"files\":3,\"dry_run\":false,\"backup\":\"-\"}\n";
        const bool jsonRestoredOk =
            readAll(jsonRoot + "/learning/weights.tsv") == snapWeights &&
            readAll(jsonRoot + "/userdict.txt") == snapUserdict &&
            readAll(jsonRoot + "/learning/typos.tsv") == snapTypos;
        const std::string jsonText = jsonOut.str();
        const std::size_t posCode = jsonText.find("\"code\"");
        const std::size_t posFiles = jsonText.find("\"files\"");
        const std::size_t posDry = jsonText.find("\"dry_run\"");
        const std::size_t posBackup = jsonText.find("\"backup\"");
        const bool keysOk = posCode != std::string::npos &&
            posFiles != std::string::npos && posDry != std::string::npos &&
            posBackup != std::string::npos && posCode < posFiles &&
            posFiles < posDry && posDry < posBackup;
        harness.check(
            "restore --backup 空数据根码为 - 且还原照常",
            fixtureOk && textRc == kExitOk && textErr.str().empty() &&
                textOut.str() == "restored=learning/backups/" + snapCode +
                    " files=3 backup=-\n" &&
                textRestoredOk && jsonRc == kExitOk &&
                jsonErr.str().empty() && jsonOut.str() == expectedJson &&
                keysOk && jsonRestoredOk,
            "textRc=" + std::to_string(textRc) + " textOut=" + textOut.str() +
                " textErr=" + textErr.str() +
                " jsonRc=" + std::to_string(jsonRc) +
                " jsonOut=" + jsonOut.str() +
                " jsonErr=" + jsonErr.str() +
                " keysOk=" + (keysOk ? "true" : "false") +
                " textRestoredOk=" + (textRestoredOk ? "true" : "false") +
                " jsonRestoredOk=" + (jsonRestoredOk ? "true" : "false"));
    }

    // 84. restore --backup --verify 篡改快照不覆盖也不打新快照；不带
    //     --backup 时文本/JSON 输出不变
    {
        const std::string root = work + "/restore-backup-verify-root";
        const std::string backupsDir = root + "/learning/backups";
        const std::string snapWeights =
            std::string(kWeightsHeader) + "\ntamper\t篡改\t0.1000\t1\t1\t"
            "2026-01-01T00:00:00\t2026-01-02T00:00:00\tselect\t0\n";
        const std::string snapUserdict = "tamper-u\t词\n";
        const std::string snapTypos = "tamper-t\t错\n";
        const std::string snapCode =
            digestOf(snapWeights + snapUserdict + snapTypos).code;
        const std::string tamperedWeights =
            snapWeights.empty() || snapWeights[0] == '#'
                ? std::string("!") + snapWeights.substr(snapWeights.size() > 0
                                                            ? 1
                                                            : 0)
                : std::string("#") + snapWeights.substr(1);
        const std::string liveWeights = "# live weights\n";
        const std::string liveUserdict = "live-u\n";
        const std::string liveTypos = "live-t\n";
        const std::string liveCode =
            digestOf(liveWeights + liveUserdict + liveTypos).code;
        const std::string snapDir = backupsDir + "/" + snapCode;
        const bool fixtureOk = liveCode != snapCode &&
            writeAll(snapDir + "/weights.tsv", tamperedWeights) &&
            writeAll(snapDir + "/userdict.txt", snapUserdict) &&
            writeAll(snapDir + "/typos.tsv", snapTypos) &&
            writeAll(root + "/learning/weights.tsv", liveWeights) &&
            writeAll(root + "/userdict.txt", liveUserdict) &&
            writeAll(root + "/learning/typos.tsv", liveTypos);
        const auto before = snapshotRoot(root);
        std::ostringstream out;
        std::ostringstream err;
        const int rc = runRestore(snapCode, root, true, false, true, true,
                                  false, false, out, err);
        const bool tamperOk =
            rc == kExitMismatch && out.str().empty() &&
            err.str().find("配对码不匹配: learning/backups/" + snapCode +
                           " 重算=") == 0 &&
            before == snapshotRoot(root);

        const std::string plainRoot = work + "/restore-plain-format-root";
        const std::string plainBackups = plainRoot + "/learning/backups";
        const bool plainFixtureOk =
            writeAll(plainBackups + "/" + snapCode + "/weights.tsv",
                     snapWeights) &&
            writeAll(plainBackups + "/" + snapCode + "/userdict.txt",
                     snapUserdict) &&
            writeAll(plainBackups + "/" + snapCode + "/typos.tsv",
                     snapTypos) &&
            writeAll(plainRoot + "/learning/weights.tsv", liveWeights) &&
            writeAll(plainRoot + "/userdict.txt", liveUserdict) &&
            writeAll(plainRoot + "/learning/typos.tsv", liveTypos);
        const auto plainBackupsBefore = snapshotRoot(plainBackups);
        std::ostringstream plainOut;
        std::ostringstream plainErr;
        const int plainRc = runRestore(snapCode, plainRoot, true, false, false,
                                       false, false, false, plainOut, plainErr);
        std::ostringstream plainJsonOut;
        std::ostringstream plainJsonErr;
        const int plainJsonRc = runRestore(snapCode, plainRoot, true, false,
                                           false, false, false, true,
                                           plainJsonOut, plainJsonErr);
        const bool plainOk =
            plainRc == kExitOk && plainErr.str().empty() &&
            plainOut.str() ==
                "restored=learning/backups/" + snapCode + " files=3\n" &&
            plainJsonRc == kExitOk && plainJsonErr.str().empty() &&
            plainJsonOut.str() == "{\"code\":\"" + snapCode +
                "\",\"files\":3,\"dry_run\":false}\n" &&
            plainJsonOut.str().find("backup") == std::string::npos &&
            plainBackupsBefore == snapshotRoot(plainBackups);
        harness.check(
            "restore --backup --verify 篡改退 3 且不打快照；不带 --backup 输出不变",
            fixtureOk && tamperOk && plainFixtureOk && plainOk,
            "rc=" + std::to_string(rc) + " out=" + out.str() + " err=" +
                err.str() + " same=" + (before == snapshotRoot(root) ? "true"
                                                                     : "false") +
                " plainRc=" + std::to_string(plainRc) +
                " plainOut=" + plainOut.str() +
                " plainJsonRc=" + std::to_string(plainJsonRc) +
                " plainJsonOut=" + plainJsonOut.str() +
                " plainErr=" + plainErr.str() +
                " plainJsonErr=" + plainJsonErr.str() +
                " plainFixtureOk=" + (plainFixtureOk ? "true" : "false") +
                " plainOk=" + (plainOk ? "true" : "false"));
    }

    // 85. restore --exact 正常：还原快照里的表并删掉数据根多余表
    {
        const std::string root = work + "/restore-exact-ok-root";
        const std::string backupsDir = root + "/learning/backups";
        const std::string snapWeights =
            std::string(kWeightsHeader) + "\nexact-ok\t精确\t0.1000\t1\t1\t"
            "2026-01-01T00:00:00\t2026-01-02T00:00:00\tselect\t0\n";
        const std::string snapCode = digestOf(snapWeights).code;
        const std::string snapDir = backupsDir + "/" + snapCode;
        const bool fixtureOk =
            writeAll(snapDir + "/weights.tsv", snapWeights) &&
            writeAll(root + "/learning/weights.tsv", "# live weights\n") &&
            writeAll(root + "/userdict.txt", "live-userdict\n") &&
            writeAll(root + "/learning/typos.tsv", "live-typos\n");
        const auto before = snapshotRoot(snapDir);
        std::ostringstream out;
        std::ostringstream err;
        const int rc = runRestore(snapCode, root, true, false, false, false,
                                  true, false, out, err);
        std::error_code userdictEc;
        std::error_code typosEc;
        const bool removedOk =
            !std::filesystem::exists(root + "/userdict.txt", userdictEc) &&
            !std::filesystem::exists(root + "/learning/typos.tsv", typosEc) &&
            !userdictEc && !typosEc;
        harness.check(
            "restore --exact 正常删掉快照没有的表",
            fixtureOk && rc == kExitOk && err.str().empty() &&
                out.str() == "restored=learning/backups/" + snapCode +
                    " files=1 removed=2\n" &&
                readAll(root + "/learning/weights.tsv") == snapWeights &&
                removedOk && before == snapshotRoot(snapDir),
            "rc=" + std::to_string(rc) + " out=" + out.str() + " err=" +
                err.str() + " removedOk=" + (removedOk ? "true" : "false") +
                " same=" + (before == snapshotRoot(snapDir) ? "true"
                                                           : "false"));
    }

    // 86. restore --exact --dry-run 只计数不删表不写盘
    {
        const std::string root = work + "/restore-exact-dry-root";
        const std::string backupsDir = root + "/learning/backups";
        const std::string snapWeights =
            std::string(kWeightsHeader) + "\nexact-dry\t预览\t0.1000\t1\t1\t"
            "2026-01-01T00:00:00\t2026-01-02T00:00:00\tselect\t0\n";
        const std::string snapCode = digestOf(snapWeights).code;
        const bool fixtureOk =
            writeAll(backupsDir + "/" + snapCode + "/weights.tsv",
                     snapWeights) &&
            writeAll(root + "/learning/weights.tsv", "live-w\n") &&
            writeAll(root + "/userdict.txt", "live-u\n") &&
            writeAll(root + "/learning/typos.tsv", "live-t\n");
        const auto before = snapshotRoot(root);
        std::ostringstream out;
        std::ostringstream err;
        const int rc = runRestore(snapCode, root, true, true, false, false,
                                  true, false, out, err);
        std::ostringstream jsonOut;
        std::ostringstream jsonErr;
        const int jsonRc = runRestore(snapCode, root, true, true, false, false,
                                      true, true, jsonOut, jsonErr);
        const std::string expectedJson = "{\"code\":\"" + snapCode +
            "\",\"files\":1,\"dry_run\":true,\"removed\":2}\n";
        harness.check(
            "restore --exact --dry-run 只预览不写盘",
            fixtureOk && rc == kExitOk && err.str().empty() &&
                out.str() == "restored=learning/backups/" + snapCode +
                    " files=1 removed=2\n" &&
                jsonRc == kExitOk && jsonErr.str().empty() &&
                jsonOut.str() == expectedJson &&
                jsonOut.str().find("\"dry_run\":true") != std::string::npos &&
                jsonOut.str().find("\"removed\":2") != std::string::npos &&
                before == snapshotRoot(root),
            "rc=" + std::to_string(rc) + " out=" + out.str() + " err=" +
                err.str() + " jsonRc=" + std::to_string(jsonRc) +
                " jsonOut=" + jsonOut.str() + " jsonErr=" + jsonErr.str() +
                " same=" + (before == snapshotRoot(root) ? "true" : "false"));
    }

    // 87. restore --exact 三份表齐全 removed=0；JSON 键序
    {
        const std::string root = work + "/restore-exact-full-root";
        const std::string backupsDir = root + "/learning/backups";
        const std::string snapWeights =
            std::string(kWeightsHeader) + "\nexact-full\t齐全\t0.1000\t1\t1\t"
            "2026-01-01T00:00:00\t2026-01-02T00:00:00\tselect\t0\n";
        const std::string snapUserdict = "full-snap-u\t词\n";
        const std::string snapTypos = "full-snap-t\t错\n";
        const std::string snapCode =
            digestOf(snapWeights + snapUserdict + snapTypos).code;
        const std::string snapDir = backupsDir + "/" + snapCode;
        const bool fixtureOk =
            writeAll(snapDir + "/weights.tsv", snapWeights) &&
            writeAll(snapDir + "/userdict.txt", snapUserdict) &&
            writeAll(snapDir + "/typos.tsv", snapTypos) &&
            writeAll(root + "/learning/weights.tsv", "# live full w\n") &&
            writeAll(root + "/userdict.txt", "live-full-u\n") &&
            writeAll(root + "/learning/typos.tsv", "live-full-t\n");
        std::ostringstream out;
        std::ostringstream err;
        const int rc = runRestore(snapCode, root, true, false, false, false,
                                  true, false, out, err);
        std::ostringstream jsonOut;
        std::ostringstream jsonErr;
        const int jsonRc = runRestore(snapCode, root, true, false, false, false,
                                      true, true, jsonOut, jsonErr);
        const std::string expectedJson = "{\"code\":\"" + snapCode +
            "\",\"files\":3,\"dry_run\":false,\"removed\":0}\n";
        const bool jsonOk = jsonRc == kExitOk && jsonErr.str().empty() &&
            jsonOut.str() == expectedJson &&
            jsonOut.str().find("\"removed\":0") != std::string::npos &&
            jsonOut.str().find("\"backup\"") == std::string::npos;
        const std::string liveWeights2 = "# live full w2\n";
        const std::string liveUserdict2 = "live-full-u2\n";
        const std::string liveTypos2 = "live-full-t2\n";
        const std::string backupCode =
            digestOf(liveWeights2 + liveUserdict2 + liveTypos2).code;
        const bool refillOk =
            backupCode != snapCode &&
            writeAll(root + "/learning/weights.tsv", liveWeights2) &&
            writeAll(root + "/userdict.txt", liveUserdict2) &&
            writeAll(root + "/learning/typos.tsv", liveTypos2);
        std::ostringstream backupOut;
        std::ostringstream backupErr;
        const int backupRc = runRestore(snapCode, root, true, false, false,
                                        true, true, true, backupOut,
                                        backupErr);
        const std::string expectedBackupJson = "{\"code\":\"" + snapCode +
            "\",\"files\":3,\"dry_run\":false,\"backup\":\"" + backupCode +
            "\",\"removed\":0}\n";
        harness.check(
            "restore --exact 三份表齐全 removed=0 且 JSON 键序正确",
            fixtureOk && rc == kExitOk && err.str().empty() &&
                out.str() == "restored=learning/backups/" + snapCode +
                    " files=3 removed=0\n" &&
                jsonOk && refillOk && backupRc == kExitOk &&
                backupErr.str().empty() &&
                backupOut.str() == expectedBackupJson,
            "rc=" + std::to_string(rc) + " out=" + out.str() + " err=" +
                err.str() + " jsonRc=" + std::to_string(jsonRc) +
                " jsonOut=" + jsonOut.str() + " backupRc=" +
                std::to_string(backupRc) + " backupOut=" + backupOut.str() +
                " backupErr=" + backupErr.str() +
                " refillOk=" + (refillOk ? "true" : "false"));
    }

    // 88. restore --exact --verify 篡改退 3：不删表也不打新快照
    {
        const std::string root = work + "/restore-exact-verify-root";
        const std::string backupsDir = root + "/learning/backups";
        const std::string snapWeights =
            std::string(kWeightsHeader) + "\nexact-tamper\t篡改\t0.1000\t1\t1\t"
            "2026-01-01T00:00:00\t2026-01-02T00:00:00\tselect\t0\n";
        const std::string snapUserdict = "exact-tamper-u\t词\n";
        const std::string snapTypos = "exact-tamper-t\t错\n";
        const std::string snapCode =
            digestOf(snapWeights + snapUserdict + snapTypos).code;
        const bool fixtureOk =
            writeAll(backupsDir + "/" + snapCode + "/weights.tsv",
                     snapWeights) &&
            writeAll(root + "/learning/weights.tsv", "live-w\n") &&
            writeAll(root + "/userdict.txt", "live-u\n") &&
            writeAll(root + "/learning/typos.tsv", "live-t\n");
        const auto before = snapshotRoot(root);
        const auto backupsBefore = snapshotRoot(backupsDir);
        std::ostringstream out;
        std::ostringstream err;
        const int rc = runRestore(snapCode, root, true, false, true, false,
                                  true, false, out, err);
        const bool mismatchOk =
            rc == kExitMismatch && out.str().empty() &&
            err.str().find("配对码不匹配: learning/backups/" + snapCode +
                           " 重算=") == 0;
        const bool unchanged =
            before == snapshotRoot(root) &&
            backupsBefore == snapshotRoot(backupsDir) &&
            readAll(root + "/learning/weights.tsv") == "live-w\n" &&
            readAll(root + "/userdict.txt") == "live-u\n" &&
            readAll(root + "/learning/typos.tsv") == "live-t\n";
        harness.check(
            "restore --exact --verify 篡改退 3 且不删表不打快照",
            fixtureOk && mismatchOk && unchanged,
            "rc=" + std::to_string(rc) + " out=" + out.str() + " err=" +
                err.str() + " mismatchOk=" +
                (mismatchOk ? "true" : "false") +
                " unchanged=" + (unchanged ? "true" : "false"));
    }

    // 89. bundle --from-backup 从快照导出且不读当前表
    const std::string fbRoot = work + "/bundle-fb-root";
    const std::string fbCode = "246810";
    const std::string fbSnapBase = fbRoot + "/learning/backups/" + fbCode;
    const bool fbFixtureOk =
        writeAll(fbSnapBase + "/weights.tsv",
                 std::string(kWeightsHeader) + "\n"
                 "fbsnap\t快照\t0.3000\t3\t2\t2026-01-01T00:00:00\t"
                 "2026-01-02T00:00:00\tselect\t0\n"
                 "fbsnap2\t快照二\t0.2000\t2\t1\t2026-01-01T00:00:00\t"
                 "2026-01-02T00:00:00\tselect\t0\n") &&
        writeAll(fbSnapBase + "/userdict.txt", "# 注释\nfbsnap-u\t快照词\n") &&
        writeAll(fbSnapBase + "/typos.tsv", "\nfbsnapt\t快照错\n") &&
        writeAll(fbRoot + "/learning/weights.tsv",
                 std::string(kWeightsHeader) + "\n"
                 "livew\t现行\t0.1000\t1\t1\t2026-01-01T00:00:00\t"
                 "2026-01-02T00:00:00\tselect\t0\n") &&
        writeAll(fbRoot + "/userdict.txt", "liveu\t现行词\n") &&
        writeAll(fbRoot + "/learning/typos.tsv", "livet\t现行错\n");
    {
        const auto before = snapshotRoot(fbRoot);
        const std::string fbFile = work + "/bundle-fb.txt";
        std::ostringstream out;
        std::ostringstream err;
        const int rc = runBundleCommand(
            {fbFile, "--from-backup", fbCode, "--data-dir", fbRoot}, out, err);
        const std::string text = out.str();
        const std::string suffix = " from_backup=" + fbCode + "\n";
        const bool endsOk =
            text.size() >= suffix.size() &&
            text.compare(text.size() - suffix.size(), suffix.size(), suffix) ==
                0;
        const std::string raw = readAll(fbFile);
        const bool countsOk =
            text.find(" entries=4 weights=2 userdict=1 typos=1" + suffix) !=
            std::string::npos;
        const bool rawOk =
            raw.find("fbsnap\t快照\t") != std::string::npos &&
            raw.find("fbsnap2\t快照二\t") != std::string::npos &&
            raw.find("fbsnap-u\t快照词") != std::string::npos &&
            raw.find("fbsnapt\t快照错") != std::string::npos &&
            raw.find("livew") == std::string::npos &&
            raw.find("liveu") == std::string::npos &&
            raw.find("livet") == std::string::npos &&
            raw.find(kWeightsHeader) == std::string::npos;
        const bool unchanged = before == snapshotRoot(fbRoot);
        harness.check(
            "bundle --from-backup 从快照导出且不读当前表",
            fbFixtureOk && rc == kExitOk && err.str().empty() && endsOk &&
                countsOk && rawOk && unchanged,
            "rc=" + std::to_string(rc) + " out=" + text + " err=" +
                err.str() + " rawOk=" + (rawOk ? "true" : "false") +
                " unchanged=" + (unchanged ? "true" : "false"));
    }

    // 90. bundle --from-backup= --json 八键顺序正确
    {
        const std::string fbJsonFile = work + "/bundle-fb-json.txt";
        std::ostringstream out;
        std::ostringstream err;
        const int rc = runBundleCommand(
            {fbJsonFile, "--from-backup=" + fbCode, "--json", "--data-dir",
             fbRoot},
            out, err);
        const std::string raw = readAll(fbJsonFile);
        const PackageDigest d = digestOf(raw);
        const std::string expected =
            "{\"code\":\"" + d.code + "\",\"sha256\":\"" + d.sha256 +
            "\",\"bytes\":" + std::to_string(raw.size()) +
            ",\"entries\":4,\"weights\":2,\"userdict\":1,\"typos\":1,"
            "\"from_backup\":\"" +
            fbCode + "\"}\n";
        std::ostringstream codeOut;
        std::ostringstream codeErr;
        const int codeRc = runCode(fbJsonFile, false, codeOut, codeErr);
        const std::string codeExpected = "code=" + d.code + " sha256=" +
                                         d.sha256 + " bytes=" +
                                         std::to_string(raw.size()) + "\n";
        const std::string text = out.str();
        const std::size_t newlinePos = text.find('\n');
        const bool oneLine =
            newlinePos != std::string::npos &&
            newlinePos == text.size() - 1 &&
            text.find('\n', newlinePos + 1) == std::string::npos;
        harness.check(
            "bundle --from-backup= --json 八键顺序正确",
            rc == kExitOk && err.str().empty() && text == expected &&
                oneLine && codeRc == kExitOk && codeErr.str().empty() &&
                codeOut.str() == codeExpected,
            "rc=" + std::to_string(rc) + " out=" + text + " err=" +
                err.str() + " code=" + codeOut.str());
    }

    // 91. bundle --from-backup 错误分支
    {
        const std::string missingFile = work + "/bundle-fb-missing.txt";
        std::ostringstream missOut;
        std::ostringstream missErr;
        const int missRc = runBundleCommand(
            {missingFile, "--from-backup", "999999", "--data-dir", fbRoot},
            missOut, missErr);
        const bool missingOk =
            missRc == kExitFail && missOut.str().empty() &&
            missErr.str() == "备份不存在: learning/backups/999999\n" &&
            !std::filesystem::exists(missingFile);
        const std::string badFile = work + "/bundle-fb-bad.txt";
        std::ostringstream shortOut;
        std::ostringstream shortErr;
        const int shortRc =
            runBundleCommand({badFile, "--from-backup", "12345"}, shortOut,
                             shortErr);
        std::ostringstream noValOut;
        std::ostringstream noValErr;
        const int noValRc =
            runBundleCommand({badFile, "--from-backup"}, noValOut, noValErr);
        std::ostringstream alphaOut;
        std::ostringstream alphaErr;
        const int alphaRc = runBundleCommand(
            {badFile, "--from-backup", "abcdef"}, alphaOut, alphaErr);
        const bool badCodesOk =
            shortRc == kExitUsage && shortOut.str().empty() &&
            noValRc == kExitUsage && noValOut.str().empty() &&
            alphaRc == kExitUsage && alphaOut.str().empty() &&
            !std::filesystem::exists(badFile);
        harness.check(
            "bundle --from-backup 错误分支",
            fbFixtureOk && missingOk && badCodesOk,
            "missRc=" + std::to_string(missRc) + " missErr=" +
                missErr.str() + " shortRc=" + std::to_string(shortRc) +
                " noValRc=" + std::to_string(noValRc) +
                " alphaRc=" + std::to_string(alphaRc));
    }

    // 92. bundle --from-backup 仅 weights 快照导出并 unbundle 进空根
    {
        const std::string root = work + "/bundle-fb-only-root";
        const std::string code = "135790";
        const std::string weightsRow =
            "fbonly\t单表\t0.1000\t1\t1\t2026-01-01T00:00:00\t"
            "2026-01-02T00:00:00\tselect\t0\n";
        const bool fixtureOk =
            writeAll(root + "/learning/backups/" + code + "/weights.tsv",
                     std::string(kWeightsHeader) + "\n" + weightsRow) &&
            writeAll(root + "/learning/weights.tsv",
                     std::string(kWeightsHeader) + "\n"
                     "liveonly\t现行\t0.1000\t1\t1\t2026-01-01T00:00:00\t"
                     "2026-01-02T00:00:00\tselect\t0\n") &&
            writeAll(root + "/userdict.txt", "liveonly-u\t现行词\n") &&
            writeAll(root + "/learning/typos.tsv", "liveonly-t\t现行错\n");
        const std::string pkgFile = work + "/bundle-fb-only.txt";
        std::ostringstream out;
        std::ostringstream err;
        const int rc = runBundleCommand(
            {pkgFile, "--from-backup=" + code, "--data-dir", root}, out, err);
        const std::string text = out.str();
        const std::string suffix = " from_backup=" + code + "\n";
        const bool outOk =
            rc == kExitOk && err.str().empty() &&
            text.find(" entries=1 weights=1 userdict=0 typos=0" + suffix) !=
                std::string::npos;
        std::string exportCode;
        if (text.rfind("code=", 0) == 0 && text.size() >= 11) {
            exportCode = text.substr(5, 6);
        }
        const std::string raw = readAll(pkgFile);
        const BundleSections sections = parseBundleBody(raw);
        const bool sectionsOk =
            sections.weights.find("fbonly\t单表\t") != std::string::npos &&
            sections.userdict.empty() && sections.typos.empty() &&
            raw.find("liveonly") == std::string::npos;
        const std::string emptyRoot = work + "/bundle-fb-only-empty";
        std::ostringstream ubOut;
        std::ostringstream ubErr;
        const int ubRc =
            exportCode.empty()
                ? kExitFail
                : runUnbundle(pkgFile, exportCode, emptyRoot, true, false,
                              false, ubOut, ubErr);
        const auto files = snapshotRoot(emptyRoot);
        const bool restoreOk =
            ubRc == kExitOk && ubErr.str().empty() && files.size() == 1 &&
            files.count("learning/weights.tsv") == 1 &&
            files.at("learning/weights.tsv").find("fbonly\t单表\t") !=
                std::string::npos &&
            !std::filesystem::exists(emptyRoot + "/userdict.txt") &&
            !std::filesystem::exists(emptyRoot + "/learning/typos.tsv");
        harness.check(
            "bundle --from-backup 仅 weights 快照导出并 unbundle 进空根",
            fixtureOk && outOk && sectionsOk && restoreOk,
            "rc=" + std::to_string(rc) + " out=" + text + " err=" +
                err.str() + " sectionsOk=" +
                (sectionsOk ? "true" : "false") + " ubRc=" +
                std::to_string(ubRc) + " files=" +
                std::to_string(files.size()));
    }

    // 93. bundle --from-backup latest 文本导出取最新快照
    const std::string ltRoot = work + "/bundle-latest-root";
    const std::string ltOldDir = ltRoot + "/learning/backups/111111";
    const std::string ltNewDir = ltRoot + "/learning/backups/222222";
    const bool ltFixtureOk =
        writeAll(ltOldDir + "/weights.tsv",
                 std::string(kWeightsHeader) + "\n"
                 "ltold\t旧\t0.1000\t1\t1\t2026-01-01T00:00:00\t"
                 "2026-01-02T00:00:00\tselect\t0\n") &&
        writeAll(ltOldDir + "/userdict.txt", "ltoldu\t旧词\n") &&
        writeAll(ltOldDir + "/typos.tsv", "ltoldt\t旧错\n") &&
        writeAll(ltNewDir + "/weights.tsv",
                 std::string(kWeightsHeader) + "\n"
                 "ltnew1\t新\t0.3000\t3\t2\t2026-01-01T00:00:00\t"
                 "2026-01-02T00:00:00\tselect\t0\n"
                 "ltnew2\t新二\t0.2000\t2\t1\t2026-01-01T00:00:00\t"
                 "2026-01-02T00:00:00\tselect\t0\n") &&
        writeAll(ltNewDir + "/userdict.txt", "ltnewu\t新词\n") &&
        writeAll(ltNewDir + "/typos.tsv", "ltnewt\t新错\n") &&
        writeAll(ltRoot + "/learning/weights.tsv",
                 std::string(kWeightsHeader) + "\n"
                 "livew\t现行\t0.1000\t1\t1\t2026-01-01T00:00:00\t"
                 "2026-01-02T00:00:00\tselect\t0\n") &&
        writeAll(ltRoot + "/userdict.txt", "liveu\t现行词\n") &&
        writeAll(ltRoot + "/learning/typos.tsv", "livet\t现行错\n");
    bool ltTimeOk = true;
    {
        std::error_code timeEc;
        const auto baseTime = std::filesystem::last_write_time(ltRoot, timeEc);
        if (timeEc) {
            ltTimeOk = false;
        } else {
            std::filesystem::last_write_time(
                ltOldDir, baseTime - std::chrono::hours(1), timeEc);
            ltTimeOk = ltTimeOk && !timeEc;
            std::filesystem::last_write_time(ltNewDir, baseTime, timeEc);
            ltTimeOk = ltTimeOk && !timeEc;
        }
    }
    {
        const auto before = snapshotRoot(ltRoot);
        const std::string ltFile = work + "/bundle-latest.txt";
        std::ostringstream out;
        std::ostringstream err;
        const int rc = runBundleCommand(
            {ltFile, "--from-backup", "latest", "--data-dir", ltRoot}, out,
            err);
        const std::string text = out.str();
        const std::string suffix = " from_backup=222222\n";
        const bool endsOk =
            text.size() >= suffix.size() &&
            text.compare(text.size() - suffix.size(), suffix.size(), suffix) ==
                0;
        const bool countsOk =
            text.find(" entries=4 weights=2 userdict=1 typos=1" + suffix) !=
            std::string::npos;
        const std::string raw = readAll(ltFile);
        const bool rawOk =
            raw.find("ltnew1\t新\t") != std::string::npos &&
            raw.find("ltnew2\t新二\t") != std::string::npos &&
            raw.find("ltnewu\t新词") != std::string::npos &&
            raw.find("ltnewt\t新错") != std::string::npos &&
            raw.find("ltold") == std::string::npos &&
            raw.find("livew") == std::string::npos &&
            raw.find("liveu") == std::string::npos &&
            raw.find("livet") == std::string::npos;
        const bool unchanged = before == snapshotRoot(ltRoot);
        harness.check(
            "bundle --from-backup latest 文本导出取最新快照",
            ltFixtureOk && ltTimeOk && rc == kExitOk && err.str().empty() &&
                endsOk && countsOk && rawOk && unchanged,
            "rc=" + std::to_string(rc) + " out=" + text + " err=" +
                err.str() + " rawOk=" + (rawOk ? "true" : "false") +
                " unchanged=" + (unchanged ? "true" : "false"));
    }

    // 94. bundle --from-backup=latest --json 八键顺序正确
    {
        const std::string ltJsonFile = work + "/bundle-latest-json.txt";
        std::ostringstream out;
        std::ostringstream err;
        const int rc = runBundleCommand(
            {ltJsonFile, "--from-backup=latest", "--json", "--data-dir",
             ltRoot},
            out, err);
        const std::string raw = readAll(ltJsonFile);
        const PackageDigest d = digestOf(raw);
        const std::string expected =
            "{\"code\":\"" + d.code + "\",\"sha256\":\"" + d.sha256 +
            "\",\"bytes\":" + std::to_string(raw.size()) +
            ",\"entries\":4,\"weights\":2,\"userdict\":1,\"typos\":1,"
            "\"from_backup\":\"222222\"}\n";
        std::ostringstream codeOut;
        std::ostringstream codeErr;
        const int codeRc = runCode(ltJsonFile, false, codeOut, codeErr);
        const std::string codeExpected = "code=" + d.code + " sha256=" +
                                         d.sha256 + " bytes=" +
                                         std::to_string(raw.size()) + "\n";
        const std::string text = out.str();
        const std::size_t newlinePos = text.find('\n');
        const bool oneLine =
            newlinePos != std::string::npos &&
            newlinePos == text.size() - 1 &&
            text.find('\n', newlinePos + 1) == std::string::npos;
        harness.check(
            "bundle --from-backup=latest --json 八键顺序正确",
            ltFixtureOk && rc == kExitOk && err.str().empty() &&
                text == expected && oneLine && codeRc == kExitOk &&
                codeErr.str().empty() && codeOut.str() == codeExpected,
            "rc=" + std::to_string(rc) + " out=" + text + " err=" +
                err.str() + " code=" + codeOut.str());
    }

    // 95. bundle --from-backup latest 错误分支
    {
        const std::string noBackupRoot = work + "/bundle-latest-nobackup-root";
        const std::string emptyBackupRoot =
            work + "/bundle-latest-emptybackup-root";
        std::error_code dirEc;
        const bool dirsOk =
            std::filesystem::create_directories(noBackupRoot, dirEc) && !dirEc &&
            std::filesystem::create_directories(
                emptyBackupRoot + "/learning/backups", dirEc) &&
            !dirEc;
        const std::string missFile1 =
            work + "/bundle-latest-miss1.txt";
        std::ostringstream missOut1;
        std::ostringstream missErr1;
        const int missRc1 = runBundleCommand(
            {missFile1, "--from-backup", "latest", "--data-dir", noBackupRoot},
            missOut1, missErr1);
        const std::string noBackupErr =
            "没有可导出的快照: learning/backups\n";
        const bool missOk1 =
            missRc1 == kExitFail && missOut1.str().empty() &&
            missErr1.str() == noBackupErr &&
            !std::filesystem::exists(missFile1);
        const std::string missFile2 =
            work + "/bundle-latest-miss2.txt";
        std::ostringstream missOut2;
        std::ostringstream missErr2;
        const int missRc2 = runBundleCommand(
            {missFile2, "--from-backup", "latest", "--data-dir",
             emptyBackupRoot},
            missOut2, missErr2);
        const bool missOk2 =
            missRc2 == kExitFail && missOut2.str().empty() &&
            missErr2.str() == noBackupErr &&
            !std::filesystem::exists(missFile2);
        const std::string badFile = work + "/bundle-latest-bad.txt";
        std::ostringstream upperOut;
        std::ostringstream upperErr;
        const int upperRc = runBundleCommand(
            {badFile, "--from-backup", "LATEST", "--data-dir", ltRoot},
            upperOut, upperErr);
        std::ostringstream suffixOut;
        std::ostringstream suffixErr;
        const int suffixRc = runBundleCommand(
            {badFile, "--from-backup", "latestx", "--data-dir", ltRoot},
            suffixOut, suffixErr);
        std::ostringstream eqOut;
        std::ostringstream eqErr;
        const int eqRc = runBundleCommand(
            {badFile, "--from-backup=latestx", "--data-dir", ltRoot}, eqOut,
            eqErr);
        std::ostringstream noValOut;
        std::ostringstream noValErr;
        const int noValRc =
            runBundleCommand({badFile, "--from-backup"}, noValOut, noValErr);
        const bool badOk =
            upperRc == kExitUsage && upperOut.str().empty() &&
            !upperErr.str().empty() && suffixRc == kExitUsage &&
            suffixOut.str().empty() && !suffixErr.str().empty() &&
            eqRc == kExitUsage && eqOut.str().empty() &&
            !eqErr.str().empty() && noValRc == kExitUsage &&
            noValOut.str().empty() && !std::filesystem::exists(badFile);
        harness.check(
            "bundle --from-backup latest 错误分支",
            dirsOk && missOk1 && missOk2 && badOk,
            "missRc1=" + std::to_string(missRc1) + " missErr1=" +
                missErr1.str() + " missRc2=" + std::to_string(missRc2) +
                " missErr2=" + missErr2.str() + " upperRc=" +
                std::to_string(upperRc) + " suffixRc=" +
                std::to_string(suffixRc) + " eqRc=" + std::to_string(eqRc) +
                " noValRc=" + std::to_string(noValRc));
    }

    // 96. bundle --from-backup latest 仅 weights 快照导出并 unbundle 进空根
    {
        const std::string root = work + "/bundle-latest-only-root";
        const std::string code = "333333";
        const std::string weightsRow =
            "latonly\t单表\t0.1000\t1\t1\t2026-01-01T00:00:00\t"
            "2026-01-02T00:00:00\tselect\t0\n";
        const bool fixtureOk =
            writeAll(root + "/learning/backups/" + code + "/weights.tsv",
                     std::string(kWeightsHeader) + "\n" + weightsRow) &&
            writeAll(root + "/learning/weights.tsv",
                     std::string(kWeightsHeader) + "\n"
                     "livelo\t现行\t0.1000\t1\t1\t2026-01-01T00:00:00\t"
                     "2026-01-02T00:00:00\tselect\t0\n") &&
            writeAll(root + "/userdict.txt", "livelo-u\t现行词\n") &&
            writeAll(root + "/learning/typos.tsv", "livelo-t\t现行错\n");
        const std::string pkgFile = work + "/bundle-latest-only.txt";
        std::ostringstream out;
        std::ostringstream err;
        const int rc = runBundleCommand(
            {pkgFile, "--from-backup", "latest", "--data-dir", root}, out, err);
        const std::string text = out.str();
        const std::string suffix = " from_backup=" + code + "\n";
        const bool outOk =
            rc == kExitOk && err.str().empty() &&
            text.find(" entries=1 weights=1 userdict=0 typos=0" + suffix) !=
                std::string::npos;
        std::string exportCode;
        if (text.rfind("code=", 0) == 0 && text.size() >= 11) {
            exportCode = text.substr(5, 6);
        }
        const std::string raw = readAll(pkgFile);
        const BundleSections sections = parseBundleBody(raw);
        const bool sectionsOk =
            sections.weights.find("latonly\t单表\t") != std::string::npos &&
            sections.userdict.empty() && sections.typos.empty() &&
            raw.find("livelo") == std::string::npos;
        const std::string emptyRoot = work + "/bundle-latest-only-empty";
        std::ostringstream ubOut;
        std::ostringstream ubErr;
        const int ubRc =
            exportCode.empty()
                ? kExitFail
                : runUnbundle(pkgFile, exportCode, emptyRoot, true, false,
                              false, ubOut, ubErr);
        const auto files = snapshotRoot(emptyRoot);
        const bool restoreOk =
            ubRc == kExitOk && ubErr.str().empty() && files.size() == 1 &&
            files.count("learning/weights.tsv") == 1 &&
            files.at("learning/weights.tsv").find("latonly\t单表\t") !=
                std::string::npos &&
            !std::filesystem::exists(emptyRoot + "/userdict.txt") &&
            !std::filesystem::exists(emptyRoot + "/learning/typos.tsv");
        harness.check(
            "bundle --from-backup latest 仅 weights 快照导出并 unbundle 进空根",
            fixtureOk && outOk && sectionsOk && restoreOk,
            "rc=" + std::to_string(rc) + " out=" + text + " err=" +
                err.str() + " sectionsOk=" +
                (sectionsOk ? "true" : "false") + " ubRc=" +
                std::to_string(ubRc) + " files=" +
                std::to_string(files.size()));
    }

    // 97–100 夹具：快照对照根（111111 较旧、222222 较新）与仅 weights 快照根
    const std::string dbRoot = work + "/diff-backup-root";
    const std::string dbOldDir = dbRoot + "/learning/backups/111111";
    const std::string dbNewDir = dbRoot + "/learning/backups/222222";
    const std::string dbRowTail =
        "\t2026-01-01T00:00:00\t2026-01-02T00:00:00\tselect\t";
    const bool dbFixtureOk =
        writeAll(dbOldDir + "/weights.tsv",
                 std::string(kWeightsHeader) + "\n"
                 "shared\t共同\t0.2000\t1\t1" + dbRowTail + "0\n"
                 "changed\t变\t0.5000\t5\t3" + dbRowTail + "4\n"
                 "old111\t旧\t0.1000\t1\t1" + dbRowTail + "0\n") &&
        writeAll(dbOldDir + "/userdict.txt",
                 "# 注释\noldu111\t旧词\nshared-u\t共同词\n") &&
        writeAll(dbOldDir + "/typos.tsv", "oldt111\t旧错\n") &&
        writeAll(dbNewDir + "/weights.tsv",
                 std::string(kWeightsHeader) + "\n"
                 "shared\t共同\t0.2000\t1\t1" + dbRowTail + "0\n"
                 "changed\t变\t0.6000\t6\t4" + dbRowTail + "5\n"
                 "new222a\t新一\t0.3000\t3\t2" + dbRowTail + "0\n"
                 "new222b\t新二\t0.2000\t2\t1" + dbRowTail + "0\n") &&
        writeAll(dbNewDir + "/userdict.txt", "newu222\t新词\n") &&
        writeAll(dbNewDir + "/typos.tsv", "newt222\t新错\n") &&
        writeAll(dbRoot + "/learning/weights.tsv",
                 std::string(kWeightsHeader) + "\n"
                 "shared\t共同\t0.2000\t1\t1" + dbRowTail + "0\n"
                 "changed\t变\t0.2000\t1\t1" + dbRowTail + "0\n") &&
        writeAll(dbRoot + "/userdict.txt",
                 "shared-u\t共同词\nliveu\t现行词\n") &&
        writeAll(dbRoot + "/learning/typos.tsv", "livet\t现行错\n");
    bool dbTimeOk = true;
    if (dbFixtureOk) {
        std::error_code timeEc;
        const auto baseTime = std::filesystem::last_write_time(dbRoot, timeEc);
        if (timeEc) {
            dbTimeOk = false;
        } else {
            std::filesystem::last_write_time(
                dbOldDir, baseTime - std::chrono::hours(1), timeEc);
            dbTimeOk = dbTimeOk && !timeEc;
            std::filesystem::last_write_time(dbNewDir, baseTime, timeEc);
            dbTimeOk = dbTimeOk && !timeEc;
        }
    }

    // 97. diff --from-backup latest / 按码 与 bundle 后 diff 逐字节一致且只读
    {
        const auto before = snapshotRoot(dbRoot);
        std::ostringstream latestOut;
        std::ostringstream latestErr;
        const int latestRc = runDiffCommand(
            {"--from-backup", "latest", "--data-dir", dbRoot}, latestOut,
            latestErr);
        const std::string latestBundleFile =
            work + "/diff-backup-latest-bundle.txt";
        std::ostringstream latestBundleOut;
        std::ostringstream latestBundleErr;
        const int latestBundleRc = runBundleCommand(
            {latestBundleFile, "--from-backup", "latest", "--data-dir", dbRoot},
            latestBundleOut, latestBundleErr);
        const std::string latestBundleText = latestBundleOut.str();
        const std::string latestExportCode =
            latestBundleText.rfind("code=", 0) == 0 &&
                    latestBundleText.size() >= 11
                ? latestBundleText.substr(5, 6)
                : std::string();
        std::ostringstream latestRefOut;
        std::ostringstream latestRefErr;
        const int latestRefRc =
            latestExportCode.empty()
                ? kExitFail
                : runDiff(latestBundleFile, latestExportCode, dbRoot, true,
                          false, false, latestRefOut, latestRefErr);
        std::ostringstream codeOut;
        std::ostringstream codeErr;
        const int codeRc = runDiffCommand(
            {"--from-backup", "111111", "--data-dir", dbRoot}, codeOut,
            codeErr);
        const std::string codeBundleFile =
            work + "/diff-backup-code-bundle.txt";
        std::ostringstream codeBundleOut;
        std::ostringstream codeBundleErr;
        const int codeBundleRc = runBundleCommand(
            {codeBundleFile, "--from-backup", "111111", "--data-dir", dbRoot},
            codeBundleOut, codeBundleErr);
        const std::string codeBundleText = codeBundleOut.str();
        const std::string codeExportCode =
            codeBundleText.rfind("code=", 0) == 0 &&
                    codeBundleText.size() >= 11
                ? codeBundleText.substr(5, 6)
                : std::string();
        std::ostringstream codeRefOut;
        std::ostringstream codeRefErr;
        const int codeRefRc =
            codeExportCode.empty()
                ? kExitFail
                : runDiff(codeBundleFile, codeExportCode, dbRoot, true, false,
                          false, codeRefOut, codeRefErr);
        const auto after = snapshotRoot(dbRoot);
        const std::string latestText = latestOut.str();
        const std::string codeText = codeOut.str();
        harness.check(
            "diff --from-backup latest 与按码对照 bundle 后 diff 一致",
            dbFixtureOk && dbTimeOk && latestRc == kExitOk &&
                latestErr.str().empty() && latestBundleRc == kExitOk &&
                latestBundleErr.str().empty() && latestRefRc == kExitOk &&
                latestRefErr.str().empty() &&
                latestText == latestRefOut.str() &&
                latestText.rfind("weights_added=2 ", 0) == 0 &&
                codeRc == kExitOk && codeErr.str().empty() &&
                codeBundleRc == kExitOk && codeBundleErr.str().empty() &&
                codeRefRc == kExitOk && codeRefErr.str().empty() &&
                codeText == codeRefOut.str() &&
                codeText.rfind("weights_added=1 ", 0) == 0 && before == after,
            "latestRc=" + std::to_string(latestRc) + " text=" + latestText +
                " ref=" + latestRefOut.str() + " codeRc=" +
                std::to_string(codeRc) + " codeText=" + codeText +
                " codeRef=" + codeRefOut.str() + " errs=" + latestErr.str() +
                latestBundleErr.str() + codeErr.str() +
                latestRefErr.str() + codeBundleErr.str() + codeRefErr.str());
    }

    // 98. diff --from-backup latest --json 单行六键与文件模式一致
    {
        std::ostringstream textOut;
        std::ostringstream textErr;
        const int textRc = runDiffCommand(
            {"--from-backup", "latest", "--data-dir", dbRoot}, textOut,
            textErr);
        const std::string text = textOut.str();
        auto fieldOf = [&](const std::string &key) -> std::string {
            const std::string needle = key + "=";
            const auto pos = text.find(needle);
            if (pos == std::string::npos) {
                return "?";
            }
            const auto start = pos + needle.size();
            const auto end = text.find(' ', start);
            const auto nl = text.find('\n', start);
            auto stop = end;
            if (stop == std::string::npos ||
                (nl != std::string::npos && nl < stop)) {
                stop = nl;
            }
            return text.substr(start, stop == std::string::npos
                                          ? std::string::npos
                                          : stop - start);
        };
        const std::string expected =
            "{\"weights_added\":" + fieldOf("weights_added") +
            ",\"weights_changed\":" + fieldOf("weights_changed") +
            ",\"weights_same\":" + fieldOf("weights_same") +
            ",\"weights_bad\":" + fieldOf("weights_bad") +
            ",\"userdict_added\":" + fieldOf("userdict_added") +
            ",\"typos_added\":" + fieldOf("typos_added") + "}\n";
        std::ostringstream jsonOut;
        std::ostringstream jsonErr;
        const int jsonRc = runDiffCommand(
            {"--from-backup=latest", "--json", "--data-dir", dbRoot}, jsonOut,
            jsonErr);
        const std::string json = jsonOut.str();
        const std::size_t nl = json.find('\n');
        const bool oneLine = nl != std::string::npos &&
                             nl == json.size() - 1 &&
                             json.find('\n') == nl;
        harness.check(
            "diff --from-backup latest --json 单行六键与文件模式一致",
            dbFixtureOk && dbTimeOk && textRc == kExitOk &&
                textErr.str().empty() && jsonRc == kExitOk &&
                jsonErr.str().empty() && oneLine && json == expected,
            "textRc=" + std::to_string(textRc) + " text=" + text +
                " jsonRc=" + std::to_string(jsonRc) + " json=" + json +
                " expected=" + expected + " errs=" + textErr.str() +
                jsonErr.str());
    }

    // 99. diff --from-backup 错误分支
    {
        const std::string noBackupRoot = work + "/diff-backup-nobackup-root";
        const std::string emptyBackupRoot =
            work + "/diff-backup-emptybackup-root";
        const std::string emptySnapRoot = work + "/diff-backup-emptysnap-root";
        std::error_code dirEc;
        const bool dirsOk =
            std::filesystem::create_directories(noBackupRoot, dirEc) &&
            !dirEc &&
            std::filesystem::create_directories(
                emptyBackupRoot + "/learning/backups", dirEc) &&
            !dirEc &&
            std::filesystem::create_directories(
                emptySnapRoot + "/learning/backups/777777", dirEc) &&
            !dirEc;
        std::ostringstream missOut1;
        std::ostringstream missErr1;
        const int missRc1 = runDiffCommand(
            {"--from-backup", "latest", "--data-dir", noBackupRoot}, missOut1,
            missErr1);
        const std::string noBackupErr = "没有可对照的快照: learning/backups\n";
        const bool missOk1 = missRc1 == kExitFail && missOut1.str().empty() &&
                             missErr1.str() == noBackupErr;
        std::ostringstream missOut2;
        std::ostringstream missErr2;
        const int missRc2 = runDiffCommand(
            {"--from-backup", "latest", "--data-dir", emptyBackupRoot},
            missOut2, missErr2);
        const bool missOk2 = missRc2 == kExitFail && missOut2.str().empty() &&
                             missErr2.str() == noBackupErr;
        std::ostringstream missCodeOut;
        std::ostringstream missCodeErr;
        const int missCodeRc = runDiffCommand(
            {"--from-backup", "999999", "--data-dir", dbRoot}, missCodeOut,
            missCodeErr);
        const bool missCodeOk =
            missCodeRc == kExitFail && missCodeOut.str().empty() &&
            missCodeErr.str() == "备份不存在: learning/backups/999999\n";
        std::ostringstream emptyOut;
        std::ostringstream emptyErr;
        const int emptyRc = runDiffCommand(
            {"--from-backup", "777777", "--data-dir", emptySnapRoot}, emptyOut,
            emptyErr);
        const bool emptyOk =
            emptyRc == kExitFail && emptyOut.str().empty() &&
            emptyErr.str() == "备份里没有学习表: learning/backups/777777\n";
        const std::vector<std::vector<std::string>> badArgSets = {
            {"--from-backup", "LATEST", "--data-dir", dbRoot},
            {"--from-backup", "latestx", "--data-dir", dbRoot},
            {"--from-backup=latestx", "--data-dir", dbRoot},
            {"--from-backup"},
            {"some-file.txt", "--from-backup", "latest", "--data-dir", dbRoot},
            {"--from-backup", "latest", "--code", "111111", "--data-dir",
             dbRoot},
            {"--from-backup=111111", "--code=111111", "--data-dir", dbRoot},
        };
        bool badOk = true;
        std::string badDetail;
        for (const auto &badArgs : badArgSets) {
            std::ostringstream badOut;
            std::ostringstream badErr;
            const int badRc = runDiffCommand(badArgs, badOut, badErr);
            if (badRc != kExitUsage || !badOut.str().empty() ||
                badErr.str().empty()) {
                badOk = false;
                badDetail += " rc=" + std::to_string(badRc) + "out=" +
                             badOut.str();
            }
        }
        harness.check(
            "diff --from-backup 错误分支",
            dbFixtureOk && dirsOk && missOk1 && missOk2 && missCodeOk &&
                emptyOk && badOk,
            "missRc1=" + std::to_string(missRc1) + " err1=" + missErr1.str() +
                " missRc2=" + std::to_string(missRc2) + " err2=" +
                missErr2.str() + " missCodeRc=" +
                std::to_string(missCodeRc) + " err3=" + missCodeErr.str() +
                " emptyRc=" + std::to_string(emptyRc) + " err4=" +
                emptyErr.str() + " badOk=" + (badOk ? "true" : "false") +
                badDetail);
    }

    // 100. diff --from-backup --list 一致且仅 weights 快照不读当前 userdict/typos
    {
        std::ostringstream listOut;
        std::ostringstream listErr;
        const int listRc = runDiffCommand(
            {"--from-backup", "111111", "--list", "--data-dir", dbRoot},
            listOut, listErr);
        const std::string listBundleFile =
            work + "/diff-backup-list-bundle.txt";
        std::ostringstream listBundleOut;
        std::ostringstream listBundleErr;
        const int listBundleRc = runBundleCommand(
            {listBundleFile, "--from-backup", "111111", "--data-dir", dbRoot},
            listBundleOut, listBundleErr);
        const std::string listBundleText = listBundleOut.str();
        const std::string listExportCode =
            listBundleText.rfind("code=", 0) == 0 &&
                    listBundleText.size() >= 11
                ? listBundleText.substr(5, 6)
                : std::string();
        std::ostringstream listRefOut;
        std::ostringstream listRefErr;
        const int listRefRc =
            listExportCode.empty()
                ? kExitFail
                : runDiff(listBundleFile, listExportCode, dbRoot, true, true,
                          false, listRefOut, listRefErr);
        const std::string listed = listOut.str();
        const bool listOk =
            listRc == kExitOk && listErr.str().empty() &&
            listBundleRc == kExitOk && listBundleErr.str().empty() &&
            listRefRc == kExitOk && listRefErr.str().empty() &&
            listed == listRefOut.str() &&
            listed.find("+weight old111 -> 旧 w=0.1000 select\n") !=
                std::string::npos &&
            listed.find("~weight changed -> 变 w=0.5000 select\n") !=
                std::string::npos &&
            listed.find("+userdict oldu111\t旧词\n") != std::string::npos &&
            listed.find("+typos oldt111\t旧错\n") != std::string::npos;
        const std::string onlyRoot =
            work + "/diff-backup-onlyweights-root";
        const std::string onlyRow =
            "onlyw\t单表\t0.1000\t1\t1\t2026-01-01T00:00:00\t"
            "2026-01-02T00:00:00\tselect\t0\n";
        const bool onlyFixtureOk =
            writeAll(onlyRoot + "/learning/backups/111111/weights.tsv",
                     std::string(kWeightsHeader) + "\n" + onlyRow) &&
            writeAll(onlyRoot + "/learning/weights.tsv",
                     std::string(kWeightsHeader) + "\n"
                     "liveonly\t现行\t0.1000\t1\t1\t2026-01-01T00:00:00\t"
                     "2026-01-02T00:00:00\tselect\t0\n") &&
            writeAll(onlyRoot + "/userdict.txt", "liveonly-u\t现行词\n") &&
            writeAll(onlyRoot + "/learning/typos.tsv",
                     "liveonly-t\t现行错\n");
        const auto onlyBefore = snapshotRoot(onlyRoot);
        std::ostringstream onlyOut;
        std::ostringstream onlyErr;
        const int onlyRc = runDiffCommand(
            {"--from-backup", "111111", "--data-dir", onlyRoot}, onlyOut,
            onlyErr);
        const auto onlyAfter = snapshotRoot(onlyRoot);
        const std::string onlyExpected =
            "weights_added=1 weights_changed=0 weights_same=0 weights_bad=0 "
            "userdict_added=0 typos_added=0\n";
        harness.check(
            "diff --from-backup --list 一致与仅 weights 快照计数",
            dbFixtureOk && dbTimeOk && listOk && onlyFixtureOk &&
                onlyRc == kExitOk && onlyErr.str().empty() &&
                onlyOut.str() == onlyExpected && onlyBefore == onlyAfter,
            "listRc=" + std::to_string(listRc) + " list=" + listed +
                " listRefRc=" + std::to_string(listRefRc) +
                " listRef=" + listRefOut.str() + " onlyRc=" +
                std::to_string(onlyRc) + " only=" + onlyOut.str() +
                " onlyErr=" + onlyErr.str() + " listErr=" + listErr.str() +
                listBundleErr.str() + listRefErr.str());
    }

    // 101. pull --from-backup 文本模式与文件模式输出、结果一致
    {
        const std::string rootA = work + "/pull-backup-text-a-root";
        const std::string rootB = work + "/pull-backup-text-b-root";
        const std::string snapRows =
            "pbw1\t快照一\t0.2000\t2\t1\t2026-01-01T00:00:00\t"
            "2026-01-02T00:00:00\tselect\t0\n"
            "pbw2\t快照二\t0.3000\t3\t2\t2026-01-01T00:00:00\t"
            "2026-01-02T00:00:00\tselect\t0\n"
            "pbw3\t快照三\t0.4000\t4\t3\t2026-01-01T00:00:00\t"
            "2026-01-02T00:00:00\tselect\t0\n";
        const std::string snapshotWeights =
            std::string(kWeightsHeader) + "\n# 注释行\n\n" + snapRows;
        const std::string liveWeights =
            std::string(kWeightsHeader) + "\n"
            "pblive\t现行\t0.1000\t1\t1\t2026-01-01T00:00:00\t"
            "2026-01-02T00:00:00\tselect\t0\n";
        const std::string exportFile = work + "/pull-backup-text-export.txt";
        const std::string exportContent =
            std::string(kWeightsHeader) + "\n" + snapRows;
        const std::string exportCode = digestOf(exportContent).code;
        const bool fixtureOk =
            writeAll(rootA + "/learning/weights.tsv", liveWeights) &&
            writeAll(rootB + "/learning/weights.tsv", liveWeights) &&
            writeAll(rootB + "/learning/backups/111111/weights.tsv",
                     snapshotWeights) &&
            writeAll(exportFile, exportContent);
        const auto snapBefore = snapshotRoot(rootB + "/learning/backups");
        std::ostringstream fileOut;
        std::ostringstream fileErr;
        const int fileRc = runPull(exportFile, exportCode, rootA, true, false,
                                   false, fileOut, fileErr);
        std::ostringstream cmdOut;
        std::ostringstream cmdErr;
        const int cmdRc = runPullCommand(
            {"--from-backup", "111111", "--data-dir", rootB}, cmdOut, cmdErr);
        const std::string weightsA = readAll(rootA + "/learning/weights.tsv");
        const std::string weightsB = readAll(rootB + "/learning/weights.tsv");
        const auto snapAfter = snapshotRoot(rootB + "/learning/backups");
        harness.check(
            "pull --from-backup 文本与文件模式一致且快照不变",
            fixtureOk && fileRc == kExitOk && cmdRc == kExitOk &&
                fileErr.str().empty() && cmdErr.str().empty() &&
                fileOut.str() == "added=3 merged=0 bad=0\n" &&
                fileOut.str() == cmdOut.str() && !weightsA.empty() &&
                weightsA == weightsB && snapBefore == snapAfter,
            "fileRc=" + std::to_string(fileRc) + " cmdRc=" +
                std::to_string(cmdRc) + " fileOut=" + fileOut.str() +
                " cmdOut=" + cmdOut.str() + " errs=" + fileErr.str() +
                cmdErr.str() + " snapSame=" +
                (snapBefore == snapAfter ? "true" : "false") +
                " weightsSame=" + (weightsA == weightsB ? "true" : "false"));
    }

    // 102. pull --from-backup latest --json 单行三键且等号写法可用
    {
        const std::string rootText = work + "/pull-backup-json-text-root";
        const std::string rootJson = work + "/pull-backup-json-root";
        const std::string rootEq = work + "/pull-backup-json-eq-root";
        const std::string liveWeights =
            std::string(kWeightsHeader) + "\n"
            "pjl\t现行\t0.1000\t1\t1\t2026-01-01T00:00:00\t"
            "2026-01-02T00:00:00\tselect\t0\n";
        const std::string snapWeights =
            std::string(kWeightsHeader) + "\n# 注释\n\n"
            "pjl\t现行\t0.5000\t5\t4\t2026-01-01T00:00:00\t"
            "2026-01-02T00:00:00\tselect\t0\n"
            "pjn\t新增\t0.3000\t3\t2\t2026-01-01T00:00:00\t"
            "2026-01-02T00:00:00\tselect\t0\n"
            "broken-line\n";
        const std::string userdict = "pju\t现行词\n";
        const std::string typos = "pjt\t现行错\n";
        const bool fixtureOk =
            writeAll(rootText + "/learning/weights.tsv", liveWeights) &&
            writeAll(rootText + "/learning/backups/555555/weights.tsv",
                     snapWeights) &&
            writeAll(rootJson + "/learning/weights.tsv", liveWeights) &&
            writeAll(rootJson + "/userdict.txt", userdict) &&
            writeAll(rootJson + "/learning/typos.tsv", typos) &&
            writeAll(rootJson + "/learning/backups/555555/weights.tsv",
                     snapWeights) &&
            writeAll(rootEq + "/learning/weights.tsv", liveWeights) &&
            writeAll(rootEq + "/learning/backups/555555/weights.tsv",
                     snapWeights);
        std::ostringstream textOut;
        std::ostringstream textErr;
        const int textRc = runPullCommand(
            {"--from-backup", "latest", "--data-dir", rootText}, textOut,
            textErr);
        std::ostringstream jsonOut;
        std::ostringstream jsonErr;
        const int jsonRc = runPullCommand(
            {"--from-backup", "latest", "--data-dir", rootJson, "--json"},
            jsonOut, jsonErr);
        const std::string json = jsonOut.str();
        const std::size_t nl = json.find('\n');
        const bool oneLine =
            nl != std::string::npos && nl == json.size() - 1 &&
            json.find('\n', nl + 1) == std::string::npos;
        std::ostringstream eqOut;
        std::ostringstream eqErr;
        const int eqRc = runPullCommand(
            {"--from-backup=555555", "--data-dir", rootEq}, eqOut, eqErr);
        const std::string text = textOut.str();
        harness.check(
            "pull --from-backup latest --json 单行三键且等号写法可用",
            fixtureOk && textRc == kExitOk && textErr.str().empty() &&
                text == "added=1 merged=1 bad=1\n" &&
                text.find("backup=") == std::string::npos &&
                jsonRc == kExitOk && jsonErr.str().empty() && oneLine &&
                json == "{\"added\":1,\"merged\":1,\"bad\":1}\n" &&
                json.find("backup") == std::string::npos &&
                readAll(rootJson + "/userdict.txt") == userdict &&
                readAll(rootJson + "/learning/typos.tsv") == typos &&
                eqRc == kExitOk && eqErr.str().empty() &&
                eqOut.str() == text,
            "textRc=" + std::to_string(textRc) + " text=" + text +
                " jsonRc=" + std::to_string(jsonRc) + " json=" + json +
                " eqRc=" + std::to_string(eqRc) + " eq=" + eqOut.str() +
                " errs=" + textErr.str() + jsonErr.str() + eqErr.str());
    }

    // 103. pull --from-backup 错误分支
    {
        const std::string noBackupRoot = work + "/pull-backup-nobackup-root";
        const std::string errRoot = work + "/pull-backup-err-root";
        std::error_code dirEc;
        const bool dirsOk =
            std::filesystem::create_directories(noBackupRoot, dirEc) &&
            !dirEc &&
            writeAll(errRoot + "/learning/backups/888888/userdict.txt",
                     "u\t词\n");
        std::ostringstream missOut;
        std::ostringstream missErr;
        const int missRc = runPullCommand(
            {"--from-backup", "latest", "--data-dir", noBackupRoot}, missOut,
            missErr);
        const bool missOk = missRc == kExitFail && missOut.str().empty() &&
                            missErr.str() ==
                                "没有可合并的快照: learning/backups\n";
        std::ostringstream codeOut;
        std::ostringstream codeErr;
        const int codeRc = runPullCommand(
            {"--from-backup", "999999", "--data-dir", errRoot}, codeOut,
            codeErr);
        const bool codeOk =
            codeRc == kExitFail && codeOut.str().empty() &&
            codeErr.str() == "备份不存在: learning/backups/999999\n";
        std::ostringstream nwOut;
        std::ostringstream nwErr;
        const int nwRc = runPullCommand(
            {"--from-backup", "888888", "--data-dir", errRoot}, nwOut, nwErr);
        const bool nwOk =
            nwRc == kExitFail && nwOut.str().empty() &&
            nwErr.str() == "备份里没有权重表: learning/backups/888888\n";
        const std::vector<std::vector<std::string>> badArgSets = {
            {"--from-backup", "LATEST", "--data-dir", errRoot},
            {"--from-backup", "latestx", "--data-dir", errRoot},
            {"--from-backup"},
            {"some-file.txt", "--from-backup", "latest", "--data-dir",
             errRoot},
            {"--from-backup", "latest", "--code", "111111", "--data-dir",
             errRoot},
            {"--from-backup=latest", "--code=111111", "--data-dir", errRoot},
        };
        bool badOk = true;
        std::string badDetail;
        for (const auto &badArgs : badArgSets) {
            std::ostringstream badOut;
            std::ostringstream badErr;
            const int badRc = runPullCommand(badArgs, badOut, badErr);
            if (badRc != kExitUsage || !badOut.str().empty() ||
                badErr.str().empty()) {
                badOk = false;
                badDetail += " rc=" + std::to_string(badRc) + "out=" +
                             badOut.str();
            }
        }
        harness.check(
            "pull --from-backup 错误分支",
            dirsOk && missOk && codeOk && nwOk && badOk,
            "missRc=" + std::to_string(missRc) + " err1=" + missErr.str() +
                " codeRc=" + std::to_string(codeRc) + " err2=" +
                codeErr.str() + " nwRc=" + std::to_string(nwRc) + " err3=" +
                nwErr.str() + " badOk=" + (badOk ? "true" : "false") +
                badDetail);
    }

    // 104. pull --from-backup 仅权重快照不造旁表且按码取旧快照
    {
        const std::string onlyRoot = work + "/pull-backup-only-root";
        const std::string oldRoot = work + "/pull-backup-old-root";
        const std::string oldRow =
            "pbo\t旧快照\t0.2000\t2\t1\t2026-01-01T00:00:00\t"
            "2026-01-02T00:00:00\tselect\t0\n";
        const std::string newRow1 =
            "pbn1\t新快照一\t0.3000\t3\t2\t2026-01-01T00:00:00\t"
            "2026-01-02T00:00:00\tselect\t0\n";
        const std::string newRow2 =
            "pbn2\t新快照二\t0.4000\t4\t3\t2026-01-01T00:00:00\t"
            "2026-01-02T00:00:00\tselect\t0\n";
        const bool fixtureOk =
            writeAll(onlyRoot + "/learning/backups/666666/weights.tsv",
                     std::string(kWeightsHeader) + "\n" + oldRow) &&
            writeAll(oldRoot + "/learning/backups/111112/weights.tsv",
                     std::string(kWeightsHeader) + "\n" + oldRow) &&
            writeAll(oldRoot + "/learning/backups/222223/weights.tsv",
                     std::string(kWeightsHeader) + "\n" + newRow1 + newRow2);
        bool timeOk = true;
        {
            std::error_code timeEc;
            const auto baseTime = std::filesystem::last_write_time(
                oldRoot + "/learning/backups", timeEc);
            if (timeEc) {
                timeOk = false;
            } else {
                std::filesystem::last_write_time(
                    oldRoot + "/learning/backups/111112",
                    baseTime - std::chrono::hours(1), timeEc);
                timeOk = timeOk && !timeEc;
                std::filesystem::last_write_time(
                    oldRoot + "/learning/backups/222223", baseTime, timeEc);
                timeOk = timeOk && !timeEc;
            }
        }
        std::ostringstream onlyOut;
        std::ostringstream onlyErr;
        const int onlyRc = runPullCommand(
            {"--from-backup", "latest", "--data-dir", onlyRoot}, onlyOut,
            onlyErr);
        std::error_code existsEc;
        const bool onlyOk =
            onlyRc == kExitOk && onlyErr.str().empty() &&
            onlyOut.str() == "added=1 merged=0 bad=0\n" &&
            !std::filesystem::exists(onlyRoot + "/userdict.txt", existsEc) &&
            !existsEc &&
            !std::filesystem::exists(onlyRoot + "/learning/typos.tsv",
                                     existsEc) &&
            !existsEc;
        std::ostringstream oldOut;
        std::ostringstream oldErr;
        const int oldRc = runPullCommand(
            {"--from-backup", "111112", "--data-dir", oldRoot}, oldOut,
            oldErr);
        const std::string oldWeights =
            readAll(oldRoot + "/learning/weights.tsv");
        const bool oldOk =
            oldRc == kExitOk && oldErr.str().empty() &&
            oldOut.str() == "added=1 merged=0 bad=0\n" &&
            oldWeights.find("pbo\t旧快照\t") != std::string::npos &&
            oldWeights.find("pbn1") == std::string::npos &&
            oldWeights.find("pbn2") == std::string::npos;
        harness.check(
            "pull --from-backup 仅权重快照不造旁表且按码取旧快照",
            fixtureOk && timeOk && onlyOk && oldOk,
            "onlyRc=" + std::to_string(onlyRc) + " onlyOut=" + onlyOut.str() +
                " oldRc=" + std::to_string(oldRc) + " oldOut=" +
                oldOut.str() + " oldWeights=" + oldWeights + " errs=" +
                onlyErr.str() + oldErr.str());
    }

    // 105. unbundle --from-backup 文本模式与文件模式输出、结果一致
    {
        const std::string rootA = work + "/unbundle-backup-text-a-root";
        const std::string rootB = work + "/unbundle-backup-text-b-root";
        const std::string snapWeights =
            std::string(kWeightsHeader) + "\n# 注释行\n\n"
            "ubt1\t快照一\t0.2000\t2\t1\t2026-01-01T00:00:00\t"
            "2026-01-02T00:00:00\tselect\t0\n"
            "ubt2\t快照二\t0.3000\t3\t2\t2026-01-01T00:00:00\t"
            "2026-01-02T00:00:00\tselect\t0\n"
            "ubt3\t快照三\t0.4000\t4\t3\t2026-01-01T00:00:00\t"
            "2026-01-02T00:00:00\tselect\t0\n";
        const std::string snapUserdict =
            "# 注释\n\nubtu1\t新词一\nubtu2\t新词二\n";
        const std::string snapTypos = "\n# 注释\nubtt1\t新错一\n";
        const std::string liveWeights =
            std::string(kWeightsHeader) + "\n"
            "ubl\t现行\t0.1000\t1\t1\t2026-01-01T00:00:00\t"
            "2026-01-02T00:00:00\tselect\t0\n";
        const std::string liveUserdict = "ublu\t现行词\n";
        const std::string liveTypos = "ublt\t现行错\n";
        const std::string exportFile =
            work + "/unbundle-backup-text-export.txt";
        const bool fixtureOk =
            writeAll(rootA + "/learning/weights.tsv", liveWeights) &&
            writeAll(rootA + "/userdict.txt", liveUserdict) &&
            writeAll(rootA + "/learning/typos.tsv", liveTypos) &&
            writeAll(rootB + "/learning/weights.tsv", liveWeights) &&
            writeAll(rootB + "/userdict.txt", liveUserdict) &&
            writeAll(rootB + "/learning/typos.tsv", liveTypos) &&
            writeAll(rootB + "/learning/backups/111111/weights.tsv",
                     snapWeights) &&
            writeAll(rootB + "/learning/backups/111111/userdict.txt",
                     snapUserdict) &&
            writeAll(rootB + "/learning/backups/111111/typos.tsv",
                     snapTypos);
        std::ostringstream bundleOut;
        std::ostringstream bundleErr;
        const int bundleRc = runBundleFromBackup(
            exportFile, "111111", rootB, true, false, false, false, bundleOut,
            bundleErr);
        const std::string exportCode = digestOf(readAll(exportFile)).code;
        const auto snapBefore = snapshotRoot(rootB + "/learning/backups");
        std::ostringstream fileOut;
        std::ostringstream fileErr;
        const int fileRc = runUnbundle(exportFile, exportCode, rootA, true,
                                       false, false, fileOut, fileErr);
        std::ostringstream cmdOut;
        std::ostringstream cmdErr;
        const int cmdRc = runUnbundleCommand(
            {"--from-backup", "111111", "--data-dir", rootB}, cmdOut, cmdErr);
        const auto snapAfter = snapshotRoot(rootB + "/learning/backups");
        const std::string expected =
            "weights_added=3 weights_merged=0 weights_bad=0 "
            "userdict_added=2 typos_added=1\n";
        const bool tablesOk =
            readAll(rootA + "/learning/weights.tsv") ==
                readAll(rootB + "/learning/weights.tsv") &&
            readAll(rootA + "/userdict.txt") ==
                readAll(rootB + "/userdict.txt") &&
            readAll(rootA + "/learning/typos.tsv") ==
                readAll(rootB + "/learning/typos.tsv") &&
            !readAll(rootA + "/learning/weights.tsv").empty();
        harness.check(
            "unbundle --from-backup 文本与文件模式一致且快照不变",
            fixtureOk && bundleRc == kExitOk && bundleErr.str().empty() &&
                fileRc == kExitOk && cmdRc == kExitOk &&
                fileErr.str().empty() && cmdErr.str().empty() &&
                fileOut.str() == expected && fileOut.str() == cmdOut.str() &&
                tablesOk && snapBefore == snapAfter,
            "bundleRc=" + std::to_string(bundleRc) + " fileRc=" +
                std::to_string(fileRc) + " cmdRc=" + std::to_string(cmdRc) +
                " fileOut=" + fileOut.str() + " cmdOut=" + cmdOut.str() +
                " errs=" + bundleErr.str() + fileErr.str() + cmdErr.str() +
                " tablesOk=" + (tablesOk ? "true" : "false") +
                " snapSame=" + (snapBefore == snapAfter ? "true" : "false"));
    }

    // 106. unbundle --from-backup latest --json 单行五键且等号写法可用
    {
        const std::string rootText = work + "/unbundle-backup-json-text-root";
        const std::string rootJson = work + "/unbundle-backup-json-root";
        const std::string rootEq = work + "/unbundle-backup-json-eq-root";
        const std::string liveWeights =
            std::string(kWeightsHeader) + "\n"
            "ujw\t现行\t0.1000\t1\t1\t2026-01-01T00:00:00\t"
            "2026-01-02T00:00:00\tselect\t0\n";
        const std::string snapWeights =
            std::string(kWeightsHeader) + "\n# 注释\n\n"
            "ujw\t现行\t0.5000\t5\t4\t2026-01-01T00:00:00\t"
            "2026-01-02T00:00:00\tselect\t0\n"
            "ujn\t新增\t0.3000\t3\t2\t2026-01-01T00:00:00\t"
            "2026-01-02T00:00:00\tselect\t0\n"
            "broken-line\n";
        const std::string liveUserdict = "uju\t现行词\n";
        const std::string liveTypos = "ujt\t现行错\n";
        const std::string snapUserdict =
            "# 注释\n\nuju\t现行词\nujnu\t新词\n";
        const std::string snapTypos = "\n# 注释\nujt\t现行错\nujnt\t新错\n";
        const bool fixtureOk =
            writeAll(rootText + "/learning/weights.tsv", liveWeights) &&
            writeAll(rootText + "/userdict.txt", liveUserdict) &&
            writeAll(rootText + "/learning/typos.tsv", liveTypos) &&
            writeAll(rootText + "/learning/backups/555555/weights.tsv",
                     snapWeights) &&
            writeAll(rootText + "/learning/backups/555555/userdict.txt",
                     snapUserdict) &&
            writeAll(rootText + "/learning/backups/555555/typos.tsv",
                     snapTypos) &&
            writeAll(rootJson + "/learning/weights.tsv", liveWeights) &&
            writeAll(rootJson + "/userdict.txt", liveUserdict) &&
            writeAll(rootJson + "/learning/typos.tsv", liveTypos) &&
            writeAll(rootJson + "/learning/backups/555555/weights.tsv",
                     snapWeights) &&
            writeAll(rootJson + "/learning/backups/555555/userdict.txt",
                     snapUserdict) &&
            writeAll(rootJson + "/learning/backups/555555/typos.tsv",
                     snapTypos) &&
            writeAll(rootEq + "/learning/weights.tsv", liveWeights) &&
            writeAll(rootEq + "/userdict.txt", liveUserdict) &&
            writeAll(rootEq + "/learning/typos.tsv", liveTypos) &&
            writeAll(rootEq + "/learning/backups/555555/weights.tsv",
                     snapWeights) &&
            writeAll(rootEq + "/learning/backups/555555/userdict.txt",
                     snapUserdict) &&
            writeAll(rootEq + "/learning/backups/555555/typos.tsv",
                     snapTypos);
        std::ostringstream textOut;
        std::ostringstream textErr;
        const int textRc = runUnbundleCommand(
            {"--from-backup", "latest", "--data-dir", rootText}, textOut,
            textErr);
        std::ostringstream jsonOut;
        std::ostringstream jsonErr;
        const int jsonRc = runUnbundleCommand(
            {"--from-backup", "latest", "--data-dir", rootJson, "--json"},
            jsonOut, jsonErr);
        std::ostringstream eqOut;
        std::ostringstream eqErr;
        const int eqRc = runUnbundleCommand(
            {"--from-backup=555555", "--data-dir", rootEq}, eqOut, eqErr);
        const std::string text = textOut.str();
        const std::string json = jsonOut.str();
        const std::string expectedText =
            "weights_added=1 weights_merged=1 weights_bad=1 "
            "userdict_added=1 typos_added=1\n";
        const std::string expectedJson =
            "{\"weights_added\":1,\"weights_merged\":1,\"weights_bad\":1,"
            "\"userdict_added\":1,\"typos_added\":1}\n";
        harness.check(
            "unbundle --from-backup latest --json 单行五键且等号写法可用",
            fixtureOk && textRc == kExitOk && textErr.str().empty() &&
                jsonRc == kExitOk && jsonErr.str().empty() &&
                eqRc == kExitOk && eqErr.str().empty() &&
                text == expectedText && json == expectedJson &&
                json.find('\n') == json.size() - 1 &&
                json.find("backup") == std::string::npos &&
                text.find("backup") == std::string::npos &&
                eqOut.str() == expectedText,
            "textRc=" + std::to_string(textRc) + " jsonRc=" +
                std::to_string(jsonRc) + " eqRc=" + std::to_string(eqRc) +
                " text=" + text + " json=" + json + " eq=" + eqOut.str() +
                " errs=" + textErr.str() + jsonErr.str() + eqErr.str());
    }

    // 107. unbundle --from-backup 错误分支
    {
        const std::string noBackupRoot = work + "/unbundle-backup-err-none";
        const std::string errRoot = work + "/unbundle-backup-err-root";
        const std::string liveWeights =
            std::string(kWeightsHeader) + "\n"
            "uew\t现行\t0.1000\t1\t1\t2026-01-01T00:00:00\t"
            "2026-01-02T00:00:00\tselect\t0\n";
        const bool fixtureOk =
            writeAll(noBackupRoot + "/learning/weights.tsv", liveWeights) &&
            writeAll(errRoot + "/learning/weights.tsv", liveWeights) &&
            writeAll(errRoot + "/learning/backups/444444/note.txt",
                     "unrelated\n");
        std::error_code emptyEc;
        std::filesystem::create_directories(
            errRoot + "/learning/backups/333333", emptyEc);
        const bool emptyDirOk = !emptyEc;
        std::ostringstream missOut;
        std::ostringstream missErr;
        const int missRc = runUnbundleCommand(
            {"--from-backup", "latest", "--data-dir", noBackupRoot}, missOut,
            missErr);
        const bool missOk =
            missRc == kExitFail && missOut.str().empty() &&
            missErr.str() == "没有可导入的快照: learning/backups\n";
        std::ostringstream codeOut;
        std::ostringstream codeErr;
        const int codeRc = runUnbundleCommand(
            {"--from-backup", "999999", "--data-dir", errRoot}, codeOut,
            codeErr);
        const bool codeOk =
            codeRc == kExitFail && codeOut.str().empty() &&
            codeErr.str() == "备份不存在: learning/backups/999999\n";
        std::ostringstream emptyOut;
        std::ostringstream emptyErr;
        const int emptyRc = runUnbundleCommand(
            {"--from-backup", "444444", "--data-dir", errRoot}, emptyOut,
            emptyErr);
        const bool emptyOk =
            emptyRc == kExitFail && emptyOut.str().empty() &&
            emptyErr.str() == "没有可导入的学习表: learning/backups/444444\n";
        std::ostringstream dirOut;
        std::ostringstream dirErr;
        const int dirRc = runUnbundleCommand(
            {"--from-backup", "333333", "--data-dir", errRoot}, dirOut,
            dirErr);
        const bool dirOk =
            dirRc == kExitFail && dirOut.str().empty() &&
            dirErr.str() == "没有可导入的学习表: learning/backups/333333\n";
        const std::vector<std::vector<std::string>> badArgSets = {
            {"--from-backup", "LATEST", "--data-dir", errRoot},
            {"--from-backup", "latestx", "--data-dir", errRoot},
            {"--from-backup"},
            {"some-file.txt", "--from-backup", "latest", "--data-dir",
             errRoot},
            {"--from-backup", "latest", "--code", "111111", "--data-dir",
             errRoot},
            {"--from-backup=latest", "--code=111111", "--data-dir", errRoot},
        };
        bool badOk = true;
        std::string badDetail;
        for (const auto &badArgs : badArgSets) {
            std::ostringstream badOut;
            std::ostringstream badErr;
            const int badRc = runUnbundleCommand(badArgs, badOut, badErr);
            if (badRc != kExitUsage || !badOut.str().empty() ||
                badErr.str().empty()) {
                badOk = false;
                badDetail += " rc=" + std::to_string(badRc) +
                             "out=" + badOut.str();
            }
        }
        harness.check(
            "unbundle --from-backup 错误分支",
            fixtureOk && emptyDirOk && missOk && codeOk && emptyOk &&
                dirOk && badOk,
            "missRc=" + std::to_string(missRc) + " err1=" + missErr.str() +
                " codeRc=" + std::to_string(codeRc) + " err2=" +
                codeErr.str() + " emptyRc=" + std::to_string(emptyRc) +
                " err3=" + emptyErr.str() + " dirRc=" +
                std::to_string(dirRc) + " err4=" + dirErr.str() +
                " badOk=" + (badOk ? "true" : "false") + badDetail);
    }

    // 108. unbundle --from-backup 仅权重快照不造旁表且按码取旧快照
    {
        const std::string onlyRoot = work + "/unbundle-backup-only-root";
        const std::string oldRoot = work + "/unbundle-backup-old-root";
        const std::string oldRow =
            "uboldw\t旧快照\t0.2000\t2\t1\t2026-01-01T00:00:00\t"
            "2026-01-02T00:00:00\tselect\t0\n";
        const std::string newRow1 =
            "ubnew1\t新快照一\t0.3000\t3\t2\t2026-01-01T00:00:00\t"
            "2026-01-02T00:00:00\tselect\t0\n";
        const std::string newRow2 =
            "ubnew2\t新快照二\t0.4000\t4\t3\t2026-01-01T00:00:00\t"
            "2026-01-02T00:00:00\tselect\t0\n";
        const bool fixtureOk =
            writeAll(onlyRoot + "/learning/backups/666666/weights.tsv",
                     std::string(kWeightsHeader) + "\n" + oldRow) &&
            writeAll(oldRoot + "/learning/backups/111112/weights.tsv",
                     std::string(kWeightsHeader) + "\n" + oldRow) &&
            writeAll(oldRoot + "/learning/backups/111112/userdict.txt",
                     "uboldu\t旧词\n") &&
            writeAll(oldRoot + "/learning/backups/111112/typos.tsv",
                     "uboldt\t旧错\n") &&
            writeAll(oldRoot + "/learning/backups/222223/weights.tsv",
                     std::string(kWeightsHeader) + "\n" + newRow1 + newRow2) &&
            writeAll(oldRoot + "/learning/backups/222223/userdict.txt",
                     "ubnewu\t新词\n") &&
            writeAll(oldRoot + "/learning/backups/222223/typos.tsv",
                     "ubnewt\t新错\n");
        bool timeOk = true;
        {
            std::error_code timeEc;
            const auto baseTime = std::filesystem::last_write_time(
                oldRoot + "/learning/backups", timeEc);
            if (timeEc) {
                timeOk = false;
            } else {
                std::filesystem::last_write_time(
                    oldRoot + "/learning/backups/111112",
                    baseTime - std::chrono::hours(1), timeEc);
                timeOk = timeOk && !timeEc;
                std::filesystem::last_write_time(
                    oldRoot + "/learning/backups/222223", baseTime, timeEc);
                timeOk = timeOk && !timeEc;
            }
        }
        std::ostringstream onlyOut;
        std::ostringstream onlyErr;
        const int onlyRc = runUnbundleCommand(
            {"--from-backup", "latest", "--data-dir", onlyRoot}, onlyOut,
            onlyErr);
        std::error_code existsEc;
        const bool onlyOk =
            onlyRc == kExitOk && onlyErr.str().empty() &&
            onlyOut.str() ==
                "weights_added=1 weights_merged=0 weights_bad=0 "
                "userdict_added=0 typos_added=0\n" &&
            !std::filesystem::exists(onlyRoot + "/userdict.txt", existsEc) &&
            !existsEc &&
            !std::filesystem::exists(onlyRoot + "/learning/typos.tsv",
                                     existsEc) &&
            !existsEc;
        std::ostringstream oldOut;
        std::ostringstream oldErr;
        const int oldRc = runUnbundleCommand(
            {"--from-backup", "111112", "--data-dir", oldRoot}, oldOut,
            oldErr);
        const std::string oldWeights =
            readAll(oldRoot + "/learning/weights.tsv");
        const std::string oldUserdict = readAll(oldRoot + "/userdict.txt");
        const std::string oldTypos =
            readAll(oldRoot + "/learning/typos.tsv");
        const bool oldOk =
            oldRc == kExitOk && oldErr.str().empty() &&
            oldOut.str() ==
                "weights_added=1 weights_merged=0 weights_bad=0 "
                "userdict_added=1 typos_added=1\n" &&
            oldWeights.find("uboldw\t旧快照\t") != std::string::npos &&
            oldWeights.find("ubnew1") == std::string::npos &&
            oldWeights.find("ubnew2") == std::string::npos &&
            oldUserdict.find("uboldu\t旧词") != std::string::npos &&
            oldUserdict.find("ubnewu") == std::string::npos &&
            oldTypos.find("uboldt\t旧错") != std::string::npos &&
            oldTypos.find("ubnewt") == std::string::npos;
        harness.check(
            "unbundle --from-backup 仅权重快照不造旁表且按码取旧快照",
            fixtureOk && timeOk && onlyOk && oldOk,
            "onlyRc=" + std::to_string(onlyRc) + " onlyOut=" +
                onlyOut.str() + " onlyErr=" + onlyErr.str() +
                " oldRc=" + std::to_string(oldRc) + " oldOut=" +
                oldOut.str() + " oldWeights=" + oldWeights +
                " oldUserdict=" + oldUserdict + " oldTypos=" + oldTypos +
                " oldErr=" + oldErr.str() + " timeOk=" +
                (timeOk ? "true" : "false"));
    }

    // 109. pull --from-backup --backup 文本与 JSON 均先给当前表打快照
    {
        const std::string rootText = work + "/pull-backup-save-text-root";
        const std::string rootJson = work + "/pull-backup-save-json-root";
        const std::string liveWeights =
            std::string(kWeightsHeader) + "\n"
            "psw\t现行\t0.1000\t1\t1\t2026-01-01T00:00:00\t"
            "2026-01-02T00:00:00\tselect\t0\n";
        const std::string liveUserdict = "psu\t现行词\n";
        const std::string liveTypos = "pst\t现行错\n";
        const std::string snapWeights =
            std::string(kWeightsHeader) + "\n"
            "psn\t新增\t0.2000\t2\t1\t2026-01-01T00:00:00\t"
            "2026-01-02T00:00:00\tselect\t0\n";
        const bool fixtureOk =
            writeAll(rootText + "/learning/weights.tsv", liveWeights) &&
            writeAll(rootText + "/userdict.txt", liveUserdict) &&
            writeAll(rootText + "/learning/typos.tsv", liveTypos) &&
            writeAll(rootText + "/learning/backups/777777/weights.tsv",
                     snapWeights) &&
            writeAll(rootJson + "/learning/weights.tsv", liveWeights) &&
            writeAll(rootJson + "/userdict.txt", liveUserdict) &&
            writeAll(rootJson + "/learning/typos.tsv", liveTypos) &&
            writeAll(rootJson + "/learning/backups/777777/weights.tsv",
                     snapWeights);
        const std::string expectedCode =
            digestOf(liveWeights + liveUserdict + liveTypos).code;
        const auto snapTextDirBefore =
            snapshotRoot(rootText + "/learning/backups/777777");
        const auto snapJsonDirBefore =
            snapshotRoot(rootJson + "/learning/backups/777777");
        std::ostringstream textOut;
        std::ostringstream textErr;
        const int textRc = runPullCommand(
            {"--from-backup", "777777", "--backup", "--data-dir", rootText},
            textOut, textErr);
        std::ostringstream jsonOut;
        std::ostringstream jsonErr;
        const int jsonRc = runPullCommand(
            {"--from-backup", "latest", "--backup", "--data-dir", rootJson,
             "--json"},
            jsonOut, jsonErr);
        const std::string expectedText =
            "added=1 merged=0 bad=0\nbackup=learning/backups/" +
            expectedCode + "\n";
        const std::string expectedJson =
            "{\"added\":1,\"merged\":0,\"bad\":0,\"backup\":"
            "\"learning/backups/" + expectedCode + "\"}\n";
        const std::string backupDir = "/learning/backups/" + expectedCode;
        const bool textOk =
            textRc == kExitOk && textErr.str().empty() &&
            textOut.str() == expectedText &&
            readAll(rootText + backupDir + "/weights.tsv") == liveWeights &&
            readAll(rootText + backupDir + "/userdict.txt") == liveUserdict &&
            readAll(rootText + backupDir + "/typos.tsv") == liveTypos &&
            snapshotRoot(rootText + "/learning/backups/777777") ==
                snapTextDirBefore;
        const bool jsonOk =
            jsonRc == kExitOk && jsonErr.str().empty() &&
            jsonOut.str() == expectedJson &&
            jsonOut.str().find('\n') == jsonOut.str().size() - 1 &&
            readAll(rootJson + backupDir + "/weights.tsv") == liveWeights &&
            readAll(rootJson + backupDir + "/userdict.txt") == liveUserdict &&
            readAll(rootJson + backupDir + "/typos.tsv") == liveTypos &&
            snapshotRoot(rootJson + "/learning/backups/777777") ==
                snapJsonDirBefore;
        harness.check(
            "pull --from-backup --backup 文本与 JSON 先备份当前表",
            fixtureOk && expectedCode != "777777" && textOk && jsonOk,
            "textRc=" + std::to_string(textRc) + " text=" + textOut.str() +
                " jsonRc=" + std::to_string(jsonRc) + " json=" +
                jsonOut.str() + " code=" + expectedCode + " errs=" +
                textErr.str() + jsonErr.str());
    }

    // 110. unbundle --from-backup latest --backup --json 一并备份（新码不同）
    {
        const std::string root = work + "/unbundle-backup-save-diff-root";
        const std::string liveWeights =
            std::string(kWeightsHeader) + "\n"
            "usw\t现行\t0.1000\t1\t1\t2026-01-01T00:00:00\t"
            "2026-01-02T00:00:00\tselect\t0\n";
        const std::string liveUserdict = "usu\t现行词\n";
        const std::string liveTypos = "ust\t现行错\n";
        const std::string snapWeights =
            std::string(kWeightsHeader) + "\n"
            "usn\t新增\t0.2000\t2\t1\t2026-01-01T00:00:00\t"
            "2026-01-02T00:00:00\tselect\t0\n";
        const std::string snapUserdict = "usnu\t新词\n";
        const std::string snapTypos = "usnt\t新错\n";
        const bool fixtureOk =
            writeAll(root + "/learning/weights.tsv", liveWeights) &&
            writeAll(root + "/userdict.txt", liveUserdict) &&
            writeAll(root + "/learning/typos.tsv", liveTypos) &&
            writeAll(root + "/learning/backups/777777/weights.tsv",
                     snapWeights) &&
            writeAll(root + "/learning/backups/777777/userdict.txt",
                     snapUserdict) &&
            writeAll(root + "/learning/backups/777777/typos.tsv",
                     snapTypos);
        const std::string expectedCode =
            digestOf(liveWeights + liveUserdict + liveTypos).code;
        const auto snapBefore = snapshotRoot(root + "/learning/backups/777777");
        std::ostringstream out;
        std::ostringstream err;
        const int rc = runUnbundleCommand(
            {"--from-backup", "latest", "--backup", "--json", "--data-dir",
             root},
            out, err);
        const auto snapAfter = snapshotRoot(root + "/learning/backups/777777");
        const std::string expected = "{\"weights_added\":1,"
            "\"weights_merged\":0,\"weights_bad\":0,\"userdict_added\":1,"
            "\"typos_added\":1,\"backup\":\"learning/backups/" +
            expectedCode + "\"}\n";
        const std::string backupDir = "/learning/backups/" + expectedCode;
        const bool ok =
            rc == kExitOk && err.str().empty() && out.str() == expected &&
            out.str().find('\n') == out.str().size() - 1 &&
            expectedCode != "777777" &&
            readAll(root + backupDir + "/weights.tsv") == liveWeights &&
            readAll(root + backupDir + "/userdict.txt") == liveUserdict &&
            readAll(root + backupDir + "/typos.tsv") == liveTypos &&
            snapBefore == snapAfter;
        harness.check(
            "unbundle --from-backup latest --backup 新码不同时备份当前表",
            fixtureOk && ok,
            "rc=" + std::to_string(rc) + " out=" + out.str() + " err=" +
                err.str() + " code=" + expectedCode +
                " snapSame=" + (snapBefore == snapAfter ? "true" : "false"));
    }

    // 111. unbundle --from-backup latest --backup --json（新码与源快照码相同）
    {
        const std::string root = work + "/unbundle-backup-save-same-root";
        const std::string liveWeights =
            std::string(kWeightsHeader) + "\n"
            "uss\t现行\t0.1000\t1\t1\t2026-01-01T00:00:00\t"
            "2026-01-02T00:00:00\tselect\t0\n";
        const std::string liveUserdict = "ussu\t现行词\n";
        const std::string liveTypos = "usst\t现行错\n";
        const std::string sameCode =
            digestOf(liveWeights + liveUserdict + liveTypos).code;
        const std::string snapDir = root + "/learning/backups/" + sameCode;
        const bool fixtureOk =
            writeAll(root + "/learning/weights.tsv", liveWeights) &&
            writeAll(root + "/userdict.txt", liveUserdict) &&
            writeAll(root + "/learning/typos.tsv", liveTypos) &&
            writeAll(snapDir + "/weights.tsv", liveWeights) &&
            writeAll(snapDir + "/userdict.txt", liveUserdict) &&
            writeAll(snapDir + "/typos.tsv", liveTypos);
        const auto snapBefore = snapshotRoot(snapDir);
        std::ostringstream out;
        std::ostringstream err;
        const int rc = runUnbundleCommand(
            {"--from-backup", "latest", "--backup", "--json", "--data-dir",
             root},
            out, err);
        const auto snapAfter = snapshotRoot(snapDir);
        const std::string outText = out.str();
        const std::string expectedTail =
            ",\"backup\":\"learning/backups/" + sameCode + "\"}\n";
        const bool keysOrdered =
            outText.rfind("{\"weights_added\":", 0) == 0 &&
            outText.find("\"weights_merged\":") != std::string::npos &&
            outText.find("\"weights_bad\":") != std::string::npos &&
            outText.find("\"userdict_added\":") != std::string::npos &&
            outText.find("\"typos_added\":") != std::string::npos &&
            outText.find("\"typos_added\":") <
                outText.find("\"backup\":");
        const bool tailOk =
            outText.size() >= expectedTail.size() &&
            outText.compare(outText.size() - expectedTail.size(),
                            expectedTail.size(), expectedTail) == 0;
        const bool ok =
            rc == kExitOk && err.str().empty() &&
            outText.find('\n') == outText.size() - 1 && keysOrdered &&
            tailOk &&
            readAll(snapDir + "/weights.tsv") == liveWeights &&
            readAll(snapDir + "/userdict.txt") == liveUserdict &&
            readAll(snapDir + "/typos.tsv") == liveTypos &&
            snapBefore == snapAfter;
        harness.check(
            "unbundle --from-backup latest --backup 新码相同时不写源快照",
            fixtureOk && ok,
            "rc=" + std::to_string(rc) + " out=" + outText + " err=" +
                err.str() + " code=" + sameCode +
                " snapSame=" + (snapBefore == snapAfter ? "true" : "false"));
    }

    // 112. 无当前学习表时快照模式 --backup 退 1 且不导入
    {
        const std::string pullRoot = work + "/pull-backup-save-empty-root";
        const std::string unbundleRoot =
            work + "/unbundle-backup-save-empty-root";
        const std::string snapWeights =
            std::string(kWeightsHeader) + "\n"
            "pew\t新增\t0.2000\t2\t1\t2026-01-01T00:00:00\t"
            "2026-01-02T00:00:00\tselect\t0\n";
        const bool fixtureOk =
            writeAll(pullRoot + "/learning/backups/888888/weights.tsv",
                     snapWeights) &&
            writeAll(unbundleRoot + "/learning/backups/888888/weights.tsv",
                     snapWeights);
        const auto pullBefore = snapshotRoot(pullRoot);
        const auto unbundleBefore = snapshotRoot(unbundleRoot);
        std::ostringstream pullOut;
        std::ostringstream pullErr;
        const int pullRc = runPullCommand(
            {"--from-backup", "888888", "--backup", "--data-dir", pullRoot},
            pullOut, pullErr);
        std::ostringstream unbundleOut;
        std::ostringstream unbundleErr;
        const int unbundleRc = runUnbundleCommand(
            {"--from-backup", "888888", "--backup", "--data-dir",
             unbundleRoot},
            unbundleOut, unbundleErr);
        const auto pullAfter = snapshotRoot(pullRoot);
        const auto unbundleAfter = snapshotRoot(unbundleRoot);
        const std::string expectedErr =
            "没有可备份的学习表: " + pullRoot + "\n";
        const std::string expectedErr2 =
            "没有可备份的学习表: " + unbundleRoot + "\n";
        const bool pullOk = pullRc == kExitFail && pullOut.str().empty() &&
            pullErr.str() == expectedErr && pullBefore == pullAfter;
        const bool unbundleOk = unbundleRc == kExitFail &&
            unbundleOut.str().empty() &&
            unbundleErr.str() == expectedErr2 &&
            unbundleBefore == unbundleAfter;
        harness.check(
            "快照模式 --backup 无当前学习表时退 1 且不导入",
            fixtureOk && pullOk && unbundleOk,
            "pullRc=" + std::to_string(pullRc) + " pullOut=" +
                pullOut.str() + " pullErr=" + pullErr.str() + " unbundleRc=" +
                std::to_string(unbundleRc) + " unbundleOut=" +
                unbundleOut.str() + " unbundleErr=" + unbundleErr.str());
    }

    // 113. pull --from-backup --verify 一致快照输出与不带 --verify 相同
    {
        const std::string snapWeights =
            std::string(kWeightsHeader) + "\n"
            "pvsw\t快照权\t0.2000\t2\t1\t2026-01-01T00:00:00\t"
            "2026-01-02T00:00:00\tselect\t0\n";
        const std::string snapUserdict = "pvsu\t快照词\n";
        const std::string snapTypos = "pvst\t快照错\n";
        const std::string code =
            digestOf(snapWeights + snapUserdict + snapTypos).code;
        const std::string rootPlain = work + "/pull-verify-same-plain-root";
        const std::string rootVerify = work + "/pull-verify-same-verify-root";
        const std::string rootJsonPlain =
            work + "/pull-verify-same-json-plain-root";
        const std::string rootJsonVerify =
            work + "/pull-verify-same-json-verify-root";
        bool fixtureOk = true;
        for (const std::string &root :
             {rootPlain, rootVerify, rootJsonPlain, rootJsonVerify}) {
            fixtureOk = fixtureOk &&
                writeAll(root + "/learning/backups/" + code + "/weights.tsv",
                         snapWeights) &&
                writeAll(root + "/learning/backups/" + code + "/userdict.txt",
                         snapUserdict) &&
                writeAll(root + "/learning/backups/" + code + "/typos.tsv",
                         snapTypos);
        }
        std::ostringstream plainOut;
        std::ostringstream plainErr;
        const int plainRc = runPullCommand(
            {"--from-backup", code, "--data-dir", rootPlain}, plainOut,
            plainErr);
        std::ostringstream verifyOut;
        std::ostringstream verifyErr;
        const int verifyRc = runPullCommand(
            {"--from-backup", code, "--verify", "--data-dir", rootVerify},
            verifyOut, verifyErr);
        std::ostringstream jsonPlainOut;
        std::ostringstream jsonPlainErr;
        const int jsonPlainRc = runPullCommand(
            {"--from-backup", code, "--json", "--data-dir", rootJsonPlain},
            jsonPlainOut, jsonPlainErr);
        std::ostringstream jsonVerifyOut;
        std::ostringstream jsonVerifyErr;
        const int jsonVerifyRc = runPullCommand(
            {"--from-backup", code, "--verify", "--json", "--data-dir",
             rootJsonVerify},
            jsonVerifyOut, jsonVerifyErr);
        const bool textOk = plainRc == kExitOk && verifyRc == kExitOk &&
            plainErr.str().empty() && verifyErr.str().empty() &&
            plainOut.str() == verifyOut.str();
        const bool jsonOk =
            jsonPlainRc == kExitOk && jsonVerifyRc == kExitOk &&
            jsonPlainErr.str().empty() && jsonVerifyErr.str().empty() &&
            jsonPlainOut.str() == jsonVerifyOut.str();
        harness.check(
            "pull --from-backup --verify 一致快照与不带 --verify 输出相同",
            fixtureOk && textOk && jsonOk,
            "code=" + code + " plainRc=" + std::to_string(plainRc) +
                " verifyRc=" + std::to_string(verifyRc) + " plainOut=" +
                plainOut.str() + " verifyOut=" + verifyOut.str() +
                " jsonPlainRc=" + std::to_string(jsonPlainRc) +
                " jsonVerifyRc=" + std::to_string(jsonVerifyRc) +
                " jsonPlainOut=" + jsonPlainOut.str() + " jsonVerifyOut=" +
                jsonVerifyOut.str() + " errs=" + plainErr.str() +
                verifyErr.str() + jsonPlainErr.str() + jsonVerifyErr.str());
    }

    // 114. pull --from-backup --verify --backup 快照被改时退 3 且不写盘
    {
        const std::string root = work + "/pull-verify-mismatch-root";
        const std::string snapWeights =
            std::string(kWeightsHeader) + "\n"
            "pvmw\t快照权\t0.2000\t2\t1\t2026-01-01T00:00:00\t"
            "2026-01-02T00:00:00\tselect\t0\n";
        const std::string snapUserdict = "pvmu\t快照词\n";
        const std::string snapTypos = "pvmt\t快照错\n";
        const std::string code =
            digestOf(snapWeights + snapUserdict + snapTypos).code;
        const std::string liveWeights =
            std::string(kWeightsHeader) + "\n"
            "pvml\t现行\t0.1000\t1\t1\t2026-01-01T00:00:00\t"
            "2026-01-02T00:00:00\tselect\t0\n";
        const std::string snapDir =
            root + "/learning/backups/" + code;
        const bool fixtureOk =
            writeAll(root + "/learning/weights.tsv", liveWeights) &&
            writeAll(root + "/userdict.txt", "pvmu0\t现行词\n") &&
            writeAll(root + "/learning/typos.tsv", "pvmt0\t现行错\n") &&
            writeAll(snapDir + "/weights.tsv", snapWeights) &&
            writeAll(snapDir + "/userdict.txt", snapUserdict) &&
            writeAll(snapDir + "/typos.tsv", snapTypos) &&
            writeAll(snapDir + "/weights.tsv", snapWeights + "x\n");
        const auto before = snapshotRoot(root);
        std::ostringstream out;
        std::ostringstream err;
        const int rc = runPullCommand(
            {"--from-backup", code, "--verify", "--backup", "--data-dir",
             root},
            out, err);
        const auto after = snapshotRoot(root);
        const bool ok = fixtureOk && rc == kExitMismatch &&
            out.str().empty() && err.str() == "配对码不匹配\n" &&
            before == after;
        harness.check(
            "pull --from-backup --verify 快照被改时退 3 且不写盘",
            ok,
            "code=" + code + " rc=" + std::to_string(rc) + " out=" +
                out.str() + " err=" + err.str() +
                " same=" + (before == after ? "true" : "false"));
    }

    // 115. unbundle --from-backup latest --verify 快照被改时退 3 且不写盘
    {
        const std::string root = work + "/unbundle-verify-mismatch-root";
        const std::string snapWeights =
            std::string(kWeightsHeader) + "\n"
            "uvmw\t快照权\t0.2000\t2\t1\t2026-01-01T00:00:00\t"
            "2026-01-02T00:00:00\tselect\t0\n";
        const std::string snapUserdict = "uvmu\t快照词\n";
        const std::string snapTypos = "uvmt\t快照错\n";
        const std::string code =
            digestOf(snapWeights + snapUserdict + snapTypos).code;
        const std::string liveWeights =
            std::string(kWeightsHeader) + "\n"
            "uvml\t现行\t0.1000\t1\t1\t2026-01-01T00:00:00\t"
            "2026-01-02T00:00:00\tselect\t0\n";
        const std::string snapDir =
            root + "/learning/backups/" + code;
        const bool fixtureOk =
            writeAll(root + "/learning/weights.tsv", liveWeights) &&
            writeAll(root + "/userdict.txt", "uvmu0\t现行词\n") &&
            writeAll(root + "/learning/typos.tsv", "uvmt0\t现行错\n") &&
            writeAll(snapDir + "/weights.tsv", snapWeights) &&
            writeAll(snapDir + "/userdict.txt", snapUserdict) &&
            writeAll(snapDir + "/typos.tsv", snapTypos) &&
            writeAll(snapDir + "/userdict.txt", snapUserdict + "x\n");
        const auto before = snapshotRoot(root);
        std::ostringstream out;
        std::ostringstream err;
        const int rc = runUnbundleCommand(
            {"--from-backup", "latest", "--verify", "--json", "--data-dir",
             root},
            out, err);
        const auto after = snapshotRoot(root);
        const bool ok = fixtureOk && rc == kExitMismatch &&
            out.str().empty() && err.str() == "配对码不匹配\n" &&
            before == after;
        harness.check(
            "unbundle --from-backup latest --verify 快照被改时退 3 且不写盘",
            ok,
            "code=" + code + " rc=" + std::to_string(rc) + " out=" +
                out.str() + " err=" + err.str() +
                " same=" + (before == after ? "true" : "false"));
    }

    // 116. unbundle --from-backup --verify --backup --json 与文件模式拒收
    {
        const std::string root = work + "/unbundle-verify-same-root";
        const std::string snapWeights =
            std::string(kWeightsHeader) + "\n"
            "uvsw\t快照权\t0.2000\t2\t1\t2026-01-01T00:00:00\t"
            "2026-01-02T00:00:00\tselect\t0\n";
        const std::string snapUserdict = "uvsu\t快照词\n";
        const std::string snapTypos = "uvst\t快照错\n";
        const std::string code =
            digestOf(snapWeights + snapUserdict + snapTypos).code;
        const std::string liveWeights =
            std::string(kWeightsHeader) + "\n"
            "uvlw\t现行\t0.1000\t1\t1\t2026-01-01T00:00:00\t"
            "2026-01-02T00:00:00\tselect\t0\n";
        const std::string liveUserdict = "uvlu\t现行词\n";
        const std::string liveTypos = "uvlt\t现行错\n";
        const std::string newCode =
            digestOf(liveWeights + liveUserdict + liveTypos).code;
        const std::string snapDir =
            root + "/learning/backups/" + code;
        const bool fixtureOk =
            writeAll(root + "/learning/weights.tsv", liveWeights) &&
            writeAll(root + "/userdict.txt", liveUserdict) &&
            writeAll(root + "/learning/typos.tsv", liveTypos) &&
            writeAll(snapDir + "/weights.tsv", snapWeights) &&
            writeAll(snapDir + "/userdict.txt", snapUserdict) &&
            writeAll(snapDir + "/typos.tsv", snapTypos);
        std::ostringstream out;
        std::ostringstream err;
        const int rc = runUnbundleCommand(
            {"--from-backup", code, "--verify", "--backup", "--json",
             "--data-dir", root},
            out, err);
        const std::string expected =
            "{\"weights_added\":1,\"weights_merged\":0,\"weights_bad\":0,"
            "\"userdict_added\":1,\"typos_added\":1,\"backup\":"
            "\"learning/backups/" + newCode + "\"}\n";
        const std::string backupDir = "/learning/backups/" + newCode;
        const bool snapshotOk = fixtureOk && newCode != code &&
            rc == kExitOk && err.str().empty() && out.str() == expected &&
            readAll(root + backupDir + "/weights.tsv") == liveWeights &&
            readAll(root + backupDir + "/userdict.txt") == liveUserdict &&
            readAll(root + backupDir + "/typos.tsv") == liveTypos;
        std::ostringstream pullFileOut;
        std::ostringstream pullFileErr;
        const int pullFileRc = runPullCommand(
            {work + "/verify-file-export.txt", "--code", code, "--verify"},
            pullFileOut, pullFileErr);
        std::ostringstream unbundleFileOut;
        std::ostringstream unbundleFileErr;
        const int unbundleFileRc = runUnbundleCommand(
            {work + "/verify-file-export.txt", "--code", code, "--verify"},
            unbundleFileOut, unbundleFileErr);
        const bool fileOk = pullFileRc == kExitUsage &&
            pullFileOut.str().empty() && !pullFileErr.str().empty() &&
            unbundleFileRc == kExitUsage &&
            unbundleFileOut.str().empty() &&
            !unbundleFileErr.str().empty();
        harness.check(
            "unbundle --from-backup --verify --backup 一致快照与文件模式拒收",
            snapshotOk && fileOk,
            "code=" + code + " newCode=" + newCode + " rc=" +
                std::to_string(rc) + " out=" + out.str() + " err=" +
                err.str() + " pullFileRc=" + std::to_string(pullFileRc) +
                " pullFileOut=" + pullFileOut.str() +
                " unbundleFileRc=" + std::to_string(unbundleFileRc) +
                " unbundleFileOut=" + unbundleFileOut.str());
    }

    // 117. diff --from-backup --verify 一致快照输出与不带 --verify 相同
    {
        const std::string root = work + "/diff-verify-same-root";
        const std::string liveWeights =
            std::string(kWeightsHeader) + "\n"
            "dvslw\t现行权\t0.1000\t1\t1\t2026-01-01T00:00:00\t"
            "2026-01-02T00:00:00\tselect\t0\n";
        const std::string liveUserdict = "dvslu\t现行词\n";
        const std::string liveTypos = "dvslt\t现行错\n";
        const std::string snapWeights =
            std::string(kWeightsHeader) + "\n"
            "dvsw\t快照权\t0.2000\t2\t1\t2026-01-01T00:00:00\t"
            "2026-01-02T00:00:00\tselect\t0\n";
        const std::string snapUserdict = "dvsu\t快照词\n";
        const std::string snapTypos = "dvst\t快照错\n";
        const std::string code =
            digestOf(snapWeights + snapUserdict + snapTypos).code;
        const std::string snapDir = root + "/learning/backups/" + code;
        const bool fixtureOk =
            writeAll(root + "/learning/weights.tsv", liveWeights) &&
            writeAll(root + "/userdict.txt", liveUserdict) &&
            writeAll(root + "/learning/typos.tsv", liveTypos) &&
            writeAll(snapDir + "/weights.tsv", snapWeights) &&
            writeAll(snapDir + "/userdict.txt", snapUserdict) &&
            writeAll(snapDir + "/typos.tsv", snapTypos);
        std::ostringstream plainOut;
        std::ostringstream plainErr;
        const int plainRc = runDiffCommand(
            {"--from-backup", code, "--data-dir", root}, plainOut, plainErr);
        std::ostringstream verifyOut;
        std::ostringstream verifyErr;
        const int verifyRc = runDiffCommand(
            {"--from-backup", code, "--verify", "--data-dir", root}, verifyOut,
            verifyErr);
        std::ostringstream jsonPlainOut;
        std::ostringstream jsonPlainErr;
        const int jsonPlainRc = runDiffCommand(
            {"--from-backup", code, "--json", "--data-dir", root},
            jsonPlainOut, jsonPlainErr);
        std::ostringstream jsonVerifyOut;
        std::ostringstream jsonVerifyErr;
        const int jsonVerifyRc = runDiffCommand(
            {"--from-backup", code, "--verify", "--json", "--data-dir", root},
            jsonVerifyOut, jsonVerifyErr);
        const bool textOk = plainRc == kExitOk && verifyRc == kExitOk &&
            plainErr.str().empty() && verifyErr.str().empty() &&
            plainOut.str() == verifyOut.str();
        const bool jsonOk = jsonPlainRc == kExitOk &&
            jsonVerifyRc == kExitOk && jsonPlainErr.str().empty() &&
            jsonVerifyErr.str().empty() &&
            jsonPlainOut.str() == jsonVerifyOut.str();
        harness.check(
            "diff --from-backup --verify 一致快照与不带 --verify 输出相同",
            fixtureOk && textOk && jsonOk,
            "code=" + code + " plainRc=" + std::to_string(plainRc) +
                " verifyRc=" + std::to_string(verifyRc) + " plainOut=" +
                plainOut.str() + " verifyOut=" + verifyOut.str() +
                " jsonPlainRc=" + std::to_string(jsonPlainRc) +
                " jsonVerifyRc=" + std::to_string(jsonVerifyRc) +
                " jsonPlainOut=" + jsonPlainOut.str() + " jsonVerifyOut=" +
                jsonVerifyOut.str() + " errs=" + plainErr.str() +
                verifyErr.str() + jsonPlainErr.str() + jsonVerifyErr.str());
    }

    // 118. diff --from-backup --verify 快照 weights.tsv 被改时退 3 且不动文件
    {
        const std::string root = work + "/diff-verify-mismatch-root";
        const std::string snapWeights =
            std::string(kWeightsHeader) + "\n"
            "dvmw\t快照权\t0.2000\t2\t1\t2026-01-01T00:00:00\t"
            "2026-01-02T00:00:00\tselect\t0\n";
        const std::string snapUserdict = "dvmu\t快照词\n";
        const std::string snapTypos = "dvmt\t快照错\n";
        const std::string code =
            digestOf(snapWeights + snapUserdict + snapTypos).code;
        const std::string liveWeights =
            std::string(kWeightsHeader) + "\n"
            "dvml\t现行权\t0.1000\t1\t1\t2026-01-01T00:00:00\t"
            "2026-01-02T00:00:00\tselect\t0\n";
        const std::string snapDir = root + "/learning/backups/" + code;
        const bool fixtureOk =
            writeAll(root + "/learning/weights.tsv", liveWeights) &&
            writeAll(root + "/userdict.txt", "dvmu0\t现行词\n") &&
            writeAll(root + "/learning/typos.tsv", "dvmt0\t现行错\n") &&
            writeAll(snapDir + "/weights.tsv", snapWeights) &&
            writeAll(snapDir + "/userdict.txt", snapUserdict) &&
            writeAll(snapDir + "/typos.tsv", snapTypos) &&
            writeAll(snapDir + "/weights.tsv", snapWeights + "x\n");
        const auto before = snapshotRoot(root);
        std::ostringstream out;
        std::ostringstream err;
        const int rc = runDiffCommand(
            {"--from-backup", code, "--verify", "--data-dir", root}, out, err);
        const auto after = snapshotRoot(root);
        const bool ok = fixtureOk && rc == kExitMismatch &&
            out.str().empty() && err.str() == "配对码不匹配\n" &&
            before == after;
        harness.check(
            "diff --from-backup --verify 快照被改时退 3 且不动文件",
            ok,
            "code=" + code + " rc=" + std::to_string(rc) + " out=" +
                out.str() + " err=" + err.str() +
                " same=" + (before == after ? "true" : "false"));
    }

    // 119. bundle --from-backup latest --verify 快照 userdict.txt 被改时退 3 且不写文件
    {
        const std::string root = work + "/bundle-verify-mismatch-root";
        const std::string outPath =
            work + "/bundle-verify-mismatch-out.txt";
        const std::string snapWeights =
            std::string(kWeightsHeader) + "\n"
            "bvmw\t快照权\t0.2000\t2\t1\t2026-01-01T00:00:00\t"
            "2026-01-02T00:00:00\tselect\t0\n";
        const std::string snapUserdict = "bvmu\t快照词\n";
        const std::string snapTypos = "bvmt\t快照错\n";
        const std::string code =
            digestOf(snapWeights + snapUserdict + snapTypos).code;
        const std::string liveWeights =
            std::string(kWeightsHeader) + "\n"
            "bvml\t现行权\t0.1000\t1\t1\t2026-01-01T00:00:00\t"
            "2026-01-02T00:00:00\tselect\t0\n";
        const std::string snapDir = root + "/learning/backups/" + code;
        std::error_code removeEc;
        std::filesystem::remove(outPath, removeEc);
        const bool fixtureOk =
            writeAll(root + "/learning/weights.tsv", liveWeights) &&
            writeAll(root + "/userdict.txt", "bvmu0\t现行词\n") &&
            writeAll(root + "/learning/typos.tsv", "bvmt0\t现行错\n") &&
            writeAll(snapDir + "/weights.tsv", snapWeights) &&
            writeAll(snapDir + "/userdict.txt", snapUserdict) &&
            writeAll(snapDir + "/typos.tsv", snapTypos) &&
            writeAll(snapDir + "/userdict.txt", snapUserdict + "x\n");
        const auto before = snapshotRoot(root);
        std::ostringstream out;
        std::ostringstream err;
        const int rc = runBundleCommand(
            {outPath, "--from-backup", "latest", "--verify", "--json",
             "--data-dir", root},
            out, err);
        const auto after = snapshotRoot(root);
        std::error_code outEc;
        const bool outExists = std::filesystem::exists(outPath, outEc);
        const bool ok = fixtureOk && rc == kExitMismatch &&
            out.str().empty() && err.str() == "配对码不匹配\n" && !outExists &&
            before == after;
        harness.check(
            "bundle --from-backup latest --verify 快照被改时退 3 且不写盘",
            ok,
            "code=" + code + " rc=" + std::to_string(rc) + " out=" +
                out.str() + " err=" + err.str() +
                " outExists=" + (outExists ? "true" : "false") +
                " same=" + (before == after ? "true" : "false"));
    }

    // 120. bundle --from-backup --verify 一致快照产物相同与文件模式拒收
    {
        const std::string root = work + "/bundle-verify-same-root";
        const std::string outPlain =
            work + "/bundle-verify-same-plain.txt";
        const std::string outVerify =
            work + "/bundle-verify-same-verify.txt";
        const std::string snapWeights =
            std::string(kWeightsHeader) + "\n"
            "bvsw\t快照权\t0.2000\t2\t1\t2026-01-01T00:00:00\t"
            "2026-01-02T00:00:00\tselect\t0\n";
        const std::string snapUserdict = "bvsu\t快照词\n";
        const std::string snapTypos = "bvst\t快照错\n";
        const std::string code =
            digestOf(snapWeights + snapUserdict + snapTypos).code;
        const std::string liveWeights =
            std::string(kWeightsHeader) + "\n"
            "bvslw\t现行权\t0.1000\t1\t1\t2026-01-01T00:00:00\t"
            "2026-01-02T00:00:00\tselect\t0\n";
        const std::string snapDir = root + "/learning/backups/" + code;
        const bool fixtureOk =
            writeAll(root + "/learning/weights.tsv", liveWeights) &&
            writeAll(root + "/userdict.txt", "bvslu\t现行词\n") &&
            writeAll(root + "/learning/typos.tsv", "bvslt\t现行错\n") &&
            writeAll(snapDir + "/weights.tsv", snapWeights) &&
            writeAll(snapDir + "/userdict.txt", snapUserdict) &&
            writeAll(snapDir + "/typos.tsv", snapTypos);
        std::ostringstream plainOut;
        std::ostringstream plainErr;
        const int plainRc = runBundleCommand(
            {outPlain, "--from-backup", code, "--data-dir", root}, plainOut,
            plainErr);
        std::ostringstream verifyOut;
        std::ostringstream verifyErr;
        const int verifyRc = runBundleCommand(
            {outVerify, "--from-backup", code, "--verify", "--data-dir", root},
            verifyOut, verifyErr);
        const std::string plainBytes = readAll(outPlain);
        const std::string verifyBytes = readAll(outVerify);
        const bool bundleOk = fixtureOk && plainRc == kExitOk &&
            verifyRc == kExitOk && plainErr.str().empty() &&
            verifyErr.str().empty() && plainOut.str() == verifyOut.str() &&
            !plainBytes.empty() && plainBytes == verifyBytes &&
            plainOut.str().find("from_backup=" + code) != std::string::npos;
        std::ostringstream diffFileOut;
        std::ostringstream diffFileErr;
        const int diffFileRc = runDiffCommand(
            {work + "/verify-file-export.txt", "--code", code, "--verify"},
            diffFileOut, diffFileErr);
        std::ostringstream bundleFileOut;
        std::ostringstream bundleFileErr;
        const int bundleFileRc = runBundleCommand(
            {work + "/verify-bundle-file-out.txt", "--verify"}, bundleFileOut,
            bundleFileErr);
        const bool fileOk = diffFileRc == kExitUsage &&
            diffFileOut.str().empty() && !diffFileErr.str().empty() &&
            bundleFileRc == kExitUsage &&
            bundleFileOut.str().empty() && !bundleFileErr.str().empty();
        harness.check(
            "bundle --from-backup --verify 一致快照产物相同与文件模式拒收",
            bundleOk && fileOk,
            "code=" + code + " plainRc=" + std::to_string(plainRc) +
                " verifyRc=" + std::to_string(verifyRc) + " plainOut=" +
                plainOut.str() + " verifyOut=" + verifyOut.str() +
                " bytesSame=" + (plainBytes == verifyBytes ? "true" : "false") +
                " diffFileRc=" + std::to_string(diffFileRc) +
                " diffFileOut=" + diffFileOut.str() +
                " bundleFileRc=" + std::to_string(bundleFileRc) +
                " bundleFileOut=" + bundleFileOut.str() + " errs=" +
                plainErr.str() + verifyErr.str() + diffFileErr.str() +
                bundleFileErr.str());
    }

    // 121. pack --from-backup 从快照导出权重，文本与 JSON 摘要正确
    {
        const std::string root = work + "/pack-backup-root";
        const std::string outTextPath = work + "/pack-backup-out.txt";
        const std::string outJsonPath = work + "/pack-backup-out.json";
        const std::string snapWeights =
            std::string(kWeightsHeader) + "\n"
            "# 注释\n"
            "pbw1\t快照权一\t0.2000\t2\t1\t2026-01-01T00:00:00\t"
            "2026-01-02T00:00:00\tselect\t0\n"
            "pbw2\t快照权二\t0.1000\t1\t1\t2026-01-01T00:00:00\t"
            "2026-01-02T00:00:00\tselect\t0\n";
        const std::string snapUserdict = "pbu\t快照词\n";
        const std::string snapTypos = "pbt\t快照错\n";
        const std::string code =
            digestOf(snapWeights + snapUserdict + snapTypos).code;
        const std::string liveWeights =
            std::string(kWeightsHeader) + "\n"
            "pbl\t现行权\t0.1000\t1\t1\t2026-01-01T00:00:00\t"
            "2026-01-02T00:00:00\tselect\t0\n";
        const std::string snapDir = root + "/learning/backups/" + code;
        const bool fixtureOk =
            writeAll(root + "/learning/weights.tsv", liveWeights) &&
            writeAll(root + "/userdict.txt", "pbul\t现行词\n") &&
            writeAll(root + "/learning/typos.tsv", "pbtl\t现行错\n") &&
            writeAll(snapDir + "/weights.tsv", snapWeights) &&
            writeAll(snapDir + "/userdict.txt", snapUserdict) &&
            writeAll(snapDir + "/typos.tsv", snapTypos);
        std::ostringstream out;
        std::ostringstream err;
        const int rc = runPackCommand(
            {outTextPath, "--from-backup", code, "--data-dir", root}, out, err);
        std::ostringstream jsonOut;
        std::ostringstream jsonErr;
        const int jsonRc = runPackCommand(
            {outJsonPath, "--from-backup=" + code, "--json", "--data-dir",
             root},
            jsonOut, jsonErr);
        const std::string raw = readAll(outTextPath);
        const PackageDigest d = digestOf(raw);
        const std::string expectedText =
            "code=" + d.code + " sha256=" + d.sha256 +
            " bytes=" + std::to_string(raw.size()) +
            " entries=2 from_backup=" + code + "\n";
        const std::string expectedJson =
            "{\"code\":\"" + d.code + "\",\"sha256\":\"" + d.sha256 +
            "\",\"bytes\":" + std::to_string(raw.size()) +
            ",\"entries\":2,\"from_backup\":\"" + code + "\"}\n";
        std::ostringstream codeOut;
        std::ostringstream codeErr;
        const int codeRc = runCode(outTextPath, false, codeOut, codeErr);
        const std::string expectedCodeLine = "code=" + d.code + " ";
        const bool ok = fixtureOk && rc == kExitOk && err.str().empty() &&
            out.str() == expectedText && codeRc == kExitOk &&
            codeErr.str().empty() &&
            codeOut.str().rfind(expectedCodeLine, 0) == 0 &&
            raw.rfind(std::string(kWeightsHeader) + "\n", 0) == 0 &&
            raw.find("pbw1") != std::string::npos &&
            raw.find("pbl\t") == std::string::npos &&
            jsonRc == kExitOk && jsonErr.str().empty() &&
            jsonOut.str() == expectedJson;
        harness.check(
            "pack --from-backup 从快照导出权重并给出配对码与摘要",
            ok,
            "code=" + code + " rc=" + std::to_string(rc) + " out=" +
                out.str() + " expected=" + expectedText + " jsonRc=" +
                std::to_string(jsonRc) + " jsonOut=" + jsonOut.str() +
                " errs=" + err.str() + jsonErr.str());
    }

    // 122. pack --from-backup --verify 改快照 weights.tsv 一字节退 3 且不动文件
    {
        const std::string root = work + "/pack-verify-mismatch-root";
        const std::string outPath = work + "/pack-verify-mismatch-out.txt";
        const std::string snapWeights =
            std::string(kWeightsHeader) + "\n"
            "pvmm\t校验权\t0.2000\t2\t1\t2026-01-01T00:00:00\t"
            "2026-01-02T00:00:00\tselect\t0\n";
        const std::string snapUserdict = "pvmu\t校验词\n";
        const std::string snapTypos = "pvmt\t校验错\n";
        const std::string code =
            digestOf(snapWeights + snapUserdict + snapTypos).code;
        const std::string snapDir = root + "/learning/backups/" + code;
        const bool fixtureOk =
            writeAll(root + "/learning/weights.tsv",
                     std::string(kWeightsHeader) + "\n"
                     "pvml\t现行权\t0.1000\t1\t1\t2026-01-01T00:00:00\t"
                     "2026-01-02T00:00:00\tselect\t0\n") &&
            writeAll(snapDir + "/weights.tsv", snapWeights + "x\n") &&
            writeAll(snapDir + "/userdict.txt", snapUserdict) &&
            writeAll(snapDir + "/typos.tsv", snapTypos);
        const auto before = snapshotRoot(root);
        std::ostringstream out;
        std::ostringstream err;
        const int rc = runPackCommand(
            {outPath, "--from-backup", code, "--verify", "--data-dir", root},
            out, err);
        const auto after = snapshotRoot(root);
        std::error_code outEc;
        const bool outExists = std::filesystem::exists(outPath, outEc);
        harness.check(
            "pack --from-backup --verify 快照被改时退 3 且不动文件",
            fixtureOk && rc == kExitMismatch && out.str().empty() &&
                err.str() == "配对码不匹配\n" && !outExists &&
                before == after,
            "code=" + code + " rc=" + std::to_string(rc) + " out=" +
                out.str() + " err=" + err.str() +
                " outExists=" + (outExists ? "true" : "false") +
                " same=" + (before == after ? "true" : "false"));
    }

    // 123. pack --from-backup latest --verify：一致输出相同，改 userdict 退 3
    {
        const std::string root = work + "/pack-latest-verify-root";
        const std::string outPlain = work + "/pack-latest-plain.txt";
        const std::string outVerify = work + "/pack-latest-verify.txt";
        const std::string outTamper = work + "/pack-latest-tamper.txt";
        const std::string oldWeights =
            std::string(kWeightsHeader) + "\n"
            "plo\t旧权\t0.2000\t2\t1\t2026-01-01T00:00:00\t"
            "2026-01-02T00:00:00\tselect\t0\n";
        const std::string oldUserdict = "plou\t旧词\n";
        const std::string oldTypos = "plot\t旧错\n";
        const std::string oldCode =
            digestOf(oldWeights + oldUserdict + oldTypos).code;
        const std::string newWeights =
            std::string(kWeightsHeader) + "\n"
            "pln\t新权\t0.3000\t3\t2\t2026-01-01T00:00:00\t"
            "2026-01-02T00:00:00\tselect\t0\n";
        const std::string newUserdict = "plnu\t新词\n";
        const std::string newTypos = "plnt\t新错\n";
        const std::string newCode =
            digestOf(newWeights + newUserdict + newTypos).code;
        const std::string backupsDir = root + "/learning/backups";
        const std::string oldDir = backupsDir + "/" + oldCode;
        const std::string newDir = backupsDir + "/" + newCode;
        bool fixtureOk =
            oldCode != newCode &&
            writeAll(root + "/learning/weights.tsv",
                     std::string(kWeightsHeader) + "\n"
                     "pll\t现行权\t0.1000\t1\t1\t2026-01-01T00:00:00\t"
                     "2026-01-02T00:00:00\tselect\t0\n") &&
            writeAll(oldDir + "/weights.tsv", oldWeights) &&
            writeAll(oldDir + "/userdict.txt", oldUserdict) &&
            writeAll(oldDir + "/typos.tsv", oldTypos) &&
            writeAll(newDir + "/weights.tsv", newWeights) &&
            writeAll(newDir + "/userdict.txt", newUserdict) &&
            writeAll(newDir + "/typos.tsv", newTypos);
        const auto base = std::filesystem::file_time_type(
            std::chrono::duration_cast<
                std::filesystem::file_time_type::duration>(
                std::chrono::hours(100000)));
        std::error_code timeEc;
        std::filesystem::last_write_time(oldDir, base, timeEc);
        if (timeEc) {
            fixtureOk = false;
        }
        std::filesystem::last_write_time(newDir, base + std::chrono::hours(1),
                                         timeEc);
        if (timeEc) {
            fixtureOk = false;
        }
        std::error_code removeEc;
        std::filesystem::remove(outPlain, removeEc);
        std::filesystem::remove(outVerify, removeEc);
        std::filesystem::remove(outTamper, removeEc);
        std::ostringstream plainOut;
        std::ostringstream plainErr;
        const int plainRc = runPackCommand(
            {outPlain, "--from-backup", "latest", "--json", "--data-dir", root},
            plainOut, plainErr);
        std::ostringstream verifyOut;
        std::ostringstream verifyErr;
        const int verifyRc = runPackCommand(
            {outVerify, "--from-backup", "latest", "--verify", "--json",
             "--data-dir", root},
            verifyOut, verifyErr);
        const std::string plainBytes = readAll(outPlain);
        const std::string verifyBytes = readAll(outVerify);
        const bool sameOk = fixtureOk && plainRc == kExitOk &&
            verifyRc == kExitOk && plainErr.str().empty() &&
            verifyErr.str().empty() && plainOut.str() == verifyOut.str() &&
            !plainBytes.empty() && plainBytes == verifyBytes &&
            plainOut.str().find("\"from_backup\":\"" + newCode + "\"") !=
                std::string::npos;
        const bool tamperWriteOk = writeAll(newDir + "/userdict.txt",
                                            newUserdict + "x\n");
        std::ostringstream tamperOut;
        std::ostringstream tamperErr;
        const int tamperRc = runPackCommand(
            {outTamper, "--from-backup", "latest", "--verify", "--json",
             "--data-dir", root},
            tamperOut, tamperErr);
        std::error_code outEc;
        const bool outExists = std::filesystem::exists(outTamper, outEc);
        const bool tamperOk = tamperWriteOk && tamperRc == kExitMismatch &&
            tamperOut.str().empty() &&
            tamperErr.str() == "配对码不匹配\n" && !outExists;
        harness.check(
            "pack --from-backup latest --verify 一致相同、改 userdict 退 3",
            sameOk && tamperOk,
            "newCode=" + newCode + " plainRc=" + std::to_string(plainRc) +
                " verifyRc=" + std::to_string(verifyRc) +
                " plainOut=" + plainOut.str() + " verifyOut=" +
                verifyOut.str() +
                " bytesSame=" + (plainBytes == verifyBytes ? "true" : "false") +
                " tamperRc=" + std::to_string(tamperRc) +
                " tamperOut=" + tamperOut.str() +
                " tamperErr=" + tamperErr.str() +
                " outExists=" + (outExists ? "true" : "false") + " errs=" +
                plainErr.str() + verifyErr.str());
    }

    // 124. pack 错误分支：缺 weights.tsv、非法码、缺值、文件模式 --verify
    {
        const std::string root = work + "/pack-error-root";
        const std::string outPath = work + "/pack-error-out.txt";
        const std::string missingCode = "654321";
        const std::string snapDir = root + "/learning/backups/" + missingCode;
        const bool fixtureOk =
            writeAll(snapDir + "/userdict.txt", "pek\t缺表\n") &&
            writeAll(root + "/learning/weights.tsv",
                     std::string(kWeightsHeader) + "\n"
                     "pek\t文件模式权\t0.1000\t1\t1\t2026-01-01T00:00:00\t"
                     "2026-01-02T00:00:00\tselect\t0\n") &&
            writeAll(root + "/userdict.txt", "peku\t文件模式词\n") &&
            writeAll(root + "/learning/typos.tsv", "pekt\t文件模式错\n");
        std::error_code removeEc;
        std::filesystem::remove(outPath, removeEc);
        std::ostringstream missingOut;
        std::ostringstream missingErr;
        const int missingRc = runPackCommand(
            {outPath, "--from-backup", missingCode, "--data-dir", root},
            missingOut, missingErr);
        std::error_code outEc;
        const bool missingOutExists =
            std::filesystem::exists(outPath, outEc);
        const bool missingOk = fixtureOk && missingRc == kExitFail &&
            missingOut.str().empty() && !missingErr.str().empty() &&
            !missingOutExists;

        std::ostringstream badCodeOut;
        std::ostringstream badCodeErr;
        const int badCodeRc = runPackCommand(
            {outPath, "--from-backup", "12345", "--data-dir", root},
            badCodeOut, badCodeErr);
        std::ostringstream missingValOut;
        std::ostringstream missingValErr;
        const int missingValRc =
            runPackCommand({outPath, "--from-backup"}, missingValOut,
                           missingValErr);
        std::ostringstream fileVerifyOut;
        std::ostringstream fileVerifyErr;
        const int fileVerifyRc =
            runPackCommand({outPath, "--verify", "--data-dir", root},
                           fileVerifyOut, fileVerifyErr);
        std::ostringstream fileJsonVerifyOut;
        std::ostringstream fileJsonVerifyErr;
        const int fileJsonVerifyRc = runPackCommand(
            {outPath, "--json", "--verify", "--data-dir", root},
            fileJsonVerifyOut, fileJsonVerifyErr);
        const bool usageOk = badCodeRc == kExitUsage &&
            badCodeOut.str().empty() && !badCodeErr.str().empty() &&
            missingValRc == kExitUsage && missingValOut.str().empty() &&
            !missingValErr.str().empty() &&
            fileVerifyRc == kExitUsage && fileVerifyOut.str().empty() &&
            !fileVerifyErr.str().empty() &&
            fileJsonVerifyRc == kExitUsage &&
            fileJsonVerifyOut.str().empty() &&
            !fileJsonVerifyErr.str().empty();

        const std::string fileOutPath = work + "/pack-file-mode-out.txt";
        std::ostringstream fileOut;
        std::ostringstream fileErr;
        const int fileRc =
            runPackCommand({fileOutPath, "--data-dir", root}, fileOut, fileErr);
        const bool fileOk = fileRc == kExitOk && fileErr.str().empty() &&
            fileOut.str().find("from_backup=") == std::string::npos &&
            fileOut.str().find("entries=1") != std::string::npos &&
            readAll(fileOutPath).rfind(std::string(kWeightsHeader) + "\n", 0) ==
                0;
        harness.check(
            "pack 缺 weights.tsv/非法码/缺值/文件模式 --verify 错误分支",
            missingOk && usageOk && fileOk,
            "missingRc=" + std::to_string(missingRc) + " missingErr=" +
                missingErr.str() +
                " missingOutExists=" + (missingOutExists ? "true" : "false") +
                " badCodeRc=" + std::to_string(badCodeRc) +
                " missingValRc=" + std::to_string(missingValRc) +
                " fileVerifyRc=" + std::to_string(fileVerifyRc) +
                " fileJsonVerifyRc=" + std::to_string(fileJsonVerifyRc) +
                " fileRc=" + std::to_string(fileRc) + " fileOut=" +
                fileOut.str());
    }

    // 125–128 夹具：diff --list --json 独立子目录
    {
        const std::string jfDir = work + "/diff-json-fixture";
        const std::string jfRoot = jfDir + "/root";
        const std::string jfBundle = jfDir + "/bundle.txt";
        const std::string jfBackupRoot = jfDir + "/backup-root";
        const std::string jfEmptyRoot = jfDir + "/empty-root";
        const std::string jfEmptyBundle = jfDir + "/empty-bundle.txt";

        const std::string jfRowAdd =
            "add\t加\t0.3000\t2\t1\t2026-01-01T00:00:00\t"
            "2026-01-02T00:00:00\tselect\t0\n";
        const std::string jfRowChanged =
            "changed\t变\t0.5000\t3\t2\t2026-01-01T00:00:00\t"
            "2026-01-02T00:00:00\tselect\t0\n";
        const std::string jfRowSame =
            "same\t同\t0.4000\t2\t1\t2026-01-01T00:00:00\t"
            "2026-01-02T00:00:00\tselect\t0\n";
        const std::string jfLocalChanged =
            "changed\t变\t0.1000\t1\t1\t2026-01-01T00:00:00\t"
            "2026-01-02T00:00:00\tselect\t0\n";
        const std::string jfUserExisting = "已有\t词";
        const std::string jfTypoExisting = "ycuo\t错";
        const std::string jfUserNew = "新词\"引号\txin\\y\x01";
        const std::string jfTypoNew = "huixn\t会心";

        const std::string jfWeightsSegment =
            jfRowAdd + jfRowChanged + jfRowSame;
        const std::string jfUserdictSegment =
            jfUserExisting + "\n" + jfUserNew + "\n";
        const std::string jfTyposSegment =
            jfTypoExisting + "\n" + jfTypoNew + "\n";
        const std::string jfBundleRaw =
            std::string(kBundleHeader) + "\n" + kWeightsSection + "\n" +
            jfWeightsSegment + kUserdictSection + "\n" +
            jfUserdictSegment + kTyposSection + "\n" + jfTyposSegment;
        const std::string jfCode = digestOf(jfBundleRaw).code;
        const std::string jfEmptyRaw =
            std::string(kBundleHeader) + "\n" + kWeightsSection + "\n" +
            kUserdictSection + "\n" + kTyposSection + "\n";
        const std::string jfEmptyCode = digestOf(jfEmptyRaw).code;
        const std::string jfLocalWeights =
            std::string(kWeightsHeader) + "\n" + jfLocalChanged + jfRowSame;
        const bool jfFixtureOk =
            writeAll(jfBundle, jfBundleRaw) &&
            writeAll(jfRoot + "/learning/weights.tsv", jfLocalWeights) &&
            writeAll(jfRoot + "/userdict.txt",
                     jfUserExisting + "\n") &&
            writeAll(jfRoot + "/learning/typos.tsv",
                     jfTypoExisting + "\n") &&
            writeAll(jfEmptyBundle, jfEmptyRaw) &&
            writeAll(jfEmptyRoot + "/learning/weights.tsv",
                     std::string(kWeightsHeader) + "\n") &&
            writeAll(jfEmptyRoot + "/userdict.txt", "# 注释\n") &&
            writeAll(jfEmptyRoot + "/learning/typos.tsv", "");

        const std::string jfOldJson =
            "{\"weights_added\":1,\"weights_changed\":1,\"weights_same\":1,"
            "\"weights_bad\":0,\"userdict_added\":1,\"typos_added\":1}\n";
        const std::string jfCountLine =
            "weights_added=1 weights_changed=1 weights_same=1 "
            "weights_bad=0 userdict_added=1 typos_added=1\n";
        const std::string jfListText =
            jfCountLine +
            "+weight add -> 加 w=0.3000 select\n"
            "~weight changed -> 变 w=0.5000 select\n" +
            "+userdict " + jfUserNew + "\n" + "+typos " + jfTypoNew + "\n";
        const std::string jfListJson =
            "{\"weights_added\":1,\"weights_changed\":1,\"weights_same\":1,"
            "\"weights_bad\":0,\"userdict_added\":1,\"typos_added\":1,"
            "\"items\":["
            "{\"kind\":\"weight\",\"op\":\"add\",\"pattern\":\"add\","
            "\"target\":\"加\",\"w\":\"0.3000\",\"source\":\"select\"},"
            "{\"kind\":\"weight\",\"op\":\"changed\","
            "\"pattern\":\"changed\",\"target\":\"变\",\"w\":\"0.5000\","
            "\"source\":\"select\"},"
            "{\"kind\":\"userdict\",\"op\":\"add\","
            "\"line\":\"新词\\\"引号\\txin\\\\y\\u0001\"},"
            "{\"kind\":\"typos\",\"op\":\"add\","
            "\"line\":\"huixn\\t会心\"}]}\n";

        // 125. 文件模式 --list --json
        {
            const auto before = snapshotRoot(jfRoot);
            std::ostringstream out;
            std::ostringstream err;
            const int rc = runDiffCommand(
                {jfBundle, "--code", jfCode, "--list", "--json",
                 "--data-dir", jfRoot},
                out, err);
            std::ostringstream textOut;
            std::ostringstream textErr;
            const int textRc = runDiffCommand(
                {jfBundle, "--code", jfCode, "--list", "--data-dir", jfRoot},
                textOut, textErr);
            const auto after = snapshotRoot(jfRoot);
            const std::string json = out.str();
            const std::string text = textOut.str();
            const auto weightPos = json.find("\"kind\":\"weight\"");
            const auto userdictPos = json.find("\"kind\":\"userdict\"");
            const auto typosPos = json.find("\"kind\":\"typos\"");
            const bool orderOk = weightPos != std::string::npos &&
                userdictPos != std::string::npos &&
                typosPos != std::string::npos && weightPos < userdictPos &&
                userdictPos < typosPos;
            const std::string textCount =
                text.find('\n') == std::string::npos
                    ? text
                    : text.substr(0, text.find('\n') + 1);
            harness.check(
                "diff --list --json 文件模式单行附 items 明细",
                jfFixtureOk && rc == kExitOk && err.str().empty() &&
                    json == jfListJson &&
                    textRc == kExitOk && textErr.str().empty() &&
                    textCount == jfCountLine && orderOk && before == after,
                "rc=" + std::to_string(rc) + " json=" + json +
                    " expected=" + jfListJson + " err=" + err.str() +
                    " textRc=" + std::to_string(textRc) + " text=" + text);
        }

        // 126. --from-backup --list --json 与等价包文件模式逐字节一致且只读
        {
            const std::string jfSnapWeightsRaw =
                std::string(kWeightsHeader) + "\n" + jfWeightsSegment;
            const std::string jfSnapCode =
                digestOf(jfSnapWeightsRaw + jfUserdictSegment +
                         jfTyposSegment).code;
            const std::string jfSnapDir =
                jfBackupRoot + "/learning/backups/" + jfSnapCode;
            const bool backupFixtureOk =
                jfFixtureOk &&
                writeAll(jfBackupRoot + "/learning/weights.tsv",
                         jfLocalWeights) &&
                writeAll(jfBackupRoot + "/userdict.txt",
                         jfUserExisting + "\n") &&
                writeAll(jfBackupRoot + "/learning/typos.tsv",
                         jfTypoExisting + "\n") &&
                writeAll(jfSnapDir + "/weights.tsv", jfSnapWeightsRaw) &&
                writeAll(jfSnapDir + "/userdict.txt", jfUserdictSegment) &&
                writeAll(jfSnapDir + "/typos.tsv", jfTyposSegment);
            const auto before = snapshotRoot(jfBackupRoot);
            std::ostringstream fileOut;
            std::ostringstream fileErr;
            const int fileRc = runDiffCommand(
                {jfBundle, "--code", jfCode, "--list", "--json",
                 "--data-dir", jfBackupRoot},
                fileOut, fileErr);
            std::ostringstream backupOut;
            std::ostringstream backupErr;
            const int backupRc = runDiffCommand(
                {"--from-backup", jfSnapCode, "--list", "--json",
                 "--data-dir", jfBackupRoot},
                backupOut, backupErr);
            const auto after = snapshotRoot(jfBackupRoot);
            harness.check(
                "diff --from-backup --list --json 与文件模式逐字节一致且只读",
                backupFixtureOk && fileRc == kExitOk &&
                    fileErr.str().empty() && backupRc == kExitOk &&
                    backupErr.str().empty() &&
                    backupOut.str() == fileOut.str() &&
                    backupOut.str() == jfListJson && before == after,
                "fileRc=" + std::to_string(fileRc) +
                    " fileErr=" + fileErr.str() + " backupRc=" +
                    std::to_string(backupRc) + " backupErr=" +
                    backupErr.str() + " backup=" + backupOut.str() +
                    " file=" + fileOut.str());
        }

        // 127. 空差异与错误分支
        {
            std::ostringstream emptyOut;
            std::ostringstream emptyErr;
            const int emptyRc = runDiffCommand(
                {jfEmptyBundle, "--code", jfEmptyCode, "--list", "--json",
                 "--data-dir", jfEmptyRoot},
                emptyOut, emptyErr);
            const std::string emptyExpected =
                "{\"weights_added\":0,\"weights_changed\":0,"
                "\"weights_same\":0,\"weights_bad\":0,\"userdict_added\":0,"
                "\"typos_added\":0,\"items\":[]}\n";
            const bool emptyOk = emptyRc == kExitOk &&
                emptyErr.str().empty() && emptyOut.str() == emptyExpected;
            const bool wrongCodeOk = jfCode != "999999";
            std::ostringstream wrongOut;
            std::ostringstream wrongErr;
            const int wrongRc = runDiffCommand(
                {jfBundle, "--code", "999999", "--list", "--json",
                 "--data-dir", jfRoot},
                wrongOut, wrongErr);
            const bool mismatchOk = wrongRc == kExitMismatch &&
                wrongOut.str().empty() &&
                wrongErr.str() == "配对码不匹配\n";
            std::ostringstream bothOut;
            std::ostringstream bothErr;
            const int bothRc = runDiffCommand(
                {jfBundle, "--code", jfCode, "--from-backup", "latest",
                 "--list", "--json", "--data-dir", jfRoot},
                bothOut, bothErr);
            const bool bothOk = bothRc == kExitUsage && bothOut.str().empty();
            std::ostringstream verifyOut;
            std::ostringstream verifyErr;
            const int verifyRc = runDiffCommand(
                {jfBundle, "--code", jfCode, "--list", "--json", "--verify",
                 "--data-dir", jfRoot},
                verifyOut, verifyErr);
            const bool verifyOk =
                verifyRc == kExitUsage && verifyOut.str().empty();
            harness.check(
                "diff --list --json 空差异与错误分支",
                jfFixtureOk && emptyOk && wrongCodeOk && mismatchOk &&
                    bothOk && verifyOk,
                "emptyRc=" + std::to_string(emptyRc) + " empty=" +
                    emptyOut.str() + " emptyErr=" + emptyErr.str() +
                    " wrongRc=" + std::to_string(wrongRc) + " wrongOut=" +
                    wrongOut.str() + " wrongErr=" + wrongErr.str() +
                    " bothRc=" + std::to_string(bothRc) + " verifyRc=" +
                    std::to_string(verifyRc));
        }

        // 128. --list / --json 单独使用时输出逐字节不变
        {
            std::ostringstream oldJsonOut;
            std::ostringstream oldJsonErr;
            const int oldJsonRc = runDiffCommand(
                {jfBundle, "--code", jfCode, "--json", "--data-dir", jfRoot},
                oldJsonOut, oldJsonErr);
            std::ostringstream oldTextOut;
            std::ostringstream oldTextErr;
            const int oldTextRc = runDiffCommand(
                {jfBundle, "--code", jfCode, "--list", "--data-dir", jfRoot},
                oldTextOut, oldTextErr);
            harness.check(
                "diff --json/--list 旧口径输出逐字节不变",
                jfFixtureOk && oldJsonRc == kExitOk &&
                    oldJsonErr.str().empty() &&
                    oldJsonOut.str() == jfOldJson &&
                    oldTextRc == kExitOk && oldTextErr.str().empty() &&
                    oldTextOut.str() == jfListText,
                "jsonRc=" + std::to_string(oldJsonRc) + " json=" +
                    oldJsonOut.str() + " expectedJson=" + jfOldJson +
                    " textRc=" + std::to_string(oldTextRc) + " text=" +
                    oldTextOut.str() + " expectedText=" + jfListText);
        }
    }

    // 129-132. status 新字段、latest_ok 与缺表计 0
    {
        const std::string root = work + "/status-new-fields-root";
        const std::string weightsBody =
            std::string(kWeightsHeader) + "\n" +
            "nihao\t你好\t0.3000\t3\t2\t2026-01-01T00:00:00\t"
            "2026-01-02T00:00:00\tselect\t0\n"
            "shijie\t世界\t0.2000\t2\t1\t2026-01-01T00:00:00\t"
            "2026-01-02T00:00:00\tselect\t0\n"
            "nihao\t你号\t0.0500\t1\t1\t2026-01-01T00:00:00\t"
            "2026-01-02T00:00:00\tsuppress\t0\n";
        const std::string userdict =
            "# 注释\n\n会心\thuixin\n世界\tshijie\n";
        const std::string typos = "huixn\t会心\n";
        const std::string snapWeights =
            std::string(kWeightsHeader) + "\n" +
            "kuaizhao\t快照\t0.3000\t3\t2\t2026-01-01T00:00:00\t"
            "2026-01-02T00:00:00\tselect\t0\n";
        const std::string snapUserdict = "# 注释\n快照词\tkuaizhao\n";
        const std::string snapTypos = "\nsnap\t快照\n";
        const std::string newCode =
            digestOf(snapWeights + snapUserdict + snapTypos).code;
        const std::string oldCode = digestOf("old snapshot\n").code;
        const std::string backups = root + "/learning/backups";
        const std::string newDir = backups + "/" + newCode;
        bool fixtureOk = newCode != oldCode &&
            writeAll(root + "/learning/weights.tsv", weightsBody) &&
            writeAll(root + "/userdict.txt", userdict) &&
            writeAll(root + "/learning/typos.tsv", typos) &&
            writeAll(newDir + "/weights.tsv", snapWeights) &&
            writeAll(newDir + "/userdict.txt", snapUserdict) &&
            writeAll(newDir + "/typos.tsv", snapTypos) &&
            writeAll(backups + "/" + oldCode + "/weights.tsv", "# old\n");
        const auto base = std::filesystem::file_time_type(
            std::chrono::duration_cast<
                std::filesystem::file_time_type::duration>(
                std::chrono::hours(100000)));
        std::error_code timeEc;
        std::filesystem::last_write_time(backups + "/" + oldCode, base,
                                         timeEc);
        if (timeEc) {
            fixtureOk = false;
        }
        std::filesystem::last_write_time(newDir, base + std::chrono::hours(1),
                                         timeEc);
        if (timeEc) {
            fixtureOk = false;
        }

        // 129. status 文本新字段与 latest_ok
        {
            const auto before = snapshotRoot(root);
            std::ostringstream out;
            std::ostringstream err;
            const int rc = runStatus(root, true, false, false, out, err);
            const auto after = snapshotRoot(root);
            const std::string expectedOut =
                "weights=2\nsuppressions=1\nuserdict=2\ntypos=1\n"
                "backups=2\nlatest=" + newCode + "\nlatest_ok=1\n";
            harness.check(
                "status 文本新字段与 latest_ok 校验",
                fixtureOk && rc == kExitOk && err.str().empty() &&
                    out.str() == expectedOut && before == after,
                "rc=" + std::to_string(rc) + " out=" + out.str() + " err=" +
                    err.str() + " fixtureOk=" +
                    (fixtureOk ? "true" : "false") +
                    " same=" + (before == after ? "true" : "false"));
        }

        // 130. status --json 新字段键顺序与布尔字面量
        {
            const auto before = snapshotRoot(root);
            std::ostringstream out;
            std::ostringstream err;
            const int rc = runStatus(root, true, true, false, out, err);
            const auto after = snapshotRoot(root);
            const std::string expectedOut =
                "{\"weights\":2,\"suppressions\":1,\"userdict\":2,"
                "\"typos\":1,\"backups\":2,\"latest\":\"" + newCode +
                "\",\"latest_ok\":true}\n";
            harness.check(
                "status --json 新字段键顺序与布尔字面量",
                fixtureOk && rc == kExitOk && err.str().empty() &&
                    out.str() == expectedOut && before == after,
                "rc=" + std::to_string(rc) + " out=" + out.str() + " err=" +
                    err.str() + " fixtureOk=" +
                    (fixtureOk ? "true" : "false") +
                    " same=" + (before == after ? "true" : "false"));
        }

        // 131. status 篡改快照与无表快照 latest_ok 为 0
        {
            std::string tamperedTypos = snapTypos;
            if (!tamperedTypos.empty()) {
                tamperedTypos[0] = tamperedTypos[0] == '\n' ? '!' : '\n';
            }
            const bool tampered =
                writeAll(newDir + "/typos.tsv", tamperedTypos);
            std::ostringstream out;
            std::ostringstream err;
            const int rc = runStatus(root, true, false, false, out, err);
            const std::string expectedText =
                "weights=2\nsuppressions=1\nuserdict=2\ntypos=1\n"
                "backups=2\nlatest=" + newCode + "\nlatest_ok=0\n";
            std::ostringstream jsonOut;
            std::ostringstream jsonErr;
            const int jsonRc = runStatus(root, true, true, false, jsonOut, jsonErr);
            const std::string expectedJson =
                "{\"weights\":2,\"suppressions\":1,\"userdict\":2,"
                "\"typos\":1,\"backups\":2,\"latest\":\"" + newCode +
                "\",\"latest_ok\":false}\n";
            const std::string noTableRoot = work + "/status-notable-root";
            const std::string noTableCode = "654321";
            std::error_code mkEc;
            std::filesystem::create_directories(
                noTableRoot + "/learning/backups/" + noTableCode, mkEc);
            std::ostringstream noTableOut;
            std::ostringstream noTableErr;
            const int noTableRc =
                runStatus(noTableRoot, true, false, false, noTableOut, noTableErr);
            const std::string expectedNoTable =
                "weights=0\nsuppressions=0\nuserdict=0\ntypos=0\n"
                "backups=1\nlatest=" + noTableCode + "\nlatest_ok=0\n";
            std::ostringstream noTableJsonOut;
            std::ostringstream noTableJsonErr;
            const int noTableJsonRc = runStatus(
                noTableRoot, true, true, false, noTableJsonOut,
                noTableJsonErr);
            const std::string expectedNoTableJson =
                "{\"weights\":0,\"suppressions\":0,\"userdict\":0,"
                "\"typos\":0,\"backups\":1,\"latest\":\"" + noTableCode +
                "\",\"latest_ok\":false}\n";
            harness.check(
                "status 篡改快照与无表快照 latest_ok 为 0",
                fixtureOk && tampered && rc == kExitOk && err.str().empty() &&
                    out.str() == expectedText && jsonRc == kExitOk &&
                    jsonErr.str().empty() &&
                    jsonOut.str() == expectedJson && !mkEc &&
                    noTableRc == kExitOk && noTableErr.str().empty() &&
                    noTableOut.str() == expectedNoTable &&
                    noTableJsonRc == kExitOk &&
                    noTableJsonErr.str().empty() &&
                    noTableJsonOut.str() == expectedNoTableJson,
                "rc=" + std::to_string(rc) + " out=" + out.str() +
                    " jsonRc=" + std::to_string(jsonRc) + " jsonOut=" +
                    jsonOut.str() + " noTableRc=" +
                    std::to_string(noTableRc) + " noTableOut=" +
                    noTableOut.str() + " noTableJsonOut=" +
                    noTableJsonOut.str());
        }

        // 132. status 缺表计 0
        {
            const std::string zeroRoot = work + "/status-missing-tables-root";
            const bool wrote =
                writeAll(zeroRoot + "/learning/weights.tsv", weightsBody);
            const auto before = snapshotRoot(zeroRoot);
            std::ostringstream out;
            std::ostringstream err;
            const int rc = runStatus(zeroRoot, true, false, false, out, err);
            const auto after = snapshotRoot(zeroRoot);
            const std::string expectedText =
                "weights=2\nsuppressions=1\nuserdict=0\ntypos=0\n"
                "backups=0\nlatest=-\nlatest_ok=0\n";
            std::ostringstream jsonOut;
            std::ostringstream jsonErr;
            const int jsonRc = runStatus(zeroRoot, true, true, false, jsonOut, jsonErr);
            const auto afterJson = snapshotRoot(zeroRoot);
            const std::string expectedJson =
                "{\"weights\":2,\"suppressions\":1,\"userdict\":0,"
                "\"typos\":0,\"backups\":0,\"latest\":\"-\","
                "\"latest_ok\":false}\n";
            harness.check(
                "status 缺表计零且不建目录",
                wrote && rc == kExitOk && err.str().empty() &&
                    out.str() == expectedText && jsonRc == kExitOk &&
                    jsonErr.str().empty() && jsonOut.str() == expectedJson &&
                    before == after && before == afterJson,
                "rc=" + std::to_string(rc) + " out=" + out.str() +
                    " jsonRc=" + std::to_string(jsonRc) + " jsonOut=" +
                    jsonOut.str() + " wrote=" +
                    (wrote ? "true" : "false") +
                    " same=" + (before == after ? "true" : "false"));
        }
    }

    // 133-136. status --strict 与参数分派
    {
        const std::string root = work + "/status-strict-root";
        const std::string snapWeights =
            std::string(kWeightsHeader) + "\n" +
            "strict\t严格\t0.3000\t3\t2\t2026-01-01T00:00:00\t"
            "2026-01-02T00:00:00\tselect\t0\n";
        const std::string snapUserdict = "# 注释\n严格词\tstrict\n";
        const std::string snapTypos = "strct\t严格\n";
        const std::string code =
            digestOf(snapWeights + snapUserdict + snapTypos).code;
        const std::string snapDir = root + "/learning/backups/" + code;
        const bool fixtureOk =
            writeAll(root + "/learning/weights.tsv", snapWeights) &&
            writeAll(root + "/userdict.txt", snapUserdict) &&
            writeAll(root + "/learning/typos.tsv", snapTypos) &&
            writeAll(snapDir + "/weights.tsv", snapWeights) &&
            writeAll(snapDir + "/userdict.txt", snapUserdict) &&
            writeAll(snapDir + "/typos.tsv", snapTypos);
        const std::string expectedText =
            "weights=1\nsuppressions=0\nuserdict=1\ntypos=1\n"
            "backups=1\nlatest=" + code + "\nlatest_ok=1\n";

        // 133. strict 有效快照退 0 且输出与不带 --strict 逐字节相同
        {
            const auto before = snapshotRoot(root);
            std::ostringstream looseOut;
            std::ostringstream looseErr;
            const int looseRc =
                runStatus(root, true, false, false, looseOut, looseErr);
            std::ostringstream out;
            std::ostringstream err;
            const int rc = runStatus(root, true, false, true, out, err);
            const auto after = snapshotRoot(root);
            harness.check(
                "status --strict 有效快照退 0 且输出不变",
                fixtureOk && looseRc == kExitOk && looseErr.str().empty() &&
                    rc == kExitOk && err.str().empty() &&
                    out.str() == expectedText &&
                    out.str() == looseOut.str() && before == after,
                "rc=" + std::to_string(rc) + " out=" + out.str() +
                    " looseRc=" + std::to_string(looseRc) +
                    " same=" + (before == after ? "true" : "false") +
                    " fixtureOk=" + (fixtureOk ? "true" : "false"));
        }

        // 134. 篡改后 --strict 退 3，输出不变且只读
        {
            std::string tamperedTypos = snapTypos;
            if (!tamperedTypos.empty()) {
                tamperedTypos[0] = tamperedTypos[0] == '\n' ? '!' : '\n';
            }
            const bool tampered =
                writeAll(snapDir + "/typos.tsv", tamperedTypos);
            const auto before = snapshotRoot(root);
            std::ostringstream strictOut;
            std::ostringstream strictErr;
            const int strictRc =
                runStatus(root, true, false, true, strictOut, strictErr);
            std::ostringstream looseOut;
            std::ostringstream looseErr;
            const int looseRc =
                runStatus(root, true, false, false, looseOut, looseErr);
            const std::string expectedTamperedText =
                "weights=1\nsuppressions=0\nuserdict=1\ntypos=1\n"
                "backups=1\nlatest=" + code + "\nlatest_ok=0\n";
            std::ostringstream strictJsonOut;
            std::ostringstream strictJsonErr;
            const int strictJsonRc = runStatus(
                root, true, true, true, strictJsonOut, strictJsonErr);
            std::ostringstream looseJsonOut;
            std::ostringstream looseJsonErr;
            const int looseJsonRc = runStatus(
                root, true, true, false, looseJsonOut, looseJsonErr);
            const std::string expectedTamperedJson =
                "{\"weights\":1,\"suppressions\":0,\"userdict\":1,"
                "\"typos\":1,\"backups\":1,\"latest\":\"" + code +
                "\",\"latest_ok\":false}\n";
            const auto after = snapshotRoot(root);
            harness.check(
                "status --strict 篡改快照退 3 且输出与只读不变",
                fixtureOk && tampered && strictRc == kExitMismatch &&
                    strictErr.str().empty() &&
                    strictOut.str() == expectedTamperedText &&
                    looseRc == kExitOk && looseErr.str().empty() &&
                    looseOut.str() == expectedTamperedText &&
                    strictJsonRc == kExitMismatch &&
                    strictJsonErr.str().empty() &&
                    strictJsonOut.str() == expectedTamperedJson &&
                    looseJsonRc == kExitOk && looseJsonErr.str().empty() &&
                    looseJsonOut.str() == expectedTamperedJson &&
                    before == after,
                "strictRc=" + std::to_string(strictRc) +
                    " strictOut=" + strictOut.str() +
                    " strictJsonRc=" + std::to_string(strictJsonRc) +
                    " strictJsonOut=" + strictJsonOut.str() +
                    " looseRc=" + std::to_string(looseRc) +
                    " same=" + (before == after ? "true" : "false"));
        }

        // 135. 无快照根 --strict 退 3 且不建 backups
        {
            const std::string zeroRoot = work + "/status-strict-root-empty";
            const bool wrote =
                writeAll(zeroRoot + "/learning/weights.tsv", snapWeights);
            const auto before = snapshotRoot(zeroRoot);
            std::ostringstream strictOut;
            std::ostringstream strictErr;
            const int strictRc =
                runStatus(zeroRoot, true, false, true, strictOut, strictErr);
            std::ostringstream looseOut;
            std::ostringstream looseErr;
            const int looseRc =
                runStatus(zeroRoot, true, false, false, looseOut, looseErr);
            const std::string expectedZero =
                "weights=1\nsuppressions=0\nuserdict=0\ntypos=0\n"
                "backups=0\nlatest=-\nlatest_ok=0\n";
            std::error_code backupEc;
            const bool backupsExists = std::filesystem::exists(
                zeroRoot + "/learning/backups", backupEc);
            const auto after = snapshotRoot(zeroRoot);
            harness.check(
                "status --strict 无快照退 3 且不建 backups",
                wrote && strictRc == kExitMismatch &&
                    strictErr.str().empty() &&
                    strictOut.str() == expectedZero && looseRc == kExitOk &&
                    looseErr.str().empty() && looseOut.str() == expectedZero &&
                    !backupsExists && before == after,
                "strictRc=" + std::to_string(strictRc) +
                    " strictOut=" + strictOut.str() +
                    " looseRc=" + std::to_string(looseRc) +
                    " backupsExists=" +
                    (backupsExists ? "true" : "false") +
                    " same=" + (before == after ? "true" : "false"));
        }

        // 136. --strict=1 不识别：退 2 且 stdout 零字节
        {
            std::string exe;
            std::error_code exeEc;
            exe = std::filesystem::read_symlink("/proc/self/exe", exeEc)
                      .string();
            if (exeEc) {
                exe.clear();
            }
            const std::string outPath =
                work + "/status-strict-arg-out.txt";
            const std::string errPath =
                work + "/status-strict-arg-err.txt";
            int sysRc = -1;
            bool sawOut = false;
            std::string capturedOut;
            if (!exe.empty()) {
                const std::string cmd = "'" + exe +
                    "' status --strict=1 --data-dir '" + root + "' > '" +
                    outPath + "' 2> '" + errPath + "'";
                sysRc = std::system(cmd.c_str());
                std::error_code outEc;
                sawOut = std::filesystem::exists(outPath, outEc);
                if (sawOut) {
                    std::ifstream in(outPath, std::ios::binary);
                    capturedOut.assign(
                        std::istreambuf_iterator<char>(in),
                        std::istreambuf_iterator<char>());
                }
            }
            const bool exitOk = sysRc != -1 && WIFEXITED(sysRc) &&
                WEXITSTATUS(sysRc) == kExitUsage;
            harness.check(
                "status --strict=1 退 2 且 stdout 零字节",
                fixtureOk && exitOk && sawOut && capturedOut.empty(),
                "sysRc=" + std::to_string(sysRc) +
                    " sawOut=" + (sawOut ? "true" : "false") +
                    " out=" + capturedOut +
                    " fixtureOk=" + (fixtureOk ? "true" : "false"));
        }
    }

    // 137. backup --keep 文本裁剪只留最近 N 份
    {
        const std::string root = work + "/backup-keep-text-root";
        const std::string backupsDir = root + "/learning/backups";
        const std::string weights =
            std::string(kWeightsHeader) + "\n" + fixtureBody;
        const std::string userdict = "# 注释\n会心\thuixin\n";
        const std::string typos = "\nhuixn\t会心\n";
        const std::string oldWeights = "# old\n";
        const bool wroteTables =
            writeAll(root + "/learning/weights.tsv", weights) &&
            writeAll(root + "/userdict.txt", userdict) &&
            writeAll(root + "/learning/typos.tsv", typos);
        const std::string material =
            readAll(root + "/learning/weights.tsv") +
            readAll(root + "/userdict.txt") +
            readAll(root + "/learning/typos.tsv");
        const std::string code = digestOf(material).code;
        auto pickOld = [&](int n) {
            std::string c = "10000" + std::to_string(n);
            if (c == code) {
                c = "20" + c.substr(2);
            }
            return c;
        };
        const std::string old1 = pickOld(1);
        const std::string old2 = pickOld(2);
        const std::string old3 = pickOld(3);
        const bool wroteOld =
            writeAll(backupsDir + "/" + old1 + "/weights.tsv", oldWeights) &&
            writeAll(backupsDir + "/" + old2 + "/weights.tsv", oldWeights) &&
            writeAll(backupsDir + "/" + old3 + "/weights.tsv", oldWeights);
        const auto base = std::filesystem::file_time_type::clock::now() -
            std::chrono::duration_cast<
                std::filesystem::file_time_type::duration>(
                std::chrono::hours(10));
        std::error_code timeEc;
        std::filesystem::last_write_time(backupsDir + "/" + old1,
                                         base, timeEc);
        std::filesystem::last_write_time(
            backupsDir + "/" + old2, base + std::chrono::hours(1), timeEc);
        std::filesystem::last_write_time(
            backupsDir + "/" + old3, base + std::chrono::hours(2), timeEc);
        const std::string expected = "code=" + code + " files=3 bytes=" +
            std::to_string(material.size()) + "\nkept=2 removed=2\n";
        std::ostringstream out;
        std::ostringstream err;
        const int rc =
            runBackup(root, true, false, false, 2, out, err);
        std::error_code existsEc;
        const bool haveNew =
            std::filesystem::exists(backupsDir + "/" + code, existsEc);
        const bool haveOld3 =
            std::filesystem::exists(backupsDir + "/" + old3, existsEc);
        const bool old1Gone =
            !std::filesystem::exists(backupsDir + "/" + old1, existsEc);
        const bool old2Gone =
            !std::filesystem::exists(backupsDir + "/" + old2, existsEc);
        const bool tablesSame =
            readAll(root + "/learning/weights.tsv") == weights &&
            readAll(root + "/userdict.txt") == userdict &&
            readAll(root + "/learning/typos.tsv") == typos;
        harness.check(
            "backup --keep 文本裁剪只留最近 N 份",
            wroteTables && wroteOld && !timeEc && rc == kExitOk &&
                err.str().empty() && out.str() == expected && haveNew &&
                haveOld3 && old1Gone && old2Gone && tablesSame,
            "rc=" + std::to_string(rc) + " out=" + out.str() +
                " err=" + err.str() +
                " haveNew=" + (haveNew ? "true" : "false") +
                " haveOld3=" + (haveOld3 ? "true" : "false") +
                " oldGone=" +
                std::string(old1Gone && old2Gone ? "true" : "false") +
                " tablesSame=" + (tablesSame ? "true" : "false"));
    }

    // 138. backup --keep json 追加键且 keep=0 输出不变
    {
        const std::string root = work + "/backup-keep-json-root";
        const std::string backupsDir = root + "/learning/backups";
        const std::string weights =
            std::string(kWeightsHeader) + "\n" + fixtureBody;
        const std::string userdict = "# 注释\n会心\thuixin\n";
        const std::string typos = "\nhuixn\t会心\n";
        const std::string oldWeights = "# old\n";
        const bool wroteTables =
            writeAll(root + "/learning/weights.tsv", weights) &&
            writeAll(root + "/userdict.txt", userdict) &&
            writeAll(root + "/learning/typos.tsv", typos);
        const std::string material =
            readAll(root + "/learning/weights.tsv") +
            readAll(root + "/userdict.txt") +
            readAll(root + "/learning/typos.tsv");
        const std::string code = digestOf(material).code;
        auto pickOld = [&](int n) {
            std::string c = "10000" + std::to_string(n);
            if (c == code) {
                c = "20" + c.substr(2);
            }
            return c;
        };
        const std::string old1 = pickOld(1);
        const std::string old2 = pickOld(2);
        const std::string old3 = pickOld(3);
        const bool wroteOld =
            writeAll(backupsDir + "/" + old1 + "/weights.tsv", oldWeights) &&
            writeAll(backupsDir + "/" + old2 + "/weights.tsv", oldWeights) &&
            writeAll(backupsDir + "/" + old3 + "/weights.tsv", oldWeights);
        const auto base = std::filesystem::file_time_type::clock::now() -
            std::chrono::duration_cast<
                std::filesystem::file_time_type::duration>(
                std::chrono::hours(10));
        std::error_code timeEc;
        std::filesystem::last_write_time(backupsDir + "/" + old1,
                                         base, timeEc);
        std::filesystem::last_write_time(
            backupsDir + "/" + old2, base + std::chrono::hours(1), timeEc);
        std::filesystem::last_write_time(
            backupsDir + "/" + old3, base + std::chrono::hours(2), timeEc);
        const std::string baseJson = "{\"code\":\"" + code +
            "\",\"files\":3,\"bytes\":" + std::to_string(material.size()) +
            ",\"path\":\"learning/backups/" + code + "\"";
        const std::string expectedKeep = baseJson +
            ",\"keep\":2,\"kept\":2,\"removed\":2}\n";
        const std::string expectedPlain = baseJson + "}\n";
        std::ostringstream keepOut;
        std::ostringstream keepErr;
        const int keepRc =
            runBackup(root, true, true, false, 2, keepOut, keepErr);
        std::ostringstream plainOut;
        std::ostringstream plainErr;
        const int plainRc =
            runBackup(root, true, true, false, 0, plainOut, plainErr);
        const std::string keepText = keepOut.str();
        const std::string plainText = plainOut.str();
        const std::size_t keepNl = keepText.find('\n');
        const bool keepOneLine = keepNl != std::string::npos &&
            keepNl == keepText.size() - 1;
        const bool plainNoKeep = plainText.find("\"keep\"") ==
                std::string::npos &&
            plainText.find("\"kept\"") == std::string::npos &&
            plainText.find("\"removed\"") == std::string::npos;
        std::error_code existsEc;
        const bool haveNew =
            std::filesystem::exists(backupsDir + "/" + code, existsEc);
        const bool haveOld3 =
            std::filesystem::exists(backupsDir + "/" + old3, existsEc);
        const bool oldGone =
            !std::filesystem::exists(backupsDir + "/" + old1, existsEc) &&
            !std::filesystem::exists(backupsDir + "/" + old2, existsEc);
        harness.check(
            "backup --keep json 追加键且 keep=0 输出不变",
            wroteTables && wroteOld && !timeEc && keepRc == kExitOk &&
                keepErr.str().empty() && keepText == expectedKeep &&
                keepOneLine && plainRc == kExitOk && plainErr.str().empty() &&
                plainText == expectedPlain && plainNoKeep && haveNew &&
                haveOld3 && oldGone,
            "keepRc=" + std::to_string(keepRc) + " keepOut=" + keepText +
                " keepErr=" + keepErr.str() +
                " plainRc=" + std::to_string(plainRc) +
                " plainOut=" + plainText + " plainErr=" + plainErr.str() +
                " plainNoKeep=" + (plainNoKeep ? "true" : "false") +
                " oldGone=" + (oldGone ? "true" : "false"));
    }

    // 139. backup --keep 非法参数退 2 且零字节只读
    {
        const std::string root = work + "/backup-keep-arg-root";
        const bool wrote =
            writeAll(root + "/learning/weights.tsv",
                     std::string(kWeightsHeader) + "\n" + fixtureBody) &&
            writeAll(root + "/userdict.txt", "# 注释\n会心\thuixin\n") &&
            writeAll(root + "/learning/typos.tsv", "\nhuixn\t会心\n");
        std::string exe;
        std::error_code exeEc;
        exe = std::filesystem::read_symlink("/proc/self/exe", exeEc).string();
        if (exeEc) {
            exe.clear();
        }
        const auto before = snapshotRoot(root);
        const std::string argSets[] = {
            "backup --keep 0 --data-dir '" + root + "'",
            "backup --keep=-1 --data-dir '" + root + "'",
            "backup --keep abc --data-dir '" + root + "'",
            "backup --data-dir '" + root + "' --keep",
        };
        bool allOk = wrote && !exe.empty();
        std::string detail;
        for (std::size_t idx = 0; idx < 4; ++idx) {
            const std::string outPath = work + "/backup-keep-arg-out-" +
                std::to_string(idx) + ".txt";
            const std::string errPath = work + "/backup-keep-arg-err-" +
                std::to_string(idx) + ".txt";
            const std::string cmd = "'" + exe + "' " + argSets[idx] +
                " > '" + outPath + "' 2> '" + errPath + "'";
            const int sysRc = std::system(cmd.c_str());
            std::error_code outEc;
            const bool sawOut = std::filesystem::exists(outPath, outEc);
            std::string capturedOut;
            if (sawOut) {
                std::ifstream in(outPath, std::ios::binary);
                capturedOut.assign(
                    std::istreambuf_iterator<char>(in),
                    std::istreambuf_iterator<char>());
            }
            const bool exitOk = sysRc != -1 && WIFEXITED(sysRc) &&
                WEXITSTATUS(sysRc) == kExitUsage;
            const bool ok = exitOk && sawOut && capturedOut.empty();
            allOk = allOk && ok;
            if (!ok) {
                detail += " arg" + std::to_string(idx) + " rc=" +
                    std::to_string(sysRc) + " out=" + capturedOut;
            }
        }
        const auto after = snapshotRoot(root);
        const bool same = before == after;
        std::error_code backupsEc;
        const bool backupsExists =
            std::filesystem::exists(root + "/learning/backups", backupsEc);
        harness.check(
            "backup --keep 非法参数退 2 且零字节只读",
            allOk && same && !backupsExists,
            "allOk=" + std::string(allOk ? "true" : "false") +
                " same=" + (same ? "true" : "false") +
                " backupsExists=" + (backupsExists ? "true" : "false") +
                detail);
    }

    // 140. backup --dry-run --keep 退 2 且不建目录
    {
        const std::string root = work + "/backup-keep-dry-root";
        const bool wrote =
            writeAll(root + "/learning/weights.tsv",
                     std::string(kWeightsHeader) + "\n" + fixtureBody) &&
            writeAll(root + "/userdict.txt", "# 注释\n会心\thuixin\n") &&
            writeAll(root + "/learning/typos.tsv", "\nhuixn\t会心\n");
        std::string exe;
        std::error_code exeEc;
        exe = std::filesystem::read_symlink("/proc/self/exe", exeEc).string();
        if (exeEc) {
            exe.clear();
        }
        const auto before = snapshotRoot(root);
        const std::string outPath = work + "/backup-keep-dry-out.txt";
        const std::string errPath = work + "/backup-keep-dry-err.txt";
        int sysRc = -1;
        bool sawOut = false;
        std::string capturedOut;
        if (!exe.empty()) {
            const std::string cmd = "'" + exe +
                "' backup --dry-run --keep 2 --data-dir '" + root +
                "' > '" + outPath + "' 2> '" + errPath + "'";
            sysRc = std::system(cmd.c_str());
            std::error_code outEc;
            sawOut = std::filesystem::exists(outPath, outEc);
            if (sawOut) {
                std::ifstream in(outPath, std::ios::binary);
                capturedOut.assign(
                    std::istreambuf_iterator<char>(in),
                    std::istreambuf_iterator<char>());
            }
        }
        const bool exitOk = sysRc != -1 && WIFEXITED(sysRc) &&
            WEXITSTATUS(sysRc) == kExitUsage;
        const auto after = snapshotRoot(root);
        const bool same = before == after;
        std::error_code backupsEc;
        const bool backupsExists =
            std::filesystem::exists(root + "/learning/backups", backupsEc);
        harness.check(
            "backup --dry-run --keep 退 2 且不建目录",
            wrote && exitOk && sawOut && capturedOut.empty() && same &&
                !backupsExists,
            "sysRc=" + std::to_string(sysRc) +
                " sawOut=" + (sawOut ? "true" : "false") +
                " out=" + capturedOut + " same=" +
                (same ? "true" : "false") + " backupsExists=" +
                (backupsExists ? "true" : "false"));
    }

    // 141. restore --backup --keep 文本裁剪只留最近 N 份
    {
        const std::string root = work + "/restore-keep-text-root";
        const std::string backupsDir = root + "/learning/backups";
        const std::string snapWeights =
            std::string(kWeightsHeader) + "\n" + fixtureBody;
        const std::string snapUserdict = "# 注释\n会心\thuixin\n";
        const std::string snapTypos = "\nhuixn\t会心\n";
        const std::string snapCode =
            digestOf(snapWeights + snapUserdict + snapTypos).code;
        const std::string liveWeights = "# live keep w\n";
        const std::string liveUserdict = "live-keep-u\n";
        const std::string liveTypos = "live-keep-t\n";
        const std::string backupCode =
            digestOf(liveWeights + liveUserdict + liveTypos).code;
        auto pickOld = [&](const std::string &cand) {
            std::string c = cand;
            if (c == snapCode || c == backupCode) {
                c = "9" + c.substr(1);
            }
            return c;
        };
        const std::string old1 = pickOld("100001");
        const std::string old2 = pickOld("100002");
        const bool fixtureOk =
            writeAll(backupsDir + "/" + snapCode + "/weights.tsv",
                     snapWeights) &&
            writeAll(backupsDir + "/" + snapCode + "/userdict.txt",
                     snapUserdict) &&
            writeAll(backupsDir + "/" + snapCode + "/typos.tsv", snapTypos) &&
            writeAll(backupsDir + "/" + old1 + "/weights.tsv", "# old1\n") &&
            writeAll(backupsDir + "/" + old2 + "/weights.tsv", "# old2\n") &&
            writeAll(backupsDir + "/notes/keep.txt", "keep me\n") &&
            writeAll(root + "/learning/weights.tsv", liveWeights) &&
            writeAll(root + "/userdict.txt", liveUserdict) &&
            writeAll(root + "/learning/typos.tsv", liveTypos);
        const auto base = std::filesystem::file_time_type::clock::now() -
            std::chrono::duration_cast<
                std::filesystem::file_time_type::duration>(
                std::chrono::hours(10));
        std::error_code timeEc;
        std::filesystem::last_write_time(backupsDir + "/" + old1, base,
                                         timeEc);
        std::filesystem::last_write_time(
            backupsDir + "/" + old2, base + std::chrono::hours(1), timeEc);
        std::filesystem::last_write_time(
            backupsDir + "/" + snapCode, base + std::chrono::hours(2), timeEc);
        std::ostringstream out;
        std::ostringstream err;
        const int rc = runRestore(snapCode, root, true, false, false, true,
                                  false, false, out, err, 2);
        const std::string expected = "restored=learning/backups/" + snapCode +
            " files=3 backup=" + backupCode + " kept=2 pruned=2\n";
        std::error_code existsEc;
        const bool haveNew =
            std::filesystem::exists(backupsDir + "/" + backupCode, existsEc);
        const bool haveTarget =
            std::filesystem::exists(backupsDir + "/" + snapCode, existsEc);
        const bool old1Gone =
            !std::filesystem::exists(backupsDir + "/" + old1, existsEc);
        const bool old2Gone =
            !std::filesystem::exists(backupsDir + "/" + old2, existsEc);
        const bool notesKept =
            readAll(backupsDir + "/notes/keep.txt") == "keep me\n";
        std::set<std::string> backupNames;
        std::error_code iterEc;
        std::filesystem::directory_iterator bit(backupsDir, iterEc);
        const std::filesystem::directory_iterator bend;
        while (!iterEc && bit != bend) {
            backupNames.insert(bit->path().filename().string());
            bit.increment(iterEc);
        }
        const std::set<std::string> expectedNames = {backupCode, snapCode,
                                                     "notes"};
        const bool tablesSame =
            readAll(root + "/learning/weights.tsv") == snapWeights &&
            readAll(root + "/userdict.txt") == snapUserdict &&
            readAll(root + "/learning/typos.tsv") == snapTypos;
        harness.check(
            "restore --backup --keep 文本裁剪只留最近 N 份",
            fixtureOk && !timeEc && rc == kExitOk && err.str().empty() &&
                out.str() == expected && haveNew && haveTarget && old1Gone &&
                old2Gone && notesKept && !iterEc &&
                backupNames == expectedNames && tablesSame,
            "rc=" + std::to_string(rc) + " out=" + out.str() +
                " err=" + err.str() +
                " haveNew=" + (haveNew ? "true" : "false") +
                " haveTarget=" + (haveTarget ? "true" : "false") +
                " oldGone=" +
                std::string(old1Gone && old2Gone ? "true" : "false") +
                " notesKept=" + (notesKept ? "true" : "false") +
                " tablesSame=" + (tablesSame ? "true" : "false"));
    }

    // 142. restore --backup --keep json 追加键且 keep=0 输出不变
    {
        const std::string root = work + "/restore-keep-json-root";
        const std::string backupsDir = root + "/learning/backups";
        const std::string snapWeights =
            std::string(kWeightsHeader) + "\n" + fixtureBody;
        const std::string snapUserdict = "# 注释\n会心\thuixin\n";
        const std::string snapTypos = "\nhuixn\t会心\n";
        const std::string snapCode =
            digestOf(snapWeights + snapUserdict + snapTypos).code;
        const std::string liveWeights = "# live json w\n";
        const std::string liveUserdict = "live-json-u\n";
        const std::string liveTypos = "live-json-t\n";
        const std::string backupCode =
            digestOf(liveWeights + liveUserdict + liveTypos).code;
        auto pickOld = [&](const std::string &cand) {
            std::string c = cand;
            if (c == snapCode || c == backupCode) {
                c = "9" + c.substr(1);
            }
            return c;
        };
        const std::string old1 = pickOld("200001");
        const std::string old2 = pickOld("200002");
        const bool fixtureOk =
            writeAll(backupsDir + "/" + snapCode + "/weights.tsv",
                     snapWeights) &&
            writeAll(backupsDir + "/" + snapCode + "/userdict.txt",
                     snapUserdict) &&
            writeAll(backupsDir + "/" + snapCode + "/typos.tsv", snapTypos) &&
            writeAll(backupsDir + "/" + old1 + "/weights.tsv", "# old1\n") &&
            writeAll(backupsDir + "/" + old2 + "/weights.tsv", "# old2\n") &&
            writeAll(root + "/learning/weights.tsv", liveWeights) &&
            writeAll(root + "/userdict.txt", liveUserdict) &&
            writeAll(root + "/learning/typos.tsv", liveTypos);
        const auto base = std::filesystem::file_time_type::clock::now() -
            std::chrono::duration_cast<
                std::filesystem::file_time_type::duration>(
                std::chrono::hours(10));
        std::error_code timeEc;
        std::filesystem::last_write_time(backupsDir + "/" + old1, base,
                                         timeEc);
        std::filesystem::last_write_time(
            backupsDir + "/" + old2, base + std::chrono::hours(1), timeEc);
        std::filesystem::last_write_time(
            backupsDir + "/" + snapCode, base + std::chrono::hours(2), timeEc);
        const std::string expectedKeep = "{\"code\":\"" + snapCode +
            "\",\"files\":3,\"dry_run\":false,\"backup\":\"" + backupCode +
            "\",\"keep\":2,\"kept\":2,\"pruned\":2}\n";
        const std::string expectedPlain = "{\"code\":\"" + snapCode +
            "\",\"files\":3,\"dry_run\":false,\"backup\":\"" + snapCode +
            "\"}\n";
        std::ostringstream keepOut;
        std::ostringstream keepErr;
        const int keepRc = runRestore(snapCode, root, true, false, false,
                                      true, false, true, keepOut, keepErr, 2);
        std::ostringstream plainOut;
        std::ostringstream plainErr;
        const int plainRc = runRestore(snapCode, root, true, false, false,
                                       true, false, true, plainOut, plainErr,
                                       0);
        const std::string keepText = keepOut.str();
        const std::string plainText = plainOut.str();
        const std::size_t keepNl = keepText.find('\n');
        const bool keepOneLine = keepNl != std::string::npos &&
            keepNl == keepText.size() - 1;
        const bool plainNoKeep =
            plainText.find("keep") == std::string::npos &&
            plainText.find("kept") == std::string::npos &&
            plainText.find("pruned") == std::string::npos;
        harness.check(
            "restore --backup --keep json 追加键且 keep=0 输出不变",
            fixtureOk && !timeEc && keepRc == kExitOk &&
                keepErr.str().empty() && keepText == expectedKeep &&
                keepOneLine && plainRc == kExitOk && plainErr.str().empty() &&
                plainText == expectedPlain && plainNoKeep,
            "keepRc=" + std::to_string(keepRc) + " keepOut=" + keepText +
                " keepErr=" + keepErr.str() +
                " plainRc=" + std::to_string(plainRc) +
                " plainOut=" + plainText + " plainErr=" + plainErr.str() +
                " plainNoKeep=" + (plainNoKeep ? "true" : "false"));
    }

    // 143. restore --keep 非法参数退 2 且零字节只读
    {
        const std::string root = work + "/restore-keep-arg-root";
        const std::string backupsDir = root + "/learning/backups";
        const std::string snapWeights =
            std::string(kWeightsHeader) + "\n" + fixtureBody;
        const std::string snapUserdict = "# 注释\n会心\thuixin\n";
        const std::string snapTypos = "\nhuixn\t会心\n";
        const std::string snapCode =
            digestOf(snapWeights + snapUserdict + snapTypos).code;
        const bool fixtureOk =
            writeAll(backupsDir + "/" + snapCode + "/weights.tsv",
                     snapWeights) &&
            writeAll(backupsDir + "/" + snapCode + "/userdict.txt",
                     snapUserdict) &&
            writeAll(backupsDir + "/" + snapCode + "/typos.tsv", snapTypos) &&
            writeAll(root + "/learning/weights.tsv", "# live arg w\n") &&
            writeAll(root + "/userdict.txt", "live-arg-u\n") &&
            writeAll(root + "/learning/typos.tsv", "live-arg-t\n");
        std::string exe;
        std::error_code exeEc;
        exe = std::filesystem::read_symlink("/proc/self/exe", exeEc).string();
        if (exeEc) {
            exe.clear();
        }
        const auto before = snapshotRoot(root);
        const std::string argSets[] = {
            "restore " + snapCode + " --keep 2 --data-dir '" + root + "'",
            "restore --latest --backup --keep 0 --data-dir '" + root + "'",
            "restore --latest --backup --keep=-1 --data-dir '" + root + "'",
            "restore --latest --backup --keep abc --data-dir '" + root + "'",
            "restore --latest --backup --data-dir '" + root + "' --keep",
            "restore --latest --backup --dry-run --keep 2 --data-dir '" +
                root + "'",
        };
        bool allOk = fixtureOk && !exe.empty();
        std::string detail;
        for (std::size_t idx = 0; idx < 6; ++idx) {
            const std::string outPath = work + "/restore-keep-arg-out-" +
                std::to_string(idx) + ".txt";
            const std::string errPath = work + "/restore-keep-arg-err-" +
                std::to_string(idx) + ".txt";
            const std::string cmd = "'" + exe + "' " + argSets[idx] +
                " > '" + outPath + "' 2> '" + errPath + "'";
            const int sysRc = std::system(cmd.c_str());
            std::error_code outEc;
            const bool sawOut = std::filesystem::exists(outPath, outEc);
            std::string capturedOut;
            if (sawOut) {
                std::ifstream in(outPath, std::ios::binary);
                capturedOut.assign(
                    std::istreambuf_iterator<char>(in),
                    std::istreambuf_iterator<char>());
            }
            const bool exitOk = sysRc != -1 && WIFEXITED(sysRc) &&
                WEXITSTATUS(sysRc) == kExitUsage;
            const bool ok = exitOk && sawOut && capturedOut.empty();
            allOk = allOk && ok;
            if (!ok) {
                detail += " arg" + std::to_string(idx) + " rc=" +
                    std::to_string(sysRc) + " out=" + capturedOut;
            }
        }
        const auto after = snapshotRoot(root);
        const bool same = before == after;
        harness.check(
            "restore --keep 非法参数退 2 且零字节只读",
            allOk && same,
            "allOk=" + std::string(allOk ? "true" : "false") +
                " same=" + (same ? "true" : "false") + detail);
    }

    // 144. restore --latest --backup --keep 1 与 --exact 组合
    {
        const std::string root = work + "/restore-keep-one-root";
        const std::string backupsDir = root + "/learning/backups";
        const std::string snapWeights =
            std::string(kWeightsHeader) + "\n" + fixtureBody;
        const std::string snapUserdict = "# 注释\n会心\thuixin\n";
        const std::string snapTypos = "\nhuixn\t会心\n";
        const std::string snapCode =
            digestOf(snapWeights + snapUserdict + snapTypos).code;
        const std::string liveWeights = "# live one w\n";
        const std::string liveUserdict = "live-one-u\n";
        const std::string liveTypos = "live-one-t\n";
        const std::string backupCode =
            digestOf(liveWeights + liveUserdict + liveTypos).code;
        auto pickOld = [&](const std::string &cand) {
            std::string c = cand;
            if (c == snapCode || c == backupCode) {
                c = "9" + c.substr(1);
            }
            return c;
        };
        const std::string old1 = pickOld("300001");
        const std::string old2 = pickOld("300002");
        const bool fixtureOk =
            writeAll(backupsDir + "/" + snapCode + "/weights.tsv",
                     snapWeights) &&
            writeAll(backupsDir + "/" + snapCode + "/userdict.txt",
                     snapUserdict) &&
            writeAll(backupsDir + "/" + snapCode + "/typos.tsv", snapTypos) &&
            writeAll(backupsDir + "/" + old1 + "/weights.tsv", "# old1\n") &&
            writeAll(backupsDir + "/" + old2 + "/weights.tsv", "# old2\n") &&
            writeAll(root + "/learning/weights.tsv", liveWeights) &&
            writeAll(root + "/userdict.txt", liveUserdict) &&
            writeAll(root + "/learning/typos.tsv", liveTypos);
        const auto base = std::filesystem::file_time_type::clock::now() -
            std::chrono::duration_cast<
                std::filesystem::file_time_type::duration>(
                std::chrono::hours(10));
        std::error_code timeEc;
        std::filesystem::last_write_time(backupsDir + "/" + old1, base,
                                         timeEc);
        std::filesystem::last_write_time(
            backupsDir + "/" + old2, base + std::chrono::hours(1), timeEc);
        std::filesystem::last_write_time(
            backupsDir + "/" + snapCode, base + std::chrono::hours(2), timeEc);
        std::ostringstream oneOut;
        std::ostringstream oneErr;
        const int oneRc = runRestoreLatest(root, true, false, false, true,
                                           false, false, oneOut, oneErr, 1);
        const std::string oneExpected = "restored=learning/backups/" +
            snapCode + " files=3 backup=" + backupCode +
            " kept=1 pruned=3\n";
        std::set<std::string> oneNames;
        std::error_code iterEc;
        std::filesystem::directory_iterator bit(backupsDir, iterEc);
        const std::filesystem::directory_iterator bend;
        while (!iterEc && bit != bend) {
            oneNames.insert(bit->path().filename().string());
            bit.increment(iterEc);
        }
        const std::set<std::string> oneExpectedNames = {backupCode};
        const bool oneTables =
            readAll(root + "/learning/weights.tsv") == snapWeights &&
            readAll(root + "/userdict.txt") == snapUserdict &&
            readAll(root + "/learning/typos.tsv") == snapTypos;
        const bool oneOk = fixtureOk && !timeEc && oneRc == kExitOk &&
            oneErr.str().empty() && oneOut.str() == oneExpected &&
            !iterEc && oneNames == oneExpectedNames && oneTables;
        // --exact 与 --keep 并用：快照缺 typos，删除多余表 removed=1；
        // 文本与 JSON 各对一份独立根验证 removed 与 kept/pruned 并存。
        auto setupExact = [&](const std::string &exactRoot,
                              std::string &outSnapCode,
                              std::string &outBackupCode,
                              std::string &outSnapWeights,
                              std::string &outSnapUserdict) {
            const std::string dir = exactRoot + "/learning/backups";
            outSnapWeights = std::string(kWeightsHeader) + "\n" + fixtureBody;
            outSnapUserdict = "# 注释\n会心\thuixin\n";
            outSnapCode =
                digestOf(outSnapWeights + outSnapUserdict).code;
            const std::string ew = "# live exact w\n";
            const std::string eu = "live-exact-u\n";
            const std::string et = "live-exact-t\n";
            outBackupCode = digestOf(ew + eu + et).code;
            auto pick = [&](const std::string &cand) {
                std::string c = cand;
                if (c == outSnapCode || c == outBackupCode) {
                    c = "9" + c.substr(1);
                }
                return c;
            };
            const std::string eo1 = pick("400001");
            const std::string eo2 = pick("400002");
            const bool wrote =
                writeAll(dir + "/" + outSnapCode + "/weights.tsv",
                         outSnapWeights) &&
                writeAll(dir + "/" + outSnapCode + "/userdict.txt",
                         outSnapUserdict) &&
                writeAll(dir + "/" + eo1 + "/weights.tsv", "# old1\n") &&
                writeAll(dir + "/" + eo2 + "/weights.tsv", "# old2\n") &&
                writeAll(exactRoot + "/learning/weights.tsv", ew) &&
                writeAll(exactRoot + "/userdict.txt", eu) &&
                writeAll(exactRoot + "/learning/typos.tsv", et);
            const auto b = std::filesystem::file_time_type::clock::now() -
                std::chrono::duration_cast<
                    std::filesystem::file_time_type::duration>(
                    std::chrono::hours(10));
            std::error_code ec2;
            std::filesystem::last_write_time(dir + "/" + eo1, b, ec2);
            std::filesystem::last_write_time(
                dir + "/" + eo2, b + std::chrono::hours(1), ec2);
            std::filesystem::last_write_time(
                dir + "/" + outSnapCode, b + std::chrono::hours(2), ec2);
            return wrote && !ec2;
        };
        const std::string exactTextRoot = work + "/restore-exact-keep-text";
        std::string exSnap;
        std::string exBackup;
        std::string exWeights;
        std::string exUserdict;
        const bool exTextFixture = setupExact(
            exactTextRoot, exSnap, exBackup, exWeights, exUserdict);
        std::ostringstream exTextOut;
        std::ostringstream exTextErr;
        const int exTextRc = runRestore(exSnap, exactTextRoot, true, false,
                                        false, true, true, false, exTextOut,
                                        exTextErr, 2);
        const std::string exText = exTextOut.str();
        const std::string exTextExpected = "restored=learning/backups/" +
            exSnap + " files=2 backup=" + exBackup +
            " removed=1 kept=2 pruned=2\n";
        const bool exTextOk = exTextRc == kExitOk && exTextErr.str().empty() &&
            exText == exTextExpected &&
            exText.find("removed=1") != std::string::npos &&
            exText.find("kept=2") != std::string::npos &&
            exText.find("pruned=2") != std::string::npos;
        const std::string exactJsonRoot = work + "/restore-exact-keep-json";
        std::string ejSnap;
        std::string ejBackup;
        std::string ejWeights;
        std::string ejUserdict;
        const bool exJsonFixture = setupExact(
            exactJsonRoot, ejSnap, ejBackup, ejWeights, ejUserdict);
        std::ostringstream exJsonOut;
        std::ostringstream exJsonErr;
        const int exJsonRc = runRestore(ejSnap, exactJsonRoot, true, false,
                                        false, true, true, true, exJsonOut,
                                        exJsonErr, 2);
        const std::string exJson = exJsonOut.str();
        const std::string exJsonExpected = "{\"code\":\"" + ejSnap +
            "\",\"files\":2,\"dry_run\":false,\"backup\":\"" + ejBackup +
            "\",\"removed\":1,\"keep\":2,\"kept\":2,\"pruned\":2}\n";
        const bool exJsonOk = exJsonRc == kExitOk &&
            exJsonErr.str().empty() && exJson == exJsonExpected &&
            exJson.find("\"removed\":1") != std::string::npos &&
            exJson.find("\"pruned\":2") != std::string::npos;
        harness.check(
            "restore --latest --backup --keep 1 与 --exact --keep 2",
            oneOk && exTextFixture && exJsonFixture && exTextOk && exJsonOk,
            "oneRc=" + std::to_string(oneRc) + " oneOut=" + oneOut.str() +
                " oneErr=" + oneErr.str() +
                " exTextRc=" + std::to_string(exTextRc) +
                " exText=" + exText + " exTextErr=" + exTextErr.str() +
                " exJsonRc=" + std::to_string(exJsonRc) +
                " exJson=" + exJson + " exJsonErr=" + exJsonErr.str() +
                " oneOk=" + (oneOk ? "true" : "false") +
                " exTextOk=" + (exTextOk ? "true" : "false") +
                " exJsonOk=" + (exJsonOk ? "true" : "false"));
    }

    // 145. pull --backup --keep 文本裁剪只留最近 N 份
    {
        const std::string row =
            "pkrow\t裁剪\t0.5000\t3\t2\t2026-01-01T00:00:00\t"
            "2026-01-02T00:00:00\tselect\t0\n";
        const std::string exportContent =
            std::string(kWeightsHeader) + "\n" + row;
        const std::string exportPath = work + "/pull-keep-export.txt";
        const std::string exportCode = digestOf(exportContent).code;
        const bool wroteExport = writeAll(exportPath, exportContent);
        const std::string liveWeights = "# live b232 w\n";
        const std::string liveUserdict = "b232u\t现行词\n";
        const std::string liveTypos = "b232t\t现行错\n";
        auto pickOld = [&](int n) {
            std::string c = "50000" + std::to_string(n);
            if (c == exportCode) {
                c = "90" + c.substr(2);
            }
            return c;
        };
        const std::string old1 = pickOld(1);
        const std::string old2 = pickOld(2);
        const std::string old3 = pickOld(3);
        auto setupRoot = [&](const std::string &root) {
            const std::string backupsDir = root + "/learning/backups";
            const bool wrote =
                writeAll(root + "/learning/weights.tsv", liveWeights) &&
                writeAll(root + "/userdict.txt", liveUserdict) &&
                writeAll(root + "/learning/typos.tsv", liveTypos) &&
                writeAll(backupsDir + "/" + old1 + "/weights.tsv",
                         "# old1\n") &&
                writeAll(backupsDir + "/" + old2 + "/weights.tsv",
                         "# old2\n") &&
                writeAll(backupsDir + "/" + old3 + "/weights.tsv",
                         "# old3\n") &&
                writeAll(backupsDir + "/notes/keep.txt", "keep me\n");
            const auto base = std::filesystem::file_time_type::clock::now() -
                std::chrono::duration_cast<
                    std::filesystem::file_time_type::duration>(
                    std::chrono::hours(10));
            std::error_code timeEc;
            std::filesystem::last_write_time(backupsDir + "/" + old1, base,
                                             timeEc);
            std::filesystem::last_write_time(
                backupsDir + "/" + old2, base + std::chrono::hours(1),
                timeEc);
            std::filesystem::last_write_time(
                backupsDir + "/" + old3, base + std::chrono::hours(2),
                timeEc);
            return wrote && !timeEc;
        };
        const std::string root = work + "/pull-keep-text-root";
        const std::string baseRoot = work + "/pull-keep-text-base-root";
        const bool fixtureOk =
            wroteExport && setupRoot(root) && setupRoot(baseRoot);
        std::ostringstream out;
        std::ostringstream err;
        const int rc = runPull(exportPath, exportCode, root, true, true, false,
                               out, err, 2);
        std::ostringstream baseOut;
        std::ostringstream baseErr;
        const int baseRc = runPull(exportPath, exportCode, baseRoot, true,
                                   true, false, baseOut, baseErr, 0);
        const std::string text = out.str();
        const auto lines = splitLines(text);
        const auto baseLines = splitLines(baseOut.str());
        const std::string backupsDir = root + "/learning/backups";
        std::set<std::string> names;
        std::error_code iterEc;
        std::filesystem::directory_iterator it(backupsDir, iterEc);
        const std::filesystem::directory_iterator end;
        while (!iterEc && it != end) {
            names.insert(it->path().filename().string());
            it.increment(iterEc);
        }
        const std::set<std::string> expectedNames = {exportCode, old3,
                                                     "notes"};
        const bool weightsMerged =
            readAll(root + "/learning/weights.tsv").find("pkrow\t裁剪\t") !=
            std::string::npos;
        const bool oldGone =
            !std::filesystem::exists(backupsDir + "/" + old1) &&
            !std::filesystem::exists(backupsDir + "/" + old2);
        harness.check(
            "pull --backup --keep 文本裁剪只留最近 N 份",
            fixtureOk && rc == kExitOk && err.str().empty() &&
                baseRc == kExitOk && baseErr.str().empty() &&
                baseLines.size() == 2 && lines.size() == 2 &&
                lines[0] == baseLines[0] &&
                lines[1] == "backup=learning/backups/" + exportCode +
                    " kept=2 pruned=2" &&
                text.back() == '\n' && !iterEc && names == expectedNames &&
                oldGone && weightsMerged &&
                readAll(backupsDir + "/notes/keep.txt") == "keep me\n",
            "rc=" + std::to_string(rc) + " out=" + text +
                " err=" + err.str() + " baseOut=" + baseOut.str() +
                " baseErr=" + baseErr.str() +
                " oldGone=" + (oldGone ? "true" : "false") +
                " weightsMerged=" + (weightsMerged ? "true" : "false"));
    }

    // 146. pull --backup --keep json 追加键且 keep=0 输出不变
    {
        const std::string row =
            "pjrow\t裁剪json\t0.5000\t3\t2\t2026-01-01T00:00:00\t"
            "2026-01-02T00:00:00\tselect\t0\n";
        const std::string exportContent =
            std::string(kWeightsHeader) + "\n" + row;
        const std::string exportPath = work + "/pull-keep-json-export.txt";
        const std::string exportCode = digestOf(exportContent).code;
        const bool wroteExport = writeAll(exportPath, exportContent);
        const std::string liveWeights = "# live b232 json w\n";
        const std::string liveUserdict = "b232ju\t现行词\n";
        const std::string liveTypos = "b232jt\t现行错\n";
        auto pickOld = [&](int n) {
            std::string c = "52000" + std::to_string(n);
            if (c == exportCode) {
                c = "92" + c.substr(2);
            }
            return c;
        };
        const std::string old1 = pickOld(1);
        const std::string old2 = pickOld(2);
        const std::string old3 = pickOld(3);
        const std::string root = work + "/pull-keep-json-root";
        const std::string backupsDir = root + "/learning/backups";
        const bool fixtureOk =
            wroteExport &&
            writeAll(root + "/learning/weights.tsv", liveWeights) &&
            writeAll(root + "/userdict.txt", liveUserdict) &&
            writeAll(root + "/learning/typos.tsv", liveTypos) &&
            writeAll(backupsDir + "/" + old1 + "/weights.tsv", "# old1\n") &&
            writeAll(backupsDir + "/" + old2 + "/weights.tsv", "# old2\n") &&
            writeAll(backupsDir + "/" + old3 + "/weights.tsv", "# old3\n");
        const auto base = std::filesystem::file_time_type::clock::now() -
            std::chrono::duration_cast<
                std::filesystem::file_time_type::duration>(
                std::chrono::hours(10));
        std::error_code timeEc;
        std::filesystem::last_write_time(backupsDir + "/" + old1, base,
                                         timeEc);
        std::filesystem::last_write_time(
            backupsDir + "/" + old2, base + std::chrono::hours(1), timeEc);
        std::filesystem::last_write_time(
            backupsDir + "/" + old3, base + std::chrono::hours(2), timeEc);
        std::ostringstream plainOut;
        std::ostringstream plainErr;
        const int plainRc = runPull(exportPath, exportCode, root, true, true,
                                    true, plainOut, plainErr, 0);
        const std::string expectedPlain = "{\"added\":1,\"merged\":0,"
            "\"bad\":0,\"backup\":\"learning/backups/" + exportCode + "\"}\n";
        const std::string plainText = plainOut.str();
        const bool plainNoKeep =
            plainText.find("keep") == std::string::npos &&
            plainText.find("kept") == std::string::npos &&
            plainText.find("pruned") == std::string::npos;
        std::ostringstream keepOut;
        std::ostringstream keepErr;
        const int keepRc = runPull(exportPath, exportCode, root, true, true,
                                   true, keepOut, keepErr, 2);
        const std::string keepText = keepOut.str();
        const bool keepOneLine = !keepText.empty() &&
            keepText.find('\n') == keepText.size() - 1;
        const std::size_t aPos = keepText.find("\"added\":");
        const std::size_t mPos = keepText.find("\"merged\":");
        const std::size_t bPos = keepText.find("\"bad\":");
        const std::size_t backupPos =
            keepText.find("\"backup\":\"learning/backups/");
        const std::string keepSuffix = "\"backup\":\"learning/backups/" +
            exportCode + "\",\"keep\":2,\"kept\":2,\"pruned\":2}\n";
        const bool keepOrdered = aPos != std::string::npos &&
            mPos != std::string::npos && bPos != std::string::npos &&
            backupPos != std::string::npos && aPos < mPos && mPos < bPos &&
            bPos < backupPos &&
            keepText.rfind(keepSuffix) == keepText.size() - keepSuffix.size();
        harness.check(
            "pull --backup --keep json 追加键且 keep=0 输出不变",
            fixtureOk && !timeEc && plainRc == kExitOk &&
                plainErr.str().empty() && plainText == expectedPlain &&
                plainNoKeep && keepRc == kExitOk && keepErr.str().empty() &&
                keepOneLine && keepOrdered,
            "plainRc=" + std::to_string(plainRc) + " plain=" + plainText +
                " plainErr=" + plainErr.str() +
                " keepRc=" + std::to_string(keepRc) + " keep=" + keepText +
                " keepErr=" + keepErr.str() +
                " keepOrdered=" + (keepOrdered ? "true" : "false") +
                " plainNoKeep=" + (plainNoKeep ? "true" : "false"));
    }

    // 147. pull --keep 非法参数退 2 且零字节只读
    {
        const std::string root = work + "/pull-keep-arg-root";
        const std::string snapCode = "510001";
        const bool fixtureOk =
            writeAll(root + "/learning/weights.tsv", "# live arg b232 w\n") &&
            writeAll(root + "/userdict.txt", "b232au\t现行词\n") &&
            writeAll(root + "/learning/typos.tsv", "b232at\t现行错\n") &&
            writeAll(root + "/learning/backups/" + snapCode + "/weights.tsv",
                     "# snap b232\n");
        auto backupDirs = [&]() {
            std::set<std::string> names;
            std::error_code dirEc;
            std::filesystem::directory_iterator it(
                root + "/learning/backups", dirEc);
            const std::filesystem::directory_iterator end;
            while (!dirEc && it != end) {
                names.insert(it->path().filename().string());
                it.increment(dirEc);
            }
            return names;
        };
        const auto before = snapshotRoot(root);
        const auto dirsBefore = backupDirs();
        const std::vector<std::vector<std::string>> argSets = {
            {exportFile, "--code", pairingCode, "--keep", "2", "--data-dir",
             root},
            {exportFile, "--code", pairingCode, "--backup", "--keep", "0",
             "--data-dir", root},
            {exportFile, "--code", pairingCode, "--backup", "--keep=-1",
             "--data-dir", root},
            {exportFile, "--code", pairingCode, "--backup", "--keep", "abc",
             "--data-dir", root},
            {exportFile, "--code", pairingCode, "--backup", "--data-dir", root,
             "--keep"},
            {"--from-backup", "latest", "--keep", "2", "--data-dir", root},
        };
        bool allOk = fixtureOk;
        std::string detail;
        for (std::size_t idx = 0; idx < argSets.size(); ++idx) {
            std::ostringstream badOut;
            std::ostringstream badErr;
            const int badRc = runPullCommand(argSets[idx], badOut, badErr);
            if (badRc != kExitUsage || !badOut.str().empty() ||
                badErr.str().empty()) {
                allOk = false;
                detail += " idx" + std::to_string(idx) + " rc=" +
                    std::to_string(badRc) + " out=" + badOut.str();
            }
        }
        const auto after = snapshotRoot(root);
        const bool sameTree = before == after;
        const auto dirsAfter = backupDirs();
        const bool sameDirs =
            dirsBefore == dirsAfter && !dirsBefore.empty();
        const bool tablesSame =
            readAll(root + "/learning/weights.tsv") == "# live arg b232 w\n" &&
            readAll(root + "/userdict.txt") == "b232au\t现行词\n" &&
            readAll(root + "/learning/typos.tsv") == "b232at\t现行错\n";
        harness.check(
            "pull --keep 非法参数退 2 且零字节只读",
            allOk && sameTree && sameDirs && tablesSame,
            "allOk=" + std::string(allOk ? "true" : "false") +
                " sameTree=" + (sameTree ? "true" : "false") +
                " sameDirs=" + (sameDirs ? "true" : "false") +
                " tablesSame=" + (tablesSame ? "true" : "false") + detail);
    }

    // 148. pull --from-backup --backup --keep 文本与 JSON 裁剪
    {
        const std::string snapRow =
            "psnap\t快照\t0.4000\t2\t1\t2026-01-01T00:00:00\t"
            "2026-01-02T00:00:00\tselect\t0\n";
        const std::string snapWeights =
            std::string(kWeightsHeader) + "\n" + snapRow;
        const std::string liveWeights = "# live b232 snap w\n";
        const std::string liveUserdict = "b232su\t现行词\n";
        const std::string liveTypos = "b232st\t现行错\n";
        const std::string newCode =
            digestOf(liveWeights + liveUserdict + liveTypos).code;
        auto pickOld = [&](int n) {
            std::string c = "61000" + std::to_string(n);
            if (c == newCode) {
                c = "94" + c.substr(2);
            }
            return c;
        };
        const std::string sourceCode = pickOld(1);
        const std::string old2 = pickOld(2);
        const std::string old3 = pickOld(3);
        const std::string old4 = pickOld(4);
        auto setupRoot = [&](const std::string &root) {
            const std::string backupsDir = root + "/learning/backups";
            const bool wrote =
                writeAll(root + "/learning/weights.tsv", liveWeights) &&
                writeAll(root + "/userdict.txt", liveUserdict) &&
                writeAll(root + "/learning/typos.tsv", liveTypos) &&
                writeAll(backupsDir + "/" + sourceCode + "/weights.tsv",
                         snapWeights) &&
                writeAll(backupsDir + "/" + old2 + "/weights.tsv",
                         "# old2\n") &&
                writeAll(backupsDir + "/" + old3 + "/weights.tsv",
                         "# old3\n") &&
                writeAll(backupsDir + "/" + old4 + "/weights.tsv",
                         "# old4\n");
            const auto base = std::filesystem::file_time_type::clock::now() -
                std::chrono::duration_cast<
                    std::filesystem::file_time_type::duration>(
                    std::chrono::hours(10));
            std::error_code timeEc;
            std::filesystem::last_write_time(backupsDir + "/" + old2, base,
                                             timeEc);
            std::filesystem::last_write_time(
                backupsDir + "/" + old3, base + std::chrono::hours(1),
                timeEc);
            std::filesystem::last_write_time(
                backupsDir + "/" + old4, base + std::chrono::hours(2),
                timeEc);
            std::filesystem::last_write_time(
                backupsDir + "/" + sourceCode, base + std::chrono::hours(3),
                timeEc);
            return wrote && !timeEc;
        };
        const std::string textRoot = work + "/pull-backup-keep-text-root";
        const bool textFixture = setupRoot(textRoot);
        std::ostringstream out;
        std::ostringstream err;
        const int rc = runPullFromBackup(sourceCode, textRoot, true, true,
                                         false, false, out, err, 1);
        const std::string text = out.str();
        const auto lines = splitLines(text);
        std::set<std::string> names;
        std::error_code iterEc;
        std::filesystem::directory_iterator it(
            textRoot + "/learning/backups", iterEc);
        const std::filesystem::directory_iterator end;
        while (!iterEc && it != end) {
            names.insert(it->path().filename().string());
            it.increment(iterEc);
        }
        const bool merged =
            readAll(textRoot + "/learning/weights.tsv").find(
                "psnap\t快照\t") != std::string::npos;
        const bool textOk = rc == kExitOk && err.str().empty() &&
            lines.size() == 2 &&
            lines[0] == "added=1 merged=0 bad=0" &&
            lines[1] == "backup=learning/backups/" + newCode +
                " kept=1 pruned=4" &&
            text.back() == '\n' &&
            names == std::set<std::string>{newCode} && merged;
        const std::string jsonRoot = work + "/pull-backup-keep-json-root";
        const bool jsonFixture = setupRoot(jsonRoot);
        std::ostringstream jsonOut;
        std::ostringstream jsonErr;
        const int jsonRc = runPullFromBackup(sourceCode, jsonRoot, true, true,
                                             false, true, jsonOut, jsonErr, 2);
        const std::string jsonText = jsonOut.str();
        const std::string expectedJson =
            "{\"added\":1,\"merged\":0,\"bad\":0,\"backup\":"
            "\"learning/backups/" + newCode +
            "\",\"keep\":2,\"kept\":2,\"pruned\":3}\n";
        const bool jsonOneLine = !jsonText.empty() &&
            jsonText.find('\n') == jsonText.size() - 1;
        const bool jsonOk = jsonRc == kExitOk && jsonErr.str().empty() &&
            jsonText == expectedJson && jsonOneLine;
        harness.check(
            "pull --from-backup --backup --keep 文本与 JSON 裁剪",
            textFixture && jsonFixture && textOk && jsonOk,
            "rc=" + std::to_string(rc) + " text=" + text +
                " err=" + err.str() + " jsonRc=" + std::to_string(jsonRc) +
                " json=" + jsonText + " jsonErr=" + jsonErr.str() +
                " merged=" + (merged ? "true" : "false") +
                " textOk=" + (textOk ? "true" : "false") +
                " jsonOk=" + (jsonOk ? "true" : "false"));
    }

    // 149. unbundle --backup --keep 文本裁剪只留最近 N 份
    {
        const std::string srcRoot = work + "/unbundle-keep-src-root";
        const std::string exportPath = work + "/unbundle-keep-export.txt";
        const bool srcOk =
            writeAll(srcRoot + "/learning/weights.tsv",
                     std::string(kWeightsHeader) + "\n"
                     "ukw\t导出权\t0.5000\t3\t2\t2026-01-01T00:00:00\t"
                     "2026-01-02T00:00:00\tselect\t0\n") &&
            writeAll(srcRoot + "/userdict.txt", "uku\t导出词\n") &&
            writeAll(srcRoot + "/learning/typos.tsv", "ukt\t导出错\n");
        std::ostringstream bundleOut;
        std::ostringstream bundleErr;
        const int bundleRc = runBundle(exportPath, srcRoot, true, false,
                                       bundleOut, bundleErr);
        const std::string exportCode = digestOf(readAll(exportPath)).code;
        const std::string liveWeights = "# live b233 w\n";
        const std::string liveUserdict = "b233u\t现行词\n";
        const std::string liveTypos = "b233t\t现行错\n";
        auto pickOld = [&](int n) {
            std::string c = "73000" + std::to_string(n);
            if (c == exportCode) {
                c = "93" + c.substr(2);
            }
            return c;
        };
        const std::string old1 = pickOld(1);
        const std::string old2 = pickOld(2);
        const std::string old3 = pickOld(3);
        auto setupRoot = [&](const std::string &root) {
            const std::string backupsDir = root + "/learning/backups";
            const bool wrote =
                writeAll(root + "/learning/weights.tsv", liveWeights) &&
                writeAll(root + "/userdict.txt", liveUserdict) &&
                writeAll(root + "/learning/typos.tsv", liveTypos) &&
                writeAll(backupsDir + "/" + old1 + "/weights.tsv",
                         "# old1\n") &&
                writeAll(backupsDir + "/" + old2 + "/weights.tsv",
                         "# old2\n") &&
                writeAll(backupsDir + "/" + old3 + "/weights.tsv",
                         "# old3\n") &&
                writeAll(backupsDir + "/notes/keep.txt", "keep me\n");
            const auto base = std::filesystem::file_time_type::clock::now() -
                std::chrono::duration_cast<
                    std::filesystem::file_time_type::duration>(
                    std::chrono::hours(10));
            std::error_code timeEc;
            std::filesystem::last_write_time(backupsDir + "/" + old1, base,
                                             timeEc);
            std::filesystem::last_write_time(
                backupsDir + "/" + old2, base + std::chrono::hours(1),
                timeEc);
            std::filesystem::last_write_time(
                backupsDir + "/" + old3, base + std::chrono::hours(2),
                timeEc);
            return wrote && !timeEc;
        };
        const std::string root = work + "/unbundle-keep-text-root";
        const std::string baseRoot = work + "/unbundle-keep-text-base-root";
        const bool fixtureOk =
            srcOk && bundleRc == kExitOk && bundleErr.str().empty() &&
            setupRoot(root) && setupRoot(baseRoot);
        std::ostringstream out;
        std::ostringstream err;
        const int rc = runUnbundle(exportPath, exportCode, root, true, true,
                                   false, out, err, 2);
        std::ostringstream baseOut;
        std::ostringstream baseErr;
        const int baseRc = runUnbundle(exportPath, exportCode, baseRoot, true,
                                       true, false, baseOut, baseErr, 0);
        const std::string text = out.str();
        const auto lines = splitLines(text);
        const auto baseLines = splitLines(baseOut.str());
        const std::string backupsDir = root + "/learning/backups";
        std::set<std::string> names;
        std::error_code iterEc;
        std::filesystem::directory_iterator it(backupsDir, iterEc);
        const std::filesystem::directory_iterator end;
        while (!iterEc && it != end) {
            names.insert(it->path().filename().string());
            it.increment(iterEc);
        }
        const std::set<std::string> expectedNames = {exportCode, old3,
                                                     "notes"};
        const bool tablesMerged =
            readAll(root + "/learning/weights.tsv").find("ukw\t导出权\t") !=
                std::string::npos &&
            readAll(root + "/userdict.txt").find("uku\t导出词\n") !=
                std::string::npos &&
            readAll(root + "/learning/typos.tsv").find("ukt\t导出错\n") !=
                std::string::npos;
        const bool oldGone =
            !std::filesystem::exists(backupsDir + "/" + old1) &&
            !std::filesystem::exists(backupsDir + "/" + old2);
        harness.check(
            "unbundle --backup --keep 文本裁剪只留最近 N 份",
            fixtureOk && rc == kExitOk && err.str().empty() &&
                baseRc == kExitOk && baseErr.str().empty() &&
                baseLines.size() == 2 && lines.size() == 2 &&
                lines[0] == baseLines[0] &&
                lines[1] == "backup=learning/backups/" + exportCode +
                    " kept=2 pruned=2" &&
                text.back() == '\n' && !iterEc && names == expectedNames &&
                oldGone && tablesMerged &&
                readAll(backupsDir + "/notes/keep.txt") == "keep me\n",
            "rc=" + std::to_string(rc) + " out=" + text +
                " err=" + err.str() + " baseOut=" + baseOut.str() +
                " baseErr=" + baseErr.str() +
                " oldGone=" + (oldGone ? "true" : "false") +
                " tablesMerged=" + (tablesMerged ? "true" : "false"));
    }

    // 150. unbundle --backup --keep json 追加键且 keep=0 输出不变
    {
        const std::string srcRoot = work + "/unbundle-keep-json-src-root";
        const std::string exportPath = work + "/unbundle-keep-json-export.txt";
        const bool srcOk =
            writeAll(srcRoot + "/learning/weights.tsv",
                     std::string(kWeightsHeader) + "\n"
                     "ujw\t导出json权\t0.5000\t3\t2\t2026-01-01T00:00:00\t"
                     "2026-01-02T00:00:00\tselect\t0\n") &&
            writeAll(srcRoot + "/userdict.txt", "uju\t导出json词\n") &&
            writeAll(srcRoot + "/learning/typos.tsv", "ujt\t导出json错\n");
        std::ostringstream bundleOut;
        std::ostringstream bundleErr;
        const int bundleRc = runBundle(exportPath, srcRoot, true, false,
                                       bundleOut, bundleErr);
        const std::string exportCode = digestOf(readAll(exportPath)).code;
        const std::string liveWeights = "# live b233 json w\n";
        const std::string liveUserdict = "b233ju\t现行词\n";
        const std::string liveTypos = "b233jt\t现行错\n";
        auto pickOld = [&](int n) {
            std::string c = "74000" + std::to_string(n);
            if (c == exportCode) {
                c = "94" + c.substr(2);
            }
            return c;
        };
        const std::string old1 = pickOld(1);
        const std::string old2 = pickOld(2);
        const std::string old3 = pickOld(3);
        const std::string root = work + "/unbundle-keep-json-root";
        const std::string backupsDir = root + "/learning/backups";
        const bool fixtureOk =
            srcOk && bundleRc == kExitOk && bundleErr.str().empty() &&
            writeAll(root + "/learning/weights.tsv", liveWeights) &&
            writeAll(root + "/userdict.txt", liveUserdict) &&
            writeAll(root + "/learning/typos.tsv", liveTypos) &&
            writeAll(backupsDir + "/" + old1 + "/weights.tsv", "# old1\n") &&
            writeAll(backupsDir + "/" + old2 + "/weights.tsv", "# old2\n") &&
            writeAll(backupsDir + "/" + old3 + "/weights.tsv", "# old3\n");
        const auto base = std::filesystem::file_time_type::clock::now() -
            std::chrono::duration_cast<
                std::filesystem::file_time_type::duration>(
                std::chrono::hours(10));
        std::error_code timeEc;
        std::filesystem::last_write_time(backupsDir + "/" + old1, base,
                                         timeEc);
        std::filesystem::last_write_time(
            backupsDir + "/" + old2, base + std::chrono::hours(1), timeEc);
        std::filesystem::last_write_time(
            backupsDir + "/" + old3, base + std::chrono::hours(2), timeEc);
        std::ostringstream plainOut;
        std::ostringstream plainErr;
        const int plainRc = runUnbundle(exportPath, exportCode, root, true,
                                        true, true, plainOut, plainErr, 0);
        const std::string expectedPlain =
            "{\"weights_added\":1,\"weights_merged\":0,\"weights_bad\":0,"
            "\"userdict_added\":1,\"typos_added\":1,\"backup\":"
            "\"learning/backups/" + exportCode + "\"}\n";
        const std::string plainText = plainOut.str();
        const bool plainNoKeep =
            plainText.find("keep") == std::string::npos &&
            plainText.find("kept") == std::string::npos &&
            plainText.find("pruned") == std::string::npos;
        std::ostringstream keepOut;
        std::ostringstream keepErr;
        const int keepRc = runUnbundle(exportPath, exportCode, root, true,
                                       true, true, keepOut, keepErr, 2);
        const std::string keepText = keepOut.str();
        const bool keepOneLine = !keepText.empty() &&
            keepText.find('\n') == keepText.size() - 1;
        const std::size_t wAddedPos = keepText.find("\"weights_added\":");
        const std::size_t wMergedPos = keepText.find("\"weights_merged\":");
        const std::size_t wBadPos = keepText.find("\"weights_bad\":");
        const std::size_t uPos = keepText.find("\"userdict_added\":");
        const std::size_t tPos = keepText.find("\"typos_added\":");
        const std::size_t backupPos =
            keepText.find("\"backup\":\"learning/backups/");
        const std::string keepSuffix = "\"backup\":\"learning/backups/" +
            exportCode + "\",\"keep\":2,\"kept\":2,\"pruned\":2}\n";
        const bool keepOrdered = wAddedPos != std::string::npos &&
            wMergedPos != std::string::npos && wBadPos != std::string::npos &&
            uPos != std::string::npos && tPos != std::string::npos &&
            backupPos != std::string::npos && wAddedPos < wMergedPos &&
            wMergedPos < wBadPos && wBadPos < uPos && uPos < tPos &&
            tPos < backupPos &&
            keepText.rfind(keepSuffix) == keepText.size() - keepSuffix.size();
        harness.check(
            "unbundle --backup --keep json 追加键且 keep=0 输出不变",
            fixtureOk && !timeEc && plainRc == kExitOk &&
                plainErr.str().empty() && plainText == expectedPlain &&
                plainNoKeep && keepRc == kExitOk && keepErr.str().empty() &&
                keepOneLine && keepOrdered,
            "plainRc=" + std::to_string(plainRc) + " plain=" + plainText +
                " plainErr=" + plainErr.str() +
                " keepRc=" + std::to_string(keepRc) + " keep=" + keepText +
                " keepErr=" + keepErr.str() +
                " keepOrdered=" + (keepOrdered ? "true" : "false") +
                " plainNoKeep=" + (plainNoKeep ? "true" : "false"));
    }

    // 151. unbundle --keep 非法参数退 2 且零字节只读
    {
        const std::string srcRoot = work + "/unbundle-keep-arg-src-root";
        const std::string exportPath = work + "/unbundle-keep-arg-export.txt";
        const bool srcOk =
            writeAll(srcRoot + "/learning/weights.tsv",
                     std::string(kWeightsHeader) + "\n"
                     "uaw\t导出参数权\t0.5000\t3\t2\t2026-01-01T00:00:00\t"
                     "2026-01-02T00:00:00\tselect\t0\n") &&
            writeAll(srcRoot + "/userdict.txt", "uau\t导出参数词\n") &&
            writeAll(srcRoot + "/learning/typos.tsv", "uat\t导出参数错\n");
        std::ostringstream bundleOut;
        std::ostringstream bundleErr;
        const int bundleRc = runBundle(exportPath, srcRoot, true, false,
                                       bundleOut, bundleErr);
        const std::string exportCode = digestOf(readAll(exportPath)).code;
        const std::string root = work + "/unbundle-keep-arg-root";
        const std::string snapCode = "750001";
        const bool fixtureOk =
            srcOk && bundleRc == kExitOk && bundleErr.str().empty() &&
            writeAll(root + "/learning/weights.tsv", "# live arg b233 w\n") &&
            writeAll(root + "/userdict.txt", "b233au\t现行词\n") &&
            writeAll(root + "/learning/typos.tsv", "b233at\t现行错\n") &&
            writeAll(root + "/learning/backups/" + snapCode + "/weights.tsv",
                     "# snap b233\n");
        auto backupDirs = [&]() {
            std::set<std::string> names;
            std::error_code dirEc;
            std::filesystem::directory_iterator it(
                root + "/learning/backups", dirEc);
            const std::filesystem::directory_iterator end;
            while (!dirEc && it != end) {
                names.insert(it->path().filename().string());
                it.increment(dirEc);
            }
            return names;
        };
        const auto before = snapshotRoot(root);
        const auto dirsBefore = backupDirs();
        const std::vector<std::vector<std::string>> argSets = {
            {exportPath, "--code", exportCode, "--keep", "2", "--data-dir",
             root},
            {exportPath, "--code", exportCode, "--backup", "--keep", "0",
             "--data-dir", root},
            {exportPath, "--code", exportCode, "--backup", "--keep=-1",
             "--data-dir", root},
            {exportPath, "--code", exportCode, "--backup", "--keep", "abc",
             "--data-dir", root},
            {exportPath, "--code", exportCode, "--backup", "--data-dir", root,
             "--keep"},
            {"--from-backup", "latest", "--keep", "2", "--data-dir", root},
        };
        bool allOk = fixtureOk;
        std::string detail;
        for (std::size_t idx = 0; idx < argSets.size(); ++idx) {
            std::ostringstream badOut;
            std::ostringstream badErr;
            const int badRc = runUnbundleCommand(argSets[idx], badOut, badErr);
            if (badRc != kExitUsage || !badOut.str().empty() ||
                badErr.str().empty()) {
                allOk = false;
                detail += " idx" + std::to_string(idx) + " rc=" +
                    std::to_string(badRc) + " out=" + badOut.str();
            }
        }
        const auto after = snapshotRoot(root);
        const bool sameTree = before == after;
        const auto dirsAfter = backupDirs();
        const bool sameDirs =
            dirsBefore == dirsAfter && !dirsBefore.empty();
        const bool tablesSame =
            readAll(root + "/learning/weights.tsv") == "# live arg b233 w\n" &&
            readAll(root + "/userdict.txt") == "b233au\t现行词\n" &&
            readAll(root + "/learning/typos.tsv") == "b233at\t现行错\n";
        harness.check(
            "unbundle --keep 非法参数退 2 且零字节只读",
            allOk && sameTree && sameDirs && tablesSame,
            "allOk=" + std::string(allOk ? "true" : "false") +
                " sameTree=" + (sameTree ? "true" : "false") +
                " sameDirs=" + (sameDirs ? "true" : "false") +
                " tablesSame=" + (tablesSame ? "true" : "false") + detail);
    }

    // 152. unbundle --from-backup --backup --keep 文本与 JSON 裁剪
    {
        const std::string snapRow =
            "usnap\t快照\t0.4000\t2\t1\t2026-01-01T00:00:00\t"
            "2026-01-02T00:00:00\tselect\t0\n";
        const std::string snapWeights =
            std::string(kWeightsHeader) + "\n" + snapRow;
        const std::string snapUserdict = "usnapu\t快照词\n";
        const std::string snapTypos = "usnapt\t快照错\n";
        const std::string liveWeights = "# live b233 snap w\n";
        const std::string liveUserdict = "b233su\t现行词\n";
        const std::string liveTypos = "b233st\t现行错\n";
        const std::string newCode =
            digestOf(liveWeights + liveUserdict + liveTypos).code;
        auto pickOld = [&](int n) {
            std::string c = "76000" + std::to_string(n);
            if (c == newCode) {
                c = "96" + c.substr(2);
            }
            return c;
        };
        const std::string sourceCode = pickOld(1);
        const std::string old2 = pickOld(2);
        const std::string old3 = pickOld(3);
        const std::string old4 = pickOld(4);
        auto setupRoot = [&](const std::string &root) {
            const std::string backupsDir = root + "/learning/backups";
            const bool wrote =
                writeAll(root + "/learning/weights.tsv", liveWeights) &&
                writeAll(root + "/userdict.txt", liveUserdict) &&
                writeAll(root + "/learning/typos.tsv", liveTypos) &&
                writeAll(backupsDir + "/" + sourceCode + "/weights.tsv",
                         snapWeights) &&
                writeAll(backupsDir + "/" + sourceCode + "/userdict.txt",
                         snapUserdict) &&
                writeAll(backupsDir + "/" + sourceCode + "/typos.tsv",
                         snapTypos) &&
                writeAll(backupsDir + "/" + old2 + "/weights.tsv",
                         "# old2\n") &&
                writeAll(backupsDir + "/" + old3 + "/weights.tsv",
                         "# old3\n") &&
                writeAll(backupsDir + "/" + old4 + "/weights.tsv",
                         "# old4\n");
            const auto base = std::filesystem::file_time_type::clock::now() -
                std::chrono::duration_cast<
                    std::filesystem::file_time_type::duration>(
                    std::chrono::hours(10));
            std::error_code timeEc;
            std::filesystem::last_write_time(backupsDir + "/" + old2, base,
                                             timeEc);
            std::filesystem::last_write_time(
                backupsDir + "/" + old3, base + std::chrono::hours(1),
                timeEc);
            std::filesystem::last_write_time(
                backupsDir + "/" + old4, base + std::chrono::hours(2),
                timeEc);
            std::filesystem::last_write_time(
                backupsDir + "/" + sourceCode, base + std::chrono::hours(3),
                timeEc);
            return wrote && !timeEc;
        };
        const std::string textRoot = work + "/unbundle-backup-keep-text-root";
        const bool textFixture = setupRoot(textRoot);
        std::ostringstream out;
        std::ostringstream err;
        const int rc = runUnbundleFromBackup(sourceCode, textRoot, true, true,
                                             false, false, out, err, 1);
        const std::string text = out.str();
        const auto lines = splitLines(text);
        std::set<std::string> names;
        std::error_code iterEc;
        std::filesystem::directory_iterator it(
            textRoot + "/learning/backups", iterEc);
        const std::filesystem::directory_iterator end;
        while (!iterEc && it != end) {
            names.insert(it->path().filename().string());
            it.increment(iterEc);
        }
        const bool textTables =
            readAll(textRoot + "/learning/weights.tsv").find(
                "usnap\t快照\t") != std::string::npos &&
            readAll(textRoot + "/userdict.txt").find("usnapu\t快照词\n") !=
                std::string::npos &&
            readAll(textRoot + "/learning/typos.tsv").find(
                "usnapt\t快照错\n") != std::string::npos;
        const bool textOk = rc == kExitOk && err.str().empty() &&
            lines.size() == 2 &&
            lines[0] == "weights_added=1 weights_merged=0 weights_bad=0 "
                        "userdict_added=1 typos_added=1" &&
            lines[1] == "backup=learning/backups/" + newCode +
                " kept=1 pruned=4" &&
            text.back() == '\n' &&
            names == std::set<std::string>{newCode} && textTables;
        const std::string jsonRoot = work + "/unbundle-backup-keep-json-root";
        const bool jsonFixture = setupRoot(jsonRoot);
        std::ostringstream jsonOut;
        std::ostringstream jsonErr;
        const int jsonRc = runUnbundleFromBackup(
            sourceCode, jsonRoot, true, true, false, true, jsonOut, jsonErr,
            2);
        const std::string jsonText = jsonOut.str();
        const std::string expectedJson =
            "{\"weights_added\":1,\"weights_merged\":0,\"weights_bad\":0,"
            "\"userdict_added\":1,\"typos_added\":1,\"backup\":"
            "\"learning/backups/" + newCode +
            "\",\"keep\":2,\"kept\":2,\"pruned\":3}\n";
        const bool jsonOneLine = !jsonText.empty() &&
            jsonText.find('\n') == jsonText.size() - 1;
        const bool jsonOk = jsonRc == kExitOk && jsonErr.str().empty() &&
            jsonText == expectedJson && jsonOneLine;
        harness.check(
            "unbundle --from-backup --backup --keep 文本与 JSON 裁剪",
            textFixture && jsonFixture && textOk && jsonOk,
            "rc=" + std::to_string(rc) + " text=" + text +
                " err=" + err.str() + " jsonRc=" + std::to_string(jsonRc) +
                " json=" + jsonText + " jsonErr=" + jsonErr.str() +
                " textTables=" + (textTables ? "true" : "false") +
                " textOk=" + (textOk ? "true" : "false") +
                " jsonOk=" + (jsonOk ? "true" : "false"));
    }

    // 153. backups --detail 文本统计三表份数与字节
    {
        const std::string root = work + "/backups-detail-text-root";
        const std::string backupsDir = root + "/learning/backups";
        const std::string w1 = "w-one\n";
        const std::string w2 = "w-two\n";
        const std::string u2 = "u-two\n";
        const std::string t2 = "t-two\n";
        bool fixtureOk =
            writeAll(backupsDir + "/800001/weights.tsv", w1) &&
            writeAll(backupsDir + "/800001/notes.txt", "notes\n") &&
            writeAll(backupsDir + "/800002/weights.tsv", w2) &&
            writeAll(backupsDir + "/800002/userdict.txt", u2) &&
            writeAll(backupsDir + "/800002/typos.tsv", t2) &&
            writeAll(backupsDir + "/abcde1/weights.tsv", "bad\n");
        const auto base = std::filesystem::file_time_type::clock::now() -
            std::chrono::duration_cast<
                std::filesystem::file_time_type::duration>(
                std::chrono::hours(10));
        std::error_code timeEc;
        std::filesystem::last_write_time(backupsDir + "/800002", base,
                                         timeEc);
        std::filesystem::last_write_time(
            backupsDir + "/800001", base + std::chrono::hours(3), timeEc);
        const bool timeOk = !timeEc;
        std::ostringstream out;
        std::ostringstream err;
        const int rc = runBackups(root, true, false, out, err, true);
        const std::string expected =
            "800001 files=1 bytes=" + std::to_string(w1.size()) + "\n" +
            "800002 files=3 bytes=" +
            std::to_string(w2.size() + u2.size() + t2.size()) + "\n";
        harness.check(
            "backups --detail 文本统计三表份数与字节",
            fixtureOk && timeOk && rc == kExitOk && err.str().empty() &&
                out.str() == expected,
            "rc=" + std::to_string(rc) + " out=" + out.str() + " err=" +
                err.str() + " expected=" + expected + " fixtureOk=" +
                (fixtureOk ? "true" : "false") + " timeOk=" +
                (timeOk ? "true" : "false"));
    }

    // 154. backups --json --detail 追加 items 且不带 detail 格式不变
    {
        const std::string root = work + "/backups-detail-json-root";
        const std::string backupsDir = root + "/learning/backups";
        const std::string w1 = "j-one\n";
        const std::string w2 = "j-two\n";
        const std::string u2 = "ju-two\n";
        const std::string t2 = "jt-two\n";
        bool fixtureOk =
            writeAll(backupsDir + "/800001/weights.tsv", w1) &&
            writeAll(backupsDir + "/800001/notes.txt", "notes\n") &&
            writeAll(backupsDir + "/800002/weights.tsv", w2) &&
            writeAll(backupsDir + "/800002/userdict.txt", u2) &&
            writeAll(backupsDir + "/800002/typos.tsv", t2) &&
            writeAll(backupsDir + "/abcde1/weights.tsv", "bad\n");
        const auto base = std::filesystem::file_time_type::clock::now() -
            std::chrono::duration_cast<
                std::filesystem::file_time_type::duration>(
                std::chrono::hours(10));
        std::error_code timeEc;
        std::filesystem::last_write_time(backupsDir + "/800002", base,
                                         timeEc);
        std::filesystem::last_write_time(
            backupsDir + "/800001", base + std::chrono::hours(3), timeEc);
        const bool timeOk = !timeEc;
        std::ostringstream detailOut;
        std::ostringstream detailErr;
        const int detailRc =
            runBackups(root, true, true, detailOut, detailErr, true);
        const std::string expectedDetail =
            "{\"backups\":2,\"latest\":\"800001\",\"codes\":"
            "[\"800001\",\"800002\"],\"items\":[{\"code\":\"800001\","
            "\"files\":1,\"bytes\":" +
            std::to_string(w1.size()) +
            "},{\"code\":\"800002\",\"files\":3,\"bytes\":" +
            std::to_string(w2.size() + u2.size() + t2.size()) + "}]}\n";
        std::ostringstream plainOut;
        std::ostringstream plainErr;
        const int plainRc =
            runBackups(root, true, true, plainOut, plainErr, false);
        const std::string expectedPlain =
            "{\"backups\":2,\"latest\":\"800001\",\"codes\":"
            "[\"800001\",\"800002\"]}\n";
        const std::string plain = plainOut.str();
        const bool plainClean = plain.find("files") == std::string::npos &&
            plain.find("bytes") == std::string::npos &&
            plain.find("items") == std::string::npos;
        harness.check(
            "backups --json --detail 追加 items 且不带 detail 格式不变",
            fixtureOk && timeOk && detailRc == kExitOk &&
                detailErr.str().empty() &&
                detailOut.str() == expectedDetail &&
                plainRc == kExitOk && plainErr.str().empty() &&
                plain == expectedPlain && plainClean,
            "detailRc=" + std::to_string(detailRc) +
                " detailOut=" + detailOut.str() + " detailErr=" +
                detailErr.str() + " plainRc=" + std::to_string(plainRc) +
                " plain=" + plain + " plainErr=" + plainErr.str() +
                " fixtureOk=" + (fixtureOk ? "true" : "false") +
                " timeOk=" + (timeOk ? "true" : "false") +
                " plainClean=" + (plainClean ? "true" : "false"));
    }

    // 155. backups --detail 空根零行，JSON 追加空 items
    {
        const std::string emptyRoot = work + "/backups-detail-empty-root";
        std::ostringstream textOut;
        std::ostringstream textErr;
        const int textRc =
            runBackups(emptyRoot, true, false, textOut, textErr, true);
        std::ostringstream jsonOut;
        std::ostringstream jsonErr;
        const int jsonRc =
            runBackups(emptyRoot, true, true, jsonOut, jsonErr, true);
        harness.check(
            "backups --detail 空根零行与 JSON 空 items",
            textRc == kExitOk && textOut.str().empty() &&
                textErr.str().empty() && jsonRc == kExitOk &&
                jsonErr.str().empty() &&
                jsonOut.str() ==
                    "{\"backups\":0,\"latest\":\"-\",\"codes\":[],"
                    "\"items\":[]}\n",
            "textRc=" + std::to_string(textRc) + " textOut=" +
                textOut.str() + " textErr=" + textErr.str() +
                " jsonRc=" + std::to_string(jsonRc) + " jsonOut=" +
                jsonOut.str() + " jsonErr=" + jsonErr.str());
    }

    // 156. backups 参数面：--detail=1 退 2 零字节，重复 --detail 幂等
    {
        const std::string root = work + "/backups-detail-args-root";
        const bool fixtureOk =
            writeAll(root + "/learning/backups/800001/weights.tsv", "arg\n");
        std::ostringstream badOut;
        std::ostringstream badErr;
        const int badRc =
            runBackupsCommand({"--detail=1"}, badOut, badErr);
        std::ostringstream okOut;
        std::ostringstream okErr;
        const int okRc = runBackupsCommand(
            {"--detail", "--detail", "--json", "--data-dir=" + root}, okOut,
            okErr);
        const std::string okText = okOut.str();
        const bool okJson =
            okRc == kExitOk && okErr.str().empty() &&
            okText.find("\"items\":[") != std::string::npos &&
            okText.find("\"code\":\"800001\"") != std::string::npos;
        harness.check(
            "backups 参数面 --detail=1 退 2 且重复 --detail 幂等",
            fixtureOk && badRc == kExitUsage && badOut.str().empty() &&
                !badErr.str().empty() && okJson,
            "badRc=" + std::to_string(badRc) + " badOut=" + badOut.str() +
                " badErr=" + badErr.str() + " okRc=" +
                std::to_string(okRc) + " okOut=" + okText + " okErr=" +
                okErr.str() + " fixtureOk=" +
                (fixtureOk ? "true" : "false"));
    }

    // 157. verify --quiet 文本只输出汇总一行
    {
        const std::string root = work + "/verify-quiet-basic-root";
        const std::string backupsDir = root + "/learning/backups";
        const std::string weightsA =
            std::string(kWeightsHeader) + "\n" + fixtureBody;
        const std::string weightsB =
            std::string(kWeightsHeader) + "\n" +
            "cihui\t词汇\t0.1000\t1\t1\t2026-01-01T00:00:00\t"
            "2026-01-02T00:00:00\tselect\t0\n";
        const std::string userdict = "# 注释\n会心\thuixin\n";
        const std::string typos = "\nhuixn\t会心\n";
        const std::string codeA =
            digestOf(weightsA + userdict + typos).code;
        const std::string codeB =
            digestOf(weightsB + userdict + typos).code;
        auto writeSnapshot = [](const std::string &dir,
                                const std::string &weights,
                                const std::string &dict,
                                const std::string &typo) {
            return writeAll(dir + "/weights.tsv", weights) &&
                writeAll(dir + "/userdict.txt", dict) &&
                writeAll(dir + "/typos.tsv", typo);
        };
        const bool fixtureOk = codeA != codeB &&
            writeSnapshot(backupsDir + "/" + codeA, weightsA, userdict,
                          typos) &&
            writeSnapshot(backupsDir + "/" + codeB, weightsB, userdict,
                          typos);
        std::ostringstream out;
        std::ostringstream err;
        const int rc =
            runVerifyAll(root, true, false, out, err, true);
        const std::string text = out.str();
        const bool clean = text.find("backup=") == std::string::npos &&
            text.find("code=") == std::string::npos &&
            text.find("match=") == std::string::npos;
        harness.check(
            "verify --all --quiet 文本只输出汇总一行",
            fixtureOk && rc == kExitOk && err.str().empty() &&
                text == "snapshots=2 ok=2 bad=0\n" && clean,
            "rc=" + std::to_string(rc) + " out=" + text + " err=" +
                err.str() + " fixtureOk=" +
                (fixtureOk ? "true" : "false") + " clean=" +
                (clean ? "true" : "false"));
    }

    // 158. verify --quiet --json 只输出汇总且不 quiet 保持 results
    {
        const std::string root = work + "/verify-quiet-json-root";
        const std::string backupsDir = root + "/learning/backups";
        const std::string weightsA =
            std::string(kWeightsHeader) + "\n" + fixtureBody;
        const std::string weightsB =
            std::string(kWeightsHeader) + "\n" +
            "cihui\t词汇\t0.1000\t1\t1\t2026-01-01T00:00:00\t"
            "2026-01-02T00:00:00\tselect\t0\n";
        const std::string userdict = "# 注释\n会心\thuixin\n";
        const std::string typos = "\nhuixn\t会心\n";
        const std::string codeA =
            digestOf(weightsA + userdict + typos).code;
        const std::string codeB =
            digestOf(weightsB + userdict + typos).code;
        auto writeSnapshot = [](const std::string &dir,
                                const std::string &weights,
                                const std::string &dict,
                                const std::string &typo) {
            return writeAll(dir + "/weights.tsv", weights) &&
                writeAll(dir + "/userdict.txt", dict) &&
                writeAll(dir + "/typos.tsv", typo);
        };
        const bool fixtureOk = codeA != codeB &&
            writeSnapshot(backupsDir + "/" + codeA, weightsA, userdict,
                          typos) &&
            writeSnapshot(backupsDir + "/" + codeB, weightsB, userdict,
                          typos);
        std::ostringstream quietOut;
        std::ostringstream quietErr;
        const int quietRc =
            runVerifyAll(root, true, true, quietOut, quietErr, true);
        const std::string quietJson = quietOut.str();
        std::ostringstream plainOut;
        std::ostringstream plainErr;
        const int plainRc =
            runVerifyAll(root, true, true, plainOut, plainErr, false);
        const std::string plainJson = plainOut.str();
        const bool quietClean =
            quietJson.find("results") == std::string::npos;
        const bool plainShape =
            plainJson.find("\"results\":[{") != std::string::npos &&
            plainJson.rfind(
                "{\"snapshots\":2,\"ok\":2,\"bad\":0,\"results\":[", 0) ==
                0;
        harness.check(
            "verify --all --quiet --json 只输出汇总且不带 results",
            fixtureOk && quietRc == kExitOk && quietErr.str().empty() &&
                quietJson == "{\"snapshots\":2,\"ok\":2,\"bad\":0}\n" &&
                quietClean && plainRc == kExitOk &&
                plainErr.str().empty() && plainShape,
            "quietRc=" + std::to_string(quietRc) + " quietOut=" +
                quietJson + " quietErr=" + quietErr.str() + " plainRc=" +
                std::to_string(plainRc) + " plainOut=" + plainJson +
                " plainErr=" + plainErr.str() + " fixtureOk=" +
                (fixtureOk ? "true" : "false") + " quietClean=" +
                (quietClean ? "true" : "false") + " plainShape=" +
                (plainShape ? "true" : "false"));
    }

    // 159. verify --quiet 篡改一份退 3 且汇总 bad=1
    {
        const std::string root = work + "/verify-quiet-tamper-root";
        const std::string backupsDir = root + "/learning/backups";
        const std::string weightsA =
            std::string(kWeightsHeader) + "\n" + fixtureBody;
        const std::string weightsB =
            std::string(kWeightsHeader) + "\n" +
            "cihui\t词汇\t0.1000\t1\t1\t2026-01-01T00:00:00\t"
            "2026-01-02T00:00:00\tselect\t0\n";
        const std::string userdict = "# 注释\n会心\thuixin\n";
        const std::string typos = "\nhuixn\t会心\n";
        const std::string codeA =
            digestOf(weightsA + userdict + typos).code;
        const std::string codeB =
            digestOf(weightsB + userdict + typos).code;
        auto writeSnapshot = [](const std::string &dir,
                                const std::string &weights,
                                const std::string &dict,
                                const std::string &typo) {
            return writeAll(dir + "/weights.tsv", weights) &&
                writeAll(dir + "/userdict.txt", dict) &&
                writeAll(dir + "/typos.tsv", typo);
        };
        const bool fixtureOk = codeA != codeB &&
            writeSnapshot(backupsDir + "/" + codeA, weightsA, userdict,
                          typos) &&
            writeSnapshot(backupsDir + "/" + codeB, weightsB, userdict,
                          typos) &&
            writeAll(backupsDir + "/910000/weights.tsv", "x\n");
        std::ostringstream textOut;
        std::ostringstream textErr;
        const int textRc =
            runVerifyAll(root, true, false, textOut, textErr, true);
        std::ostringstream jsonOut;
        std::ostringstream jsonErr;
        const int jsonRc =
            runVerifyAll(root, true, true, jsonOut, jsonErr, true);
        harness.check(
            "verify --all --quiet 篡改一份退 3 且汇总 bad=1",
            fixtureOk && textRc == kExitMismatch &&
                textErr.str().empty() &&
                textOut.str() == "snapshots=3 ok=2 bad=1\n" &&
                jsonRc == kExitMismatch && jsonErr.str().empty() &&
                jsonOut.str() ==
                    "{\"snapshots\":3,\"ok\":2,\"bad\":1}\n",
            "textRc=" + std::to_string(textRc) + " textOut=" +
                textOut.str() + " textErr=" + textErr.str() + " jsonRc=" +
                std::to_string(jsonRc) + " jsonOut=" + jsonOut.str() +
                " jsonErr=" + jsonErr.str() + " fixtureOk=" +
                (fixtureOk ? "true" : "false"));
    }

    // 160. verify --quiet 参数面：非 --all 退 2，组合与空根不变
    {
        const std::string root = work + "/verify-quiet-args-root";
        const std::string backupsDir = root + "/learning/backups";
        const std::string weightsA =
            std::string(kWeightsHeader) + "\n" + fixtureBody;
        const std::string weightsB =
            std::string(kWeightsHeader) + "\n" +
            "cihui\t词汇\t0.1000\t1\t1\t2026-01-01T00:00:00\t"
            "2026-01-02T00:00:00\tselect\t0\n";
        const std::string userdict = "# 注释\n会心\thuixin\n";
        const std::string typos = "\nhuixn\t会心\n";
        const std::string codeA =
            digestOf(weightsA + userdict + typos).code;
        const std::string codeB =
            digestOf(weightsB + userdict + typos).code;
        auto writeSnapshot = [](const std::string &dir,
                                const std::string &weights,
                                const std::string &dict,
                                const std::string &typo) {
            return writeAll(dir + "/weights.tsv", weights) &&
                writeAll(dir + "/userdict.txt", dict) &&
                writeAll(dir + "/typos.tsv", typo);
        };
        const bool fixtureOk = codeA != codeB &&
            writeSnapshot(backupsDir + "/" + codeA, weightsA, userdict,
                          typos) &&
            writeSnapshot(backupsDir + "/" + codeB, weightsB, userdict,
                          typos);
        auto callVerify = [](const std::vector<std::string> &args,
                             std::ostream &out, std::ostream &err) {
            std::vector<std::string> full = {"huixin-sync", "verify"};
            full.insert(full.end(), args.begin(), args.end());
            std::vector<char *> argv;
            argv.reserve(full.size());
            for (auto &item : full) {
                argv.push_back(item.data());
            }
            return dispatchVerify(static_cast<int>(argv.size()),
                                  argv.data(), out, err);
        };
        std::ostringstream rcOut1;
        std::ostringstream rcErr1;
        const int rc1 = callVerify({"--quiet"}, rcOut1, rcErr1);
        std::ostringstream rcOut2;
        std::ostringstream rcErr2;
        const int rc2 = callVerify({codeA, "--quiet"}, rcOut2, rcErr2);
        std::ostringstream rcOut3;
        std::ostringstream rcErr3;
        const int rc3 = callVerify({"--latest", "--quiet"}, rcOut3, rcErr3);
        std::ostringstream rcOut4;
        std::ostringstream rcErr4;
        const int rc4 =
            callVerify({"--all", "--quiet=1"}, rcOut4, rcErr4);
        std::ostringstream okOut;
        std::ostringstream okErr;
        const int okRc = callVerify(
            {"--all", "--quiet", "--quiet", "--json", "--data-dir=" + root},
            okOut, okErr);
        std::ostringstream emptyOut;
        std::ostringstream emptyErr;
        const int emptyRc = callVerify(
            {"--all", "--quiet", "--data-dir=" + work +
             "/verify-quiet-empty-root"},
            emptyOut, emptyErr);
        const bool usageOk = rc1 == kExitUsage && rcOut1.str().empty() &&
            rc2 == kExitUsage && rcOut2.str().empty() &&
            rc3 == kExitUsage && rcOut3.str().empty() &&
            rc4 == kExitUsage && rcOut4.str().empty() && !rcErr1.str().empty();
        const bool okOk = okRc == kExitOk && okErr.str().empty() &&
            okOut.str() == "{\"snapshots\":2,\"ok\":2,\"bad\":0}\n";
        const bool emptyOk = emptyRc == kExitFail &&
            emptyOut.str().empty() &&
            emptyErr.str().find("没有可检验的快照") != std::string::npos;
        harness.check(
            "verify --quiet 参数面：非 --all 退 2 且组合与空根不变",
            fixtureOk && usageOk && okOk && emptyOk,
            "rc1=" + std::to_string(rc1) + " rc2=" +
                std::to_string(rc2) + " rc3=" + std::to_string(rc3) +
                " rc4=" + std::to_string(rc4) + " rcOut=" + rcOut1.str() +
                rcOut2.str() + rcOut3.str() + rcOut4.str() + " okRc=" +
                std::to_string(okRc) + " okOut=" + okOut.str() +
                " okErr=" + okErr.str() + " emptyRc=" +
                std::to_string(emptyRc) + " emptyOut=" +
                emptyOut.str() + " emptyErr=" + emptyErr.str() +
                " fixtureOk=" + (fixtureOk ? "true" : "false") +
                " usageOk=" + (usageOk ? "true" : "false") + " okOk=" +
                (okOk ? "true" : "false") + " emptyOk=" +
                (emptyOk ? "true" : "false"));
    }

    // 161. prune quiet 文本 dry-run 只输出汇总
    {
        const std::string root = work + "/prune-quiet-text-root";
        const std::string backupsDir = root + "/learning/backups";
        const char *codes[] = {"111111", "222222", "333333", "444444"};
        bool fixtureOk = true;
        const auto base = std::filesystem::file_time_type(
            std::chrono::duration_cast<
                std::filesystem::file_time_type::duration>(
                std::chrono::hours(100000)));
        for (int i = 0; i < 4; ++i) {
            const std::string dir = backupsDir + "/" + codes[i];
            fixtureOk = fixtureOk &&
                        writeAll(dir + "/weights.tsv",
                                 std::string("# ") + codes[i] + "\n");
            std::error_code timeEc;
            std::filesystem::last_write_time(
                dir, base + std::chrono::hours(i), timeEc);
            if (timeEc) {
                fixtureOk = false;
            }
        }
        std::ostringstream out;
        std::ostringstream err;
        const int rc =
            runPrune(2, root, true, true, false, out, err, true);
        std::error_code checkEc;
        const bool allPresent =
            std::filesystem::is_directory(backupsDir + "/111111", checkEc) &&
            std::filesystem::is_directory(backupsDir + "/222222", checkEc) &&
            std::filesystem::is_directory(backupsDir + "/333333", checkEc) &&
            std::filesystem::is_directory(backupsDir + "/444444", checkEc);
        harness.check(
            "prune quiet 文本 dry-run 只输出汇总",
            fixtureOk && rc == kExitOk && err.str().empty() &&
                out.str() == "kept=2 removed=2\n" &&
                out.str().find("removed=111111") == std::string::npos &&
                out.str().find("removed=222222") == std::string::npos &&
                allPresent,
            "rc=" + std::to_string(rc) + " out=" + out.str() + " err=" +
                err.str() + " fixtureOk=" +
                (fixtureOk ? "true" : "false") + " allPresent=" +
                (allPresent ? "true" : "false"));
    }

    // 162. prune quiet JSON 与不 quiet 对照
    {
        const std::string root = work + "/prune-quiet-json-root";
        const std::string backupsDir = root + "/learning/backups";
        const char *codes[] = {"111111", "222222", "333333", "444444"};
        bool fixtureOk = true;
        const auto base = std::filesystem::file_time_type(
            std::chrono::duration_cast<
                std::filesystem::file_time_type::duration>(
                std::chrono::hours(100000)));
        for (int i = 0; i < 4; ++i) {
            const std::string dir = backupsDir + "/" + codes[i];
            fixtureOk = fixtureOk &&
                        writeAll(dir + "/weights.tsv",
                                 std::string("# ") + codes[i] + "\n");
            std::error_code timeEc;
            std::filesystem::last_write_time(
                dir, base + std::chrono::hours(i), timeEc);
            if (timeEc) {
                fixtureOk = false;
            }
        }
        std::ostringstream quietOut;
        std::ostringstream quietErr;
        const int quietRc =
            runPrune(2, root, true, true, true, quietOut, quietErr, true);
        std::ostringstream loudOut;
        std::ostringstream loudErr;
        const int loudRc =
            runPrune(2, root, true, true, true, loudOut, loudErr);
        const bool quietOk = quietRc == kExitOk && quietErr.str().empty() &&
            quietOut.str() ==
                "{\"keep\":2,\"kept\":2,\"removed_count\":2}\n" &&
            quietOut.str().find("\"removed\":") == std::string::npos;
        const bool loudOk = loudRc == kExitOk && loudErr.str().empty() &&
            loudOut.str() ==
                "{\"keep\":2,\"kept\":2,\"removed\":[\"111111\",\"222222\"]}\n";
        harness.check(
            "prune quiet JSON 只输出计数且不 quiet 不变",
            fixtureOk && quietOk && loudOk,
            "fixtureOk=" + std::string(fixtureOk ? "true" : "false") +
                " quietRc=" + std::to_string(quietRc) + " quietOut=" +
                quietOut.str() + " quietErr=" + quietErr.str() +
                " loudRc=" + std::to_string(loudRc) + " loudOut=" +
                loudOut.str() + " loudErr=" + loudErr.str());
    }

    // 163. prune quiet 真实删除与空根
    {
        const std::string root = work + "/prune-quiet-delete-root";
        const std::string backupsDir = root + "/learning/backups";
        const char *codes[] = {"111111", "222222", "333333", "444444"};
        bool fixtureOk = true;
        const auto base = std::filesystem::file_time_type(
            std::chrono::duration_cast<
                std::filesystem::file_time_type::duration>(
                std::chrono::hours(100000)));
        for (int i = 0; i < 4; ++i) {
            const std::string dir = backupsDir + "/" + codes[i];
            fixtureOk = fixtureOk &&
                        writeAll(dir + "/weights.tsv",
                                 std::string("# ") + codes[i] + "\n");
            std::error_code timeEc;
            std::filesystem::last_write_time(
                dir, base + std::chrono::hours(i), timeEc);
            if (timeEc) {
                fixtureOk = false;
            }
        }
        std::ostringstream out;
        std::ostringstream err;
        const int rc =
            runPrune(2, root, true, false, false, out, err, true);
        std::error_code checkEc;
        const bool remainOk =
            !std::filesystem::exists(backupsDir + "/111111", checkEc) &&
            !std::filesystem::exists(backupsDir + "/222222", checkEc) &&
            std::filesystem::is_directory(backupsDir + "/333333", checkEc) &&
            std::filesystem::is_directory(backupsDir + "/444444", checkEc);
        const std::string emptyRoot = work + "/prune-quiet-empty-root";
        std::ostringstream emptyOut;
        std::ostringstream emptyErr;
        const int emptyRc = runPrune(3, emptyRoot, true, false, true, emptyOut,
                                     emptyErr, true);
        std::error_code emptyEc;
        const bool backupsExists = std::filesystem::exists(
            emptyRoot + "/learning/backups", emptyEc);
        const bool deleteOk = fixtureOk && rc == kExitOk && err.str().empty() &&
            out.str() == "kept=2 removed=2\n" && remainOk;
        const bool emptyOk = emptyRc == kExitOk && emptyErr.str().empty() &&
            emptyOut.str() == "{\"keep\":3,\"kept\":0,\"removed_count\":0}\n" &&
            !backupsExists;
        harness.check(
            "prune quiet 真实删除与空根汇总",
            deleteOk && emptyOk,
            "fixtureOk=" + std::string(fixtureOk ? "true" : "false") +
                " rc=" + std::to_string(rc) + " out=" + out.str() +
                " err=" + err.str() + " remainOk=" +
                (remainOk ? "true" : "false") + " emptyRc=" +
                std::to_string(emptyRc) + " emptyOut=" + emptyOut.str() +
                " emptyErr=" + emptyErr.str() + " backupsExists=" +
                (backupsExists ? "true" : "false"));
    }

    // 164. prune --quiet 参数面
    {
        const std::string root = work + "/prune-quiet-args-root";
        const std::string backupsDir = root + "/learning/backups";
        const char *codes[] = {"111111", "222222", "333333", "444444"};
        bool fixtureOk = true;
        const auto base = std::filesystem::file_time_type(
            std::chrono::duration_cast<
                std::filesystem::file_time_type::duration>(
                std::chrono::hours(100000)));
        for (int i = 0; i < 4; ++i) {
            const std::string dir = backupsDir + "/" + codes[i];
            fixtureOk = fixtureOk &&
                        writeAll(dir + "/weights.tsv",
                                 std::string("# ") + codes[i] + "\n");
            std::error_code timeEc;
            std::filesystem::last_write_time(
                dir, base + std::chrono::hours(i), timeEc);
            if (timeEc) {
                fixtureOk = false;
            }
        }
        auto callPrune = [](const std::vector<std::string> &args,
                            std::ostream &out, std::ostream &err) {
            std::vector<std::string> full = {"huixin-sync", "prune"};
            full.insert(full.end(), args.begin(), args.end());
            std::vector<char *> argv;
            argv.reserve(full.size());
            for (auto &item : full) {
                argv.push_back(item.data());
            }
            return dispatchPrune(static_cast<int>(argv.size()), argv.data(),
                                 out, err);
        };
        std::ostringstream eqOut;
        std::ostringstream eqErr;
        const int eqRc = callPrune({"--quiet=1"}, eqOut, eqErr);
        std::ostringstream zeroOut;
        std::ostringstream zeroErr;
        const int zeroRc =
            callPrune({"--quiet", "--keep", "0"}, zeroOut, zeroErr);
        std::ostringstream okOut;
        std::ostringstream okErr;
        const int okRc = callPrune(
            {"--quiet", "--quiet", "--dry-run", "--json", "--keep", "4",
             "--data-dir=" + root},
            okOut, okErr);
        const std::string emptyRoot = work + "/prune-quiet-args-empty-root";
        std::ostringstream emptyOut;
        std::ostringstream emptyErr;
        const int emptyRc = callPrune(
            {"--quiet", "--data-dir=" + emptyRoot}, emptyOut, emptyErr);
        const bool usageOk = eqRc == kExitUsage && eqOut.str().empty() &&
            zeroRc == kExitUsage && zeroOut.str().empty() &&
            !eqErr.str().empty() && !zeroErr.str().empty();
        const bool okOk = okRc == kExitOk && okErr.str().empty() &&
            okOut.str() == "{\"keep\":4,\"kept\":4,\"removed_count\":0}\n";
        const bool emptyOk = emptyRc == kExitOk && emptyErr.str().empty() &&
            emptyOut.str() == "kept=0 removed=0\n";
        harness.check(
            "prune --quiet 参数面：未知参数退 2 且组合与空根不变",
            fixtureOk && usageOk && okOk && emptyOk,
            "fixtureOk=" + std::string(fixtureOk ? "true" : "false") +
                " eqRc=" + std::to_string(eqRc) + " eqOut=" + eqOut.str() +
                " zeroRc=" + std::to_string(zeroRc) + " zeroOut=" +
                zeroOut.str() + " okRc=" + std::to_string(okRc) +
                " okOut=" + okOut.str() + " okErr=" + okErr.str() +
                " emptyRc=" + std::to_string(emptyRc) + " emptyOut=" +
                emptyOut.str() + " emptyErr=" + emptyErr.str() + " usageOk=" +
                (usageOk ? "true" : "false") + " okOk=" +
                (okOk ? "true" : "false") + " emptyOk=" +
                (emptyOk ? "true" : "false"));
    }

    // 165. backups --quiet 文本只输出汇总一行且 detail 不带明细
    {
        const std::string root = work + "/backups-quiet-text-root";
        const std::string backupsDir = root + "/learning/backups";
        bool fixtureOk =
            writeAll(backupsDir + "/900001/weights.tsv", "q-one\n") &&
            writeAll(backupsDir + "/900002/weights.tsv", "q-two\n") &&
            writeAll(backupsDir + "/900003/weights.tsv", "q-three\n");
        const auto base = std::filesystem::file_time_type::clock::now() -
            std::chrono::duration_cast<
                std::filesystem::file_time_type::duration>(
                std::chrono::hours(10));
        std::error_code timeEc;
        std::filesystem::last_write_time(backupsDir + "/900003", base,
                                         timeEc);
        std::filesystem::last_write_time(
            backupsDir + "/900001", base + std::chrono::hours(3), timeEc);
        std::filesystem::last_write_time(
            backupsDir + "/900002", base + std::chrono::hours(6), timeEc);
        const bool timeOk = !timeEc;
        std::ostringstream quietOut;
        std::ostringstream quietErr;
        const int quietRc =
            runBackups(root, true, false, quietOut, quietErr, false, true);
        std::ostringstream detailOut;
        std::ostringstream detailErr;
        const int detailRc =
            runBackups(root, true, false, detailOut, detailErr, true, true);
        std::ostringstream plainOut;
        std::ostringstream plainErr;
        const int plainRc = runBackups(root, true, false, plainOut, plainErr);
        const std::string expectedQuiet = "backups=3 latest=900002\n";
        const std::string expectedPlain = "900001\n900002\n900003\n";
        harness.check(
            "backups --quiet 文本只输出汇总一行且 detail 不带明细",
            fixtureOk && timeOk && quietRc == kExitOk &&
                quietErr.str().empty() && quietOut.str() == expectedQuiet &&
                detailRc == kExitOk && detailErr.str().empty() &&
                detailOut.str() == expectedQuiet &&
                plainRc == kExitOk && plainErr.str().empty() &&
                plainOut.str() == expectedPlain,
            "rc=" + std::to_string(quietRc) + " out=" + quietOut.str() +
                " err=" + quietErr.str() + " detailRc=" +
                std::to_string(detailRc) + " detailOut=" + detailOut.str() +
                " plainRc=" + std::to_string(plainRc) + " plainOut=" +
                plainOut.str() + " fixtureOk=" +
                (fixtureOk ? "true" : "false") + " timeOk=" +
                (timeOk ? "true" : "false"));
    }

    // 166. backups --quiet JSON 只输出备份数与最新码
    {
        const std::string root = work + "/backups-quiet-json-root";
        const std::string backupsDir = root + "/learning/backups";
        bool fixtureOk =
            writeAll(backupsDir + "/900001/weights.tsv", "j-one\n") &&
            writeAll(backupsDir + "/900002/weights.tsv", "j-two\n") &&
            writeAll(backupsDir + "/900003/weights.tsv", "j-three\n");
        const auto base = std::filesystem::file_time_type::clock::now() -
            std::chrono::duration_cast<
                std::filesystem::file_time_type::duration>(
                std::chrono::hours(10));
        std::error_code timeEc;
        std::filesystem::last_write_time(backupsDir + "/900003", base,
                                         timeEc);
        std::filesystem::last_write_time(
            backupsDir + "/900001", base + std::chrono::hours(3), timeEc);
        std::filesystem::last_write_time(
            backupsDir + "/900002", base + std::chrono::hours(6), timeEc);
        const bool timeOk = !timeEc;
        std::ostringstream quietOut;
        std::ostringstream quietErr;
        const int quietRc =
            runBackups(root, true, true, quietOut, quietErr, false, true);
        std::ostringstream detailOut;
        std::ostringstream detailErr;
        const int detailRc =
            runBackups(root, true, true, detailOut, detailErr, true, true);
        std::ostringstream plainOut;
        std::ostringstream plainErr;
        const int plainRc = runBackups(root, true, true, plainOut, plainErr);
        const std::string expectedQuiet =
            "{\"backups\":3,\"latest\":\"900002\"}\n";
        const std::string expectedPlain =
            "{\"backups\":3,\"latest\":\"900002\",\"codes\":"
            "[\"900001\",\"900002\",\"900003\"]}\n";
        const bool quietClean =
            quietOut.str().find("\"codes\"") == std::string::npos &&
            quietOut.str().find("\"items\"") == std::string::npos;
        const bool detailClean =
            detailOut.str().find("\"items\"") == std::string::npos;
        harness.check(
            "backups --quiet JSON 只输出备份数与最新码",
            fixtureOk && timeOk && quietRc == kExitOk &&
                quietErr.str().empty() && quietOut.str() == expectedQuiet &&
                quietClean && detailRc == kExitOk &&
                detailErr.str().empty() &&
                detailOut.str() == expectedQuiet && detailClean &&
                plainRc == kExitOk && plainErr.str().empty() &&
                plainOut.str() == expectedPlain,
            "rc=" + std::to_string(quietRc) + " out=" + quietOut.str() +
                " err=" + quietErr.str() + " detailRc=" +
                std::to_string(detailRc) + " detailOut=" + detailOut.str() +
                " plainRc=" + std::to_string(plainRc) + " plainOut=" +
                plainOut.str() + " fixtureOk=" +
                (fixtureOk ? "true" : "false") + " timeOk=" +
                (timeOk ? "true" : "false") + " quietClean=" +
                (quietClean ? "true" : "false") + " detailClean=" +
                (detailClean ? "true" : "false"));
    }

    // 167. backups --quiet 空根汇总且不建目录
    {
        const std::string emptyRoot = work + "/backups-quiet-empty-root";
        std::ostringstream textOut;
        std::ostringstream textErr;
        const int textRc =
            runBackups(emptyRoot, true, false, textOut, textErr, false, true);
        std::ostringstream jsonOut;
        std::ostringstream jsonErr;
        const int jsonRc =
            runBackups(emptyRoot, true, true, jsonOut, jsonErr, false, true);
        std::ostringstream plainOut;
        std::ostringstream plainErr;
        const int plainRc =
            runBackups(emptyRoot, true, false, plainOut, plainErr);
        const bool absent = !std::filesystem::exists(
            emptyRoot + "/learning/backups");
        harness.check(
            "backups --quiet 空根汇总且不建目录",
            textRc == kExitOk && textErr.str().empty() &&
                textOut.str() == "backups=0 latest=-\n" &&
                jsonRc == kExitOk && jsonErr.str().empty() &&
                jsonOut.str() == "{\"backups\":0,\"latest\":\"-\"}\n" &&
                plainRc == kExitOk && plainErr.str().empty() &&
                plainOut.str().empty() && absent,
            "textRc=" + std::to_string(textRc) + " textOut=" +
                textOut.str() + " textErr=" + textErr.str() +
                " jsonRc=" + std::to_string(jsonRc) + " jsonOut=" +
                jsonOut.str() + " jsonErr=" + jsonErr.str() + " plainRc=" +
                std::to_string(plainRc) + " plainOut=" + plainOut.str() +
                " plainErr=" + plainErr.str() + " absent=" +
                (absent ? "true" : "false"));
    }

    // 168. backups --quiet 参数面
    {
        const std::string root = work + "/backups-quiet-args-root";
        const std::string backupsDir = root + "/learning/backups";
        bool fixtureOk =
            writeAll(backupsDir + "/900001/weights.tsv", "a-one\n") &&
            writeAll(backupsDir + "/900002/weights.tsv", "a-two\n") &&
            writeAll(backupsDir + "/900003/weights.tsv", "a-three\n");
        const auto base = std::filesystem::file_time_type::clock::now() -
            std::chrono::duration_cast<
                std::filesystem::file_time_type::duration>(
                std::chrono::hours(10));
        std::error_code timeEc;
        std::filesystem::last_write_time(backupsDir + "/900003", base,
                                         timeEc);
        std::filesystem::last_write_time(
            backupsDir + "/900001", base + std::chrono::hours(3), timeEc);
        std::filesystem::last_write_time(
            backupsDir + "/900002", base + std::chrono::hours(6), timeEc);
        const bool timeOk = !timeEc;
        const std::string emptyRoot = work + "/backups-quiet-args-empty-root";
        std::ostringstream badOut;
        std::ostringstream badErr;
        const int badRc = runBackupsCommand({"--quiet=1"}, badOut, badErr);
        std::ostringstream okOut;
        std::ostringstream okErr;
        const int okRc = runBackupsCommand(
            {"--quiet", "--quiet", "--json", "--data-dir=" + root}, okOut,
            okErr);
        std::ostringstream emptyOut;
        std::ostringstream emptyErr;
        const int emptyRc = runBackupsCommand(
            {"--quiet", "--data-dir", emptyRoot}, emptyOut, emptyErr);
        harness.check(
            "backups --quiet 参数面：未知参数退 2 且组合与空根不变",
            fixtureOk && timeOk && badRc == kExitUsage &&
                badOut.str().empty() && !badErr.str().empty() &&
                okRc == kExitOk && okErr.str().empty() &&
                okOut.str() == "{\"backups\":3,\"latest\":\"900002\"}\n" &&
                emptyRc == kExitOk && emptyErr.str().empty() &&
                emptyOut.str() == "backups=0 latest=-\n",
            "badRc=" + std::to_string(badRc) + " badOut=" + badOut.str() +
                " badErr=" + badErr.str() + " okRc=" + std::to_string(okRc) +
                " okOut=" + okOut.str() + " okErr=" + okErr.str() +
                " emptyRc=" + std::to_string(emptyRc) + " emptyOut=" +
                emptyOut.str() + " emptyErr=" + emptyErr.str() +
                " fixtureOk=" + (fixtureOk ? "true" : "false") +
                " timeOk=" + (timeOk ? "true" : "false"));
    }

    // 169-172. status --quiet 汇总、JSON 不变、strict 与参数面
    {
        const std::string root = work + "/status-quiet-root";
        const std::string weightsBody =
            std::string(kWeightsHeader) + "\n" +
            "nihao\t你好\t0.3000\t3\t2\t2026-01-01T00:00:00\t"
            "2026-01-02T00:00:00\tselect\t0\n"
            "shijie\t世界\t0.2000\t2\t1\t2026-01-01T00:00:00\t"
            "2026-01-02T00:00:00\tselect\t0\n"
            "nihao\t你号\t0.0500\t1\t1\t2026-01-01T00:00:00\t"
            "2026-01-02T00:00:00\tsuppress\t0\n";
        const std::string userdict =
            "# 注释\n\n会心\thuixin\n世界\tshijie\n";
        const std::string typos = "huixn\t会心\n";
        const std::string snapWeights =
            std::string(kWeightsHeader) + "\n" +
            "kuaizhao\t快照\t0.3000\t3\t2\t2026-01-01T00:00:00\t"
            "2026-01-02T00:00:00\tselect\t0\n";
        const std::string snapUserdict = "# 注释\n快照词\tkuaizhao\n";
        const std::string snapTypos = "\nsnap\t快照\n";
        const std::string code =
            digestOf(snapWeights + snapUserdict + snapTypos).code;
        const std::string oldCode = digestOf("old quiet snapshot\n").code;
        const std::string backups = root + "/learning/backups";
        const std::string newDir = backups + "/" + code;
        bool fixtureOk = code != oldCode &&
            writeAll(root + "/learning/weights.tsv", weightsBody) &&
            writeAll(root + "/userdict.txt", userdict) &&
            writeAll(root + "/learning/typos.tsv", typos) &&
            writeAll(newDir + "/weights.tsv", snapWeights) &&
            writeAll(newDir + "/userdict.txt", snapUserdict) &&
            writeAll(newDir + "/typos.tsv", snapTypos) &&
            writeAll(backups + "/" + oldCode + "/weights.tsv", "# old\n");
        const auto base = std::filesystem::file_time_type(
            std::chrono::duration_cast<
                std::filesystem::file_time_type::duration>(
                std::chrono::hours(100000)));
        std::error_code timeEc;
        std::filesystem::last_write_time(backups + "/" + oldCode, base,
                                         timeEc);
        if (timeEc) {
            fixtureOk = false;
        }
        std::filesystem::last_write_time(newDir,
                                         base + std::chrono::hours(1), timeEc);
        if (timeEc) {
            fixtureOk = false;
        }
        const std::string emptyRoot = work + "/status-quiet-empty-root";
        const std::string badRoot = work + "/status-quiet-bad-root";
        const bool badFixtureOk = writeAll(
            badRoot + "/learning/backups/700001/weights.tsv", "mismatch\n");
        const std::string goodText =
            "weights=2\nsuppressions=1\nuserdict=2\ntypos=1\n"
            "backups=2\nlatest=" + code + "\nlatest_ok=1\n";
        const std::string goodQuiet =
            "weights=2 suppressions=1 userdict=2 typos=1 backups=2 latest=" +
            code + " latest_ok=1\n";
        const std::string goodJson =
            "{\"weights\":2,\"suppressions\":1,\"userdict\":2,"
            "\"typos\":1,\"backups\":2,\"latest\":\"" + code +
            "\",\"latest_ok\":true}\n";
        const std::string emptyQuiet =
            "weights=0 suppressions=0 userdict=0 typos=0 backups=0 "
            "latest=- latest_ok=0\n";
        const std::string badQuiet =
            "weights=0 suppressions=0 userdict=0 typos=0 backups=1 "
            "latest=700001 latest_ok=0\n";
        const std::string badText =
            "weights=0\nsuppressions=0\nuserdict=0\ntypos=0\n"
            "backups=1\nlatest=700001\nlatest_ok=0\n";

        // 169. 文本 quiet 与非 quiet 对照（含空根）
        {
            std::ostringstream quietOut;
            std::ostringstream quietErr;
            const int quietRc = runStatus(root, true, false, false, quietOut,
                                          quietErr, true);
            std::ostringstream plainOut;
            std::ostringstream plainErr;
            const int plainRc =
                runStatus(root, true, false, false, plainOut, plainErr);
            std::ostringstream emptyOut;
            std::ostringstream emptyErr;
            const int emptyRc = runStatus(
                emptyRoot, true, false, false, emptyOut, emptyErr, true);
            harness.check(
                "status --quiet 文本只输出汇总一行且非 quiet 七行不变",
                fixtureOk && quietRc == kExitOk && quietErr.str().empty() &&
                    quietOut.str() == goodQuiet && plainRc == kExitOk &&
                    plainErr.str().empty() && plainOut.str() == goodText &&
                    emptyRc == kExitOk && emptyErr.str().empty() &&
                    emptyOut.str() == emptyQuiet,
                "quietRc=" + std::to_string(quietRc) + " quietOut=" +
                    quietOut.str() + " quietErr=" + quietErr.str() +
                    " plainRc=" + std::to_string(plainRc) + " plainOut=" +
                    plainOut.str() + " emptyRc=" +
                    std::to_string(emptyRc) + " emptyOut=" + emptyOut.str());
        }

        // 170. JSON 不受 quiet 影响与 strict + quiet 有效快照退 0
        {
            std::ostringstream quietJsonOut;
            std::ostringstream quietJsonErr;
            const int quietJsonRc = runStatus(
                root, true, true, false, quietJsonOut, quietJsonErr, true);
            std::ostringstream plainJsonOut;
            std::ostringstream plainJsonErr;
            const int plainJsonRc =
                runStatus(root, true, true, false, plainJsonOut, plainJsonErr);
            std::ostringstream strictOut;
            std::ostringstream strictErr;
            const int strictRc = runStatus(
                root, true, false, true, strictOut, strictErr, true);
            harness.check(
                "status --json 不受 --quiet 影响且 strict+quiet 有效快照退 0",
                fixtureOk && quietJsonRc == kExitOk &&
                    quietJsonErr.str().empty() &&
                    quietJsonOut.str() == goodJson &&
                    plainJsonRc == kExitOk && plainJsonErr.str().empty() &&
                    plainJsonOut.str() == goodJson &&
                    quietJsonOut.str() == plainJsonOut.str() &&
                    strictRc == kExitOk && strictErr.str().empty() &&
                    strictOut.str() == goodQuiet,
                "quietJsonRc=" + std::to_string(quietJsonRc) +
                    " quietJsonOut=" + quietJsonOut.str() +
                    " plainJsonOut=" + plainJsonOut.str() +
                    " strictRc=" + std::to_string(strictRc) +
                    " strictOut=" + strictOut.str());
        }

        // 171. strict + 篡改快照与空根
        {
            std::ostringstream strictOut;
            std::ostringstream strictErr;
            const int strictRc = runStatus(
                badRoot, true, false, true, strictOut, strictErr, true);
            std::ostringstream looseOut;
            std::ostringstream looseErr;
            const int looseRc = runStatus(
                badRoot, true, false, false, looseOut, looseErr, true);
            std::ostringstream plainOut;
            std::ostringstream plainErr;
            const int plainRc =
                runStatus(badRoot, true, false, false, plainOut, plainErr);
            std::ostringstream emptyOut;
            std::ostringstream emptyErr;
            const int emptyRc = runStatus(
                emptyRoot, true, false, true, emptyOut, emptyErr, true);
            harness.check(
                "status --strict --quiet 篡改与空根退 3 且汇总不变",
                badFixtureOk && strictRc == kExitMismatch &&
                    strictErr.str().empty() &&
                    strictOut.str() == badQuiet && looseRc == kExitOk &&
                    looseErr.str().empty() && looseOut.str() == badQuiet &&
                    plainRc == kExitOk && plainErr.str().empty() &&
                    plainOut.str() == badText &&
                    emptyRc == kExitMismatch && emptyErr.str().empty() &&
                    emptyOut.str() == emptyQuiet,
                "strictRc=" + std::to_string(strictRc) +
                    " strictOut=" + strictOut.str() +
                    " looseRc=" + std::to_string(looseRc) +
                    " looseOut=" + looseOut.str() + " plainOut=" +
                    plainOut.str() + " emptyRc=" +
                    std::to_string(emptyRc) + " emptyOut=" + emptyOut.str());
        }

        // 172. status --quiet 参数面
        {
            std::ostringstream badOut;
            std::ostringstream badErr;
            const int badRc = runStatusCommand({"--quiet=1"}, badOut, badErr);
            std::ostringstream jsonOut;
            std::ostringstream jsonErr;
            const int jsonRc = runStatusCommand(
                {"--quiet", "--quiet", "--json", "--data-dir=" + root},
                jsonOut, jsonErr);
            std::ostringstream emptyOut;
            std::ostringstream emptyErr;
            const int emptyRc = runStatusCommand(
                {"--quiet", "--data-dir", emptyRoot}, emptyOut, emptyErr);
            std::ostringstream missingOut;
            std::ostringstream missingErr;
            const int missingRc =
                runStatusCommand({"--quiet", "--data-dir"}, missingOut,
                                 missingErr);
            std::ostringstream strictOut;
            std::ostringstream strictErr;
            const int strictRc = runStatusCommand(
                {"--strict", "--quiet", "--data-dir=" + badRoot}, strictOut,
                strictErr);
            harness.check(
                "status --quiet 参数面：未知参数退 2 且组合与空根汇总不变",
                fixtureOk && badRc == kExitUsage && badOut.str().empty() &&
                    !badErr.str().empty() && jsonRc == kExitOk &&
                    jsonErr.str().empty() && jsonOut.str() == goodJson &&
                    emptyRc == kExitOk && emptyErr.str().empty() &&
                    emptyOut.str() == emptyQuiet &&
                    missingRc == kExitUsage && missingOut.str().empty() &&
                    strictRc == kExitMismatch && strictErr.str().empty() &&
                    strictOut.str() == badQuiet,
                "badRc=" + std::to_string(badRc) + " badOut=" +
                    badOut.str() + " badErr=" + badErr.str() +
                    " jsonRc=" + std::to_string(jsonRc) + " jsonOut=" +
                    jsonOut.str() + " emptyRc=" +
                    std::to_string(emptyRc) + " emptyOut=" +
                    emptyOut.str() + " missingRc=" +
                    std::to_string(missingRc) + " strictRc=" +
                    std::to_string(strictRc) + " strictOut=" +
                    strictOut.str());
        }
    }

    // 173–176. diff --quiet 配合 --list 只输出汇总
    {
        const std::string dqDir = work + "/diff-quiet-fixture";
        const std::string dqRoot = dqDir + "/root";
        const std::string dqBundle = dqDir + "/bundle.txt";
        const std::string dqBackupRoot = dqDir + "/backup-root";
        const std::string dqEmptyRoot = dqDir + "/empty-root";
        const std::string dqEmptyBundle = dqDir + "/empty-bundle.txt";

        const std::string dqRowAdd =
            "add\t加\t0.3000\t2\t1\t2026-01-01T00:00:00\t"
            "2026-01-02T00:00:00\tselect\t0\n";
        const std::string dqRowChanged =
            "changed\t变\t0.5000\t3\t2\t2026-01-01T00:00:00\t"
            "2026-01-02T00:00:00\tselect\t0\n";
        const std::string dqRowSame =
            "same\t同\t0.4000\t2\t1\t2026-01-01T00:00:00\t"
            "2026-01-02T00:00:00\tselect\t0\n";
        const std::string dqLocalChanged =
            "changed\t变\t0.1000\t1\t1\t2026-01-01T00:00:00\t"
            "2026-01-02T00:00:00\tselect\t0\n";
        const std::string dqUserExisting = "已有\t词";
        const std::string dqTypoExisting = "ycuo\t错";
        const std::string dqUserNew = "新词\"引号\txin\\y\x01";
        const std::string dqTypoNew = "huixn\t会心";

        const std::string dqWeightsSegment =
            dqRowAdd + dqRowChanged + dqRowSame;
        const std::string dqUserdictSegment =
            dqUserExisting + "\n" + dqUserNew + "\n";
        const std::string dqTyposSegment =
            dqTypoExisting + "\n" + dqTypoNew + "\n";
        const std::string dqBundleRaw =
            std::string(kBundleHeader) + "\n" + kWeightsSection + "\n" +
            dqWeightsSegment + kUserdictSection + "\n" +
            dqUserdictSegment + kTyposSection + "\n" + dqTyposSegment;
        const std::string dqCode = digestOf(dqBundleRaw).code;
        const std::string dqEmptyRaw =
            std::string(kBundleHeader) + "\n" + kWeightsSection + "\n" +
            kUserdictSection + "\n" + kTyposSection + "\n";
        const std::string dqEmptyCode = digestOf(dqEmptyRaw).code;
        const std::string dqLocalWeights =
            std::string(kWeightsHeader) + "\n" + dqLocalChanged + dqRowSame;
        const std::string dqSnapWeightsRaw =
            std::string(kWeightsHeader) + "\n" + dqWeightsSegment;
        const std::string dqSnapCode =
            digestOf(dqSnapWeightsRaw + dqUserdictSegment +
                     dqTyposSegment).code;
        const std::string dqSnapDir = dqBackupRoot + "/learning/backups/" +
                                      dqSnapCode;
        const bool dqFixtureOk =
            writeAll(dqBundle, dqBundleRaw) &&
            writeAll(dqRoot + "/learning/weights.tsv", dqLocalWeights) &&
            writeAll(dqRoot + "/userdict.txt", dqUserExisting + "\n") &&
            writeAll(dqRoot + "/learning/typos.tsv",
                     dqTypoExisting + "\n") &&
            writeAll(dqEmptyBundle, dqEmptyRaw) &&
            writeAll(dqEmptyRoot + "/learning/weights.tsv",
                     std::string(kWeightsHeader) + "\n") &&
            writeAll(dqEmptyRoot + "/userdict.txt", "# 注释\n") &&
            writeAll(dqEmptyRoot + "/learning/typos.tsv", "") &&
            writeAll(dqBackupRoot + "/learning/weights.tsv",
                     dqLocalWeights) &&
            writeAll(dqBackupRoot + "/userdict.txt",
                     dqUserExisting + "\n") &&
            writeAll(dqBackupRoot + "/learning/typos.tsv",
                     dqTypoExisting + "\n") &&
            writeAll(dqSnapDir + "/weights.tsv", dqSnapWeightsRaw) &&
            writeAll(dqSnapDir + "/userdict.txt", dqUserdictSegment) &&
            writeAll(dqSnapDir + "/typos.tsv", dqTyposSegment);

        const std::string dqCountLine =
            "weights_added=1 weights_changed=1 weights_same=1 "
            "weights_bad=0 userdict_added=1 typos_added=1\n";
        const std::string dqSix =
            "{\"weights_added\":1,\"weights_changed\":1,\"weights_same\":1,"
            "\"weights_bad\":0,\"userdict_added\":1,\"typos_added\":1}\n";
        const std::string dqEmptySix =
            "{\"weights_added\":0,\"weights_changed\":0,\"weights_same\":0,"
            "\"weights_bad\":0,\"userdict_added\":0,\"typos_added\":0}\n";

        std::ostringstream fullTextOut;
        std::ostringstream fullTextErr;
        const int fullTextRc = runDiffCommand(
            {dqBundle, "--code", dqCode, "--list", "--data-dir", dqRoot},
            fullTextOut, fullTextErr);
        std::ostringstream fullJsonOut;
        std::ostringstream fullJsonErr;
        const int fullJsonRc = runDiffCommand(
            {dqBundle, "--code", dqCode, "--list", "--json", "--data-dir",
             dqRoot},
            fullJsonOut, fullJsonErr);

        // 173. 文件模式 --list --quiet 文本只留首行计数
        {
            std::ostringstream quietOut;
            std::ostringstream quietErr;
            const int quietRc = runDiffCommand(
                {dqBundle, "--code", dqCode, "--list", "--quiet", "--data-dir",
                 dqRoot},
                quietOut, quietErr);
            const std::string text = fullTextOut.str();
            const bool firstLineOk =
                text.compare(0, dqCountLine.size(), dqCountLine) == 0;
            const bool oneLineOk =
                quietOut.str() == dqCountLine &&
                quietOut.str().find('\n') == quietOut.str().size() - 1;
            harness.check(
                "diff --list --quiet 文本只保留首行计数",
                dqFixtureOk && fullTextRc == kExitOk &&
                    fullTextErr.str().empty() && firstLineOk &&
                    quietRc == kExitOk && quietErr.str().empty() &&
                    oneLineOk && text.size() > dqCountLine.size(),
                "quietRc=" + std::to_string(quietRc) + " quiet=" +
                    quietOut.str() + " quietErr=" + quietErr.str() +
                    " fullRc=" + std::to_string(fullTextRc) + " full=" +
                    text);
        }

        // 174. --list --json --quiet 省略 items 数组
        {
            std::ostringstream quietOut;
            std::ostringstream quietErr;
            const int quietRc = runDiffCommand(
                {dqBundle, "--code", dqCode, "--list", "--json", "--quiet",
                 "--data-dir", dqRoot},
                quietOut, quietErr);
            const std::string listJson = fullJsonOut.str();
            const auto itemsPos = listJson.find(",\"items\":");
            const std::string stripped =
                itemsPos == std::string::npos
                    ? ""
                    : listJson.substr(0, itemsPos) + "}\n";
            std::ostringstream emptyOut;
            std::ostringstream emptyErr;
            const int emptyRc = runDiffCommand(
                {dqEmptyBundle, "--code", dqEmptyCode, "--list", "--json",
                 "--quiet", "--data-dir", dqEmptyRoot},
                emptyOut, emptyErr);
            std::ostringstream emptyFullOut;
            std::ostringstream emptyFullErr;
            const int emptyFullRc = runDiffCommand(
                {dqEmptyBundle, "--code", dqEmptyCode, "--list", "--json",
                 "--data-dir", dqEmptyRoot},
                emptyFullOut, emptyFullErr);
            const bool emptyOldKeepsItems =
                emptyFullRc == kExitOk && emptyFullErr.str().empty() &&
                emptyFullOut.str().find("\"items\":[]") !=
                    std::string::npos;
            harness.check(
                "diff --list --json --quiet 省略 items 数组",
                dqFixtureOk && fullJsonRc == kExitOk &&
                    fullJsonErr.str().empty() && itemsPos != std::string::npos &&
                    quietRc == kExitOk && quietErr.str().empty() &&
                    quietOut.str() == dqSix &&
                    quietOut.str() == stripped &&
                    quietOut.str().find("\"items\"") == std::string::npos &&
                    emptyRc == kExitOk && emptyErr.str().empty() &&
                    emptyOut.str() == dqEmptySix && emptyOldKeepsItems,
                "quietRc=" + std::to_string(quietRc) + " quiet=" +
                    quietOut.str() + " quietErr=" + quietErr.str() +
                    " stripped=" + stripped + " fullJson=" + listJson +
                    " emptyRc=" + std::to_string(emptyRc) + " empty=" +
                    emptyOut.str() + " emptyFull=" + emptyFullOut.str());
        }

        // 175. --from-backup latest --list --quiet 与文件模式一致且只读
        {
            const auto before = snapshotRoot(dqBackupRoot);
            std::ostringstream latestOut;
            std::ostringstream latestErr;
            const int latestRc = runDiffCommand(
                {"--from-backup", "latest", "--list", "--quiet", "--json",
                 "--data-dir", dqBackupRoot},
                latestOut, latestErr);
            std::ostringstream fileOut;
            std::ostringstream fileErr;
            const int fileRc = runDiffCommand(
                {dqBundle, "--code", dqCode, "--list", "--quiet", "--json",
                 "--data-dir", dqBackupRoot},
                fileOut, fileErr);
            std::ostringstream codeOut;
            std::ostringstream codeErr;
            const int codeRc = runDiffCommand(
                {"--from-backup", dqSnapCode, "--list", "--quiet",
                 "--data-dir", dqBackupRoot},
                codeOut, codeErr);
            std::ostringstream fileTextOut;
            std::ostringstream fileTextErr;
            const int fileTextRc = runDiffCommand(
                {dqBundle, "--code", dqCode, "--list", "--quiet", "--data-dir",
                 dqBackupRoot},
                fileTextOut, fileTextErr);
            const auto after = snapshotRoot(dqBackupRoot);
            harness.check(
                "diff --from-backup --list --quiet 与文件模式一致且只读",
                dqFixtureOk && latestRc == kExitOk &&
                    latestErr.str().empty() && fileRc == kExitOk &&
                    fileErr.str().empty() &&
                    latestOut.str() == fileOut.str() &&
                    latestOut.str() == dqSix && codeRc == kExitOk &&
                    codeErr.str().empty() && codeOut.str() == dqCountLine &&
                    fileTextRc == kExitOk && fileTextErr.str().empty() &&
                    codeOut.str() == fileTextOut.str() && before == after,
                "latestRc=" + std::to_string(latestRc) + " latest=" +
                    latestOut.str() + " file=" + fileOut.str() +
                    " codeRc=" + std::to_string(codeRc) + " codeOut=" +
                    codeOut.str() + " fileText=" + fileTextOut.str());
        }

        // 176. --quiet 参数面与旧口径
        {
            std::ostringstream badOut;
            std::ostringstream badErr;
            const int badRc = runDiffCommand(
                {dqBundle, "--code", dqCode, "--quiet=1"}, badOut, badErr);
            std::ostringstream repeatOut;
            std::ostringstream repeatErr;
            const int repeatRc = runDiffCommand(
                {dqBundle, "--code", dqCode, "--quiet", "--list", "--json",
                 "--quiet", "--data-dir", dqRoot},
                repeatOut, repeatErr);
            std::ostringstream textOut;
            std::ostringstream textErr;
            const int textRc = runDiffCommand(
                {dqBundle, "--code", dqCode, "--quiet", "--data-dir", dqRoot},
                textOut, textErr);
            std::ostringstream plainTextOut;
            std::ostringstream plainTextErr;
            const int plainTextRc = runDiffCommand(
                {dqBundle, "--code", dqCode, "--data-dir", dqRoot},
                plainTextOut, plainTextErr);
            std::ostringstream jsonOut;
            std::ostringstream jsonErr;
            const int jsonRc = runDiffCommand(
                {dqBundle, "--code", dqCode, "--json", "--quiet",
                 "--data-dir", dqRoot},
                jsonOut, jsonErr);
            std::ostringstream plainJsonOut;
            std::ostringstream plainJsonErr;
            const int plainJsonRc = runDiffCommand(
                {dqBundle, "--code", dqCode, "--json", "--data-dir", dqRoot},
                plainJsonOut, plainJsonErr);
            std::ostringstream wrongOut;
            std::ostringstream wrongErr;
            const int wrongRc = runDiffCommand(
                {dqBundle, "--code", "999999", "--list", "--quiet",
                 "--data-dir", dqRoot},
                wrongOut, wrongErr);
            std::ostringstream verifyOut;
            std::ostringstream verifyErr;
            const int verifyRc = runDiffCommand(
                {dqBundle, "--code", dqCode, "--list", "--quiet", "--verify",
                 "--data-dir", dqRoot},
                verifyOut, verifyErr);
            harness.check(
                "diff --quiet 参数面与旧口径",
                dqFixtureOk && dqCode != "999999" && badRc == kExitUsage &&
                    badOut.str().empty() && !badErr.str().empty() &&
                    repeatRc == kExitOk && repeatErr.str().empty() &&
                    repeatOut.str() == dqSix && textRc == kExitOk &&
                    textErr.str().empty() && plainTextRc == kExitOk &&
                    plainTextErr.str().empty() &&
                    textOut.str() == plainTextOut.str() &&
                    textOut.str() == dqCountLine && jsonRc == kExitOk &&
                    jsonErr.str().empty() && plainJsonRc == kExitOk &&
                    plainJsonErr.str().empty() &&
                    jsonOut.str() == plainJsonOut.str() &&
                    jsonOut.str() == dqSix && wrongRc == kExitMismatch &&
                    wrongOut.str().empty() &&
                    wrongErr.str() == "配对码不匹配\n" &&
                    verifyRc == kExitUsage && verifyOut.str().empty(),
                "badRc=" + std::to_string(badRc) + " badOut=" +
                    badOut.str() + " badErr=" + badErr.str() +
                    " repeatRc=" + std::to_string(repeatRc) + " repeat=" +
                    repeatOut.str() + " text=" + textOut.str() +
                    " plainText=" + plainTextOut.str() + " json=" +
                    jsonOut.str() + " plainJson=" + plainJsonOut.str() +
                    " wrongRc=" + std::to_string(wrongRc) + " wrongOut=" +
                    wrongOut.str() + " wrongErr=" + wrongErr.str() +
                    " verifyRc=" + std::to_string(verifyRc));
        }
    }

    // 177. backup --keep --quiet 文本合并成一行汇总
    {
        auto buildFixture = [&](const std::string &root,
                                std::string &code, std::string &old1,
                                std::string &old2,
                                std::string &old3) -> bool {
            const std::string backupsDir = root + "/learning/backups";
            const std::string weights =
                std::string(kWeightsHeader) + "\n" + fixtureBody;
            const std::string userdict = "# 注释\n会心\thuixin\n";
            const std::string typos = "\nhuixn\t会心\n";
            const std::string oldWeights = "# old\n";
            if (!writeAll(root + "/learning/weights.tsv", weights) ||
                !writeAll(root + "/userdict.txt", userdict) ||
                !writeAll(root + "/learning/typos.tsv", typos)) {
                return false;
            }
            const std::string material =
                readAll(root + "/learning/weights.tsv") +
                readAll(root + "/userdict.txt") +
                readAll(root + "/learning/typos.tsv");
            code = digestOf(material).code;
            auto pickOld = [&](int n) {
                std::string c = "10000" + std::to_string(n);
                if (c == code) {
                    c = "20" + c.substr(2);
                }
                return c;
            };
            old1 = pickOld(1);
            old2 = pickOld(2);
            old3 = pickOld(3);
            if (!writeAll(backupsDir + "/" + old1 + "/weights.tsv",
                          oldWeights) ||
                !writeAll(backupsDir + "/" + old2 + "/weights.tsv",
                          oldWeights) ||
                !writeAll(backupsDir + "/" + old3 + "/weights.tsv",
                          oldWeights)) {
                return false;
            }
            const auto base =
                std::filesystem::file_time_type::clock::now() -
                std::chrono::duration_cast<
                    std::filesystem::file_time_type::duration>(
                    std::chrono::hours(10));
            std::error_code timeEc;
            std::filesystem::last_write_time(
                backupsDir + "/" + old1, base, timeEc);
            std::filesystem::last_write_time(
                backupsDir + "/" + old2, base + std::chrono::hours(1),
                timeEc);
            std::filesystem::last_write_time(
                backupsDir + "/" + old3, base + std::chrono::hours(2),
                timeEc);
            return !timeEc;
        };
        auto writeTables = [&](const std::string &root) -> bool {
            return writeAll(root + "/learning/weights.tsv",
                            std::string(kWeightsHeader) + "\n" +
                                fixtureBody) &&
                writeAll(root + "/userdict.txt",
                         "# 注释\n会心\thuixin\n") &&
                writeAll(root + "/learning/typos.tsv", "\nhuixn\t会心\n");
        };
        const std::string root = work + "/backup-quiet-text-root";
        const std::string backupsDir = root + "/learning/backups";
        std::string code;
        std::string old1;
        std::string old2;
        std::string old3;
        const bool fixtureOk =
            buildFixture(root, code, old1, old2, old3);
        const std::string weights = readAll(root + "/learning/weights.tsv");
        const std::string userdict = readAll(root + "/userdict.txt");
        const std::string typos = readAll(root + "/learning/typos.tsv");
        const std::string material = weights + userdict + typos;
        const std::string expected = "code=" + code + " files=3 bytes=" +
            std::to_string(material.size()) + " kept=2 removed=2\n";
        std::ostringstream out;
        std::ostringstream err;
        const int rc =
            runBackup(root, true, false, false, 2, out, err, true);
        std::error_code existsEc;
        const bool haveNew =
            std::filesystem::exists(backupsDir + "/" + code, existsEc);
        const bool haveOld3 =
            std::filesystem::exists(backupsDir + "/" + old3, existsEc);
        const bool oldGone =
            !std::filesystem::exists(backupsDir + "/" + old1, existsEc) &&
            !std::filesystem::exists(backupsDir + "/" + old2, existsEc);
        const bool tablesSame =
            readAll(root + "/learning/weights.tsv") == weights &&
            readAll(root + "/userdict.txt") == userdict &&
            readAll(root + "/learning/typos.tsv") == typos;
        harness.check(
            "backup --keep --quiet 文本合并成一行汇总",
            fixtureOk && rc == kExitOk && err.str().empty() &&
                out.str() == expected && haveNew && haveOld3 && oldGone &&
                tablesSame,
            "rc=" + std::to_string(rc) + " out=" + out.str() +
                " err=" + err.str() + " expected=" + expected +
                " haveNew=" + (haveNew ? "true" : "false") +
                " haveOld3=" + (haveOld3 ? "true" : "false") +
                " oldGone=" + (oldGone ? "true" : "false") +
                " tablesSame=" + (tablesSame ? "true" : "false"));
    }

    // 178. backup --quiet 无 --keep 与 JSON 口径不变
    {
        const std::string weights =
            std::string(kWeightsHeader) + "\n" + fixtureBody;
        const std::string userdict = "# 注释\n会心\thuixin\n";
        const std::string typos = "\nhuixn\t会心\n";
        const std::string material = weights + userdict + typos;
        const std::string code = digestOf(material).code;
        auto buildFixture = [&](const std::string &root) -> bool {
            const std::string backupsDir = root + "/learning/backups";
            const std::string oldWeights = "# old\n";
            if (!writeAll(root + "/learning/weights.tsv", weights) ||
                !writeAll(root + "/userdict.txt", userdict) ||
                !writeAll(root + "/learning/typos.tsv", typos)) {
                return false;
            }
            auto pickOld = [&](int n) {
                std::string c = "10000" + std::to_string(n);
                if (c == code) {
                    c = "20" + c.substr(2);
                }
                return c;
            };
            const std::string old1 = pickOld(1);
            const std::string old2 = pickOld(2);
            const std::string old3 = pickOld(3);
            if (!writeAll(backupsDir + "/" + old1 + "/weights.tsv",
                          oldWeights) ||
                !writeAll(backupsDir + "/" + old2 + "/weights.tsv",
                          oldWeights) ||
                !writeAll(backupsDir + "/" + old3 + "/weights.tsv",
                          oldWeights)) {
                return false;
            }
            const auto base =
                std::filesystem::file_time_type::clock::now() -
                std::chrono::duration_cast<
                    std::filesystem::file_time_type::duration>(
                    std::chrono::hours(10));
            std::error_code timeEc;
            std::filesystem::last_write_time(
                backupsDir + "/" + old1, base, timeEc);
            std::filesystem::last_write_time(
                backupsDir + "/" + old2, base + std::chrono::hours(1),
                timeEc);
            std::filesystem::last_write_time(
                backupsDir + "/" + old3, base + std::chrono::hours(2),
                timeEc);
            return !timeEc;
        };
        auto writeTables = [&](const std::string &root) -> bool {
            return writeAll(root + "/learning/weights.tsv", weights) &&
                writeAll(root + "/userdict.txt", userdict) &&
                writeAll(root + "/learning/typos.tsv", typos);
        };
        bool fixtureOk = true;
        // 文本 keep=0：独立根，quiet 与默认逐字节一致
        const std::string tqRoot = work + "/backup-quiet-nokeep-text-a";
        const std::string tpRoot = work + "/backup-quiet-nokeep-text-b";
        fixtureOk = fixtureOk && writeTables(tqRoot) && writeTables(tpRoot);
        std::ostringstream tqOut;
        std::ostringstream tqErr;
        std::ostringstream tpOut;
        std::ostringstream tpErr;
        const int tqRc =
            runBackup(tqRoot, true, false, false, 0, tqOut, tqErr, true);
        const int tpRc =
            runBackup(tpRoot, true, false, false, 0, tpOut, tpErr);
        const bool textSame = tqRc == kExitOk && tpRc == kExitOk &&
            tqErr.str().empty() && tpErr.str().empty() &&
            !tqOut.str().empty() && tqOut.str() == tpOut.str();
        // JSON keep=2：独立同构根，quiet 与非 quiet 逐字节一致
        const std::string jqRoot = work + "/backup-quiet-json-keep-a";
        const std::string jpRoot = work + "/backup-quiet-json-keep-b";
        fixtureOk = fixtureOk && buildFixture(jqRoot) &&
            buildFixture(jpRoot);
        std::ostringstream jqOut;
        std::ostringstream jqErr;
        std::ostringstream jpOut;
        std::ostringstream jpErr;
        const int jqRc =
            runBackup(jqRoot, true, true, false, 2, jqOut, jqErr, true);
        const int jpRc =
            runBackup(jpRoot, true, true, false, 2, jpOut, jpErr);
        const bool jsonKeepSame = jqRc == kExitOk && jpRc == kExitOk &&
            jqErr.str().empty() && jpErr.str().empty() &&
            jqOut.str().find("\"keep\":2") != std::string::npos &&
            jqOut.str() == jpOut.str();
        // JSON keep=0：独立根，quiet 与非 quiet 逐字节一致
        const std::string jnqRoot = work + "/backup-quiet-json-nokeep-a";
        const std::string jnpRoot = work + "/backup-quiet-json-nokeep-b";
        fixtureOk = fixtureOk && writeTables(jnqRoot) &&
            writeTables(jnpRoot);
        std::ostringstream jnqOut;
        std::ostringstream jnqErr;
        std::ostringstream jnpOut;
        std::ostringstream jnpErr;
        const int jnqRc =
            runBackup(jnqRoot, true, true, false, 0, jnqOut, jnqErr, true);
        const int jnpRc =
            runBackup(jnpRoot, true, true, false, 0, jnpOut, jnpErr);
        const bool jsonNoKeepSame = jnqRc == kExitOk && jnpRc == kExitOk &&
            jnqErr.str().empty() && jnpErr.str().empty() &&
            !jnqOut.str().empty() && jnqOut.str() == jnpOut.str();
        harness.check(
            "backup --quiet 无 --keep 与 JSON 口径不变",
            fixtureOk && textSame && jsonKeepSame && jsonNoKeepSame,
            "fixtureOk=" + std::string(fixtureOk ? "true" : "false") +
                " tqRc=" + std::to_string(tqRc) + " tqOut=" + tqOut.str() +
                " tpRc=" + std::to_string(tpRc) + " tpOut=" + tpOut.str() +
                " jqRc=" + std::to_string(jqRc) + " jqOut=" + jqOut.str() +
                " jpRc=" + std::to_string(jpRc) + " jpOut=" + jpOut.str() +
                " jnqRc=" + std::to_string(jnqRc) +
                " jnqOut=" + jnqOut.str() + " jnpRc=" +
                std::to_string(jnpRc) + " jnpOut=" + jnpOut.str());
    }

    // 179. backup --dry-run --quiet 口径不变且不建目录
    {
        const std::string weights =
            std::string(kWeightsHeader) + "\n" + fixtureBody;
        const std::string userdict = "# 注释\n会心\thuixin\n";
        const std::string typos = "\nhuixn\t会心\n";
        auto writeTables = [&](const std::string &root) -> bool {
            return writeAll(root + "/learning/weights.tsv", weights) &&
                writeAll(root + "/userdict.txt", userdict) &&
                writeAll(root + "/learning/typos.tsv", typos);
        };
        const std::string tqRoot = work + "/backup-quiet-dry-text-a";
        const std::string tpRoot = work + "/backup-quiet-dry-text-b";
        const std::string jqRoot = work + "/backup-quiet-dry-json-a";
        const std::string jpRoot = work + "/backup-quiet-dry-json-b";
        const bool wrote = writeTables(tqRoot) && writeTables(tpRoot) &&
            writeTables(jqRoot) && writeTables(jpRoot);
        std::ostringstream tqOut;
        std::ostringstream tqErr;
        std::ostringstream tpOut;
        std::ostringstream tpErr;
        const int tqRc =
            runBackup(tqRoot, true, false, true, 0, tqOut, tqErr, true);
        const int tpRc =
            runBackup(tpRoot, true, false, true, 0, tpOut, tpErr);
        std::ostringstream jqOut;
        std::ostringstream jqErr;
        std::ostringstream jpOut;
        std::ostringstream jpErr;
        const int jqRc =
            runBackup(jqRoot, true, true, true, 0, jqOut, jqErr, true);
        const int jpRc =
            runBackup(jpRoot, true, true, true, 0, jpOut, jpErr);
        std::error_code existsEc;
        const bool noBackupsDir =
            !std::filesystem::exists(tqRoot + "/learning/backups",
                                     existsEc) &&
            !std::filesystem::exists(tpRoot + "/learning/backups",
                                     existsEc) &&
            !std::filesystem::exists(jqRoot + "/learning/backups",
                                     existsEc) &&
            !std::filesystem::exists(jpRoot + "/learning/backups",
                                     existsEc);
        const bool textSame = tqRc == kExitOk && tpRc == kExitOk &&
            tqErr.str().empty() && tpErr.str().empty() &&
            !tqOut.str().empty() && tqOut.str() == tpOut.str();
        const bool jsonSame = jqRc == kExitOk && jpRc == kExitOk &&
            jqErr.str().empty() && jpErr.str().empty() &&
            !jqOut.str().empty() && jqOut.str() == jpOut.str();
        harness.check(
            "backup --dry-run --quiet 口径不变且不建目录",
            wrote && noBackupsDir && textSame && jsonSame,
            "wrote=" + std::string(wrote ? "true" : "false") +
                " noBackupsDir=" +
                std::string(noBackupsDir ? "true" : "false") +
                " tqRc=" + std::to_string(tqRc) + " tqOut=" + tqOut.str() +
                " tpRc=" + std::to_string(tpRc) + " tpOut=" + tpOut.str() +
                " jqRc=" + std::to_string(jqRc) + " jqOut=" + jqOut.str() +
                " jpRc=" + std::to_string(jpRc) + " jpOut=" + jpOut.str());
    }

    // 180. backup --quiet 参数面与旧口径
    {
        const std::string weights =
            std::string(kWeightsHeader) + "\n" + fixtureBody;
        const std::string userdict = "# 注释\n会心\thuixin\n";
        const std::string typos = "\nhuixn\t会心\n";
        const std::string material = weights + userdict + typos;
        const std::string code = digestOf(material).code;
        auto buildFixture = [&](const std::string &root) -> bool {
            const std::string backupsDir = root + "/learning/backups";
            const std::string oldWeights = "# old\n";
            if (!writeAll(root + "/learning/weights.tsv", weights) ||
                !writeAll(root + "/userdict.txt", userdict) ||
                !writeAll(root + "/learning/typos.tsv", typos)) {
                return false;
            }
            auto pickOld = [&](int n) {
                std::string c = "10000" + std::to_string(n);
                if (c == code) {
                    c = "20" + c.substr(2);
                }
                return c;
            };
            const std::string old1 = pickOld(1);
            const std::string old2 = pickOld(2);
            const std::string old3 = pickOld(3);
            if (!writeAll(backupsDir + "/" + old1 + "/weights.tsv",
                          oldWeights) ||
                !writeAll(backupsDir + "/" + old2 + "/weights.tsv",
                          oldWeights) ||
                !writeAll(backupsDir + "/" + old3 + "/weights.tsv",
                          oldWeights)) {
                return false;
            }
            const auto base =
                std::filesystem::file_time_type::clock::now() -
                std::chrono::duration_cast<
                    std::filesystem::file_time_type::duration>(
                    std::chrono::hours(10));
            std::error_code timeEc;
            std::filesystem::last_write_time(
                backupsDir + "/" + old1, base, timeEc);
            std::filesystem::last_write_time(
                backupsDir + "/" + old2, base + std::chrono::hours(1),
                timeEc);
            std::filesystem::last_write_time(
                backupsDir + "/" + old3, base + std::chrono::hours(2),
                timeEc);
            return !timeEc;
        };
        auto writeTables = [&](const std::string &root) -> bool {
            return writeAll(root + "/learning/weights.tsv", weights) &&
                writeAll(root + "/userdict.txt", userdict) &&
                writeAll(root + "/learning/typos.tsv", typos);
        };
        std::string exe;
        std::error_code exeEc;
        exe = std::filesystem::read_symlink("/proc/self/exe", exeEc).string();
        if (exeEc) {
            exe.clear();
        }
        auto exitIs = [](int sysRc, int want) {
            return sysRc != -1 && WIFEXITED(sysRc) &&
                WEXITSTATUS(sysRc) == want;
        };
        auto runCli = [&](const std::string &args, const std::string &tag,
                          std::string &capturedOut, std::string &capturedErr,
                          int &sysRc) {
            const std::string outPath =
                work + "/backup-quiet-cli-" + tag + "-out.txt";
            const std::string errPath =
                work + "/backup-quiet-cli-" + tag + "-err.txt";
            const std::string cmd = "'" + exe + "' " + args +
                " > '" + outPath + "' 2> '" + errPath + "'";
            sysRc = std::system(cmd.c_str());
            capturedOut.clear();
            capturedErr.clear();
            std::error_code capEc;
            if (std::filesystem::exists(outPath, capEc)) {
                std::ifstream in(outPath, std::ios::binary);
                capturedOut.assign(
                    std::istreambuf_iterator<char>(in),
                    std::istreambuf_iterator<char>());
            }
            if (std::filesystem::exists(errPath, capEc)) {
                std::ifstream in(errPath, std::ios::binary);
                capturedErr.assign(
                    std::istreambuf_iterator<char>(in),
                    std::istreambuf_iterator<char>());
            }
        };
        const std::string singleRoot = work + "/backup-quiet-cli-single";
        const std::string doubleRoot = work + "/backup-quiet-cli-double";
        const std::string firstRoot = work + "/backup-quiet-cli-first";
        const std::string plainRoot = work + "/backup-quiet-cli-plain";
        const std::string badRoot = work + "/backup-quiet-cli-bad";
        const bool fixturesOk = buildFixture(singleRoot) &&
            buildFixture(doubleRoot) && buildFixture(firstRoot) &&
            buildFixture(plainRoot) && writeTables(badRoot);
        const std::string expectedOne = "code=" + code + " files=3 bytes=" +
            std::to_string(material.size()) + " kept=2 removed=2\n";
        const std::string expectedTwo = "code=" + code + " files=3 bytes=" +
            std::to_string(material.size()) +
            "\nkept=2 removed=2\n";
        bool cliOk = fixturesOk && !exe.empty();
        std::string detail;
        std::string singleOut;
        std::string singleErr;
        int singleSys = -1;
        if (!exe.empty()) {
            runCli("backup --keep 2 --quiet --data-dir '" + singleRoot + "'",
                   "single", singleOut, singleErr, singleSys);
        }
        const bool singleOk = exitIs(singleSys, kExitOk) &&
            singleOut == expectedOne && singleErr.empty();
        cliOk = cliOk && singleOk;
        if (!singleOk) {
            detail += " singleRc=" + std::to_string(singleSys) +
                " singleOut=" + singleOut + " singleErr=" + singleErr;
        }
        const auto badBefore = snapshotRoot(badRoot);
        std::string badOut;
        std::string badErr;
        int badSys = -1;
        if (!exe.empty()) {
            runCli("backup --quiet=1 --data-dir '" + badRoot + "'", "bad",
                   badOut, badErr, badSys);
        }
        const auto badAfter = snapshotRoot(badRoot);
        const bool badOk = exitIs(badSys, kExitUsage) && badOut.empty() &&
            !badErr.empty() && badBefore == badAfter;
        cliOk = cliOk && badOk;
        if (!badOk) {
            detail += " badRc=" + std::to_string(badSys) + " badOut=" +
                badOut + " badErrLen=" + std::to_string(badErr.size()) +
                " badSame=" +
                (badBefore == badAfter ? "true" : "false");
        }
        std::string doubleOut;
        std::string doubleErr;
        int doubleSys = -1;
        if (!exe.empty()) {
            runCli("backup --keep 2 --quiet --quiet --data-dir '" +
                       doubleRoot + "'",
                   "double", doubleOut, doubleErr, doubleSys);
        }
        const bool doubleOk = exitIs(doubleSys, kExitOk) &&
            doubleOut == expectedOne && doubleOut == singleOut &&
            doubleErr.empty();
        cliOk = cliOk && doubleOk;
        if (!doubleOk) {
            detail += " doubleRc=" + std::to_string(doubleSys) +
                " doubleOut=" + doubleOut + " doubleErr=" + doubleErr;
        }
        std::string firstOut;
        std::string firstErr;
        int firstSys = -1;
        if (!exe.empty()) {
            runCli("backup --quiet --keep 2 --data-dir '" + firstRoot + "'",
                   "first", firstOut, firstErr, firstSys);
        }
        const bool firstOk = exitIs(firstSys, kExitOk) &&
            firstOut == expectedOne && firstOut == singleOut &&
            firstErr.empty();
        cliOk = cliOk && firstOk;
        if (!firstOk) {
            detail += " firstRc=" + std::to_string(firstSys) +
                " firstOut=" + firstOut + " firstErr=" + firstErr;
        }
        std::string plainOut;
        std::string plainErr;
        int plainSys = -1;
        if (!exe.empty()) {
            runCli("backup --keep 2 --data-dir '" + plainRoot + "'", "plain",
                   plainOut, plainErr, plainSys);
        }
        const bool plainOk = exitIs(plainSys, kExitOk) &&
            plainOut == expectedTwo && plainOut != expectedOne &&
            plainErr.empty();
        cliOk = cliOk && plainOk;
        if (!plainOk) {
            detail += " plainRc=" + std::to_string(plainSys) + " plainOut=" +
                plainOut + " plainErr=" + plainErr;
        }
        harness.check("backup --quiet 参数面与旧口径", cliOk, detail);
    }

    // 181. pull --backup --keep --quiet 文本合并成一行汇总
    {
        std::string detail;
        const bool ok = selftestPullQuietText(work, detail);
        harness.check("pull --backup --keep --quiet 文本合并成一行汇总", ok,
                      detail);
    }

    // 182. pull --quiet 无 --backup 与 JSON 口径不变
    {
        std::string detail;
        const bool ok = selftestPullQuietNoBackupJson(work, detail);
        harness.check("pull --quiet 无 --backup 与 JSON 口径不变", ok, detail);
    }

    // 183. pull --from-backup --quiet 文本合并与 --verify 口径
    {
        std::string detail;
        const bool ok = selftestPullQuietFromBackup(work, detail);
        harness.check("pull --from-backup --quiet 文本合并与 --verify 口径",
                      ok, detail);
    }

    // 184. pull --quiet 参数面与旧口径
    {
        std::string detail;
        const bool ok = selftestPullQuietArgs(work, detail);
        harness.check("pull --quiet 参数面与旧口径", ok, detail);
    }

    // 185. unbundle --backup --keep --quiet 文本合并成一行汇总
    {
        std::string detail;
        const bool ok = selftestUnbundleQuietText(work, detail);
        harness.check("unbundle --backup --keep --quiet 文本合并成一行汇总",
                      ok, detail);
    }

    // 186. unbundle --quiet 无 --backup 与 JSON 口径不变
    {
        std::string detail;
        const bool ok = selftestUnbundleQuietNoBackupJson(work, detail);
        harness.check("unbundle --quiet 无 --backup 与 JSON 口径不变", ok,
                      detail);
    }

    // 187. unbundle --from-backup --quiet 文本合并与 --verify 口径
    {
        std::string detail;
        const bool ok = selftestUnbundleQuietFromBackup(work, detail);
        harness.check("unbundle --from-backup --quiet 文本合并与 --verify 口径",
                      ok, detail);
    }

    // 188. unbundle --quiet 参数面与旧口径
    {
        std::string detail;
        const bool ok = selftestUnbundleQuietArgs(work, detail);
        harness.check("unbundle --quiet 参数面与旧口径", ok, detail);
    }

    // 189. --version --json 输出裸版本号单行 JSON 且不建目录
    {
        std::string detail;
        const bool ok = selftestVersionJson(work, detail);
        harness.check("--version --json 输出裸版本号单行 JSON 且不建目录",
                      ok, detail);
    }

    // 190. 三张自定义用户表 bundle → 清空 → unbundle 往返一致（行数与逐字节内容）
    {
        const std::string root = work + "/custom-roundtrip-root";
        const std::string bundleFile2 = work + "/custom-roundtrip-bundle.txt";
        const std::string customEmoji =
            "# 表情用户表\nwx\t😊\t微笑\nxy\t😄\t大笑\n";
        const std::string customSymbols = "s1\t， 。 ？\t标点\n";
        const std::string customKaomoji = "开心\t(＾▽＾)\n生气\t(╯°□°）╯\n";
        const std::string fixtureWeights =
            std::string(kWeightsHeader) + "\n" + fixtureBody;
        const bool fixtureOk =
            writeAll(root + "/learning/weights.tsv", fixtureWeights) &&
            writeAll(root + "/userdict.txt", "会心\thuixin\n") &&
            writeAll(root + "/learning/typos.tsv", "huixn\t会心\n") &&
            writeAll(root + "/emoji-user.tsv", customEmoji) &&
            writeAll(root + "/symbols-user.tsv", customSymbols) &&
            writeAll(root + "/kaomoji-user.tsv", customKaomoji);
        const std::size_t rowsBefore[3] = {2, 1, 2};
        const std::string emojiData = "wx\t😊\t微笑\nxy\t😄\t大笑\n";
        std::ostringstream bundleOut;
        std::ostringstream bundleErr;
        const int bundleRc = runBundle(bundleFile2, root, true, false,
                                       bundleOut, bundleErr);
        const std::string bundleLine = bundleOut.str();
        const std::string bundleRaw = readAll(bundleFile2);
        const auto emojiPos = bundleRaw.find(kEmojiUserSection);
        const auto symbolsPos = bundleRaw.find(kSymbolsUserSection);
        const auto kaomojiPos = bundleRaw.find(kKaomojiUserSection);
        const bool bundleShapeOk =
            bundleRc == kExitOk && bundleErr.str().empty() &&
            emojiPos != std::string::npos && symbolsPos != std::string::npos &&
            kaomojiPos != std::string::npos && emojiPos < symbolsPos &&
            symbolsPos < kaomojiPos &&
            bundleRaw.find("wx\t😊\t微笑") != std::string::npos &&
            bundleRaw.find("s1\t， 。 ？\t标点") != std::string::npos &&
            bundleRaw.find("开心\t(＾▽＾)") != std::string::npos &&
            bundleLine.find(" emoji_user=2 symbols_user=1 kaomoji_user=2") !=
                std::string::npos;
        std::string code = "000000";
        if (bundleLine.size() > 5) {
            code = bundleLine.substr(5, 6);
        }
        std::error_code clearEc;
        std::filesystem::remove_all(root, clearEc);
        std::ostringstream unbundleOut;
        std::ostringstream unbundleErr;
        const int unbundleRc =
            runUnbundle(bundleFile2, code, root, true, false, false,
                        unbundleOut, unbundleErr);
        const std::string out = unbundleOut.str();
        const bool restored =
            readAll(root + "/emoji-user.tsv") == emojiData &&
            readAll(root + "/symbols-user.tsv") == customSymbols &&
            readAll(root + "/kaomoji-user.tsv") == customKaomoji &&
            countDataLines(readAll(root + "/emoji-user.tsv")) ==
                rowsBefore[0] &&
            countDataLines(readAll(root + "/symbols-user.tsv")) ==
                rowsBefore[1] &&
            countDataLines(readAll(root + "/kaomoji-user.tsv")) ==
                rowsBefore[2];
        const bool countsOk =
            out.find("emoji_user_added=2 symbols_user_added=1 "
                     "kaomoji_user_added=2") != std::string::npos;
        harness.check(
            "custom 三表导出清空导入往返一致",
            fixtureOk && !clearEc && bundleShapeOk &&
                unbundleRc == kExitOk && unbundleErr.str().empty() &&
                restored && countsOk,
            "bundleRc=" + std::to_string(bundleRc) + " unbundleRc=" +
                std::to_string(unbundleRc) + " rows=" +
                std::to_string(rowsBefore[0]) + "/" +
                std::to_string(rowsBefore[1]) + "/" +
                std::to_string(rowsBefore[2]) + " out=" + out + " err=" +
                unbundleErr.str());
    }

    // 191. pull 也接纳 bundle 并导入三张自定义表；sha256 派生配对码不匹配时拒绝
    {
        const std::string bundleFile2 = work + "/custom-roundtrip-bundle.txt";
        const std::string bundleRaw = readAll(bundleFile2);
        const std::string code = digestOf(bundleRaw).code;
        const std::string pullRoot = work + "/custom-pull-root";
        std::ostringstream pullOut;
        std::ostringstream pullErr;
        const int pullRc = runPull(bundleFile2, code, pullRoot, true, false,
                                   false, pullOut, pullErr);
        const bool pullOk = pullRc == kExitOk && pullErr.str().empty() &&
            readAll(pullRoot + "/emoji-user.tsv").find("wx\t😊\t微笑") !=
                std::string::npos &&
            readAll(pullRoot + "/symbols-user.tsv").find("s1\t") !=
                std::string::npos &&
            readAll(pullRoot + "/kaomoji-user.tsv").find("开心\t(＾▽＾)") !=
                std::string::npos;
        const std::string tamperedFile = work + "/custom-tampered.txt";
        std::string tampered = bundleRaw;
        const auto pos = tampered.find("wx\t😊\t微笑");
        if (pos != std::string::npos) {
            const std::string oldLine = "wx\t😊\t微笑";
            tampered.replace(pos, oldLine.size(), "wx\t😈\t篡改");
        }
        const bool wroteTampered = writeAll(tamperedFile, tampered);
        const std::string rejectRoot = work + "/custom-reject-root";
        std::ostringstream rejectOut;
        std::ostringstream rejectErr;
        const int rejectRc = runUnbundle(tamperedFile, code, rejectRoot, true,
                                         false, false, rejectOut, rejectErr);
        const bool rejected = rejectRc == kExitMismatch &&
            rejectOut.str().empty() &&
            rejectErr.str().find("配对码不匹配") != std::string::npos &&
            !std::filesystem::exists(rejectRoot + "/emoji-user.tsv") &&
            digestOf(tampered).code != code;
        harness.check("custom 三表 pull 与 sha256 不匹配拒绝",
                      pullOk && wroteTampered && rejected,
                      "pullRc=" + std::to_string(pullRc) + " pullOut=" +
                          pullOut.str() + " rejectRc=" +
                          std::to_string(rejectRc) + " rejectErr=" +
                          rejectErr.str());
    }

    std::filesystem::remove_all(work, ec);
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
            std::cout << "huixin-sync " << HUIXIN_VERSION << '\n';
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
    if (command == "code") {
        std::string file;
        bool haveFile = false;
        bool json = false;
        for (int i = 2; i < argc; ++i) {
            const std::string arg = argv[i];
            if (arg == "--json") {
                json = true;
            } else if (arg.empty() || arg[0] == '-') {
                usage(std::cerr);
                return kExitUsage;
            } else if (haveFile) {
                usage(std::cerr);
                return kExitUsage;
            } else {
                file = arg;
                haveFile = true;
            }
        }
        if (!haveFile) {
            usage(std::cerr);
            return kExitUsage;
        }
        return runCode(file, json, std::cout, std::cerr);
    }
    if (command == "pull") {
        if (argc < 3) {
            usage(std::cerr);
            return kExitUsage;
        }
        std::vector<std::string> args;
        args.reserve(static_cast<std::size_t>(argc - 2));
        for (int i = 2; i < argc; ++i) {
            args.emplace_back(argv[i]);
        }
        return runPullCommand(args, std::cout, std::cerr);
    }
    if (command == "pack") {
        std::vector<std::string> args;
        for (int i = 2; i < argc; ++i) {
            args.emplace_back(argv[i]);
        }
        return runPackCommand(args, std::cout, std::cerr);
    }
    if (command == "bundle") {
        std::vector<std::string> args;
        for (int i = 2; i < argc; ++i) {
            args.emplace_back(argv[i]);
        }
        return runBundleCommand(args, std::cout, std::cerr);
    }
    if (command == "unbundle") {
        std::vector<std::string> args;
        for (int i = 2; i < argc; ++i) {
            args.emplace_back(argv[i]);
        }
        return runUnbundleCommand(args, std::cout, std::cerr);
    }
    if (command == "diff") {
        std::vector<std::string> args;
        for (int i = 2; i < argc; ++i) {
            args.emplace_back(argv[i]);
        }
        return runDiffCommand(args, std::cout, std::cerr);
    }
    if (command == "backup") {
        bool haveDataDir = false;
        bool json = false;
        bool dryRun = false;
        bool quiet = false;
        int keep = 0;
        std::string dataDir;
        for (int i = 2; i < argc; ++i) {
            const std::string arg = argv[i];
            bool isKeep = false;
            std::string keepRaw;
            if (arg == "--json") {
                json = true;
            } else if (arg == "--dry-run") {
                dryRun = true;
            } else if (arg == "--quiet") {
                quiet = true;
            } else if (arg == "--keep") {
                if (i + 1 >= argc) {
                    usage(std::cerr);
                    return kExitUsage;
                }
                keepRaw = argv[++i];
                isKeep = true;
            } else if (arg.rfind("--keep=", 0) == 0) {
                keepRaw = arg.substr(7);
                isKeep = true;
            } else if (arg == "--data-dir") {
                if (i + 1 >= argc) {
                    usage(std::cerr);
                    return kExitUsage;
                }
                dataDir = argv[++i];
                haveDataDir = true;
            } else if (arg.rfind("--data-dir=", 0) == 0) {
                dataDir = arg.substr(11);
                haveDataDir = true;
            } else {
                usage(std::cerr);
                return kExitUsage;
            }
            if (isKeep) {
                if (keepRaw.empty()) {
                    usage(std::cerr);
                    return kExitUsage;
                }
                long long value = 0;
                bool digitsOk = true;
                for (char c : keepRaw) {
                    if (c < '0' || c > '9') {
                        digitsOk = false;
                        break;
                    }
                    value = value * 10 + (c - '0');
                    if (value > 2147483647LL) {
                        digitsOk = false;
                        break;
                    }
                }
                if (!digitsOk || value < 1) {
                    usage(std::cerr);
                    return kExitUsage;
                }
                keep = static_cast<int>(value);
            }
        }
        if (keep > 0 && dryRun) {
            usage(std::cerr);
            return kExitUsage;
        }
        return runBackup(dataDir, haveDataDir, json, dryRun, keep,
                         std::cout, std::cerr, quiet);
    }
    if (command == "backups") {
        std::vector<std::string> args;
        args.reserve(static_cast<std::size_t>(argc - 2));
        for (int i = 2; i < argc; ++i) {
            args.emplace_back(argv[i]);
        }
        return runBackupsCommand(args, std::cout, std::cerr);
    }
    if (command == "restore") {
        std::string code;
        bool haveCode = false;
        bool latest = false;
        bool haveDataDir = false;
        bool dryRun = false;
        bool verify = false;
        bool backup = false;
        bool exact = false;
        bool json = false;
        int keep = 0;
        std::string dataDir;
        for (int i = 2; i < argc; ++i) {
            const std::string arg = argv[i];
            bool isKeep = false;
            std::string keepRaw;
            if (arg == "--dry-run") {
                dryRun = true;
            } else if (arg == "--verify") {
                verify = true;
            } else if (arg == "--backup") {
                backup = true;
            } else if (arg == "--exact") {
                exact = true;
            } else if (arg == "--json") {
                json = true;
            } else if (arg == "--latest") {
                latest = true;
            } else if (arg == "--keep") {
                if (i + 1 >= argc) {
                    usage(std::cerr);
                    return kExitUsage;
                }
                keepRaw = argv[++i];
                isKeep = true;
            } else if (arg.rfind("--keep=", 0) == 0) {
                keepRaw = arg.substr(7);
                isKeep = true;
            } else if (arg == "--data-dir") {
                if (i + 1 >= argc) {
                    usage(std::cerr);
                    return kExitUsage;
                }
                dataDir = argv[++i];
                haveDataDir = true;
            } else if (arg.rfind("--data-dir=", 0) == 0) {
                dataDir = arg.substr(11);
                haveDataDir = true;
            } else if (!arg.empty() && arg[0] == '-') {
                usage(std::cerr);
                return kExitUsage;
            } else if (haveCode) {
                usage(std::cerr);
                return kExitUsage;
            } else {
                code = arg;
                haveCode = true;
            }
            if (isKeep) {
                if (keepRaw.empty()) {
                    usage(std::cerr);
                    return kExitUsage;
                }
                long long value = 0;
                bool digitsOk = true;
                for (char c : keepRaw) {
                    if (c < '0' || c > '9') {
                        digitsOk = false;
                        break;
                    }
                    value = value * 10 + (c - '0');
                    if (value > 2147483647LL) {
                        digitsOk = false;
                        break;
                    }
                }
                if (!digitsOk || value < 1) {
                    usage(std::cerr);
                    return kExitUsage;
                }
                keep = static_cast<int>(value);
            }
        }
        if ((latest && haveCode) || (!latest && !haveCode) ||
            (!latest && !isSixDigits(code))) {
            usage(std::cerr);
            return kExitUsage;
        }
        if (keep > 0 && !backup) {
            usage(std::cerr);
            return kExitUsage;
        }
        if (keep > 0 && dryRun) {
            usage(std::cerr);
            return kExitUsage;
        }
        if (latest) {
            return runRestoreLatest(dataDir, haveDataDir, dryRun, verify,
                                    backup, exact, json, std::cout,
                                    std::cerr, keep);
        }
        return runRestore(code, dataDir, haveDataDir, dryRun, verify, backup,
                          exact, json, std::cout, std::cerr, keep);
    }
    if (command == "verify") {
        return dispatchVerify(argc, argv, std::cout, std::cerr);
    }
    if (command == "prune") {
        return dispatchPrune(argc, argv, std::cout, std::cerr);
    }
    if (command == "status") {
        std::vector<std::string> args;
        for (int i = 2; i < argc; ++i) {
            args.emplace_back(argv[i]);
        }
        return runStatusCommand(args, std::cout, std::cerr);
    }
    usage(std::cerr);
    return kExitUsage;
}
