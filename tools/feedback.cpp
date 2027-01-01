// huixin-feedback：查看、定位、导出用户反馈标记。
// 无参数或 --list 列出反馈记录；--latest 打印最新一份路径；
// --export [路径] 合并导出为一份 JSON；--selftest 在临时目录跑内置自检。
// 不碰网络，也不改输入法数据。退出码：0 成功，1 无记录或读写失败，2 用法错误。

#include "core/feedback.h"
#include "core/platform.h"

#include <algorithm>
#include <cerrno>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

#include <unistd.h>

#ifndef HUIXIN_VERSION
#define HUIXIN_VERSION "0.0.0"
#endif

namespace {

constexpr int kExitOk = 0;
constexpr int kExitFail = 1;
constexpr int kExitUsage = 2;

constexpr const char *kConfigPathLabel = "~/.config/fcitx5/conf/huixin.conf";

void usage(std::ostream &out) {
    out << "用法: huixin-feedback [--list|--latest|--export [路径]]\n"
           "  （无参数）或 --list      按时间倒序列出反馈：marked_at<TAB>status<TAB>followup_chars/10<TAB>path\n"
           "  --latest                 打印最新一份反馈文件的绝对路径\n"
           "  --export [路径]          合并导出全部反馈记录为一份 JSON；路径是目录时\n"
           "                           写入 huixin-feedback-export-<YYYYMMDD-HHMMSS>.json，\n"
           "                           是 .json 文件时写入该文件，缺省写到反馈目录\n"
           "  --version                打版本号（配合 --json 输出单行 JSON {\"version\":\"…\"}）\n"
           "  --selftest               在临时目录里跑内置自检\n"
           "  -h, --help               显示本帮助\n"
           "退出码: 0 成功，1 无记录或读写失败，2 用法错误\n";
}

std::string readText(const std::string &path) {
    std::string content;
    if (path.empty() || !huixin::platform::readTextFile(path, content)) {
        return {};
    }
    return content;
}

std::string trimCopy(std::string_view text) {
    std::size_t begin = 0;
    std::size_t end = text.size();
    while (begin < end) {
        const char ch = text[begin];
        if (ch != ' ' && ch != '\t' && ch != '\r' && ch != '\n') {
            break;
        }
        ++begin;
    }
    while (end > begin) {
        const char ch = text[end - 1];
        if (ch != ' ' && ch != '\t' && ch != '\r' && ch != '\n') {
            break;
        }
        --end;
    }
    return std::string(text.substr(begin, end - begin));
}

/// 简单检查括号与引号是否配对。
bool looksLikeJsonObject(std::string_view text) {
    std::size_t i = 0;
    while (i < text.size() && (text[i] == ' ' || text[i] == '\t' ||
                               text[i] == '\r' || text[i] == '\n')) {
        ++i;
    }
    if (i >= text.size() || text[i] != '{') {
        return false;
    }
    bool inString = false;
    bool escaped = false;
    int depth = 0;
    char last = 0;
    for (; i < text.size(); ++i) {
        const char ch = text[i];
        if (inString) {
            if (escaped) {
                escaped = false;
            } else if (ch == '\\') {
                escaped = true;
            } else if (ch == '"') {
                inString = false;
            }
            continue;
        }
        if (ch == '"') {
            inString = true;
            last = ch;
        } else if (ch == '{' || ch == '[') {
            ++depth;
            last = ch;
        } else if (ch == '}' || ch == ']') {
            --depth;
            if (depth < 0) {
                return false;
            }
            last = ch;
        } else if (ch != ' ' && ch != '\t' && ch != '\r' && ch != '\n') {
            last = ch;
        }
    }
    return !inString && depth == 0 && last == '}';
}

bool isFeedbackFileName(const std::string &name) {
    if (name.size() <= 5) {
        return false;
    }
    if (name.compare(name.size() - 5, 5, ".json") != 0) {
        return false;
    }
    // 默认导出的合并文件也在同一个目录里，不能当成一条记录。
    if (name.rfind("huixin-feedback-export-", 0) == 0) {
        return false;
    }
    return true;
}

/// 同秒冲突文件 feedback-<ts>-2.json 的序号；无后缀算 1。
int collisionRank(const std::string &name) {
    if (name.size() <= 5) {
        return 1;
    }
    const std::string stem = name.substr(0, name.size() - 5);
    if (stem.size() > 24 && stem[24] == '-') {
        const std::string digits = stem.substr(25);
        if (!digits.empty()) {
            bool allDigits = true;
            for (const char ch : digits) {
                if (ch < '0' || ch > '9') {
                    allDigits = false;
                    break;
                }
            }
            if (allDigits) {
                return std::atoi(digits.c_str());
            }
        }
    }
    return 1;
}

struct RecordFile {
    std::string path;
    std::string name;
    std::string markedAt;
    std::string status;
    std::int64_t followupChars = 0;
    std::string content;
};

std::vector<RecordFile> scanRecords(const std::string &dir) {
    std::vector<RecordFile> records;
    if (dir.empty()) {
        return records;
    }
    std::error_code ec;
    if (!std::filesystem::is_directory(dir, ec)) {
        return records;
    }
    std::filesystem::directory_iterator it(dir, ec);
    if (ec) {
        return records;
    }
    for (const auto &entry : it) {
        std::error_code entryEc;
        if (!entry.is_regular_file(entryEc)) {
            continue;
        }
        const std::string name = entry.path().filename().string();
        if (!isFeedbackFileName(name)) {
            continue;
        }
        std::string content = readText(entry.path().string());
        if (content.empty() ||
            content.find("\"marked_at\"") == std::string::npos) {
            continue;
        }
        RecordFile record;
        record.name = name;
        std::error_code absEc;
        const auto absolute = std::filesystem::absolute(entry.path(), absEc);
        record.path = absEc ? entry.path().string() : absolute.string();
        record.markedAt =
            huixin::feedbackJsonStringField(content, "marked_at");
        record.status = huixin::feedbackJsonStringField(content, "status");
        record.followupChars =
            huixin::feedbackJsonIntField(content, "followup_chars", 0);
        record.content = std::move(content);
        records.push_back(std::move(record));
    }
    std::sort(records.begin(), records.end(),
              [](const RecordFile &a, const RecordFile &b) {
                  if (a.markedAt != b.markedAt) {
                      return a.markedAt > b.markedAt;
                  }
                  const int ra = collisionRank(a.name);
                  const int rb = collisionRank(b.name);
                  if (ra != rb) {
                      return ra > rb;
                  }
                  return a.name > b.name;
              });
    return records;
}

std::string fcitxConfigPath() {
    const std::string configDir = huixin::platform::configDir();
    if (configDir.empty()) {
        return {};
    }
    return (std::filesystem::path(configDir).parent_path() / "fcitx5" /
            "conf" / "huixin.conf")
        .string();
}

std::string stampForFile(std::chrono::system_clock::time_point now) {
    const std::string iso = huixin::platform::formatLocalIso(now);
    if (iso.size() < 19) {
        return "00000000-000000";
    }
    std::string stamp;
    stamp.reserve(15);
    stamp += iso.substr(0, 4);
    stamp += iso.substr(5, 2);
    stamp += iso.substr(8, 2);
    stamp += '-';
    stamp += iso.substr(11, 2);
    stamp += iso.substr(14, 2);
    stamp += iso.substr(17, 2);
    return stamp;
}

std::string buildExportJson(const std::string &feedbackDir,
                            const std::string &configPath) {
    const auto records = scanRecords(feedbackDir);
    const std::string config =
        configPath.empty() ? std::string() : readText(configPath);
    std::string out;
    out.reserve(256 + config.size() + records.size() * 512);
    out += "{\"schema\":1,\"version\":\"";
    out += huixin::feedbackJsonEscape(HUIXIN_VERSION);
    out += "\",\"exported_at\":\"";
    out += huixin::feedbackJsonEscape(
        huixin::platform::formatLocalIso(huixin::platform::systemNow()));
    out += "\",\"config_path\":\"";
    out += kConfigPathLabel;
    out += "\",\"config\":\"";
    out += huixin::feedbackJsonEscape(config);
    out += "\",\"records\":[";
    bool first = true;
    for (const auto &record : records) {
        const std::string object = trimCopy(record.content);
        if (!looksLikeJsonObject(object)) {
            continue;
        }
        if (!first) {
            out += ',';
        }
        first = false;
        out += object;
    }
    out += "]}";
    out += '\n';
    return out;
}

std::string resolveExportTarget(const std::string &arg,
                                const std::string &feedbackDir) {
    const std::string stamp = stampForFile(huixin::platform::systemNow());
    const std::string filename =
        "huixin-feedback-export-" + stamp + ".json";
    if (arg.empty()) {
        std::string root = feedbackDir;
        if (root.empty()) {
            root = huixin::defaultFeedbackDir();
        }
        if (root.empty()) {
            return {};
        }
        return (std::filesystem::path(root) / filename).string();
    }
    std::filesystem::path target(arg);
    std::error_code ec;
    const bool isDir = std::filesystem::is_directory(target, ec);
    const bool slashDir = !arg.empty() && arg.back() == '/';
    if (isDir || slashDir || target.extension() != ".json") {
        return (target / filename).string();
    }
    return target.string();
}

} // namespace

