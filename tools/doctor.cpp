// huixin-doctor：安装与数据自助诊断的入口。
// 具体检查在 doctor.h；这里只把命令行转成参数并映射退出码，
// 以及 --selftest 的自检。

#include "doctor.h"

#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <sstream>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

#include <sys/stat.h>
#include <sys/time.h>

namespace {

constexpr int kSelftestOk = 0;
constexpr int kSelftestFail = 1;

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

bool contains(const std::string &text, const std::string &needle) {
    return text.find(needle) != std::string::npos;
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
            fields.push_back(line.substr(start));
            return fields;
        }
        fields.push_back(line.substr(start, tab - start));
        start = tab + 1;
    }
}

int runDoctor(const std::vector<std::string> &args, std::string &out,
              std::string &err) {
    std::ostringstream outStream;
    std::ostringstream errStream;
    const int code = huixin::doctor::run(args, outStream, errStream);
    out = outStream.str();
    err = errStream.str();
    return code;
}

// ---- JSON 解析：只给自检核对 --json 输出用，不依赖外部库 ----

struct JsonValue {
    enum class Kind { String, Number, Object, Array };

    Kind kind = Kind::String;
    std::string text;
    std::vector<std::pair<std::string, JsonValue>> members;
    std::vector<JsonValue> elements;

    const JsonValue *member(std::string_view key) const {
        for (const auto &entry : members) {
            if (entry.first == key) {
                return &entry.second;
            }
        }
        return nullptr;
    }
};

class JsonParser {
public:
    explicit JsonParser(std::string text) : text_(std::move(text)) {}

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

    std::string text_;
    std::size_t pos_ = 0;
};

std::string jsonString(const JsonValue *value) {
    if (value == nullptr || value->kind != JsonValue::Kind::String) {
        return {};
    }
    return value->text;
}

bool jsonNumber(const JsonValue *value, long long &out) {
    if (value == nullptr || value->kind != JsonValue::Kind::Number ||
        value->text.empty()) {
        return false;
    }
    try {
        out = std::stoll(value->text);
    } catch (...) {
        return false;
    }
    return true;
}

struct SavedEnv {
    bool had = false;
    std::string value;
};

SavedEnv saveEnv(const char *name) {
    const char *value = std::getenv(name);
    return {value != nullptr,
            value != nullptr ? std::string(value) : std::string()};
}

void restoreEnv(const char *name, const SavedEnv &saved) {
    if (saved.had) {
        ::setenv(name, saved.value.c_str(), 1);
    } else {
        ::unsetenv(name);
    }
}

} // namespace

