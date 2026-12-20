// huixin-doctor-probe：诊断工具的离线断言。
// 夹具只落在 build/ 下：空数据根、3 条正向 + 1 条抑制、坏行、weights.tsv
// 是目录、weights.tsv 读不了、敲错表 2 好 1 坏，六套；
// 全程在同一进程里调 doctor 的 run()，不起子进程，绝不碰用户目录。
// 只读断言用 SHA-256 对夹具目录逐文件比对，读前读后必须一致。
// 输出每行 PASS/FAIL\t<名字>\t<细节>，末行 total=<n> pass=<n> fail=<n>。
// 退出码：0 全过，1 有失败，3 夹具写不进去。

#include "doctor.h"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <sstream>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

namespace {

int gTotal = 0;
int gFailures = 0;

bool check(const std::string &name, bool ok, const std::string &detail) {
    ++gTotal;
    if (!ok) {
        ++gFailures;
    }
    std::printf("%s\t%s\t%s\n", ok ? "PASS" : "FAIL", name.c_str(),
                detail.c_str());
    return ok;
}

// ---- SHA-256：只给夹具快照用，避免依赖外部命令 ----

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

std::string readWholeFile(const std::filesystem::path &path) {
    std::ifstream input(path, std::ios::binary);
    return std::string((std::istreambuf_iterator<char>(input)),
                       std::istreambuf_iterator<char>());
}

/// 夹具目录的完整快照：相对路径 → 内容 SHA-256，按路径排序。
/// 多一个文件、少一个文件、内容改一个字节，结果都不同。
std::map<std::string, std::string> snapshot(const std::filesystem::path &root) {
    std::map<std::string, std::string> out;
    std::error_code ec;
    if (!std::filesystem::is_directory(root, ec) || ec) {
        return out;
    }
    for (const auto &entry :
         std::filesystem::recursive_directory_iterator(root, ec)) {
        if (!entry.is_regular_file(ec) || ec) {
            continue;
        }
        Sha256 hash;
        hash.update(readWholeFile(entry.path()));
        out[std::filesystem::relative(entry.path(), root).string()] =
            hash.hex();
    }
    return out;
}

std::string describeSnapshot(const std::map<std::string, std::string> &files) {
    std::string out;
    for (const auto &[path, digest] : files) {
        out += path + "=" + digest + " ";
    }
    if (!out.empty()) {
        out.pop_back();
    }
    return out;
}

// ---- 夹具 ----

bool createDirectories(const std::filesystem::path &path, std::string &reason) {
    std::error_code ec;
    std::filesystem::create_directories(path, ec);
    if (ec) {
        reason = "建不了夹具目录 " + path.string() + ": " + ec.message();
        return false;
    }
    return true;
}

/// 3 条正向 + 1 条抑制，另加一行列数不对的坏行。
bool writeWeights(const std::filesystem::path &root, bool withBadRow,
                  std::string &reason) {
    if (!createDirectories(root / "learning", reason)) {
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
            << "zg\t这个\t0.3000\t0\t0\t2026-12-11T09:00:00\t"
               "2026-12-11T09:00:00\tsuppress\t0\n";
    if (withBadRow) {
        // 只有三列，解析器按坏行跳过，不进正向表。
        weights << "bad\trow\t0.1\n";
    }
    if (!weights.good()) {
        reason = "夹具 weights.tsv 写失败";
        return false;
    }
    return true;
}

bool writeTypos(const std::filesystem::path &root, const std::string &content,
                std::string &reason) {
    if (!createDirectories(root / "learning", reason)) {
        return false;
    }
    std::ofstream typos(root / "learning" / "typos.tsv",
                        std::ios::binary | std::ios::trunc);
    if (!typos) {
        reason = "写不了夹具 typos.tsv";
        return false;
    }
    typos << content;
    if (!typos.good()) {
        reason = "夹具 typos.tsv 写失败";
        return false;
    }
    return true;
}

struct RunResult {
    int exitCode = 0;
    std::string out;
    std::string err;
};

RunResult runDoctor(const std::vector<std::string> &args) {
    RunResult result;
    std::ostringstream out;
    std::ostringstream err;
    result.exitCode = huixin::doctor::run(args, out, err);
    result.out = out.str();
    result.err = err.str();
    return result;
}

/// 找值列里含 needle 的那一行，返回整行；找不到返回空。
std::string findRow(const std::string &text, const std::string &needle) {
    std::istringstream input(text);
    std::string line;
    while (std::getline(input, line)) {
        if (line.find(needle) != std::string::npos) {
            return line;
        }
    }
    return {};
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

struct Counts {
    int ok = 0;
    int warn = 0;
    int fail = 0;
};

/// 从结论行的值里取回三个计数；取不到时全 0。
Counts parseCounts(const std::string &text) {
    Counts counts;
    const std::string row = findRow(text, "ok=");
    const auto value = row.rfind('\t');
    if (value == std::string::npos) {
        return counts;
    }
    std::sscanf(row.c_str() + value + 1, "ok=%d warn=%d fail=%d", &counts.ok,
                &counts.warn, &counts.fail);
    return counts;
}

/// `建议/` 开头的输出行数（两种模式都按制表符切）。
int countAdviceRows(const std::string &text) {
    int count = 0;
    for (const auto &line : splitLines(text)) {
        const auto fields = splitTabs(line);
        if (fields.size() >= 2 && fields[1].rfind("建议/", 0) == 0) {
            ++count;
        }
    }
    return count;
}

/// 除「建议」「结论」外的输出行数，用来核对三数之和不含新节。
int countFactRows(const std::string &text) {
    int count = 0;
    for (const auto &line : splitLines(text)) {
        const auto fields = splitTabs(line);
        if (fields.size() < 2) {
            continue;
        }
        if (fields[1].rfind("建议/", 0) == 0 ||
            fields[1].rfind("结论/", 0) == 0) {
            continue;
        }
        ++count;
    }
    return count;
}

/// 按事实行自己的状态列重新数一遍，用来核对结论与逐项判定一致。
Counts countFactStatuses(const std::string &text) {
    Counts counts;
    for (const auto &line : splitLines(text)) {
        const auto fields = splitTabs(line);
        if (fields.size() < 2) {
            continue;
        }
        if (fields[1].rfind("建议/", 0) == 0 ||
            fields[1].rfind("结论/", 0) == 0) {
            continue;
        }
        if (fields[0] == "ok") {
            ++counts.ok;
        } else if (fields[0] == "warn") {
            ++counts.warn;
        } else if (fields[0] == "fail") {
            ++counts.fail;
        }
    }
    return counts;
}

// ---- JSON 解析：只给探针核对字段序与转义用，不依赖外部库 ----

struct JsonValue {
    enum class Kind { String, Number, Object, Array };

    Kind kind = Kind::String;
    std::string text;
    std::vector<std::pair<std::string, JsonValue>> members;
    std::vector<JsonValue> elements;

    const JsonValue *member(const std::string &key) const {
        for (const auto &[name, value] : members) {
            if (name == key) {
                return &value;
            }
        }
        return nullptr;
    }
};

class JsonParser {
public:
    explicit JsonParser(const std::string &text) : text_(text) {}

    bool parse(JsonValue &out) {
        skipSpace();
        if (!parseValue(out)) {
            return false;
        }
        skipSpace();
        return pos_ == text_.size();
    }

private:
    static int hexValue(char ch) {
        if (ch >= '0' && ch <= '9') {
            return ch - '0';
        }
        if (ch >= 'A' && ch <= 'F') {
            return ch - 'A' + 10;
        }
        if (ch >= 'a' && ch <= 'f') {
            return ch - 'a' + 10;
        }
        return -1;
    }

    static void appendUtf8(std::string &out, unsigned code) {
        if (code < 0x80) {
            out.push_back(static_cast<char>(code));
        } else if (code < 0x800) {
            out.push_back(static_cast<char>(0xC0 | (code >> 6)));
            out.push_back(static_cast<char>(0x80 | (code & 0x3F)));
        } else {
            out.push_back(static_cast<char>(0xE0 | (code >> 12)));
            out.push_back(static_cast<char>(0x80 | ((code >> 6) & 0x3F)));
            out.push_back(static_cast<char>(0x80 | (code & 0x3F)));
        }
    }

    void skipSpace() {
        while (pos_ < text_.size()) {
            const char ch = text_[pos_];
            if (ch != ' ' && ch != '\t' && ch != '\n' && ch != '\r') {
                break;
            }
            ++pos_;
        }
    }

    bool parseValue(JsonValue &out) {
        if (pos_ >= text_.size()) {
            return false;
        }
        const char ch = text_[pos_];
        if (ch == '"') {
            out.kind = JsonValue::Kind::String;
            return parseString(out.text);
        }
        if (ch == '{') {
            return parseObject(out);
        }
        if (ch == '[') {
            return parseArray(out);
        }
        if (ch == '-' || (ch >= '0' && ch <= '9')) {
            out.kind = JsonValue::Kind::Number;
            return parseNumber(out.text);
        }
        return false;
    }

    bool parseString(std::string &out) {
        if (pos_ >= text_.size() || text_[pos_] != '"') {
            return false;
        }
        ++pos_;
        while (pos_ < text_.size()) {
            const char ch = text_[pos_++];
            if (ch == '"') {
                return true;
            }
            if (ch == '\\') {
                if (pos_ >= text_.size()) {
                    return false;
                }
                const char esc = text_[pos_++];
                switch (esc) {
                    case '"':
                        out.push_back('"');
                        break;
                    case '\\':
                        out.push_back('\\');
                        break;
                    case '/':
                        out.push_back('/');
                        break;
                    case 'b':
                        out.push_back('\b');
                        break;
                    case 'f':
                        out.push_back('\f');
                        break;
                    case 'n':
                        out.push_back('\n');
                        break;
                    case 'r':
                        out.push_back('\r');
                        break;
                    case 't':
                        out.push_back('\t');
                        break;
                    case 'u': {
                        if (pos_ + 4 > text_.size()) {
                            return false;
                        }
                        unsigned code = 0;
                        for (int i = 0; i < 4; ++i) {
                            const int value = hexValue(text_[pos_++]);
                            if (value < 0) {
                                return false;
                            }
                            code = code * 16 + static_cast<unsigned>(value);
                        }
                        appendUtf8(out, code);
                        break;
                    }
                    default:
                        return false;
                }
            } else {
                if (static_cast<unsigned char>(ch) < 0x20) {
                    return false;
                }
                out.push_back(ch);
            }
        }
        return false;
    }

    bool parseNumber(std::string &out) {
        const std::size_t start = pos_;
        if (pos_ < text_.size() && text_[pos_] == '-') {
            ++pos_;
        }
        while (pos_ < text_.size() && text_[pos_] >= '0' &&
               text_[pos_] <= '9') {
            ++pos_;
        }
        if (pos_ == start || (pos_ == start + 1 && text_[start] == '-')) {
            return false;
        }
        out = text_.substr(start, pos_ - start);
        return true;
    }

    bool parseObject(JsonValue &out) {
        out.kind = JsonValue::Kind::Object;
        ++pos_;
        skipSpace();
        if (pos_ < text_.size() && text_[pos_] == '}') {
            ++pos_;
            return true;
        }
        for (;;) {
            skipSpace();
            if (pos_ >= text_.size() || text_[pos_] != '"') {
                return false;
            }
            std::string key;
            if (!parseString(key)) {
                return false;
            }
            skipSpace();
            if (pos_ >= text_.size() || text_[pos_] != ':') {
                return false;
            }
            ++pos_;
            skipSpace();
            JsonValue value;
            if (!parseValue(value)) {
                return false;
            }
            out.members.emplace_back(std::move(key), std::move(value));
            skipSpace();
            if (pos_ >= text_.size()) {
                return false;
            }
            if (text_[pos_] == ',') {
                ++pos_;
                continue;
            }
            if (text_[pos_] == '}') {
                ++pos_;
                return true;
            }
            return false;
        }
    }

    bool parseArray(JsonValue &out) {
        out.kind = JsonValue::Kind::Array;
        ++pos_;
        skipSpace();
        if (pos_ < text_.size() && text_[pos_] == ']') {
            ++pos_;
            return true;
        }
        for (;;) {
            skipSpace();
            JsonValue value;
            if (!parseValue(value)) {
                return false;
            }
            out.elements.push_back(std::move(value));
            skipSpace();
            if (pos_ >= text_.size()) {
                return false;
            }
            if (text_[pos_] == ',') {
                ++pos_;
                continue;
            }
            if (text_[pos_] == ']') {
                ++pos_;
                return true;
            }
            return false;
        }
    }

    const std::string &text_;
    std::size_t pos_ = 0;
};

std::string joinKeys(const JsonValue &object) {
    std::string out;
    for (std::size_t i = 0; i < object.members.size(); ++i) {
        if (i > 0) {
            out += ",";
        }
        out += object.members[i].first;
    }
    return out;
}

std::string jsonString(const JsonValue *value) {
    if (value == nullptr || value->kind != JsonValue::Kind::String) {
        return {};
    }
    return value->text;
}

long long jsonNumber(const JsonValue *value) {
    if (value == nullptr || value->kind != JsonValue::Kind::Number) {
        return -1;
    }
    try {
        return std::stoll(value->text);
    } catch (...) {
        return -1;
    }
}

/// 对一份夹具同时跑 --json 与 --tsv，核对结构、计数、字段序与只读。
void checkJsonFixture(const std::string &label,
                      const std::filesystem::path &fixture) {
    const auto before = snapshot(fixture);
    const auto jsonRun = runDoctor({"--dir", fixture.string(), "--json"});
    const auto tsvRun = runDoctor({"--dir", fixture.string(), "--tsv"});
    const auto after = snapshot(fixture);
    const std::string &out = jsonRun.out;

    const bool endsNewline = !out.empty() && out.back() == '\n';
    bool innerNewline = false;
    bool rawControl = false;
    for (std::size_t i = 0; i + (endsNewline ? 1 : 0) < out.size(); ++i) {
        const auto byte = static_cast<unsigned char>(out[i]);
        if (out[i] == '\n' || out[i] == '\r') {
            innerNewline = true;
        }
        if (byte < 0x20 || byte == 0x7F) {
            rawControl = true;
        }
    }
    const std::size_t newlineCount =
        static_cast<std::size_t>(std::count(out.begin(), out.end(), '\n'));
    check(label + " JSON 恰好一行且末尾换行",
          endsNewline && !innerNewline && newlineCount == 1,
          "len=" + std::to_string(out.size()) +
              " newlines=" + std::to_string(newlineCount));
    check(label + " JSON 无未转义控制字节", !rawControl,
          "rawControl=" + std::to_string(rawControl ? 1 : 0));

    const std::string body =
        endsNewline ? out.substr(0, out.size() - 1) : out;
    check(label + " JSON 首尾花括号",
          body.size() >= 2 && body.front() == '{' && body.back() == '}',
          "head=" + body.substr(0, 1) +
              " tail=" + body.substr(body.empty() ? 0 : body.size() - 1));

    JsonValue root;
    JsonParser parser(out);
    const bool parsed = parser.parse(root);
    check(label + " JSON 可解析",
          parsed && root.kind == JsonValue::Kind::Object, "len=" +
              std::to_string(out.size()));
    if (!parsed || root.kind != JsonValue::Kind::Object) {
        return;
    }

    check(label + " JSON 顶层字段序",
          joinKeys(root) == "status,ok,warn,fail,rows",
          "keys=" + joinKeys(root));

    const std::string statusStr = jsonString(root.member("status"));
    const std::string expectedStatus = jsonRun.exitCode == 4   ? "fail"
                                      : jsonRun.exitCode == 3 ? "warn"
                                      : jsonRun.exitCode == 0 ? "ok"
                                                              : "-";
    check(label + " JSON status 与退出码一致",
          (statusStr == "ok" || statusStr == "warn" ||
           statusStr == "fail") &&
              statusStr == expectedStatus &&
              jsonRun.exitCode == tsvRun.exitCode,
          "status=" + statusStr + " exit=" +
              std::to_string(jsonRun.exitCode) + " tsvExit=" +
              std::to_string(tsvRun.exitCode));

    const Counts tsvCounts = parseCounts(tsvRun.out);
    const long long okCount = jsonNumber(root.member("ok"));
    const long long warnCount = jsonNumber(root.member("warn"));
    const long long failCount = jsonNumber(root.member("fail"));
    check(label + " JSON 三计数与 --tsv 一致",
          okCount == tsvCounts.ok && warnCount == tsvCounts.warn &&
              failCount == tsvCounts.fail,
          "json=ok=" + std::to_string(okCount) + " warn=" +
              std::to_string(warnCount) + " fail=" +
              std::to_string(failCount) + " tsv=ok=" +
              std::to_string(tsvCounts.ok) + " warn=" +
              std::to_string(tsvCounts.warn) + " fail=" +
              std::to_string(tsvCounts.fail));

    const JsonValue *rows = root.member("rows");
    const auto tsvLines = splitLines(tsvRun.out);
    check(label + " JSON rows 条数与 --tsv 行数相等",
          rows != nullptr && rows->kind == JsonValue::Kind::Array &&
              rows->elements.size() == tsvLines.size(),
          "rows=" +
              std::to_string(rows != nullptr &&
                                     rows->kind == JsonValue::Kind::Array
                                 ? rows->elements.size()
                                 : 0) +
              " tsvLines=" + std::to_string(tsvLines.size()));

    bool keysOk = true;
    bool statusEnumOk = true;
    bool matchesTsv = true;
    bool hasAdvice = false;
    bool hasConclusion = false;
    std::string firstBadKey;
    std::string firstBadStatus;
    std::string firstMismatch;
    if (rows != nullptr && rows->kind == JsonValue::Kind::Array) {
        for (std::size_t i = 0; i < rows->elements.size(); ++i) {
            const auto &row = rows->elements[i];
            const std::string keys = joinKeys(row);
            if (row.kind != JsonValue::Kind::Object ||
                keys != "section,item,status,value") {
                keysOk = false;
                if (firstBadKey.empty()) {
                    firstBadKey = "i=" + std::to_string(i) + " keys=" + keys;
                }
            }
            const std::string rowStatus = jsonString(row.member("status"));
            if (rowStatus != "ok" && rowStatus != "warn" &&
                rowStatus != "fail") {
                statusEnumOk = false;
                if (firstBadStatus.empty()) {
                    firstBadStatus =
                        "i=" + std::to_string(i) + " status=" + rowStatus;
                }
            }
            const std::string section = jsonString(row.member("section"));
            const std::string item = jsonString(row.member("item"));
            const std::string value = jsonString(row.member("value"));
            if (section == "建议") {
                hasAdvice = true;
            }
            if (section == "结论" && item == "总览") {
                hasConclusion = true;
            }
            if (i < tsvLines.size()) {
                const auto fields = splitTabs(tsvLines[i]);
                if (fields.size() != 3 || fields[0] != rowStatus ||
                    fields[1] != section + "/" + item ||
                    fields[2] != value) {
                    matchesTsv = false;
                    if (firstMismatch.empty()) {
                        firstMismatch = "i=" + std::to_string(i) + " tsv=" +
                                        tsvLines[i];
                    }
                }
            }
        }
    } else {
        keysOk = false;
    }
    check(label + " JSON rows 每项四字段固定序", keysOk,
          firstBadKey.empty() ? "keys=section,item,status,value"
                              : firstBadKey);
    check(label + " JSON rows 状态在三档枚举内", statusEnumOk,
          firstBadStatus.empty() ? "statuses=ok|warn|fail" : firstBadStatus);
    check(label + " JSON rows 与 --tsv 逐行一致", matchesTsv,
          firstMismatch.empty() ? "rowsMatched=1" : firstMismatch);
    check(label + " JSON 含建议行与结论行", hasAdvice && hasConclusion,
          "advice=" + std::to_string(hasAdvice ? 1 : 0) + " conclusion=" +
              std::to_string(hasConclusion ? 1 : 0));
    check(label + " JSON 读取后夹具 SHA-256 不变", before == after,
          "files={" + describeSnapshot(before) + "} after={" +
              describeSnapshot(after) + "}");
}

/// 构造带引号、反斜杠、换行、制表符与控制字节的 Row，直接核对转义。
void checkJsonEscape() {
    using huixin::doctor::Row;
    using huixin::doctor::Status;
    const std::string raw =
        "引\"号\\斜\n换\t制\x01\x1F尾";
    const std::vector<Row> rows{{"节\"x", Status::Warn, "项\\y", raw}};
    std::ostringstream out;
    huixin::doctor::detail::writeJson(rows, 3, 2, 1, Status::Warn, out);
    const std::string text = out.str();
    const std::string expected =
        "\"section\":\"节\\\"x\",\"item\":\"项\\\\y\","
        "\"status\":\"warn\",\"value\":\"引\\\"号\\\\斜\\n换\\t制"
        "\\u0001\\u001F尾\"";
    check("JSON 转义引号反斜杠换行制表控制字节",
          text.find(expected) != std::string::npos &&
              text.back() == '\n' &&
              text.find('\n') == text.size() - 1,
          "out=" + text);
    bool rawControl = false;
    for (std::size_t i = 0; i + 1 < text.size(); ++i) {
        const auto byte = static_cast<unsigned char>(text[i]);
        if (byte < 0x20 || byte == 0x7F) {
            rawControl = true;
        }
    }
    check("JSON 转义无原始控制字节", !rawControl,
          "rawControl=" + std::to_string(rawControl ? 1 : 0));

    JsonValue json;
    JsonParser parser(text);
    const bool parsed = parser.parse(json);
    const JsonValue *rowsValue = parsed ? json.member("rows") : nullptr;
    bool roundTrip = false;
    if (rowsValue != nullptr && rowsValue->kind == JsonValue::Kind::Array &&
        rowsValue->elements.size() == 1) {
        const auto &row = rowsValue->elements.front();
        roundTrip = jsonString(row.member("section")) == "节\"x" &&
                    jsonString(row.member("item")) == "项\\y" &&
                    jsonString(row.member("value")) == raw;
    }
    check("JSON 转义可还原", parsed && roundTrip,
          "parsed=" + std::to_string(parsed ? 1 : 0) +
              " roundTrip=" + std::to_string(roundTrip ? 1 : 0));
}

} // namespace

int main() {
    const std::filesystem::path base("build");
    const std::filesystem::path empty = base / "doctor-probe-empty";
    const std::filesystem::path full = base / "doctor-probe-full";
    const std::filesystem::path bad = base / "doctor-probe-bad";
    const std::filesystem::path dirCase = base / "doctor-probe-dir";
    const std::filesystem::path perm = base / "doctor-probe-perm";
    const std::filesystem::path crashDir = base / "doctor-probe-crash";
    const std::filesystem::path typos = base / "doctor-probe-typos";
    std::error_code ec;
    for (const auto &path :
         {empty, full, bad, dirCase, perm, crashDir, typos}) {
        std::filesystem::remove_all(path, ec);
    }
    std::string reason;
    if (!createDirectories(empty, reason) ||
        !writeWeights(full, false, reason) ||
        !writeWeights(bad, true, reason) ||
        // weights.tsv 是目录：这里本该是文件。
        !createDirectories(dirCase / "learning" / "weights.tsv", reason) ||
        !writeWeights(perm, false, reason) ||
        !writeTypos(perm, "xi\txu\n", reason) ||
        !createDirectories(crashDir, reason) ||
        !writeTypos(typos, "# 注释\nxi\txu\nnihoa\tnihao\nBADLINE\n", reason)) {
        std::fprintf(stderr, "%s\n", reason.c_str());
        return 3;
    }
    // weights.tsv 与 typos.tsv 读不了：0666 拿掉全部读位。夹具在当前用户下
    // 必须真读不了，所以 root 下没有意义，直接判夹具不可用。
    const std::filesystem::path permWeights = perm / "learning" / "weights.tsv";
    const std::filesystem::path permTypos = perm / "learning" / "typos.tsv";
    std::filesystem::permissions(permWeights, std::filesystem::perms::none,
                                 std::filesystem::perm_options::replace, ec);
    if (ec) {
        std::fprintf(stderr, "打不了夹具权限 %s: %s\n", permWeights.c_str(),
                     ec.message().c_str());
        return 3;
    }
    std::filesystem::permissions(permTypos, std::filesystem::perms::none,
                                 std::filesystem::perm_options::replace, ec);
    if (ec) {
        std::fprintf(stderr, "打不了夹具权限 %s: %s\n", permTypos.c_str(),
                     ec.message().c_str());
        return 3;
    }
    if (::access(permWeights.c_str(), R_OK) == 0 ||
        ::access(permTypos.c_str(), R_OK) == 0) {
        std::fprintf(stderr, "夹具读位没生效（多半在以 root 跑）：%s / %s\n",
                     permWeights.c_str(), permTypos.c_str());
        return 3;
    }

    const std::filesystem::path crashLog = crashDir / "crash.log";
    const std::filesystem::path cleanLog = crashDir / "clean.log";
    const std::filesystem::path missingLog = crashDir / "missing.log";
    {
        std::ofstream crash(crashLog, std::ios::binary | std::ios::trunc);
        crash << "2026-03-04T05:06:07 host fcitx5[123]: Segmentation fault "
                 "(core dumped), signal SIGSEGV\n"
              << "2026-03-04T05:06:08 host kernel: SIGABRT and SIGSEGV again\n"
              << "  #9 0x1 in unrelated::frame()\n"
              << "#0 0x2 in huixin::Engine::foo()\n"
              << "    #1 0x3 in libime::something()\n"
              << "#2 0x4 in fcitx5::addon()\n"
              << "#3 0x5 in huixin::fourth()\n";
        std::ofstream clean(cleanLog, std::ios::binary | std::ios::trunc);
        clean << "2026-03-04T05:06:07 host fcitx5[123]: startup ok\n"
              << "2026-03-04T05:06:08 host fcitx5[123]: ready\n";
        if (!crash.good() || !clean.good()) {
            std::fprintf(stderr, "写不了崩溃日志夹具\n");
            return 3;
        }
    }

    // 1. 空数据根：四项学习表都缺，没有 fail，退出码 3。
    {
        const auto before = snapshot(empty);
        const auto result = runDoctor({"--dir", empty.string()});
        const auto after = snapshot(empty);
        check("空根退出码 3", result.exitCode == 3,
              "exit=" + std::to_string(result.exitCode));
        check("空根结论 fail=0",
              findRow(result.out, "ok=").find("fail=0") != std::string::npos,
              "conclusion=" + findRow(result.out, "ok="));
        for (const char *name :
             {"weights.tsv", "undo.tsv", "ngram.tsv", "typos.tsv"}) {
            const std::string row = findRow(result.out, name);
            check(std::string("空根缺 ") + name,
                  row.find("缺失") != std::string::npos,
                  "row=" + (row.empty() ? std::string("-") : row));
        }
        check("空根读后没新建文件", before == after,
              "before={" + describeSnapshot(before) + "} after={" +
                  describeSnapshot(after) + "}");

        const auto tsv = runDoctor({"--dir", empty.string(), "--tsv"});
        const Counts counts = parseCounts(tsv.out);
        const int advice = countAdviceRows(tsv.out);
        check("空根建议行数等于 warn+fail",
              advice == counts.warn + counts.fail,
              "advice=" + std::to_string(advice) + " warn=" +
                  std::to_string(counts.warn) + " fail=" +
                  std::to_string(counts.fail));
        const std::string emptyTyposCount =
            findRow(tsv.out, "学习/敲错条数");
        const std::string emptyTyposBad = findRow(tsv.out, "学习/敲错坏行");
        check("空根敲错条数 ok 0",
              emptyTyposCount.rfind("ok\t", 0) == 0 &&
                  emptyTyposCount.find("0") != std::string::npos,
              "row=" + (emptyTyposCount.empty() ? std::string("-")
                                                : emptyTyposCount));
        check("空根敲错坏行 ok 0",
              emptyTyposBad.rfind("ok\t", 0) == 0 &&
                  emptyTyposBad.find("0") != std::string::npos,
              "row=" +
                  (emptyTyposBad.empty() ? std::string("-") : emptyTyposBad));
    }

    // 2. 3 条正向 + 1 条抑制。
    {
        const auto before = snapshot(full);
        const auto result = runDoctor({"--dir", full.string()});
        const auto after = snapshot(full);
        const std::string positive = findRow(result.out, "正向条数");
        const std::string suppress = findRow(result.out, "抑制条数");
        check("正向条数 3",
              positive.find("3") != std::string::npos &&
                  positive.find("4") == std::string::npos,
              "row=" + positive);
        check("抑制条数 1", suppress.find("1") != std::string::npos,
              "row=" + suppress);
        check("有学习表时退出码 0 或 3",
              result.exitCode == 0 || result.exitCode == 3,
              "exit=" + std::to_string(result.exitCode));
        check("读后夹具逐字节相同", before == after,
              "files={" + describeSnapshot(before) + "} after={" +
                  describeSnapshot(after) + "}");
    }

    // 3. 坏行：仍报出 3 条正向，不崩，坏行计数 ≥ 1。
    {
        const auto result = runDoctor({"--dir", bad.string()});
        const std::string positive = findRow(result.out, "正向条数");
        const std::string badRow = findRow(result.out, "坏行");
        check("坏行仍报正向条数 3",
              positive.find("3") != std::string::npos &&
                  positive.find("4") == std::string::npos,
              "row=" + positive);
        check("坏行计入坏行数", badRow.find("1") != std::string::npos,
              "row=" + badRow);
        check("坏行不崩", result.exitCode == 0 || result.exitCode == 3,
              "exit=" + std::to_string(result.exitCode));

        const auto tsv = runDoctor({"--dir", bad.string(), "--tsv"});
        const Counts counts = parseCounts(tsv.out);
        const int advice = countAdviceRows(tsv.out);
        check("坏行建议行数等于 warn+fail",
              advice == counts.warn + counts.fail,
              "advice=" + std::to_string(advice) + " warn=" +
                  std::to_string(counts.warn) + " fail=" +
                  std::to_string(counts.fail));
        check("坏行建议指出坏行已被跳过",
              findRow(tsv.out, "建议/学习/坏行").find("跳过") !=
                  std::string::npos,
              "row=" + findRow(tsv.out, "建议/学习/坏行"));
    }

    // 3b. 学习表故障按根因分档：目录 / 权限 / 坏行三套夹具各一句做法。
    {
        // weights.tsv 是目录：事实行 warn，建议说「目录」且不叫人挪走。
        const auto dirRun = runDoctor({"--dir", dirCase.string(), "--tsv"});
        const std::string dirFact = findRow(dirRun.out, "学习/weights.tsv");
        const std::string dirAdvice =
            findRow(dirRun.out, "建议/学习/weights.tsv");
        check("目录档事实行是 warn",
              dirFact.rfind("warn\t", 0) == 0,
              "row=" + (dirFact.empty() ? std::string("-") : dirFact));
        check("目录档建议含目录", dirAdvice.find("目录") != std::string::npos,
              "row=" + (dirAdvice.empty() ? std::string("-") : dirAdvice));
        check("目录档建议不说挪走",
              dirAdvice.find("挪走") == std::string::npos,
              "row=" + (dirAdvice.empty() ? std::string("-") : dirAdvice));
        check("目录档退出码不是 fail", dirRun.exitCode != 4,
              "exit=" + std::to_string(dirRun.exitCode));

        // weights.tsv 读不了：事实行必须 warn 且说明读不了，建议只讲权限。
        const auto permRun = runDoctor({"--dir", perm.string(), "--tsv"});
        const std::string permFact = findRow(permRun.out, "学习/weights.tsv");
        const std::string permAdvice =
            findRow(permRun.out, "建议/学习/weights.tsv");
        check("权限档事实行是 warn",
              permFact.rfind("warn\t", 0) == 0,
              "row=" + (permFact.empty() ? std::string("-") : permFact));
        check("权限档事实行说读不了",
              permFact.find("读不了") != std::string::npos,
              "row=" + (permFact.empty() ? std::string("-") : permFact));
        check("权限档建议含权限",
              permAdvice.find("权限") != std::string::npos,
              "row=" + (permAdvice.empty() ? std::string("-") : permAdvice));
        check("权限档建议不说挪走",
              permAdvice.find("挪走") == std::string::npos,
              "row=" + (permAdvice.empty() ? std::string("-") : permAdvice));
        check("权限档建议不说删掉",
              permAdvice.find("删掉") == std::string::npos,
              "row=" + (permAdvice.empty() ? std::string("-") : permAdvice));
        check("权限档退出码不是 fail", permRun.exitCode != 4,
              "exit=" + std::to_string(permRun.exitCode));

        // 三行条数不能跟着 enabled() 假报 ok 0：表读不了时整档降级。
        const std::string permPositive =
            findRow(permRun.out, "学习/正向条数");
        const std::string permSuppress =
            findRow(permRun.out, "学习/抑制条数");
        const std::string permBadRow = findRow(permRun.out, "学习/坏行");
        check("权限档正向条数说读不了",
              permPositive.rfind("warn\t", 0) == 0 &&
                  permPositive.find("读不了") != std::string::npos,
              "row=" + (permPositive.empty() ? std::string("-")
                                             : permPositive));
        check("权限档抑制条数说读不了",
              permSuppress.rfind("warn\t", 0) == 0 &&
                  permSuppress.find("读不了") != std::string::npos,
              "row=" + (permSuppress.empty() ? std::string("-")
                                             : permSuppress));
        check("权限档坏行是未统计",
              permBadRow.rfind("warn\t", 0) == 0 &&
                  permBadRow.find("未统计") != std::string::npos,
              "row=" + (permBadRow.empty() ? std::string("-") : permBadRow));
        check("权限档条数三行没有 ok",
              !permPositive.empty() && !permSuppress.empty() &&
                  !permBadRow.empty() &&
                  permPositive.rfind("ok\t", 0) != 0 &&
                  permSuppress.rfind("ok\t", 0) != 0 &&
                  permBadRow.rfind("ok\t", 0) != 0,
              "positive=" + permPositive + " | suppress=" + permSuppress +
                  " | bad=" + permBadRow);
        const std::string permTyposCount =
            findRow(permRun.out, "学习/敲错条数");
        check("权限档敲错条数说读不了",
              permTyposCount.rfind("warn\t", 0) == 0 &&
                  permTyposCount.find("读不了") != std::string::npos,
              "row=" + (permTyposCount.empty() ? std::string("-")
                                               : permTyposCount));
        const std::string permTyposAdvice =
            findRow(permRun.out, "建议/学习/敲错条数");
        check("权限档敲错条数建议含权限",
              permTyposAdvice.find("权限") != std::string::npos,
              "row=" + (permTyposAdvice.empty() ? std::string("-")
                                                : permTyposAdvice));
        check("权限档退出码 0 或 3",
              permRun.exitCode == 0 || permRun.exitCode == 3,
              "exit=" + std::to_string(permRun.exitCode));

        // 坏行档：现状已绿，只作防回归。
        const auto badRun = runDoctor({"--dir", bad.string(), "--tsv"});
        const std::string badAdvice = findRow(badRun.out, "建议/学习/坏行");
        check("坏行档建议含坏行",
              badAdvice.find("坏行") != std::string::npos,
              "row=" + (badAdvice.empty() ? std::string("-") : badAdvice));

        // 三档的句子两两不同（比较建议行的值列）。
        const auto adviceValue = [](const std::string &line) {
            const auto fields = splitTabs(line);
            return fields.size() >= 3 ? fields[2] : std::string();
        };
        const std::string dirText = adviceValue(dirAdvice);
        const std::string permText = adviceValue(permAdvice);
        const std::string badText = adviceValue(badAdvice);
        check("目录档与权限档建议不同",
              !dirText.empty() && !permText.empty() && dirText != permText,
              "dir=" + dirText + " perm=" + permText);
        check("目录档与坏行档建议不同",
              !dirText.empty() && !badText.empty() && dirText != badText,
              "dir=" + dirText + " bad=" + badText);
        check("权限档与坏行档建议不同",
              !permText.empty() && !badText.empty() && permText != badText,
              "perm=" + permText + " bad=" + badText);
    }

    // 3c. 敲错表：2 条合法 + 1 条坏行；建议给 huixin-typos list，只读。
    {
        const auto before = snapshot(typos);
        const auto result = runDoctor({"--dir", typos.string(), "--tsv"});
        const auto after = snapshot(typos);
        const std::string countRow = findRow(result.out, "学习/敲错条数");
        const std::string badRow = findRow(result.out, "学习/敲错坏行");
        const std::string adviceRow =
            findRow(result.out, "建议/学习/敲错坏行");
        const auto fields = splitTabs(countRow);
        const std::string countValue =
            fields.size() >= 3 ? fields[2] : std::string();
        check("敲错条数 2",
              countRow.rfind("ok\t", 0) == 0 &&
                  countValue.find("2") != std::string::npos &&
                  countValue.find("3") == std::string::npos &&
                  countValue.find("4") == std::string::npos,
              "row=" + (countRow.empty() ? std::string("-") : countRow));
        check("敲错坏行 warn 1",
              badRow.rfind("warn\t", 0) == 0 &&
                  badRow.find("1") != std::string::npos,
              "row=" + (badRow.empty() ? std::string("-") : badRow));
        check("敲错坏行建议含 huixin-typos list",
              adviceRow.find("huixin-typos list") != std::string::npos &&
                  adviceRow.find("可选文件，不用管") == std::string::npos,
              "row=" + (adviceRow.empty() ? std::string("-") : adviceRow));
        check("敲错夹具读前读后 SHA-256 不变", before == after,
              "before={" + describeSnapshot(before) + "} after={" +
                  describeSnapshot(after) + "}");
        check("敲错夹具退出码 0 或 3",
              result.exitCode == 0 || result.exitCode == 3,
              "exit=" + std::to_string(result.exitCode));
    }

    // 4. --dir 指向普通文件：数据根不是目录，fail=1，退出码 4。
    {
        const auto result = runDoctor({"--dir", "/etc/passwd"});
        const std::string conclusion = findRow(result.out, "ok=");
        check("非目录退出码 4", result.exitCode == 4,
              "exit=" + std::to_string(result.exitCode));
        check("非目录结论 fail=1",
              conclusion.find("fail=1") != std::string::npos,
              "conclusion=" + conclusion);
        check("非目录是目录=否",
              findRow(result.out, "是目录").find("否") != std::string::npos,
              "row=" + findRow(result.out, "是目录"));
        check("非目录建议给出 mkdir -p",
              findRow(result.out, "建议/根/是目录").find("mkdir -p") !=
                  std::string::npos,
              "row=" + findRow(result.out, "建议/根/是目录"));
    }

    // 5. --tsv 每行 3 列，不补空格。
    {
        const auto result = runDoctor({"--dir", full.string(), "--tsv"});
        const auto lines = splitLines(result.out);
        bool threeColumns = !lines.empty();
        for (const auto &line : lines) {
            const auto fields = splitTabs(line);
            if (fields.size() != 3) {
                threeColumns = false;
            }
            if (line.find("  ") != std::string::npos) {
                threeColumns = false;
            }
        }
        check("--tsv 每行 3 列", threeColumns,
              "lines=" + std::to_string(lines.size()));
        const std::string first = lines.empty() ? std::string("-") : lines.front();
        check("--tsv 首列是状态",
              first.rfind("ok\t", 0) == 0 || first.rfind("warn\t", 0) == 0 ||
                  first.rfind("fail\t", 0) == 0,
              "first=" + first);

        // 建议行不计入计数：三数之和 == 非「建议」「结论」节的行数。
        const Counts counts = parseCounts(result.out);
        const int facts = countFactRows(result.out);
        check("建议行不计入结论计数",
              counts.ok + counts.warn + counts.fail == facts,
              "ok=" + std::to_string(counts.ok) + " warn=" +
                  std::to_string(counts.warn) + " fail=" +
                  std::to_string(counts.fail) + " facts=" +
                  std::to_string(facts));
        // 逐项重数一遍，结论与事实行自己的状态列必须一致。
        const Counts recounted = countFactStatuses(result.out);
        check("结论计数与逐项一致",
              recounted.ok == counts.ok && recounted.warn == counts.warn &&
                  recounted.fail == counts.fail,
              "conclusion=" + findRow(result.out, "ok=") + " recounted=ok=" +
                  std::to_string(recounted.ok) + " warn=" +
                  std::to_string(recounted.warn) + " fail=" +
                  std::to_string(recounted.fail));
    }

    // 5b. 默认根：守恒断言，并与加节前的事实口径逐项比对。
    {
        const auto result = runDoctor({"--tsv"});
        const Counts counts = parseCounts(result.out);
        const int advice = countAdviceRows(result.out);
        check("默认根建议行数等于 warn+fail",
              advice == counts.warn + counts.fail,
              "advice=" + std::to_string(advice) + " warn=" +
                  std::to_string(counts.warn) + " fail=" +
                  std::to_string(counts.fail));
        const int facts = countFactRows(result.out);
        check("默认根建议行不计入计数",
              counts.ok + counts.warn + counts.fail == facts,
              "sum=" +
                  std::to_string(counts.ok + counts.warn + counts.fail) +
                  " facts=" + std::to_string(facts));
        const Counts recounted = countFactStatuses(result.out);
        check("默认根结论与逐项一致",
              recounted.ok == counts.ok && recounted.warn == counts.warn &&
                  recounted.fail == counts.fail,
              "conclusion=" + findRow(result.out, "ok=") + " recounted=ok=" +
                  std::to_string(recounted.ok) + " warn=" +
                  std::to_string(recounted.warn) + " fail=" +
                  std::to_string(recounted.fail));

        // 建议节在「配置」之后、「结论」之前，且紧挨结论。
        const auto lines = splitLines(result.out);
        std::size_t firstAdvice = lines.size();
        std::size_t lastAdvice = 0;
        std::size_t config = lines.size();
        std::size_t conclusion = lines.size();
        for (std::size_t i = 0; i < lines.size(); ++i) {
            const auto fields = splitTabs(lines[i]);
            if (fields.size() < 2) {
                continue;
            }
            if (fields[1].rfind("建议/", 0) == 0) {
                firstAdvice = std::min(firstAdvice, i);
                lastAdvice = i;
            } else if (fields[1].rfind("配置/", 0) == 0) {
                config = std::min(config, i);
            } else if (fields[1].rfind("结论/", 0) == 0) {
                conclusion = i;
            }
        }
        check("建议节在配置之后、结论之前",
              config < firstAdvice && lastAdvice < conclusion &&
                  conclusion == lastAdvice + 1,
              "config=" + std::to_string(config) + " firstAdvice=" +
                  std::to_string(firstAdvice) + " lastAdvice=" +
                  std::to_string(lastAdvice) + " conclusion=" +
                  std::to_string(conclusion));
    }

    // 5c. 没有任何 warn/fail 时，建议节只出一行「无」。
    {
        using huixin::doctor::Row;
        using huixin::doctor::Status;
        const std::vector<Row> facts{{"根", Status::Ok, "数据根", "/tmp"},
                                     {"学习", Status::Ok, "weights.tsv",
                                      "存在"}};
        const auto advice =
            huixin::doctor::detail::buildAdvice(facts, "/tmp");
        check("全 ok 时建议只有一行「无」",
              advice.size() == 1 && advice.front().status == Status::Ok &&
                  advice.front().section == "建议" &&
                  advice.front().item == "无" &&
                  advice.front().value == "没有发现需要处理的项",
              "size=" + std::to_string(advice.size()) +
                  " first=" + (advice.empty()
                                   ? std::string("-")
                                   : advice.front().section + "/" +
                                         advice.front().item + "\t" +
                                         advice.front().value));
    }

    // 6. 未知参数：stderr 有原因，退出码 2。
    {
        const auto result = runDoctor({"--nope"});
        check("未知参数退出码 2", result.exitCode == 2,
              "exit=" + std::to_string(result.exitCode));
        check("未知参数写 stderr", !result.err.empty(),
              "err=" + result.err.substr(0, 60));
    }

    // 7. --help 退出码 0，帮助里有退出码说明。
    {
        const auto result = runDoctor({"--help"});
        check("--help 退出码 0", result.exitCode == 0,
              "exit=" + std::to_string(result.exitCode));
        check("--help 有退出码说明",
              result.out.find("退出码") != std::string::npos, "has=1");
    }

    // 7b. --json 参数解析：单独认、--json --tsv 冲突、--json --help 仍走帮助。
    {
        using huixin::doctor::Options;
        using huixin::doctor::ParseStatus;
        const auto parse = [](const std::vector<std::string> &args) {
            Options options;
            std::string error;
            const ParseStatus status =
                huixin::doctor::parseArgs(args, options, error);
            return std::make_tuple(status, options, error);
        };
        const auto only = parse({"--json"});
        check("parseArgs 认 --json",
              std::get<0>(only) == ParseStatus::Ok &&
                  std::get<1>(only).json && !std::get<1>(only).tsv,
              "json=" + std::to_string(std::get<1>(only).json ? 1 : 0));
        const auto jsonThenTsv = parse({"--json", "--tsv"});
        check("parseArgs --json --tsv 报错",
              std::get<0>(jsonThenTsv) == ParseStatus::Error &&
                  std::get<2>(jsonThenTsv) == "--json 与 --tsv 不能同时使用",
              "status=" +
                  std::to_string(std::get<0>(jsonThenTsv) ==
                                 ParseStatus::Error) +
                  " error=" + std::get<2>(jsonThenTsv));
        const auto tsvThenJson = parse({"--tsv", "--json"});
        check("parseArgs --tsv --json 报错",
              std::get<0>(tsvThenJson) == ParseStatus::Error &&
                  std::get<2>(tsvThenJson) == "--json 与 --tsv 不能同时使用",
              "status=" +
                  std::to_string(std::get<0>(tsvThenJson) ==
                                 ParseStatus::Error) +
                  " error=" + std::get<2>(tsvThenJson));
        const auto withHelp = parse({"--json", "--help"});
        check("parseArgs --json --help 走帮助",
              std::get<0>(withHelp) == ParseStatus::Help,
              "help=" +
                  std::to_string(std::get<0>(withHelp) == ParseStatus::Help));
        const auto jsonTsvRun = runDoctor({"--json", "--tsv"});
        check("--json --tsv 退出码 2",
              jsonTsvRun.exitCode == 2 && !jsonTsvRun.err.empty() &&
                  jsonTsvRun.err.find("--json 与 --tsv 不能同时使用") !=
                      std::string::npos,
              "exit=" + std::to_string(jsonTsvRun.exitCode) + " err=" +
                  jsonTsvRun.err.substr(0, 80));
        const auto helpRun = runDoctor({"--help"});
        check("--help 含 --json 一行",
              helpRun.out.find("--json") != std::string::npos,
              "hasJson=1");
        check("--help 含 --data-dir 一行",
              helpRun.out.find("--data-dir <路径>") != std::string::npos,
              "hasDataDir=1");
    }

    // 7b2. --data-dir 与 --dir 同义：两种写法、缺值/空串、--dir 优先。
    {
        using huixin::doctor::Options;
        using huixin::doctor::ParseStatus;
        const auto parse = [](const std::vector<std::string> &args) {
            Options options;
            std::string error;
            const ParseStatus status =
                huixin::doctor::parseArgs(args, options, error);
            return std::make_tuple(status, options, error);
        };
        const auto spaced = parse({"--data-dir", "/tmp/a"});
        check("parseArgs --data-dir 空格写法",
              std::get<0>(spaced) == ParseStatus::Ok &&
                  std::get<1>(spaced).dir == "/tmp/a",
              "status=" +
                  std::to_string(std::get<0>(spaced) == ParseStatus::Ok) +
                  " dir=" + std::get<1>(spaced).dir);
        const auto equals = parse({"--data-dir=/tmp/a"});
        check("parseArgs --data-dir= 等号写法",
              std::get<0>(equals) == ParseStatus::Ok &&
                  std::get<1>(equals).dir == "/tmp/a",
              "status=" +
                  std::to_string(std::get<0>(equals) == ParseStatus::Ok) +
                  " dir=" + std::get<1>(equals).dir);
        const auto missing = parse({"--data-dir"});
        check("parseArgs --data-dir 缺值报错",
              std::get<0>(missing) == ParseStatus::Error &&
                  !std::get<2>(missing).empty(),
              "status=" +
                  std::to_string(std::get<0>(missing) == ParseStatus::Error) +
                  " error=" + std::get<2>(missing));
        const auto empty = parse({"--data-dir="});
        check("parseArgs --data-dir= 空串报错",
              std::get<0>(empty) == ParseStatus::Error &&
                  !std::get<2>(empty).empty(),
              "status=" +
                  std::to_string(std::get<0>(empty) == ParseStatus::Error) +
                  " error=" + std::get<2>(empty));
        const auto dirFirst = parse({"--dir", "A", "--data-dir", "B"});
        check("parseArgs --dir 先给时 --dir 优先",
              std::get<0>(dirFirst) == ParseStatus::Ok &&
                  std::get<1>(dirFirst).dir == "A",
              "status=" +
                  std::to_string(std::get<0>(dirFirst) == ParseStatus::Ok) +
                  " dir=" + std::get<1>(dirFirst).dir);
        const auto dataFirst = parse({"--data-dir", "B", "--dir", "A"});
        check("parseArgs --data-dir 先给时 --dir 优先",
              std::get<0>(dataFirst) == ParseStatus::Ok &&
                  std::get<1>(dataFirst).dir == "A",
              "status=" +
                  std::to_string(std::get<0>(dataFirst) == ParseStatus::Ok) +
                  " dir=" + std::get<1>(dataFirst).dir);
    }

    // 7c. --json 输出：三份夹具上的单行、字段序、计数与只读。
    checkJsonFixture("空根", empty);
    checkJsonFixture("满夹具", full);
    checkJsonFixture("坏行", bad);
    checkJsonEscape();

    // 8. --crash 参数解析：空格/等号写法、缺值/空串、组合与重复。
    {
        using huixin::doctor::Options;
        using huixin::doctor::ParseStatus;
        const auto parse = [](const std::vector<std::string> &args) {
            Options options;
            std::string error;
            const ParseStatus status =
                huixin::doctor::parseArgs(args, options, error);
            return std::make_tuple(status, options, error);
        };
        const auto spaced = parse({"--crash", "/tmp/crash.log"});
        check("parseArgs --crash 空格写法",
              std::get<0>(spaced) == ParseStatus::Ok &&
                  std::get<1>(spaced).crashLog == "/tmp/crash.log",
              "status=" +
                  std::to_string(std::get<0>(spaced) == ParseStatus::Ok) +
                  " log=" + std::get<1>(spaced).crashLog);
        const auto equals = parse({"--crash=/tmp/crash.log"});
        check("parseArgs --crash= 等号写法",
              std::get<0>(equals) == ParseStatus::Ok &&
                  std::get<1>(equals).crashLog == "/tmp/crash.log",
              "status=" +
                  std::to_string(std::get<0>(equals) == ParseStatus::Ok) +
                  " log=" + std::get<1>(equals).crashLog);
        const auto missing = parse({"--crash"});
        check("parseArgs --crash 缺值报错",
              std::get<0>(missing) == ParseStatus::Error &&
                  std::get<2>(missing) == "--crash 缺值",
              "status=" +
                  std::to_string(std::get<0>(missing) == ParseStatus::Error) +
                  " error=" + std::get<2>(missing));
        const auto emptyArg = parse({"--crash="});
        check("parseArgs --crash= 空串报错",
              std::get<0>(emptyArg) == ParseStatus::Error &&
                  std::get<2>(emptyArg) == "--crash 不能为空",
              "status=" +
                  std::to_string(std::get<0>(emptyArg) ==
                                 ParseStatus::Error) +
                  " error=" + std::get<2>(emptyArg));
        const auto emptyValue = parse({"--crash", ""});
        check("parseArgs --crash 空串报错",
              std::get<0>(emptyValue) == ParseStatus::Error &&
                  std::get<2>(emptyValue) == "--crash 不能为空",
              "status=" +
                  std::to_string(std::get<0>(emptyValue) ==
                                 ParseStatus::Error) +
                  " error=" + std::get<2>(emptyValue));
        const auto withTsv = parse({"--tsv", "--crash", "/tmp/a.log"});
        check("parseArgs --crash 与 --tsv 组合",
              std::get<0>(withTsv) == ParseStatus::Ok &&
                  std::get<1>(withTsv).tsv &&
                  !std::get<1>(withTsv).json &&
                  std::get<1>(withTsv).crashLog == "/tmp/a.log",
              "status=" +
                  std::to_string(std::get<0>(withTsv) == ParseStatus::Ok) +
                  " log=" + std::get<1>(withTsv).crashLog);
        const auto withJson = parse({"--json", "--crash=/tmp/b.log"});
        check("parseArgs --crash 与 --json 组合",
              std::get<0>(withJson) == ParseStatus::Ok &&
                  std::get<1>(withJson).json &&
                  !std::get<1>(withJson).tsv &&
                  std::get<1>(withJson).crashLog == "/tmp/b.log",
              "status=" +
                  std::to_string(std::get<0>(withJson) == ParseStatus::Ok) +
                  " log=" + std::get<1>(withJson).crashLog);
        const auto repeated =
            parse({"--crash", "/tmp/a.log", "--crash=/tmp/b.log"});
        check("parseArgs --crash 重复取最后一个",
              std::get<0>(repeated) == ParseStatus::Ok &&
                  std::get<1>(repeated).crashLog == "/tmp/b.log",
              "log=" + std::get<1>(repeated).crashLog);
    }

    // 8b. 崩溃判定纯函数：多模式 1 行、信号去重、时间缺失、帧上限与过滤。
    {
        using huixin::doctor::detail::analyzeCrashLog;
        using huixin::doctor::detail::isCrashLine;
        const auto oneLine = analyzeCrashLog("SIGSEGV core dumped\n");
        check("崩溃同一行多命中只算 1 条",
              oneLine.crashLines == 1 && oneLine.signals == "SIGSEGV",
              "lines=" + std::to_string(oneLine.crashLines) +
                  " signals=" + oneLine.signals);
        const auto dedup = analyzeCrashLog(
            "2026-01-01T00:00:01 SIGABRT SIGSEGV\n"
            "2026-01-01T00:00:02 SIGSEGV SIGABRT SIGBUS\n");
        check("崩溃信号去重保序",
              dedup.crashLines == 2 &&
                  dedup.signals == "SIGABRT,SIGSEGV,SIGBUS",
              "lines=" + std::to_string(dedup.crashLines) +
                  " signals=" + dedup.signals);
        const auto noTime = analyzeCrashLog("SIGILL happened\n");
        check("崩溃无时间戳首末时间为无",
              noTime.crashLines == 1 && noTime.firstTime == "无" &&
                  noTime.lastTime == "无" && noTime.signals == "SIGILL" &&
                  noTime.frames == "无" && !noTime.hasFrames,
              "first=" + noTime.firstTime + " last=" + noTime.lastTime);
        const auto frames = analyzeCrashLog(
            "  #9 0x1 in unrelated::frame()\n"
            "    #0 0x2 in huixin::a()\n"
            "#1 0x3 in libime::b()\n"
            "#2 0x4 in fcitx5::c()\n"
            "#3 0x5 in huixin::d()\n");
        check("崩溃命中帧最多 3 行并跳过无关帧",
              frames.hasFrames &&
                  frames.frames ==
                      "#0 0x2 in huixin::a(); #1 0x3 in libime::b(); "
                      "#2 0x4 in fcitx5::c()",
              "frames=" + frames.frames);
        check("崩溃行模式与断言间隔",
              isCrashLine("Segmentation fault") && isCrashLine("段错误") &&
                  isCrashLine("Aborted") &&
                  isCrashLine("terminate called after throwing") &&
                  isCrashLine("Assertion 'x' failed") &&
                  !isCrashLine("Assertion failed"),
              "ok");
    }

    // 8c. --crash 真跑：错误路径、TSV 报告、建议、干净日志、JSON 与只读。
    {
        const std::string emptyPath = empty.string();
        const std::string crashPath = crashLog.string();
        const std::string cleanPath = cleanLog.string();
        const auto missing = runDoctor(
            {"--dir", emptyPath, "--tsv", "--crash", missingLog.string()});
        check("--crash 日志不存在退 1 且 stdout 空",
              missing.exitCode == 1 && missing.out.empty() &&
                  !missing.err.empty() &&
                  missing.err.find("崩溃日志读不了") != std::string::npos,
              "exit=" + std::to_string(missing.exitCode) +
                  " out=" + std::to_string(missing.out.size()) +
                  " errBytes=" + std::to_string(missing.err.size()));
        const auto dirAsLog = runDoctor(
            {"--dir", emptyPath, "--tsv", "--crash", crashDir.string()});
        check("--crash 日志是目录退 1 且 stdout 空",
              dirAsLog.exitCode == 1 && dirAsLog.out.empty() &&
                  !dirAsLog.err.empty(),
              "exit=" + std::to_string(dirAsLog.exitCode) +
                  " out=" + std::to_string(dirAsLog.out.size()));

        const auto emptyBefore = snapshot(empty);
        const auto crashBefore = snapshot(crashDir);
        const auto crashRun = runDoctor(
            {"--dir", emptyPath, "--tsv", "--crash", crashPath});
        const auto cleanRun = runDoctor(
            {"--dir", emptyPath, "--tsv", "--crash", cleanPath});
        const auto plainRun = runDoctor({"--dir", emptyPath, "--tsv"});
        const auto plainAgain = runDoctor({"--dir", emptyPath, "--tsv"});
        const auto emptyAfter = snapshot(empty);
        const auto crashAfter = snapshot(crashDir);

        const std::string expectedFrames =
            "#0 0x2 in huixin::Engine::foo(); #1 0x3 in libime::something(); "
            "#2 0x4 in fcitx5::addon()";
        const std::string logBytes =
            std::to_string(readWholeFile(crashLog).size());
        check("--crash 崩溃日志 TSV 报告与退出码",
              crashRun.exitCode == 4 && crashRun.err.empty() &&
                  findRow(crashRun.out, "崩溃/日志") ==
                      "ok\t崩溃/日志\t" + crashPath + " 存在 " + logBytes +
                          " 字节" &&
                  findRow(crashRun.out, "崩溃/崩溃行数") ==
                      "fail\t崩溃/崩溃行数\t2" &&
                  findRow(crashRun.out, "崩溃/信号") ==
                      "fail\t崩溃/信号\tSIGSEGV,SIGABRT" &&
                  findRow(crashRun.out, "崩溃/首次时间") ==
                      "fail\t崩溃/首次时间\t2026-03-04T05:06:07" &&
                  findRow(crashRun.out, "崩溃/末次时间") ==
                      "fail\t崩溃/末次时间\t2026-03-04T05:06:08" &&
                  findRow(crashRun.out, "崩溃/命中帧") ==
                      "fail\t崩溃/命中帧\t" + expectedFrames,
              "exit=" + std::to_string(crashRun.exitCode) + " rows=" +
                  findRow(crashRun.out, "崩溃/崩溃行数") + " | " +
                  findRow(crashRun.out, "崩溃/信号") + " | " +
                  findRow(crashRun.out, "崩溃/命中帧"));

        const std::string crashAdvice =
            findRow(crashRun.out, "建议/崩溃/崩溃行数");
        check("--crash 崩溃建议可执行且非兜底",
              crashAdvice.rfind("fail\t", 0) == 0 &&
                  crashAdvice.find("看命中帧") != std::string::npos &&
                  crashAdvice.find("库/符号") != std::string::npos &&
                  crashAdvice.find("huixin-doctor --version") !=
                      std::string::npos &&
                  crashAdvice.find("fcitx5 --version") != std::string::npos &&
                  crashAdvice.find("issue") != std::string::npos &&
                  crashAdvice.find("huixin-doctor --dir") !=
                      std::string::npos &&
                  crashAdvice.find("learning") != std::string::npos &&
                  crashAdvice.find("改名") != std::string::npos &&
                  crashAdvice.find("按上面这一项的提示处理后再跑一次本工具") ==
                      std::string::npos,
              "row=" + crashAdvice);

        check("--crash 崩溃节在配置之后建议之前",
              [&crashRun]() {
                  const auto lines = splitLines(crashRun.out);
                  std::size_t lastConfig = 0;
                  bool sawConfig = false;
                  std::size_t firstCrash = lines.size();
                  std::size_t lastCrash = 0;
                  std::size_t firstAdvice = lines.size();
                  for (std::size_t i = 0; i < lines.size(); ++i) {
                      const auto fields = splitTabs(lines[i]);
                      if (fields.size() < 2) {
                          continue;
                      }
                      if (fields[1].rfind("配置/", 0) == 0) {
                          sawConfig = true;
                          lastConfig = i;
                      } else if (fields[1].rfind("崩溃/", 0) == 0) {
                          firstCrash = std::min(firstCrash, i);
                          lastCrash = i;
                      } else if (fields[1].rfind("建议/", 0) == 0) {
                          firstAdvice = std::min(firstAdvice, i);
                      }
                  }
                  return sawConfig && lastConfig < firstCrash &&
                         lastCrash < firstAdvice;
              }(),
              "lines=" + std::to_string(splitLines(crashRun.out).size()));

        check("--crash 干净日志不改退出码",
              cleanRun.exitCode == plainRun.exitCode &&
                  cleanRun.err.empty() &&
                  findRow(cleanRun.out, "崩溃/崩溃行数") ==
                      "ok\t崩溃/崩溃行数\t0" &&
                  findRow(cleanRun.out, "崩溃/信号") ==
                      "ok\t崩溃/信号\t无" &&
                  findRow(cleanRun.out, "崩溃/命中帧") ==
                      "ok\t崩溃/命中帧\t无" &&
                  cleanRun.out.find("fail\t崩溃/") == std::string::npos &&
                  cleanRun.out.find("warn\t崩溃/") == std::string::npos,
              "exit=" + std::to_string(cleanRun.exitCode) +
                  " plainExit=" + std::to_string(plainRun.exitCode));

        check("不带 --crash 的 TSV 输出无崩溃字样且稳定",
              plainRun.exitCode == plainAgain.exitCode &&
                  plainRun.err.empty() && plainRun.out == plainAgain.out &&
                  plainRun.out.find("崩溃/") == std::string::npos,
              "exit=" + std::to_string(plainRun.exitCode));

        check("--crash 读取后夹具与空根 SHA-256 不变",
              emptyBefore == emptyAfter && crashBefore == crashAfter,
              "empty={" + describeSnapshot(emptyBefore) + "}->{" +
                  describeSnapshot(emptyAfter) + "} crash={" +
                  describeSnapshot(crashBefore) + "}->{" +
                  describeSnapshot(crashAfter) + "}");

        const auto jsonRun = runDoctor(
            {"--dir", emptyPath, "--json", "--crash", crashPath});
        const std::size_t newlineCount = static_cast<std::size_t>(
            std::count(jsonRun.out.begin(), jsonRun.out.end(), '\n'));
        bool jsonOk = jsonRun.exitCode == 4 && jsonRun.err.empty() &&
                      newlineCount == 1 && !jsonRun.out.empty() &&
                      jsonRun.out.back() == '\n';
        JsonValue root;
        if (jsonOk) {
            JsonParser parser(jsonRun.out);
            jsonOk =
                parser.parse(root) && root.kind == JsonValue::Kind::Object;
        }
        const Counts crashCounts = parseCounts(crashRun.out);
        const Counts plainCounts = parseCounts(plainRun.out);
        long long jsonFail = -1;
        long long jsonOkCount = -1;
        long long jsonWarn = -1;
        bool hasCrashSection = false;
        if (jsonOk) {
            jsonFail = jsonNumber(root.member("fail"));
            jsonOkCount = jsonNumber(root.member("ok"));
            jsonWarn = jsonNumber(root.member("warn"));
            jsonOk = jsonString(root.member("status")) == "fail" &&
                     jsonFail == crashCounts.fail &&
                     jsonFail == plainCounts.fail + 5 &&
                     jsonOkCount == crashCounts.ok &&
                     jsonWarn == crashCounts.warn;
            const JsonValue *rows = root.member("rows");
            if (rows != nullptr && rows->kind == JsonValue::Kind::Array) {
                for (const auto &row : rows->elements) {
                    if (jsonString(row.member("section")) == "崩溃") {
                        hasCrashSection = true;
                    }
                }
            }
            jsonOk = jsonOk && hasCrashSection;
        }
        check("--crash --json 单行且 fail 含崩溃",
              jsonOk, "exit=" + std::to_string(jsonRun.exitCode) +
                  " fail=" + std::to_string(jsonFail) +
                  " baseFail=" + std::to_string(plainCounts.fail) +
                  " newlines=" + std::to_string(newlineCount));
    }

    // 先把权限档夹具的读位恢复，否则 remove_all 删不掉。
    std::filesystem::permissions(permWeights, std::filesystem::perms::owner_all,
                                 std::filesystem::perm_options::replace, ec);
    std::filesystem::permissions(permTypos, std::filesystem::perms::owner_all,
                                 std::filesystem::perm_options::replace, ec);
    for (const auto &path :
         {empty, full, bad, dirCase, perm, crashDir, typos}) {
        std::filesystem::remove_all(path, ec);
    }
    std::printf("total=%d pass=%d fail=%d\n", gTotal, gTotal - gFailures,
                gFailures);
    return gFailures == 0 ? 0 : 1;
}