namespace {

int runList(std::ostream &out) {
    const auto records = scanRecords(huixin::defaultFeedbackDir());
    for (const auto &record : records) {
        out << record.markedAt << '\t' << record.status << '\t'
            << record.followupChars << "/" << huixin::kFeedbackFollowupTarget
            << '\t' << record.path << '\n';
    }
    return kExitOk;
}

int runLatest(std::ostream &out, std::ostream &err) {
    const auto records = scanRecords(huixin::defaultFeedbackDir());
    if (records.empty()) {
        err << "huixin-feedback: 没有反馈记录\n";
        return kExitFail;
    }
    out << records.front().path << '\n';
    return kExitOk;
}

int runExport(const std::string &arg, std::ostream &out, std::ostream &err) {
    const std::string feedbackDir = huixin::defaultFeedbackDir();
    const std::string target = resolveExportTarget(arg, feedbackDir);
    if (target.empty()) {
        err << "huixin-feedback: 找不到反馈目录\n";
        return kExitFail;
    }
    const std::string content = buildExportJson(feedbackDir, fcitxConfigPath());
    if (!huixin::platform::writeTextFile(target, content, true)) {
        err << "huixin-feedback: 写不了导出文件: " << target << '\n';
        return kExitFail;
    }
    out << target << '\n';
    return kExitOk;
}

std::size_t countOccurrences(std::string_view text, std::string_view needle) {
    if (needle.empty()) {
        return 0;
    }
    std::size_t count = 0;
    std::size_t pos = 0;
    while ((pos = text.find(needle, pos)) != std::string_view::npos) {
        ++count;
        pos += needle.size();
    }
    return count;
}

bool contains(std::string_view text, std::string_view needle) {
    return text.find(needle) != std::string_view::npos;
}

class Harness {
public:
    void check(const std::string &name, bool ok,
               const std::string &detail = std::string()) {
        ++total_;
        if (ok) {
            ++pass_;
            std::cout << "PASS\t" << name;
        } else {
            ++fail_;
            std::cout << "FAIL\t" << name;
        }
        if (!detail.empty()) {
            std::cout << '\t' << detail;
        }
        std::cout << '\n';
    }
    int total() const { return total_; }
    int pass() const { return pass_; }
    int fail() const { return fail_; }

private:
    int total_ = 0;
    int pass_ = 0;
    int fail_ = 0;
};

struct EnvGuard {
    bool hadConfig = false;
    bool hadData = false;
    std::string oldConfig;
    std::string oldData;