namespace huixin::doctor {

int selftest() {
    using namespace huixin::repair;
    std::error_code ec;
    const std::string tempBase =
        std::filesystem::temp_directory_path(ec).string();
    if (ec) {
        std::cerr << "huixin-doctor: 拿不到临时目录\n";
        return kSelftestFail;
    }
    std::string tmpl = tempBase + "/huixin-doctor-selftest-XXXXXX";
    std::vector<char> buffer(tmpl.begin(), tmpl.end());
    buffer.push_back('\0');
    if (::mkdtemp(buffer.data()) == nullptr) {
        std::cerr << "huixin-doctor: 建不了临时目录: "
                  << std::strerror(errno) << '\n';
        return kSelftestFail;
    }
    const std::string tempRoot(buffer.data());
    const std::string xdgData = tempRoot + "/xdg-data";
    const std::string xdgConfig = tempRoot + "/xdg-config";
    std::filesystem::create_directories(xdgData, ec);
    std::filesystem::create_directories(xdgConfig, ec);

    const SavedEnv oldHome = saveEnv("HOME");
    const SavedEnv oldXdgData = saveEnv("XDG_DATA_HOME");
    const SavedEnv oldXdgConfig = saveEnv("XDG_CONFIG_HOME");
    ::setenv("HOME", tempRoot.c_str(), 1);
    ::setenv("XDG_DATA_HOME", xdgData.c_str(), 1);
    ::setenv("XDG_CONFIG_HOME", xdgConfig.c_str(), 1);

    const std::string emptyRoot = tempRoot + "/empty-root";
    const std::string otherRoot = tempRoot + "/other-root";
    const std::string missingRoot = tempRoot + "/missing-root";
    std::filesystem::create_directories(emptyRoot, ec);
    std::filesystem::create_directories(otherRoot, ec);

    Harness harness;
    const auto writeTextFile = [](const std::string &path,
                                  const std::string &text) {
        std::error_code dirEc;
        const std::filesystem::path target(path);
        if (!target.parent_path().empty()) {
            std::filesystem::create_directories(target.parent_path(), dirEc);
        }
        std::ofstream out(path, std::ios::binary | std::ios::trunc);
        out << text;
        return static_cast<bool>(out);
    };

    // 1. 帮助含 --selftest
    {
        std::string out;
        std::string err;
        const int code = runDoctor({"--help"}, out, err);
        harness.check("帮助含 --selftest",
                      code == 0 && err.empty() &&
                          contains(out,
                                   "  --selftest        在临时目录里跑内置自检") &&
                          contains(out, "配合 --version 输出单行 JSON") &&
                          contains(out,
                                   "配合 --json 输出单行 JSON {\"version\":\"…\"}"),
                      out + err);
    }

    // 2. 未知选项退 2
    {
        std::string out;
        std::string err;
        const int code = runDoctor({"--bogus"}, out, err);
        harness.check("未知选项退 2",
                      code == 2 && out.empty() &&
                          contains(err, "不认识的选项: --bogus") &&
                          contains(err, "用法:"),
                      out + err);
    }

    // 3. 缺值退 2
    {
        std::string out;
        std::string err;
        const int code = runDoctor({"--dir"}, out, err);
        harness.check("缺值退 2",
                      code == 2 && out.empty() &&
                          contains(err, "--dir 缺值") &&
                          contains(err, "用法:"),
                      out + err);
    }

    // 4. --json --tsv 互斥退 2
    {
        std::string out;
        std::string err;
        const int code = runDoctor({"--json", "--tsv"}, out, err);
        harness.check("--json --tsv 互斥退 2",
                      code == 2 && out.empty() &&
                          contains(err, "--json 与 --tsv 不能同时使用"),
                      out + err);
    }

    // 5. --dir 不存在退 3
    {
        std::string out;
        std::string err;
        const int code = runDoctor({"--dir", missingRoot}, out, err);
        harness.check("--dir 不存在退 3",
                      code == 3 && err.empty() && contains(out, "结论") &&
                          contains(out, "总览"),
                      out + err);
    }

    // 6. --json 单行自洽
    {
        std::string out;
        std::string err;
        const int code = runDoctor({"--dir", emptyRoot, "--json"}, out, err);
        const auto lines = splitLines(out);
        bool ok = code == 3 && err.empty() && lines.size() == 1;
        JsonValue json;
        bool parsed = false;
        if (ok) {
            JsonParser parser(out);
            parsed = parser.parse(json) &&
                     json.kind == JsonValue::Kind::Object;
        }
        std::size_t factRows = 0;
        long long okCount = 0;
        long long warnCount = 0;
        long long failCount = 0;
        if (parsed) {
            const JsonValue *rows = json.member("rows");
            const bool fieldsOk =
                json.member("status") != nullptr &&
                jsonNumber(json.member("ok"), okCount) &&
                jsonNumber(json.member("warn"), warnCount) &&
                jsonNumber(json.member("fail"), failCount) &&
                rows != nullptr && rows->kind == JsonValue::Kind::Array;
            ok = ok && fieldsOk;
            if (fieldsOk) {
                for (const auto &row : rows->elements) {
                    const std::string section =
                        jsonString(row.member("section"));
                    const std::string item = jsonString(row.member("item"));
                    const std::string status =
                        jsonString(row.member("status"));
                    if (row.kind != JsonValue::Kind::Object ||
                        row.member("section") == nullptr ||
                        row.member("item") == nullptr || item.empty() ||
                        row.member("status") == nullptr ||
                        (status != "ok" && status != "warn" &&
                         status != "fail") ||
                        row.member("value") == nullptr) {
                        ok = false;
                        break;
                    }
                    if (section != "建议" && section != "结论") {
                        ++factRows;
                    }
                }
                ok = ok &&
                     (okCount + warnCount + failCount ==
                      static_cast<long long>(factRows));
                const std::string status = jsonString(json.member("status"));
                const std::string expected = failCount > 0   ? "fail"
                                             : warnCount > 0 ? "warn"
                                                             : "ok";
                ok = ok && status == expected;
            } else {
                ok = false;
            }
        } else {
            ok = false;
        }
        harness.check("--json 单行自洽", ok, out + err);
    }

    // 7. --tsv 三列
    {
        std::string out;
        std::string err;
        const int code = runDoctor({"--dir", emptyRoot, "--tsv"}, out, err);
        const auto lines = splitLines(out);
        bool ok = code == 3 && err.empty() && !lines.empty();
        for (const auto &line : lines) {
            const auto fields = splitTabs(line);
            if (fields.size() != 3 ||
                (fields[0] != "ok" && fields[0] != "warn" &&
                 fields[0] != "fail")) {
                ok = false;
                break;
            }
        }
        harness.check("--tsv 三列", ok, out + err);
    }

    // 8. 建议行数等于 warn+fail 事实行数
    {
        std::string out;
        std::string err;
        const int code = runDoctor({"--dir", emptyRoot, "--tsv"}, out, err);
        long long okCount = 0;
        long long warnCount = 0;
        long long failCount = 0;
        bool countsOk = false;
        bool layoutOk = true;
        std::map<std::string, std::string> facts;
        std::vector<std::pair<std::string, std::string>> advice;
        for (const auto &line : splitLines(out)) {
            const auto fields = splitTabs(line);
            if (fields.size() != 3) {
                layoutOk = false;
                continue;
            }
            const std::string &status = fields[0];
            const std::string &key = fields[1];
            if (key == "结论/总览") {
                countsOk = std::sscanf(fields[2].c_str(),
                                       "ok=%lld warn=%lld fail=%lld", &okCount,
                                       &warnCount, &failCount) == 3;
            } else if (key.rfind("建议/", 0) == 0) {
                advice.emplace_back(key.substr(std::string("建议/").size()),
                                    status);
            } else {
                facts[key] = status;
            }
        }
        bool ok = code == 3 && err.empty() && layoutOk && countsOk;
        if (ok) {
            bool allOkAdvice = false;
            if (advice.size() == 1 && advice.front().first == "无") {
                allOkAdvice = warnCount == 0 && failCount == 0 &&
                              advice.front().second == "ok";
            }
            if (allOkAdvice) {
                ok = true;
            } else {
                if (static_cast<long long>(advice.size()) !=
                    warnCount + failCount) {
                    ok = false;
                }
                std::map<std::string, int> covered;
                for (const auto &entry : advice) {
                    const auto it = facts.find(entry.first);
                    if (it == facts.end() || it->second == "ok" ||
                        it->second != entry.second) {
                        ok = false;
                        break;
                    }
                    ++covered[entry.first];
                }
                for (const auto &fact : facts) {
                    if (fact.second != "ok" && covered[fact.first] != 1) {
                        ok = false;
                    }
                }
            }
        }
        harness.check("建议行数等于 warn+fail 事实行数", ok, out + err);
    }

    // 9. --dir 优先于 --data-dir
    {
        std::string firstOut;
        std::string firstErr;
        const int firstCode = runDoctor(
            {"--data-dir", otherRoot, "--dir", emptyRoot, "--tsv"}, firstOut,
            firstErr);
        std::string secondOut;
        std::string secondErr;
        const int secondCode = runDoctor(
            {"--dir", emptyRoot, "--data-dir", otherRoot, "--tsv"}, secondOut,
            secondErr);
        const auto dataRootOf = [](const std::string &text) {
            for (const auto &line : splitLines(text)) {
                const auto fields = splitTabs(line);
                if (fields.size() == 3 && fields[1] == "根/数据根") {
                    return fields[2];
                }
            }
            return std::string();
        };
        const std::string firstRoot = dataRootOf(firstOut);
        const std::string secondRoot = dataRootOf(secondOut);
        harness.check("--dir 优先于 --data-dir",
                      firstCode == 3 && secondCode == 3 && firstErr.empty() &&
                          secondErr.empty() && firstRoot == emptyRoot &&
                          secondRoot == emptyRoot,
                      firstOut + firstErr + secondOut + secondErr);
    }

    // 10. 默认数据根未建目录
    {
        const bool xdgClean = !std::filesystem::exists(xdgData + "/huixin");
        const bool homeClean =
            !std::filesystem::exists(tempRoot + "/.local/share/huixin");
        harness.check("默认数据根未建目录", xdgClean && homeClean,
                      std::string("xdg=") + (xdgClean ? "ok" : "dirty") +
                          " home=" + (homeClean ? "ok" : "dirty"));
    }

    // 11. 帮助含 --crash
    {
        std::string out;
        std::string err;
        const int code = runDoctor({"--help"}, out, err);
        harness.check("帮助含 --crash",
                      code == 0 && err.empty() &&
                          contains(out, "--crash <文件>"),
                      out + err);
    }

    // 12. --crash 缺值或空串退 2
    {
        std::string out1;
        std::string err1;
        std::string out2;
        std::string err2;
        const int code1 = runDoctor({"--crash"}, out1, err1);
        const int code2 = runDoctor({"--crash="}, out2, err2);
        harness.check("--crash 缺值与空串退 2",
                      code1 == 2 && out1.empty() &&
                          contains(err1, "--crash 缺值") && code2 == 2 &&
                          out2.empty() && contains(err2, "--crash 不能为空"),
                      out1 + err1 + out2 + err2);
    }

    const std::string crashLog = tempRoot + "/crash.log";
    const std::string cleanLog = tempRoot + "/clean.log";
    {
        std::ofstream crash(crashLog, std::ios::binary | std::ios::trunc);
        crash << "2026-01-02T03:04:05 host fcitx5[42]: Segmentation fault\n"
              << "2026-01-02T03:04:06 host kernel: SIGSEGV\n"
              << "#0 0x0000000000012345 in huixin::foo() at foo.cpp:1\n"
              << "#1 0x0000000000067890 in huixin::bar() at bar.cpp:2\n";
        std::ofstream clean(cleanLog, std::ios::binary | std::ios::trunc);
        clean << "2026-01-02T03:04:05 host fcitx5[42]: started\n";
    }

    // 13. 崩溃日志追加崩溃节与建议
    {
        std::string out;
        std::string err;
        const int code = runDoctor(
            {"--dir", emptyRoot, "--tsv", "--crash", crashLog}, out, err);
        const auto findLine = [](const std::string &text,
                                 const std::string &needle) {
            for (const auto &line : splitLines(text)) {
                if (line.find(needle) != std::string::npos) {
                    return line;
                }
            }
            return std::string();
        };
        const std::string adviceRow = findLine(out, "建议/崩溃/崩溃行数");
        harness.check("崩溃日志追加崩溃节与建议",
                      code == 4 && err.empty() &&
                          contains(out, "fail\t崩溃/崩溃行数\t") &&
                          contains(out, "SIGSEGV") && contains(out, "huixin") &&
                          !adviceRow.empty() &&
                          !contains(adviceRow,
                                    "按上面这一项的提示处理后再跑一次本工具"),
                      out + err);
    }

    // 14. 干净日志不增加 fail
    {
        std::string crashOut;
        std::string crashErr;
        std::string plainOut;
        std::string plainErr;
        const int crashCode = runDoctor(
            {"--dir", emptyRoot, "--tsv", "--crash", cleanLog}, crashOut,
            crashErr);
        const int plainCode =
            runDoctor({"--dir", emptyRoot, "--tsv"}, plainOut, plainErr);
        harness.check("干净日志不增加 fail",
                      crashCode == plainCode && crashErr.empty() &&
                          plainErr.empty() &&
                          contains(crashOut, "崩溃/崩溃行数\t0") &&
                          !contains(crashOut, "fail\t崩溃/"),
                      crashOut + crashErr);
    }

    // 15. 崩溃日志不存在退 1
    {
        std::string out;
        std::string err;
        const std::string missingLog = tempRoot + "/no-such-crash.log";
        const int code = runDoctor(
            {"--dir", emptyRoot, "--tsv", "--crash", missingLog}, out, err);
        harness.check("崩溃日志不存在退 1",
                      code == 1 && out.empty() && !err.empty() &&
                          contains(err, "崩溃日志读不了"),
                      out + err);
    }

    // 17. --quiet 文本省略 ok 事实行、保留建议与结论
    {
        auto isOkFactTextLine = [](const std::string &line) {
            if (line.rfind("ok", 0) != 0) {
                return false;
            }
            if (line.size() > 2 && line[2] != ' ') {
                return false;
            }
            std::size_t pos = 2;
            while (pos < line.size() && line[pos] == ' ') {
                ++pos;
            }
            std::size_t end = pos;
            while (end < line.size() && line[end] != ' ' &&
                   line[end] != '\t') {
                ++end;
            }
            const std::string name = line.substr(pos, end - pos);
            return name.rfind("建议/", 0) != 0 && name.rfind("结论/", 0) != 0;
        };
        std::string plainOut;
        std::string plainErr;
        const int plainCode =
            runDoctor({"--dir", emptyRoot}, plainOut, plainErr);
        std::string quietOut;
        std::string quietErr;
        const int quietCode =
            runDoctor({"--dir", emptyRoot, "--quiet"}, quietOut, quietErr);
        const auto plainLines = splitLines(plainOut);
        const auto quietLines = splitLines(quietOut);
        bool plainHasOkFact = false;
        for (const auto &line : plainLines) {
            if (isOkFactTextLine(line)) {
                plainHasOkFact = true;
            }
        }
        bool quietHasOkFact = false;
        for (const auto &line : quietLines) {
            if (isOkFactTextLine(line)) {
                quietHasOkFact = true;
            }
        }
        harness.check("--quiet 文本省略 ok 事实行",
                      quietCode == 3 && plainCode == quietCode &&
                          quietErr.empty() && plainErr.empty() &&
                          contains(quietOut, "结论/总览") &&
                          contains(quietOut, "建议/") && plainHasOkFact &&
                          !quietHasOkFact &&
                          quietLines.size() < plainLines.size(),
                      quietOut + quietErr);
    }

    // 18. --quiet 与 --tsv / --json 配合
    {
        std::string tsvOut;
        std::string tsvErr;
        const int tsvCode =
            runDoctor({"--dir", emptyRoot, "--tsv"}, tsvOut, tsvErr);
        std::string quietTsvOut;
        std::string quietTsvErr;
        const int quietTsvCode = runDoctor(
            {"--dir", emptyRoot, "--tsv", "--quiet"}, quietTsvOut,
            quietTsvErr);
        const auto tsvLines = splitLines(tsvOut);
        const auto quietTsvLines = splitLines(quietTsvOut);
        bool tsvShapeOk = true;
        for (const auto &line : quietTsvLines) {
            const auto fields = splitTabs(line);
            if (fields.size() != 3) {
                tsvShapeOk = false;
                break;
            }
            if (fields[0] == "ok" && fields[1].rfind("建议/", 0) != 0 &&
                fields[1].rfind("结论/", 0) != 0) {
                tsvShapeOk = false;
                break;
            }
        }
        std::string jsonOut;
        std::string jsonErr;
        const int jsonCode =
            runDoctor({"--dir", emptyRoot, "--json"}, jsonOut, jsonErr);
        std::string quietJsonOut;
        std::string quietJsonErr;
        const int quietJsonCode = runDoctor(
            {"--dir", emptyRoot, "--json", "--quiet"}, quietJsonOut,
            quietJsonErr);
        harness.check("--quiet 与 --tsv/--json 配合",
                      tsvCode == 3 && quietTsvCode == 3 &&
                          tsvErr.empty() && quietTsvErr.empty() &&
                          tsvShapeOk &&
                          quietTsvLines.size() < tsvLines.size() &&
                          jsonCode == 3 && quietJsonCode == jsonCode &&
                          jsonErr.empty() && quietJsonErr.empty() &&
                          !quietJsonOut.empty() &&
                          quietJsonOut == jsonOut,
                      quietTsvOut + quietTsvErr);
    }

    // 19. --quiet 参数面：重复、顺序、--quiet=1、帮助
    {
        std::string baseOut;
        std::string baseErr;
        const int baseCode =
            runDoctor({"--dir", emptyRoot, "--quiet"}, baseOut, baseErr);
        std::string dupOut;
        std::string dupErr;
        const int dupCode = runDoctor(
            {"--dir", emptyRoot, "--quiet", "--quiet"}, dupOut, dupErr);
        std::string baseTsvOut;
        std::string baseTsvErr;
        const int baseTsvCode = runDoctor(
            {"--dir", emptyRoot, "--tsv", "--quiet"}, baseTsvOut,
            baseTsvErr);
        std::string tsvFirstOut;
        std::string tsvFirstErr;
        const int tsvFirstCode = runDoctor(
            {"--dir", emptyRoot, "--quiet", "--tsv"}, tsvFirstOut,
            tsvFirstErr);
        std::string equalOut;
        std::string equalErr;
        const int equalCode = runDoctor(
            {"--quiet=1", "--dir", emptyRoot}, equalOut, equalErr);
        std::string helpOut;
        std::string helpErr;
        const int helpCode = runDoctor({"--help"}, helpOut, helpErr);
        harness.check("--quiet 参数面",
                      baseCode == 3 && dupCode == baseCode &&
                          baseErr.empty() && dupErr.empty() &&
                          dupOut == baseOut && baseTsvCode == 3 &&
                          tsvFirstCode == baseTsvCode &&
                          baseTsvErr.empty() && tsvFirstErr.empty() &&
                          tsvFirstOut == baseTsvOut && equalCode == 2 &&
                          equalOut.empty() && !equalErr.empty() &&
                          helpCode == 0 && helpErr.empty() &&
                          contains(helpOut, "--quiet") &&
                          contains(helpOut, "省略 ok 事实行"),
                      helpOut + equalOut + equalErr);
    }

    // 20. --version --json 输出裸版本号单行 JSON 且不建目录
    {
        const std::string conf = tempRoot + "/ver-conf";
        const std::string data = tempRoot + "/ver-data";
        std::error_code vxEc;
        const std::string self =
            std::filesystem::read_symlink("/proc/self/exe", vxEc).string();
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
        const auto readAll = [](const std::string &path) {
            std::ifstream input(path, std::ios::binary);
            if (!input) {
                return std::string();
            }
            return std::string((std::istreambuf_iterator<char>(input)),
                               std::istreambuf_iterator<char>());
        };
        int seq = 0;
        const auto runCli = [&](const std::string &args, std::string &outText,
                                std::string &errText, int &code) {
            const std::string tag = std::to_string(++seq);
            const std::string outFile = tempRoot + "/verjson-" + tag + ".out";
            const std::string errFile = tempRoot + "/verjson-" + tag + ".err";
            const std::string rcFile = tempRoot + "/verjson-" + tag + ".rc";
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
        const std::string textLine = "huixin-doctor " + ver + "\n";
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
        expect("version", "--version", 0, textLine, true);
        expect("version-json", "--version --json", 0, jsonLine, true);
        expect("json-version", "--json --version", 0, jsonLine, true);
        expect("version-json-quiet", "--version --json --quiet", 0, jsonLine,
               true);
        expect("json-dir-version",
               "--json --dir " + shellQuote(emptyRoot) + " --version", 0,
               jsonLine, true);
        expect("version-json-eq", "--version --json=1", 0, textLine, true);
        expect("version-eq", "--version=1", 2, "", false);
        std::error_code existsEc;
        if (std::filesystem::exists(conf, existsEc) ||
            std::filesystem::exists(data, existsEc)) {
            ok = false;
            detail += " xdg-dir-created";
        }
        harness.check("--version --json 输出裸版本号单行 JSON 且不建目录", ok,
                      detail);
    }

    // 21. --fix 参数面与帮助
    {
        std::string helpOut;
        std::string helpErr;
        const int helpCode = runDoctor({"--help"}, helpOut, helpErr);
        Options parsed;
        std::string parseError;
        const ParseStatus fixParse = parseArgs({"--fix"}, parsed, parseError);
        Options parsedJson;
        std::string parseJsonError;
        const ParseStatus fixJsonParse =
            parseArgs({"--fix", "--json"}, parsedJson, parseJsonError);
        std::string badOut;
        std::string badErr;
        const int badCode = runDoctor({"--fix", "--bogus"}, badOut, badErr);
        harness.check("--fix 参数面与帮助",
                      helpCode == 0 && helpErr.empty() &&
                          contains(helpOut, "--fix") &&
                          contains(helpOut, "不执行 sudo/apt") &&
                          fixParse == ParseStatus::Ok && parsed.fix &&
                          !parsed.json && fixJsonParse == ParseStatus::Ok &&
                          parsedJson.fix && parsedJson.json &&
                          badCode == 2 && badOut.empty() &&
                          contains(badErr, "不认识的选项: --bogus"),
                      helpOut + badOut + badErr);
    }

    // 22. 修复报告文本与 JSON 输出
    {
        Report report;
        report.items.push_back({"panel", "悬浮栏", "running=0", "后台拉起",
                                Result::Fixed, "running=1", false});
        report.items.push_back({"plugin", "fcitx5 插件", "已加载", "无需处理",
                                Result::Ok, "", false});
        report.items.push_back({"dirs", "基础目录", "缺失", "创建",
                                Result::Failed, "建不了目录", false});
        report.items.push_back({"manual_1", "词典/首个词库", "诊断告警",
                                "未自动安装（需手动处理）", Result::Skipped,
                                "sudo apt install libime-data", true});
        std::ostringstream text;
        writeText(report, text);
        const std::string textOut = text.str();
        std::ostringstream json;
        writeJson(report, json);
        const std::string jsonOut = json.str();
        JsonValue parsed;
        bool jsonOk = false;
        if (!jsonOut.empty() && jsonOut.back() == '\n' &&
            jsonOut.find('\n') == jsonOut.size() - 1) {
            JsonParser parser(jsonOut);
            jsonOk = parser.parse(parsed) &&
                     parsed.kind == JsonValue::Kind::Object &&
                     jsonString(parsed.member("status")) == "fail";
            long long fixed = 0;
            long long failed = 0;
            long long manual = 0;
            const JsonValue *items = parsed.member("items");
            jsonOk = jsonOk && jsonNumber(parsed.member("fixed"), fixed) &&
                     fixed == 1 && jsonNumber(parsed.member("failed"), failed) &&
                     failed == 1 && jsonNumber(parsed.member("manual"), manual) &&
                     manual == 2 && items != nullptr &&
                     items->kind == JsonValue::Kind::Array &&
                     items->elements.size() == 4 &&
                     jsonString(items->elements[0].member("result")) ==
                         "fixed" &&
                     jsonString(items->elements[3].member("result")) ==
                         "skipped" &&
                     jsonString(items->elements[3].member("note")) ==
                         "sudo apt install libime-data";
        }
        const auto hints = repair::dependencyHints(
            {{"词典/首个词库", "装 libime：sudo apt install libime-data"},
             {"学习/坏行", "不用管，已经跳过"}});
        harness.check("修复报告文本与 JSON",
                      contains(textOut, "已修复 1 项 / 仍需手动处理项 2 项") &&
                          contains(textOut, "悬浮栏") &&
                          contains(textOut, "sudo apt install libime-data") &&
                          jsonOk && hints.size() == 1 &&
                          hints.front().advice ==
                              "装 libime：sudo apt install libime-data",
                      textOut + jsonOut);
    }

    const std::string repairBase = tempRoot + "/repair-base";
    {
        // 23. 锁 PID 解析与 panel.conf visible 改写
        const std::string confPath = repairBase + "/panel.conf";
        writeTextFile(confPath,
                      "[General]\nvisible=false\npos/x=12\n[Other]\nkeep=1\n");
        long long pid = 0;
        const bool pidOk = panelLockPid("4321\nhost\napp\n", pid) &&
                           pid == 4321 && !panelLockPid("bogus\n", pid) &&
                           !panelLockPid("", pid) &&
                           !panelLockPid("0\n", pid);
        const bool hiddenBefore = panelConfHidden(confPath);
        bool changed = false;
        const bool wrote = ensurePanelConfVisible(confPath, changed);
        bool changedAgain = true;
        const bool wroteAgain =
            ensurePanelConfVisible(confPath, changedAgain);
        std::string confText;
        {
            std::ifstream input(confPath, std::ios::binary);
            confText.assign(std::istreambuf_iterator<char>(input),
                            std::istreambuf_iterator<char>());
        }
        harness.check(
            "锁 PID 与 panel.conf 判定",
            pidOk && hiddenBefore && wrote && changed && wroteAgain &&
                !changedAgain && !panelConfHidden(confPath) &&
                contains(confText, "visible=true") &&
                contains(confText, "pos/x=12") &&
                contains(confText, "[Other]") && contains(confText, "keep=1"),
            confText);
    }

    {
        // 24. inspectPlugin：缺映射 / inode / (deleted) / map_files / 启动时间
        const std::string proc = repairBase + "/proc-inspect";
        std::error_code ec;
        std::filesystem::create_directories(proc, ec);
        Environment env;
        env.procRoot = proc;
        env.libPath = repairBase + "/libhuixin-inspect.so";
        writeTextFile(env.libPath, "lib");
        struct stat libStat {};
        ::stat(env.libPath.c_str(), &libStat);
        const std::string inode = std::to_string(libStat.st_ino);
        struct timeval times[2] = {{2000, 0}, {2000, 0}};
        ::utimes(env.libPath.c_str(), times);
        writeTextFile(proc + "/stat", "cpu 0 0 0\nbtime 3000\n");

        const PluginStatus none = inspectPlugin(env);
        writeTextFile(proc + "/100/comm", "fcitx5\n");
        writeTextFile(proc + "/100/maps", "");
        const PluginStatus notLoaded = inspectPlugin(env);
        const std::string freshMaps =
            "00400000-00401000 r-xp 00000000 08:01 " + inode +
            " /usr/lib/x86_64-linux-gnu/fcitx5/libhuixin.so\n";
        writeTextFile(proc + "/100/maps", freshMaps);
        std::string pidStat = "100 (fcitx5) S";
        for (int i = 0; i < 19; ++i) {
            pidStat += " 0";
        }
        pidStat += "\n";
        writeTextFile(proc + "/100/stat", pidStat);
        const PluginStatus fresh = inspectPlugin(env);

        writeTextFile(proc + "/100/maps",
                      "00400000-00401000 r-xp 00000000 08:01 " + inode +
                          " /usr/lib/x86_64-linux-gnu/fcitx5/"
                          "libhuixin.so (deleted)\n");
        const PluginStatus deleted = inspectPlugin(env);

        writeTextFile(proc + "/100/maps",
                      "00400000-00401000 r-xp 00000000 08:01 123456 "
                      "/usr/lib/x86_64-linux-gnu/fcitx5/libhuixin.so\n");
        const PluginStatus mismatch = inspectPlugin(env);

        writeTextFile(proc + "/100/maps", freshMaps);
        std::filesystem::create_directories(proc + "/100/map_files", ec);
        std::filesystem::create_symlink(
            "/usr/lib/x86_64-linux-gnu/fcitx5/libhuixin.so (deleted)",
            proc + "/100/map_files/7000", ec);
        const PluginStatus mapDeleted = inspectPlugin(env);
        std::filesystem::remove(proc + "/100/map_files/7000", ec);

        writeTextFile(proc + "/stat", "cpu 0 0 0\nbtime 1000\n");
        const PluginStatus oldProcess = inspectPlugin(env);
        harness.check(
            "插件映射判定",
            none.state == PluginState::NoProcess &&
                notLoaded.state == PluginState::NotLoaded &&
                fresh.state == PluginState::Fresh &&
                deleted.state == PluginState::Stale &&
                contains(deleted.detail, "(deleted)") &&
                mismatch.state == PluginState::Stale &&
                contains(mismatch.detail, "inode") &&
                mapDeleted.state == PluginState::Stale &&
                contains(mapDeleted.detail, "map_files") &&
                oldProcess.state == PluginState::Stale &&
                contains(oldProcess.detail, "启动时间"),
            deleted.detail + " | " + mismatch.detail + " | " +
                mapDeleted.detail + " | " + oldProcess.detail);
    }

    {
        // 25. runFix 全流程：残留锁/socket、panel.conf、拉起面板、插件、
        //     恢复输入法、基础目录、手动建议，以及第二次幂等。
        const std::string base = repairBase + "/run";
        const std::string config = base + "/config";
        const std::string cache = base + "/cache";
        const std::string data = base + "/data";
        const std::string proc = base + "/proc";
        std::error_code ec;
        std::filesystem::create_directories(config + "/huixin", ec);
        std::filesystem::create_directories(cache + "/huixin", ec);
        std::filesystem::create_directories(proc, ec);
        const std::string libPath = base + "/libhuixin.so";
        writeTextFile(libPath, "lib");
        struct stat libStat {};
        ::stat(libPath.c_str(), &libStat);
        const std::string inode = std::to_string(libStat.st_ino);
        writeTextFile(config + "/huixin/panel.conf",
                      "[General]\nvisible=false\npos/x=12\n[Other]\nkeep=1\n");
        writeTextFile(cache + "/huixin/panel.lock", "99999\nhost\n");
        writeTextFile(cache + "/huixin/panel.sock", "");
        writeTextFile(cache + "/huixin/panel-pick.sock", "");

        bool panelRunning = false;
        bool fcitxRunning = false;
        bool pluginLoaded = false;
        bool active = false;
        int selectCalls = 0;
        std::string currentIm = "keyboard-us";
        Environment env;
        env.home = base;
        env.configBase = config;
        env.cacheBase = cache;
        env.dataBase = data;
        env.dataRoot = data + "/huixin";
        env.procRoot = proc;
        env.libPath = libPath;
        env.panelBin = "huixin-panel";
        env.fcitx5Bin = "fcitx5";
        env.fcitx5RemoteBin = "fcitx5-remote";
        env.systemdRunBin = "systemd-run";
        env.pollAttempts = 2;
        env.pollIntervalMs = 0;
        env.exitPollAttempts = 2;
        env.exitPollIntervalMs = 0;
        env.sleepMs = [](int) {};
        env.socketHasPeer = [](const std::string &) { return false; };
        env.launchDetached = [&](const std::vector<std::string> &) {
            panelRunning = true;
            return true;
        };
        env.run = [&](const std::vector<std::string> &args) {
            CommandResult result;
            result.started = true;
            result.exitCode = 0;
            const std::string cmd = args.empty() ? std::string() : args[0];
            if (cmd == "huixin-panel") {
                if (args.size() > 1 && args[1] == "--status") {
                    result.out = panelRunning ? "running=1\n" : "running=0\n";
                }
            } else if (cmd == "systemd-run") {
                panelRunning = true;
            } else if (cmd == "fcitx5" && args.size() > 1 &&
                       args[1] == "-d") {
                writeTextFile(proc + "/200/comm", "fcitx5\n");
                writeTextFile(proc + "/200/maps", "");
                fcitxRunning = true;
                pluginLoaded = false;
                active = false;
            } else if (cmd == "fcitx5-remote") {
                if (args.size() == 1) {
                    if (!fcitxRunning) {
                        result.exitCode = 1;
                    } else {
                        result.out = active ? "2\n" : "1\n";
                    }
                } else if (args[1] == "-n") {
                    if (!fcitxRunning) {
                        result.exitCode = 1;
                    } else {
                        result.out = currentIm + "\n";
                    }
                } else if (args[1] == "-s" && args.size() > 2) {
                    ++selectCalls;
                    if (!fcitxRunning) {
                        result.exitCode = 1;
                    } else {
                        currentIm = args[2];
                        if (args[2] == "huixin" && !pluginLoaded) {
                            writeTextFile(
                                proc + "/200/maps",
                                "00400000-00401000 r-xp 00000000 08:01 " +
                                    inode +
                                    " /usr/lib/x86_64-linux-gnu/fcitx5/"
                                    "libhuixin.so\n");
                            pluginLoaded = true;
                        }
                    }
                } else if (args[1] == "-o") {
                    if (!fcitxRunning) {
                        result.exitCode = 1;
                    } else {
                        active = true;
                    }
                } else if (args[1] == "-e") {
                    if (fcitxRunning) {
                        std::filesystem::remove_all(proc + "/200", ec);
                        fcitxRunning = false;
                        pluginLoaded = false;
                        active = false;
                    }
                }
            } else {
                result.exitCode = 127;
            }
            return result;
        };

        const std::vector<ManualHint> hints = {
            {"词典/首个词库", "装 libime：sudo apt install libime-data"}};
        const Report report = runFix(env, hints);
        const bool filesOk =
            !std::filesystem::exists(cache + "/huixin/panel.lock") &&
            !std::filesystem::exists(cache + "/huixin/panel.sock") &&
            !std::filesystem::exists(cache + "/huixin/panel-pick.sock") &&
            !panelConfHidden(config + "/huixin/panel.conf") &&
            std::filesystem::is_directory(data + "/huixin/learning") &&
            std::filesystem::is_directory(config + "/fcitx5/conf") &&
            !std::filesystem::exists(data + "/huixin/learning/weights.tsv");
        std::string confText;
        {
            std::ifstream input(config + "/huixin/panel.conf",
                                std::ios::binary);
            confText.assign(std::istreambuf_iterator<char>(input),
                            std::istreambuf_iterator<char>());
        }
        harness.check(
            "runFix 全流程",
            filesOk && panelRunning && fcitxRunning && pluginLoaded &&
                active && currentIm == "huixin" &&
                report.fixedCount() == 4 && report.failedCount() == 0 &&
                report.manualCount() == 1 &&
                contains(confText, "visible=true") &&
                contains(confText, "pos/x=12") &&
                contains(confText, "keep=1"),
            "fixed=" + std::to_string(report.fixedCount()) +
                " failed=" + std::to_string(report.failedCount()) +
                " manual=" + std::to_string(report.manualCount()));

        const Report again = runFix(env);
        harness.check("runFix 幂等",
                      again.fixedCount() == 0 &&
                          again.failedCount() == 0 &&
                          again.manualCount() == 0 &&
                          again.overallStatus() == std::string("ok") &&
                          panelRunning && fcitxRunning && active,
                      "fixed=" + std::to_string(again.fixedCount()) +
                          " failed=" + std::to_string(again.failedCount()));

        // 当前是别的输入法且本次没动 fcitx5：不能改。
        currentIm = "keyboard-us";
        active = false;
        selectCalls = 0;
        const Report other = runFix(env);
        harness.check("runFix 不抢别的输入法",
                      other.failedCount() == 0 && selectCalls == 0 &&
                          currentIm == "keyboard-us" &&
                          other.items.size() >= 3 &&
                          other.items[2].result == Result::Skipped,
                      "selectCalls=" + std::to_string(selectCalls) +
                          " current=" + currentIm);

        // fcitx5 在跑时 panel-pick.sock 是插件 socket，不能删。
        writeTextFile(cache + "/huixin/panel-pick.sock", "");
        runFix(env);
        const bool pickKept =
            std::filesystem::exists(cache + "/huixin/panel-pick.sock");
        // fcitx5 不在跑时才算残留可删。
        std::filesystem::remove_all(proc + "/200", ec);
        fcitxRunning = false;
        pluginLoaded = false;
        runFix(env);
        const bool pickRemoved =
            !std::filesystem::exists(cache + "/huixin/panel-pick.sock");
        harness.check("panel-pick.sock 清理条件", pickKept && pickRemoved,
                      std::string("kept=") + (pickKept ? "1" : "0") +
                          " removed=" + (pickRemoved ? "1" : "0"));
    }

    {
        // 26. 启动失败要给出原因文字
        const std::string base = repairBase + "/fail";
        Environment env;
        env.home = base;
        env.configBase = base + "/config";
        env.cacheBase = base + "/cache";
        env.dataBase = base + "/data";
        env.dataRoot = base + "/data/huixin";
        env.procRoot = base + "/proc";
        env.libPath = repairBase + "/run/libhuixin.so";
        env.panelBin = "huixin-panel";
        env.fcitx5Bin = "fcitx5";
        env.fcitx5RemoteBin = "fcitx5-remote";
        env.systemdRunBin = "systemd-run";
        env.pollAttempts = 1;
        env.pollIntervalMs = 0;
        env.exitPollAttempts = 1;
        env.exitPollIntervalMs = 0;
        env.sleepMs = [](int) {};
        env.socketHasPeer = [](const std::string &) { return false; };
        env.launchDetached = [](const std::vector<std::string> &) {
            return false;
        };
        env.run = [](const std::vector<std::string> &args) {
            CommandResult result;
            result.started = true;
            const std::string cmd = args.empty() ? std::string() : args[0];
            if (cmd == "huixin-panel") {
                result.exitCode = 0;
                result.out = "running=0\n";
            } else {
                result.exitCode = 1;
            }
            return result;
        };
        std::error_code ec;
        std::filesystem::create_directories(base + "/config/huixin", ec);
        std::filesystem::create_directories(base + "/cache/huixin", ec);
        std::filesystem::create_directories(base + "/proc", ec);
        const Report report = runFix(env);
        bool panelFailed = false;
        bool pluginFailed = false;
        for (const auto &item : report.items) {
            if (item.id == "panel" && item.result == Result::Failed &&
                contains(item.note, "running=0")) {
                panelFailed = true;
            }
            if (item.id == "plugin" && item.result == Result::Failed &&
                contains(item.note, "fcitx5 未运行")) {
                pluginFailed = true;
            }
        }
        harness.check("runFix 失败原因", panelFailed && pluginFailed &&
                                              report.failedCount() >= 2,
                      report.items.empty() ? std::string()
                                           : report.items.front().note);
    }

    std::error_code cleanupEc;
    std::filesystem::remove_all(tempRoot, cleanupEc);
    harness.check("临时根已清理",
                  !std::filesystem::exists(tempRoot) && !cleanupEc,
                  cleanupEc ? cleanupEc.message()
                            : std::string("still exists"));

    restoreEnv("HOME", oldHome);
    restoreEnv("XDG_DATA_HOME", oldXdgData);
    restoreEnv("XDG_CONFIG_HOME", oldXdgConfig);

    std::cout << "total=" << harness.total << " pass=" << harness.pass
              << " fail=" << harness.fail << '\n';
    return harness.fail == 0 ? kSelftestOk : kSelftestFail;
}

} // namespace huixin::doctor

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
            std::cout << "huixin-doctor " << HUIXIN_VERSION << '\n';
        }
        return 0;
    }
    if (argc >= 2 && std::string(argv[1]) == "--selftest") {
        return huixin::doctor::selftest();
    }
    std::vector<std::string> args;
    args.reserve(static_cast<std::size_t>(argc > 0 ? argc - 1 : 0));
    for (int i = 1; i < argc; ++i) {
        args.emplace_back(argv[i]);
    }
    return huixin::doctor::run(args, std::cout, std::cerr);
}