    EnvGuard() {
        const char *cfg = std::getenv("XDG_CONFIG_HOME");
        if (cfg != nullptr) {
            hadConfig = true;
            oldConfig = cfg;
        }
        const char *data = std::getenv("XDG_DATA_HOME");
        if (data != nullptr) {
            hadData = true;
            oldData = data;
        }
    }
    ~EnvGuard() {
        if (hadConfig) {
            ::setenv("XDG_CONFIG_HOME", oldConfig.c_str(), 1);
        } else {
            ::unsetenv("XDG_CONFIG_HOME");
        }
        if (hadData) {
            ::setenv("XDG_DATA_HOME", oldData.c_str(), 1);
        } else {
            ::unsetenv("XDG_DATA_HOME");
        }
    }
};

huixin::FeedbackEvent makeEvent(const std::string &text,
                                const std::string &source = "word") {
    huixin::FeedbackEvent event;
    event.kind = "commit";
    event.app = "selftest";
    event.text = text;
    event.source = source;
    event.index = 0;
    return event;
}

int selftest() {
    std::error_code ec;
    const std::filesystem::path tempBase =
        std::filesystem::temp_directory_path(ec);
    if (ec) {
        std::cout << "FAIL\t创建临时目录\t" << ec.message() << '\n';
        std::cout << "selftest: total=1 pass=0 fail=1\n";
        return kExitFail;
    }
    const std::string tmpl =
        (tempBase / "huixin-feedback-selftest-XXXXXX").string();
    std::vector<char> chars(tmpl.begin(), tmpl.end());
    chars.push_back('\0');
    char *made = ::mkdtemp(chars.data());
    if (made == nullptr) {
        std::cout << "FAIL\t创建临时目录\t" << std::strerror(errno) << '\n';
        std::cout << "selftest: total=1 pass=0 fail=1\n";
        return kExitFail;
    }
    const std::string tempRoot(made);

    EnvGuard envGuard;
    const std::string configHome = tempRoot + "/config";
    const std::string dataHome = tempRoot + "/data";
    const std::string configFile =
        configHome + "/fcitx5/conf/huixin.conf";
    huixin::platform::createDirectories(configHome + "/fcitx5/conf");
    huixin::platform::createDirectories(dataHome);
    ::setenv("XDG_CONFIG_HOME", configHome.c_str(), 1);
    ::setenv("XDG_DATA_HOME", dataHome.c_str(), 1);
    huixin::platform::writeTextFile(configFile, "EventLog=False\n", true);

    Harness harness;
    const auto baseTime = huixin::platform::systemNow();

    // 1. 最近事件环形缓存裁剪到 20 条，保留最新。
    {
        const std::string dir = tempRoot + "/ring";
        huixin::FeedbackRecorder recorder(dir);
        for (int i = 0; i < 25; ++i) {
            std::string text = "item-";
            text += static_cast<char>('0' + (i / 10));
            text += static_cast<char>('0' + (i % 10));
            recorder.recordOutput(makeEvent(text), baseTime);
        }
        const bool started = recorder.startMark(
            "selftest", HUIXIN_VERSION, "before", "after", baseTime);
        const std::string json = readText(recorder.currentPath());
        const bool ok = started && !recorder.currentPath().empty() &&
                        contains(json, "\"recent\":[") &&
                        countOccurrences(json, "\"kind\":\"commit\"") == 20 &&
                        contains(json, "item-05") &&
                        contains(json, "item-24") &&
                        !contains(json, "item-04") &&
                        !contains(json, "item-00");
        harness.check("recent 环形缓存保留最新 20 条", ok,
                      "path=" + recorder.currentPath() +
                          " count=" +
                          std::to_string(countOccurrences(
                              json, "\"kind\":\"commit\"")));
    }

    // 2. startMark 立即写出合法 JSON（recent/context/followup_target=10）。
    {
        const std::string dir = tempRoot + "/mark";
        huixin::FeedbackRecorder recorder(dir);
        recorder.recordOutput(makeEvent("显示"), baseTime);
        const bool started = recorder.startMark(
            "chrome", HUIXIN_VERSION, "前文", "后文", baseTime);
        const std::string json = readText(recorder.currentPath());
        const bool ok =
            started && looksLikeJsonObject(json) &&
            contains(json, "\"schema\":1") &&
            contains(json, "\"version\":\"" + std::string(HUIXIN_VERSION) +
                               "\"") &&
            contains(json, "\"status\":\"collecting\"") &&
            contains(json, "\"followup_target\":10") &&
            contains(json, "\"followup_chars\":0") &&
            contains(json, "\"context\":{\"before\":\"前文\",\"after\":\"后文\"}") &&
            contains(json, "\"recent\":[") &&
            contains(json, "\"text\":\"显示\"") &&
            contains(json, "\"followup\":[]") &&
            recorder.currentPath().find("feedback-") != std::string::npos &&
            recorder.currentPath().size() > 5 &&
            recorder.currentPath().compare(
                recorder.currentPath().size() - 5, 5, ".json") == 0;
        harness.check("startMark 立即写出合法 JSON 文件", ok,
                      "path=" + recorder.currentPath());
    }

    // 3. ASCII / 标点不增加 followup_chars；汉字累加，满 10 字 complete。
    {
        const std::string dir = tempRoot + "/followup";
        huixin::FeedbackRecorder recorder(dir);
        const bool started = recorder.startMark(
            "editor", HUIXIN_VERSION, "", "", baseTime);
        auto emit = [&](const std::string &text, const std::string &source) {
            recorder.recordOutput(makeEvent(text, source),
                                  baseTime + std::chrono::seconds(1));
        };
        emit("，", "punct");
        emit("abc", "passthrough");
        std::string json = readText(recorder.currentPath());
        const bool asciiIgnored =
            started && contains(json, "\"followup_chars\":0") &&
            contains(json, "\"status\":\"collecting\"") &&
            contains(json, "\"text\":\"，\"") &&
            contains(json, "\"text\":\"abc\"");
        emit("你好", "word");
        emit("世界", "word");
        emit("测试", "word");
        emit("输入", "word");
        json = readText(recorder.currentPath());
        const bool partial =
            contains(json, "\"followup_chars\":8") &&
            contains(json, "\"status\":\"collecting\"");
        emit("完成", "word");
        const std::string completeJson = readText(recorder.currentPath());
        const bool complete =
            contains(completeJson, "\"followup_chars\":10") &&
            contains(completeJson, "\"status\":\"complete\"") &&
            !contains(completeJson, "\"completed_at\":\"\"") &&
            contains(completeJson, "\"text\":\"完成\"") &&
            contains(completeJson, "\"text\":\"你好\"") &&
            contains(completeJson, "\"text\":\"世界\"") &&
            contains(completeJson, "\"text\":\"测试\"") &&
            contains(completeJson, "\"text\":\"输入\"");
        emit("多余", "word");
        const std::string afterJson = readText(recorder.currentPath());
        const bool stopped = afterJson == completeJson &&
                             contains(afterJson, "\"status\":\"complete\"");
        harness.check("输出 ASCII/标点不计数，汉字累加到 10 字 complete",
                      asciiIgnored && partial && complete && stopped,
                      "ascii=" + std::string(asciiIgnored ? "1" : "0") +
                          " partial=" + (partial ? "1" : "0") +
                          " complete=" + (complete ? "1" : "0") +
                          " stopped=" + (stopped ? "1" : "0"));
    }

    // 4. 未满 10 字再次标记：旧文件 replaced，新文件生成（同秒加 -2）。
    {
        const std::string dir = tempRoot + "/replace";
        huixin::FeedbackRecorder recorder(dir);
        const bool firstStarted = recorder.startMark(
            "app", HUIXIN_VERSION, "", "", baseTime);
        const std::string firstPath = recorder.currentPath();
        recorder.recordOutput(makeEvent("你"),
                              baseTime + std::chrono::seconds(1));
        const bool secondStarted = recorder.startMark(
            "app", HUIXIN_VERSION, "", "", baseTime);
        const std::string secondPath = recorder.currentPath();
        const std::string oldJson = readText(firstPath);
        const std::string newJson = readText(secondPath);
        const bool ok =
            firstStarted && secondStarted && !firstPath.empty() &&
            firstPath != secondPath &&
            contains(secondPath, "-2.json") &&
            contains(oldJson, "\"status\":\"replaced\"") &&
            !contains(oldJson, "\"completed_at\":\"\"") &&
            contains(oldJson, "\"text\":\"你\"") &&
            contains(newJson, "\"status\":\"collecting\"") &&
            contains(newJson, "\"followup_chars\":0");
        harness.check("再次标记把旧文件标成 replaced 并生成新文件", ok,
                      "old=" + firstPath + " new=" + secondPath);
    }

    // 5. 超时：now+61s 仍未满 10 字 -> timeout。
    {
        const std::string dir = tempRoot + "/timeout";
        huixin::FeedbackRecorder recorder(dir);
        const bool started = recorder.startMark(
            "app", HUIXIN_VERSION, "", "", baseTime);
        recorder.recordOutput(makeEvent("你"),
                              baseTime + std::chrono::seconds(1));
        const bool timed =
            recorder.tick(baseTime + std::chrono::seconds(61));
        const std::string json = readText(recorder.currentPath());
        const bool ok =
            started && timed &&
            contains(json, "\"status\":\"timeout\"") &&
            !contains(json, "\"completed_at\":\"\"") &&
            contains(json, "\"followup_chars\":1");
        harness.check("超时（now+61s）标记为 timeout", ok,
                      "path=" + recorder.currentPath());
    }

    // 6. --export 合并 JSON 含全部 records 且结构合法。
    {
        huixin::FeedbackRecorder recorder;
        recorder.startMark("one", HUIXIN_VERSION, "a", "b", baseTime);
        recorder.startMark("two", HUIXIN_VERSION, "c", "d", baseTime);
        const std::string exportedTarget = tempRoot + "/export.json";
        std::ostringstream out;
        std::ostringstream err;
        const int code = runExport(exportedTarget, out, err);
        const std::string content = readText(exportedTarget);
        const bool ok =
            code == kExitOk && err.str().empty() &&
            trimCopy(out.str()) == exportedTarget &&
            looksLikeJsonObject(content) &&
            contains(content, "\"schema\":1") &&
            contains(content, "\"version\":\"" + std::string(HUIXIN_VERSION) +
                                  "\"") &&
            contains(content, "\"exported_at\":\"") &&
            contains(content, std::string("\"config_path\":\"") +
                                  kConfigPathLabel + "\"") &&
            contains(content, "\"config\":\"EventLog=False\\n\"") &&
            contains(content, "\"records\":[") &&
            countOccurrences(content, "\"schema\":1") == 3 &&
            contains(content, "\"app\":\"one\"") &&
            contains(content, "\"app\":\"two\"");
        harness.check("--export 合并全部 records 且结构合法", ok,
                      "target=" + exportedTarget);
    }

    std::filesystem::remove_all(tempRoot, ec);
    harness.check("临时根已清理",
                  !std::filesystem::exists(tempRoot) && !ec,
                  ec ? ec.message() : std::string("removed"));

    std::cout << "selftest: total=" << harness.total()
              << " pass=" << harness.pass()
              << " fail=" << harness.fail() << '\n';
    return harness.fail() == 0 ? kExitOk : kExitFail;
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
            std::cout << "huixin-feedback " << HUIXIN_VERSION << '\n';
        }
        return kExitOk;
    }
    if (argc < 2) {
        return runList(std::cout);
    }
    const std::string command = argv[1];
    if (command == "--help" || command == "-h") {
        if (argc != 2) {
            usage(std::cerr);
            return kExitUsage;
        }
        usage(std::cout);
        return kExitOk;
    }
    if (command == "--selftest") {
        if (argc != 2) {
            usage(std::cerr);
            return kExitUsage;
        }
        return selftest();
    }
    if (command == "--list") {
        if (argc != 2) {
            usage(std::cerr);
            return kExitUsage;
        }
        return runList(std::cout);
    }
    if (command == "--latest") {
        if (argc != 2) {
            usage(std::cerr);
            return kExitUsage;
        }
        return runLatest(std::cout, std::cerr);
    }
    if (command == "--export") {
        std::string targetArg;
        if (argc == 3) {
            targetArg = argv[2];
            if (!targetArg.empty() && targetArg[0] == '-') {
                usage(std::cerr);
                return kExitUsage;
            }
        } else if (argc > 3) {
            usage(std::cerr);
            return kExitUsage;
        }
        return runExport(targetArg, std::cout, std::cerr);
    }
    usage(std::cerr);
    return kExitUsage;
}
