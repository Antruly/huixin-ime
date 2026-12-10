// huixin-settings：配置项与短语表的命令行入口。
// list / get / set 走 huixin::loadConfig、saveConfig；
// reload 只调外部命令，不在自检里执行。
// 退出码：0 成功，1 取值或 IO 失败，2 用法错误，4 learn drop 找不到条目。

#include "../src/config.h"
#include "../src/global_learner.h"
#include "../src/phrase_table.h"
#include "config_keys.h"
#include "import_core.h"

#include <fcitx-config/rawconfig.h>

#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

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
#include <system_error>
#include <vector>

namespace {

constexpr int kExitOk = 0;
constexpr int kExitFail = 1;
constexpr int kExitUsage = 2;
constexpr int kExitNotFound = 4;

std::string joinArgs(const std::vector<std::string> &args) {
    std::string out;
    for (const auto &arg : args) {
        if (!out.empty()) {
            out.push_back(' ');
        }
        out += arg;
    }
    return out;
}

/// 配置里没有的键走默认值，读失败也按默认值继续（list / get 都要能跑）。
void loadOrDefaults(huixin::HuixinConfig &config, const std::string &path) {
    huixin::loadConfig(config, path);
}

std::string descField(const fcitx::RawConfig &desc, const std::string &key,
                      const char *field) {
    // dumpDescription 把整份配置挂在类型名那一层，先取出根名字。
    const auto roots = desc.subItems();
    if (roots.empty()) {
        return {};
    }
    const std::string *value =
        desc.valueByPath(roots.front() + "/" + key + "/" + field);
    return value ? *value : std::string();
}

std::string defaultOf(const fcitx::RawConfig &desc, const std::string &key) {
    std::string value = descField(desc, key, "DefaultValue");
    if (huixin_cli::isBoolKey(key)) {
        bool flag = false;
        if (huixin_cli::parseBool(value, flag)) {
            value = flag ? "true" : "false";
        }
    }
    return value;
}

std::string tooltipOf(const fcitx::RawConfig &desc, const std::string &key) {
    std::string text = descField(desc, key, "Tooltip");
    if (text.empty()) {
        text = descField(desc, key, "Description");
    }
    return text;
}

int listConfig(const std::string &path, std::ostream &out) {
    huixin::HuixinConfig config;
    loadOrDefaults(config, path);
    fcitx::RawConfig desc;
    config.dumpDescription(desc);

    out << "名称\t当前值\t默认值\t说明\n";
    for (const auto &key : huixin_cli::configKeys()) {
        std::string current;
        if (!huixin_cli::readKeyValue(config, key, current)) {
            current = "?";
        }
        out << key << '\t' << current << '\t' << defaultOf(desc, key) << '\t'
            << tooltipOf(desc, key) << '\n';
    }
    return kExitOk;
}

int getConfig(const std::string &path, const std::string &name,
              std::ostream &out, std::ostream &err) {
    const std::string key = huixin_cli::canonicalKey(name);
    if (key.empty()) {
        err << "未知配置项: " << name << '\n';
        return kExitFail;
    }
    huixin::HuixinConfig config;
    loadOrDefaults(config, path);
    std::string value;
    if (!huixin_cli::readKeyValue(config, key, value)) {
        err << "读不出配置项: " << key << '\n';
        return kExitFail;
    }
    out << value << '\n';
    return kExitOk;
}

bool applyBool(huixin::HuixinConfig &config, const std::string &key,
               bool value) {
    if (key == "DualTrack") {
        config.DualTrack.setValue(value);
    } else if (key == "Learning") {
        config.Learning.setValue(value);
    } else if (key == "Migration") {
        config.Migration.setValue(value);
    } else if (key == "EventLog") {
        config.EventLog.setValue(value);
    } else if (key == "ClearLearning") {
        config.ClearLearning.setValue(value);
    } else if (key == "ShowFullPinyin") {
        config.ShowFullPinyin.setValue(value);
    } else if (key == "Punctuation") {
        config.Punctuation.setValue(value);
    } else if (key == "SmartPunctuation") {
        config.SmartPunctuation.setValue(value);
    } else if (key == "Assoc") {
        config.Assoc.setValue(value);
    } else if (key == "FuzzyZhiChiShi") {
        config.FuzzyZhiChiShi.setValue(value);
    } else if (key == "FuzzyNL") {
        config.FuzzyNL.setValue(value);
    } else if (key == "FuzzyNasal") {
        config.FuzzyNasal.setValue(value);
    } else {
        return false;
    }
    return true;
}

/// 先校验再改内存，调用方失败时不会走到 saveConfig。
bool applyValue(huixin::HuixinConfig &config, const std::string &key,
                const std::string &raw, std::string &reason) {
    if (key == "PageSize") {
        int value = 0;
        if (!huixin_cli::parseInt(raw, value)) {
            reason = "PageSize 必须是整数: " + raw;
            return false;
        }
        if (value < huixin::kPageSizeMin || value > huixin::kPageSizeMax) {
            reason = "PageSize 必须在 3–9 之间: " + raw;
            return false;
        }
        config.PageSize.setValue(value);
        return true;
    }
    if (key == "RetopSeconds") {
        int value = 0;
        if (!huixin_cli::parseInt(raw, value)) {
            reason = "RetopSeconds 必须是整数: " + raw;
            return false;
        }
        if (value < huixin::kRetopSecondsMin ||
            value > huixin::kRetopSecondsMax) {
            reason = "RetopSeconds 必须在 0–600 之间: " + raw;
            return false;
        }
        config.RetopSeconds.setValue(value);
        return true;
    }
    if (key == "Shuangpin") {
        if (raw == "none") {
            config.Shuangpin.setValue(huixin::ShuangpinScheme::none);
        } else if (raw == "flypy") {
            config.Shuangpin.setValue(huixin::ShuangpinScheme::flypy);
        } else if (raw == "ms") {
            config.Shuangpin.setValue(huixin::ShuangpinScheme::ms);
        } else if (raw == "abc") {
            config.Shuangpin.setValue(huixin::ShuangpinScheme::abc);
        } else {
            reason = "Shuangpin 只认 none / flypy / ms / abc: " + raw;
            return false;
        }
        return true;
    }
    if (huixin_cli::isBoolKey(key)) {
        bool value = false;
        if (!huixin_cli::parseBoolStrict(raw, value)) {
            reason = "布尔值只认 true / false / 1 / 0: " + raw;
            return false;
        }
        return applyBool(config, key, value);
    }
    reason = "未知配置项: " + key;
    return false;
}

int setConfig(const std::string &path, const std::string &name,
              const std::string &raw, std::ostream &err) {
    const std::string key = huixin_cli::canonicalKey(name);
    if (key.empty()) {
        err << "未知配置项: " << name << '\n';
        return kExitFail;
    }
    huixin::HuixinConfig config;
    loadOrDefaults(config, path);
    std::string reason;
    if (!applyValue(config, key, raw, reason)) {
        err << reason << '\n';
        return kExitFail;
    }
    // set 不自动 reload；要生效由用户跑 reload，或引擎下次启动读。
    if (!huixin::saveConfig(config, path)) {
        err << "写不进配置: " << path << '\n';
        return kExitFail;
    }
    return kExitOk;
}

// ---- 短语表 ----

struct PhraseDocument {
    std::vector<std::string> lines;
    bool finalNewline = true;
    bool exists = false;
};

bool isBlankChar(char ch) {
    return ch == ' ' || ch == '\t' || ch == '\r' || ch == '\n';
}

std::string_view trim(std::string_view text) {
    std::size_t begin = 0;
    std::size_t end = text.size();
    while (begin < end && isBlankChar(text[begin])) {
        ++begin;
    }
    while (end > begin && isBlankChar(text[end - 1])) {
        --end;
    }
    return text.substr(begin, end - begin);
}

/// 与 src/phrase_table.cpp 的读法一致：先找制表符，再找首个空白。
bool parsePhraseLine(std::string_view line, std::string &key,
                     std::string &text) {
    const std::string_view trimmed = trim(line);
    if (trimmed.empty() || trimmed.front() == '#') {
        return false;
    }
    std::size_t split = trimmed.find('\t');
    if (split == std::string_view::npos) {
        for (std::size_t i = 0; i < trimmed.size(); ++i) {
            if (isBlankChar(trimmed[i])) {
                split = i;
                break;
            }
        }
    }
    if (split == std::string_view::npos) {
        return false;
    }
    const std::string_view left = trim(trimmed.substr(0, split));
    const std::string_view right = trim(trimmed.substr(split + 1));
    if (left.empty() || right.empty()) {
        return false;
    }
    key.assign(left);
    text.assign(right);
    return true;
}

bool readPhraseDocument(const std::string &path, PhraseDocument &doc,
                        std::string &reason) {
    doc = PhraseDocument();
    std::error_code ec;
    doc.exists = std::filesystem::exists(path, ec);
    if (!doc.exists) {
        return true;
    }
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        reason = "打不开短语表: " + path;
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

bool writePhraseDocument(const std::string &path, const PhraseDocument &doc,
                         std::string &reason) {
    const std::filesystem::path target(path);
    std::error_code ec;
    if (!target.parent_path().empty()) {
        std::filesystem::create_directories(target.parent_path(), ec);
        if (ec) {
            reason = "建不了短语表目录: " + target.parent_path().string();
            return false;
        }
    }
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    if (!out) {
        reason = "写不了短语表: " + path;
        return false;
    }
    for (std::size_t i = 0; i < doc.lines.size(); ++i) {
        out << doc.lines[i];
        if (i + 1 < doc.lines.size() || doc.finalNewline) {
            out << '\n';
        }
    }
    if (!out.good()) {
        reason = "写短语表失败: " + path;
        return false;
    }
    return true;
}

/// 键与整段都不能带换行；键不能带空白或制表符，否则写进去读不回来。
bool validPhraseKey(std::string_view key, std::string &reason) {
    if (key.empty()) {
        reason = "短语键不能为空";
        return false;
    }
    if (key.front() == '#') {
        reason = "短语键不能以 # 开头";
        return false;
    }
    for (const char ch : key) {
        if (isBlankChar(ch)) {
            reason = "短语键不能含空白: " + std::string(key);
            return false;
        }
    }
    return true;
}

bool validPhraseText(std::string_view text, std::string &reason) {
    if (text.empty()) {
        reason = "短语内容不能为空";
        return false;
    }
    for (const char ch : text) {
        if (ch == '\n' || ch == '\r') {
            reason = "短语内容不能含换行";
            return false;
        }
    }
    return true;
}

int phraseList(const std::string &path, std::ostream &out, std::ostream &err) {
    PhraseDocument doc;
    std::string reason;
    if (!readPhraseDocument(path, doc, reason)) {
        err << reason << '\n';
        return kExitFail;
    }
    for (const auto &line : doc.lines) {
        std::string key;
        std::string text;
        if (parsePhraseLine(line, key, text)) {
            out << key << '\t' << text << '\n';
        }
    }
    return kExitOk;
}

int phraseAdd(const std::string &path, const std::string &key,
              const std::string &text, std::ostream &err) {
    std::string reason;
    if (!validPhraseKey(key, reason) || !validPhraseText(text, reason)) {
        err << reason << '\n';
        return kExitFail;
    }
    PhraseDocument doc;
    if (!readPhraseDocument(path, doc, reason)) {
        err << reason << '\n';
        return kExitFail;
    }
    doc.lines.push_back(key + '\t' + text);
    doc.finalNewline = true;
    if (!writePhraseDocument(path, doc, reason)) {
        err << reason << '\n';
        return kExitFail;
    }
    return kExitOk;
}

int phraseDel(const std::string &path, const std::string &key,
              const std::string &text, std::ostream &err) {
    std::string reason;
    if (!validPhraseKey(key, reason) || !validPhraseText(text, reason)) {
        err << reason << '\n';
        return kExitFail;
    }
    PhraseDocument doc;
    if (!readPhraseDocument(path, doc, reason)) {
        err << reason << '\n';
        return kExitFail;
    }
    if (!doc.exists) {
        err << "短语表不存在: " << path << '\n';
        return kExitFail;
    }
    std::size_t removed = 0;
    auto iter = doc.lines.begin();
    while (iter != doc.lines.end()) {
        std::string lineKey;
        std::string lineText;
        if (parsePhraseLine(*iter, lineKey, lineText) && lineKey == key &&
            lineText == text) {
            iter = doc.lines.erase(iter);
            ++removed;
        } else {
            ++iter;
        }
    }
    if (removed == 0) {
        err << "没有匹配的短语: " << key << '\t' << text << '\n';
        return kExitFail;
    }
    if (!writePhraseDocument(path, doc, reason)) {
        err << reason << '\n';
        return kExitFail;
    }
    return kExitOk;
}

// ---- reload ----

bool executableOnPath(std::string_view name, std::string_view pathEnv) {
    std::string_view::size_type start = 0;
    for (;;) {
        const std::string_view::size_type colon = pathEnv.find(':', start);
        const std::string_view dir =
            colon == std::string_view::npos
                ? pathEnv.substr(start)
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

/// 按 PATH 挑 reload 命令。自检只比这个结果，不执行。
std::vector<std::string> reloadCommand(std::string_view pathEnv) {
    if (executableOnPath("fcitx5-remote", pathEnv)) {
        return {"fcitx5-remote", "-r"};
    }
    if (executableOnPath("dbus-send", pathEnv)) {
        return {"dbus-send",
                "--session",
                "--type=method_call",
                "--dest=org.fcitx.Fcitx5",
                "/controller",
                "org.fcitx.Fcitx.Controller1.ReloadConfig"};
    }
    return {};
}

int reloadConfig(std::ostream &out, std::ostream &err) {
    const char *pathEnv = std::getenv("PATH");
    const auto argv = reloadCommand(pathEnv ? pathEnv : "");
    if (argv.empty()) {
        err << "找不到 fcitx5-remote 或 dbus-send；请重启 fcitx5 使配置生效。\n";
        return kExitFail;
    }
    out << "执行: " << joinArgs(argv) << '\n';
    out.flush();

    std::vector<char *> raw;
    raw.reserve(argv.size() + 1);
    for (const auto &arg : argv) {
        raw.push_back(const_cast<char *>(arg.c_str()));
    }
    raw.push_back(nullptr);

    const pid_t pid = ::fork();
    if (pid < 0) {
        err << "fork 失败: " << std::strerror(errno) << '\n';
        return kExitFail;
    }
    if (pid == 0) {
        ::execvp(raw[0], raw.data());
        ::_exit(127);
    }
    int status = 0;
    while (::waitpid(pid, &status, 0) < 0) {
        if (errno != EINTR) {
            err << "等待子进程失败: " << std::strerror(errno) << '\n';
            return kExitFail;
        }
    }
    if (!WIFEXITED(status) || WEXITSTATUS(status) != 0) {
        err << "reload 命令执行失败；请重启 fcitx5 使配置生效。\n";
        return kExitFail;
    }
    return kExitOk;
}

// ---- migrate ----

void migrateGuide(std::ostream &out) {
    out << "从现用输入法迁移学习数据。\n"
           "来源目录只读；默认只做演练，只打印计数，不打印内容。\n"
           "写盘前先在设置面板打开 Migration，"
           "或运行 huixin-settings set Migration true。\n"
           "用法: huixin-settings migrate --from <目录> [--to <数据根>] [--apply]\n"
           "  --from <目录>  现用输入法的 learning 目录\n"
           "  --to <数据根>  缺省 ~/.local/share/huixin\n"
           "  --apply        真正写入 <数据根>/learning/\n";
}

struct MigrateOptions {
    std::string from;
    std::string to;
    bool apply = false;
    bool help = false;
};

int runMigrate(const MigrateOptions &options, std::ostream &out,
               std::ostream &err) {
    std::string to = options.to;
    if (to.empty()) {
        to = huixin::importer::defaultDataHome();
    }
    if (to.empty()) {
        err << "找不到数据目录：给 --to\n";
        return kExitUsage;
    }

    if (options.apply) {
        const std::string confPath = huixin::defaultConfigPath();
        huixin::HuixinConfig config;
        if (!confPath.empty()) {
            huixin::loadConfig(config, confPath);
        }
        if (!config.Migration.value()) {
            err << "迁移开关未开；先运行 huixin-settings set Migration true\n";
            return kExitFail;
        }
    }

    huixin::importer::ImportOptions import;
    import.from = options.from;
    import.to = to;
    import.dryRun = !options.apply;
    huixin::importer::ImportResult result;
    std::string reason;
    if (!huixin::importer::runImport(import, result, reason)) {
        err << reason << '\n';
        return kExitUsage;
    }
    out << "choices=" << result.choices << " ngram=" << result.ngram
        << " words=" << result.words << '\n';
    return kExitOk;
}

int runMigrateArgs(int argc, char **argv) {
    MigrateOptions options;
    for (int i = 2; i < argc; ++i) {
        const std::string arg = argv[i];
        auto value = [&](std::string &out) -> bool {
            if (i + 1 >= argc) {
                return false;
            }
            out = argv[++i];
            return true;
        };
        if (arg == "--from") {
            if (!value(options.from)) {
                migrateGuide(std::cerr);
                return kExitUsage;
            }
        } else if (arg.rfind("--from=", 0) == 0) {
            options.from = arg.substr(7);
        } else if (arg == "--to") {
            if (!value(options.to)) {
                migrateGuide(std::cerr);
                return kExitUsage;
            }
        } else if (arg.rfind("--to=", 0) == 0) {
            options.to = arg.substr(5);
        } else if (arg == "--apply") {
            options.apply = true;
        } else if (arg == "--help" || arg == "-h") {
            options.help = true;
        } else {
            std::cerr << "未知参数: " << arg << '\n';
            migrateGuide(std::cerr);
            return kExitUsage;
        }
    }
    if (options.help) {
        migrateGuide(std::cout);
        return kExitUsage;
    }
    if (options.from.empty()) {
        migrateGuide(std::cerr);
        return kExitUsage;
    }
    return runMigrate(options, std::cout, std::cerr);
}

// ---- learn ----

void usage(std::ostream &out);

/// 只读列全表。limit 为负表示不限；构造时 enabled=true 才会读盘。
int learnList(const std::string &root, long limit, std::ostream &out,
              std::ostream &err) {
    huixin::LearnConfig config;
    config.dir = root;
    config.enabled = true;
    huixin::GlobalLearner learner(config);
    if (!learner.enabled()) {
        err << "学习数据打不开: " << root << '\n';
        return kExitFail;
    }
    const auto rows = learner.listEntries();
    char number[32];
    long shown = 0;
    for (const auto &row : rows) {
        if (limit >= 0 && shown >= limit) {
            break;
        }
        std::snprintf(number, sizeof(number), "%.4f", row.w);
        out << row.pattern << '\t' << row.target << '\t' << number << '\t'
            << row.nEff << '\t' << row.sessions << '\t' << row.source << '\n';
        ++shown;
    }
    out << "total=" << rows.size() << '\n';
    return kExitOk;
}

/// 删一条并立即落盘；没有这条返回 kExitNotFound。
int learnDrop(const std::string &root, const std::string &pattern,
              const std::string &target, std::ostream &out,
              std::ostream &err) {
    huixin::LearnConfig config;
    config.dir = root;
    config.enabled = true;
    huixin::GlobalLearner learner(config);
    if (!learner.enabled()) {
        err << "学习数据打不开: " << root << '\n';
        return kExitFail;
    }
    const bool removed = learner.undo(pattern, target);
    out << "removed=" << (removed ? 1 : 0) << '\n';
    return removed ? kExitOk : kExitNotFound;
}

int runLearn(int argc, char **argv) {
    if (argc < 3) {
        usage(std::cerr);
        return kExitUsage;
    }
    const std::string command = argv[2];
    const std::string root = huixin::GlobalLearner::configFromEnv().dir;
    if (root.empty()) {
        std::cerr << "找不到用户数据目录\n";
        return kExitFail;
    }
    if (command == "list") {
        long limit = -1;
        for (int i = 3; i < argc; ++i) {
            const std::string arg = argv[i];
            std::string value;
            if (arg == "--limit") {
                if (i + 1 >= argc) {
                    usage(std::cerr);
                    return kExitUsage;
                }
                value = argv[++i];
            } else if (arg.rfind("--limit=", 0) == 0) {
                value = arg.substr(8);
            } else {
                std::cerr << "未知参数: " << arg << '\n';
                usage(std::cerr);
                return kExitUsage;
            }
            char *end = nullptr;
            errno = 0;
            const long parsed = std::strtol(value.c_str(), &end, 10);
            // 0 与非法值都是用法错误，不给「列 0 条」的假成功。
            if (end == value.c_str() || *end != '\0' || errno != 0 ||
                parsed <= 0) {
                std::cerr << "--limit 只认正整数: " << value << '\n';
                return kExitUsage;
            }
            limit = parsed;
        }
        return learnList(root, limit, std::cout, std::cerr);
    }
    if (command == "drop") {
        if (argc != 5) {
            usage(std::cerr);
            return kExitUsage;
        }
        return learnDrop(root, argv[3], argv[4], std::cout, std::cerr);
    }
    usage(std::cerr);
    return kExitUsage;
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

bool setOk(const std::string &path, const std::string &name,
           const std::string &value) {
    std::ostringstream err;
    return setConfig(path, name, value, err) == kExitOk;
}

/// 自检用的导入夹具目录；构建时注入源码根。
std::string tinyImportDir() {
#ifdef HUIXIN_SOURCE_DIR
    return std::string(HUIXIN_SOURCE_DIR) + "/tests/import/tiny";
#else
    return "tests/import/tiny";
#endif
}

std::string getValue(const std::string &path, const std::string &name,
                     int &code) {
    std::ostringstream out;
    std::ostringstream err;
    code = getConfig(path, name, out, err);
    return out.str();
}

bool getEquals(const std::string &path, const std::string &name,
               const std::string &want) {
    int code = kExitFail;
    return getValue(path, name, code) == want + "\n" && code == kExitOk;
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

bool makeExecutable(const std::string &path) {
    writeAll(path, "#!/bin/sh\nexit 0\n");
    return ::chmod(path.c_str(), 0755) == 0;
}

int selftest() {
    std::error_code ec;
    const auto tempBase =
        std::filesystem::temp_directory_path(ec).string();
    if (ec) {
        std::cerr << "拿不到临时目录\n";
        return kExitFail;
    }
    std::string tmpl = tempBase + "/huixin-settings-selftest-XXXXXX";
    std::vector<char> buffer(tmpl.begin(), tmpl.end());
    buffer.push_back('\0');
    if (::mkdtemp(buffer.data()) == nullptr) {
        std::cerr << "建不了临时 HOME: " << std::strerror(errno) << '\n';
        return kExitFail;
    }
    const std::string home(buffer.data());
    ::setenv("HOME", home.c_str(), 1);
    ::unsetenv("XDG_CONFIG_HOME");

    Harness harness;
    const std::string conf =
        home + "/.config/fcitx5/conf/huixin.conf";
    const std::string phrases = huixin::defaultPhrasesPath();
    {
        std::error_code removeEc;
        std::filesystem::remove(conf, removeEc);
    }

    // 1. 读写回环
    {
        std::error_code removeEc;
        std::filesystem::remove(conf, removeEc);
        const bool ok = setOk(conf, "PageSize", "7") &&
                        getEquals(conf, "PageSize", "7") &&
                        setOk(conf, "Learning", "TRUE") &&
                        getEquals(conf, "Learning", "true");
        harness.check("读写回环", ok);
    }

    // 2. PageSize 越界不写盘
    {
        std::error_code removeEc;
        std::filesystem::remove(conf, removeEc);
        const bool outOfRange =
            !setOk(conf, "PageSize", "10") &&
            !std::filesystem::exists(conf);
        bool lowerBound = false;
        if (setOk(conf, "PageSize", "7")) {
            const std::string before = readAll(conf);
            lowerBound = !setOk(conf, "PageSize", "2") &&
                         std::filesystem::exists(conf) &&
                         readAll(conf) == before;
        }
        harness.check("PageSize 越界不写盘", outOfRange && lowerBound);
    }

    // 3. 布尔坏值
    {
        std::error_code removeEc;
        std::filesystem::remove(conf, removeEc);
        const bool badWord =
            !setOk(conf, "Learning", "maybe") &&
            !std::filesystem::exists(conf);
        const bool yesRejected =
            !setOk(conf, "Learning", "yes") &&
            !std::filesystem::exists(conf);
        const bool goodUpper = setOk(conf, "Assoc", "TRUE") &&
                               getEquals(conf, "Assoc", "true");
        harness.check("布尔坏值", badWord && yesRejected && goodUpper);
    }

    // 4. Shuangpin 非法值
    {
        std::error_code removeEc;
        std::filesystem::remove(conf, removeEc);
        const bool badScheme =
            !setOk(conf, "Shuangpin", "ziranma") &&
            !std::filesystem::exists(conf);
        const bool badCase =
            !setOk(conf, "Shuangpin", "FLYPY") &&
            !std::filesystem::exists(conf);
        const bool goodScheme = setOk(conf, "Shuangpin", "ms") &&
                                getEquals(conf, "Shuangpin", "ms");
        harness.check("Shuangpin 非法值", badScheme && badCase && goodScheme);
    }

    // 5. list 含 14 项
    {
        std::ostringstream out;
        const int code = listConfig(conf, out);
        const auto lines = splitLines(out.str());
        std::vector<std::string> seen;
        bool complete = true;
        bool tips = true;
        for (std::size_t i = 1; i < lines.size(); ++i) {
            const auto fields = [&lines, i]() {
                std::vector<std::string> parts;
                std::string::size_type start = 0;
                for (;;) {
                    const auto tab = lines[i].find('\t', start);
                    if (tab == std::string::npos) {
                        parts.push_back(lines[i].substr(start));
                        return parts;
                    }
                    parts.push_back(lines[i].substr(start, tab - start));
                    start = tab + 1;
                }
            }();
            if (fields.size() != 4) {
                complete = false;
                continue;
            }
            if (fields[3].empty()) {
                tips = false;
            }
            seen.push_back(fields[0]);
        }
        bool keysMatch = seen.size() == huixin_cli::configKeys().size();
        for (const auto &key : huixin_cli::configKeys()) {
            if (std::find(seen.begin(), seen.end(), key) == seen.end()) {
                keysMatch = false;
            }
        }
        harness.check("list 含 14 项",
                      code == kExitOk && lines.size() == 15 && keysMatch &&
                          complete && tips);
    }

    // 6. get 未知键报错
    {
        std::ostringstream out;
        std::ostringstream err;
        const int code = getConfig(conf, "NoSuchKey", out, err);
        harness.check("get 未知键报错",
                      code != kExitOk && out.str().empty() &&
                          !err.str().empty());
    }

    // 7. 短语 add/list/del
    {
        std::error_code removeEc;
        std::filesystem::remove(phrases, removeEc);
        std::ostringstream out;
        std::ostringstream err;
        const bool added = phraseAdd(phrases, "waijian", "外检", err) == kExitOk;
        out.str("");
        out.clear();
        const bool listed = phraseList(phrases, out, err) == kExitOk &&
                            out.str() == "waijian\t外检\n";
        const bool deleted =
            phraseDel(phrases, "waijian", "外检", err) == kExitOk;
        out.str("");
        out.clear();
        const bool empty = phraseList(phrases, out, err) == kExitOk &&
                           out.str().empty();
        harness.check("短语 add/list/del",
                      added && listed && deleted && empty);
    }

    // 8. 短语文件注释保留
    {
        const std::string original =
            "# 注释一\nwaijian\t外检\n# 注释二\nbaobao\t宝宝";
        writeAll(phrases, original);
        std::ostringstream err;
        const bool added = phraseAdd(phrases, "ceshi", "测试", err) == kExitOk;
        const std::string afterAdd = readAll(phrases);
        const bool appended = afterAdd.rfind(original, 0) == 0 &&
                              afterAdd.find("ceshi\t测试") !=
                                  std::string::npos;
        const bool removed =
            phraseDel(phrases, "baobao", "宝宝", err) == kExitOk;
        const std::string afterDel = readAll(phrases);
        const bool kept =
            afterDel.find("# 注释一") != std::string::npos &&
            afterDel.find("# 注释二") != std::string::npos &&
            afterDel.find("waijian\t外检") != std::string::npos &&
            afterDel.find("baobao\t宝宝") == std::string::npos &&
            afterDel.find("ceshi\t测试") != std::string::npos;
        harness.check("短语文件注释保留", added && appended && removed && kept);
    }

    // 9. 文件缺失时用默认值
    {
        std::error_code removeEc;
        std::filesystem::remove(conf, removeEc);
        std::ostringstream out;
        const bool ok = getEquals(conf, "PageSize", "5") &&
                        getEquals(conf, "Punctuation", "true") &&
                        getEquals(conf, "Shuangpin", "none") &&
                        listConfig(conf, out) == kExitOk;
        harness.check("文件缺失时用默认值", ok);
    }

    // 10. reload 命令拼装 dry-run
    {
        const std::string binRemote = home + "/bin-remote";
        const std::string binDbus = home + "/bin-dbus";
        const std::string binEmpty = home + "/bin-empty";
        std::error_code makeEc;
        std::filesystem::create_directories(binRemote, makeEc);
        std::filesystem::create_directories(binDbus, makeEc);
        std::filesystem::create_directories(binEmpty, makeEc);
        const bool made = makeExecutable(binRemote + "/fcitx5-remote") &&
                          makeExecutable(binDbus + "/dbus-send");
        const auto remote = reloadCommand(binRemote);
        const auto dbus = reloadCommand(binDbus);
        const auto none = reloadCommand(binEmpty);
        const std::vector<std::string> wantRemote = {"fcitx5-remote", "-r"};
        const std::vector<std::string> wantDbus = {
            "dbus-send",
            "--session",
            "--type=method_call",
            "--dest=org.fcitx.Fcitx5",
            "/controller",
            "org.fcitx.Fcitx.Controller1.ReloadConfig"};
        harness.check("reload 命令拼装 dry-run",
                      made && remote == wantRemote && dbus == wantDbus &&
                          none.empty());
    }

    // 11. 写盘后 loadConfig 读回一致
    {
        std::error_code removeEc;
        std::filesystem::remove(conf, removeEc);
        const bool wrote = setOk(conf, "PageSize", "8") &&
                           setOk(conf, "Learning", "1") &&
                           setOk(conf, "Shuangpin", "ms") &&
                           setOk(conf, "FuzzyNL", "true");
        huixin::HuixinConfig config;
        const bool loaded = huixin::loadConfig(config, conf);
        const bool same = config.PageSize.value() == 8 &&
                          config.Learning.value() &&
                          config.Shuangpin.value() ==
                              huixin::ShuangpinScheme::ms &&
                          config.FuzzyNL.value();
        harness.check("写盘后 loadConfig 读回一致", wrote && loaded && same);
    }

    // 12. 写盘不动其它文件
    {
        const std::string dir = home + "/case12/fcitx5/conf";
        const std::string own = dir + "/huixin.conf";
        const std::string other = dir + "/other.conf";
        const std::string keep = dir + "/keep.txt";
        const std::string otherText = "other=1\n";
        const std::string keepText = "keep me\n";
        writeAll(other, otherText);
        writeAll(keep, keepText);
        const bool wrote = setOk(own, "PageSize", "7");
        const bool untouched = readAll(other) == otherText &&
                               readAll(keep) == keepText &&
                               std::filesystem::exists(keep);
        bool noTemp = true;
        std::error_code scanEc;
        for (const auto &entry :
             std::filesystem::directory_iterator(dir, scanEc)) {
            if (entry.path().filename().string().find(".tmp") !=
                std::string::npos) {
                noTemp = false;
            }
        }
        harness.check("写盘不动其它文件", wrote && untouched && noTemp &&
                                             !scanEc);
    }

    // 13. 迁移开关默认关，可写可读
    {
        std::error_code removeEc;
        std::filesystem::remove(conf, removeEc);
        const bool defaults = getEquals(conf, "Migration", "false");
        const bool wrote = setOk(conf, "Migration", "true") &&
                           getEquals(conf, "Migration", "true");
        harness.check("迁移开关默认关", defaults && wrote);
    }

    // 14. migrate 干跑不写盘
    {
        const std::string root = home + "/dry-root";
        MigrateOptions options;
        options.from = tinyImportDir();
        options.to = root;
        std::ostringstream out;
        std::ostringstream err;
        const int code = runMigrate(options, out, err);
        const bool counts = out.str() == "choices=3 ngram=2 words=3\n";
        const bool untouched = !std::filesystem::exists(root);
        harness.check("migrate 干跑不写盘", code == kExitOk && counts &&
                                               untouched);
    }

    // 15. migrate 未开开关拒绝
    {
        std::error_code removeEc;
        std::filesystem::remove(conf, removeEc);
        const std::string root = home + "/deny-root";
        MigrateOptions options;
        options.from = tinyImportDir();
        options.to = root;
        options.apply = true;
        std::ostringstream out;
        std::ostringstream err;
        const int code = runMigrate(options, out, err);
        harness.check("migrate 未开开关拒绝",
                      code == kExitFail && out.str().empty() &&
                          err.str().find("set Migration true") !=
                              std::string::npos &&
                          !std::filesystem::exists(root));
    }

    // 16. migrate 开开关后写盘
    {
        std::error_code removeEc;
        std::filesystem::remove(conf, removeEc);
        const std::string root = home + "/apply-root";
        const bool enabled = setOk(conf, "Migration", "true");
        MigrateOptions options;
        options.from = tinyImportDir();
        options.to = root;
        options.apply = true;
        std::ostringstream out;
        std::ostringstream err;
        const int code = runMigrate(options, out, err);
        const auto learning = std::filesystem::path(root) / "learning";
        const bool wrote = std::filesystem::exists(learning / "weights.tsv") &&
                           std::filesystem::exists(learning / "ngram.tsv");
        const bool counts = out.str() == "choices=3 ngram=2 words=3\n";
        harness.check("migrate 开开关后写盘",
                      enabled && code == kExitOk && wrote && counts);
    }

    // 17. learn list 空表
    {
        const std::string root = home + "/learn-empty";
        std::ostringstream out;
        std::ostringstream err;
        const int code = learnList(root, -1, out, err);
        harness.check("learn list 空表",
                      code == kExitOk && out.str() == "total=0\n");
    }

    // 18. learn list 按 w 降序
    {
        const std::string root = home + "/learn-two";
        writeAll(root + "/learning/weights.tsv",
                 "jian\t见\t0.0800\t1\t1\t2026-01-01T00:00:00\t"
                 "2026-01-01T00:00:00\tselect\t1\n"
                 "ni\t你\t0.3000\t2\t2\t2026-01-01T00:00:00\t"
                 "2026-01-01T00:00:00\tretract\t0\n");
        std::ostringstream out;
        std::ostringstream err;
        const int code = learnList(root, -1, out, err);
        const auto lines = splitLines(out.str());
        const bool ok = code == kExitOk && lines.size() == 3 &&
                        lines[0] == "ni\t你\t0.3000\t2\t2\tretract" &&
                        lines[1] == "jian\t见\t0.0800\t1\t1\tselect" &&
                        lines[2] == "total=2";
        harness.check("learn list 按 w 降序", ok, out.str());
    }

    // 19. learn drop 后少一条，再删同一条返回 4
    {
        const std::string root = home + "/learn-drop";
        writeAll(root + "/learning/weights.tsv",
                 "jian\t见\t0.0800\t1\t1\t2026-01-01T00:00:00\t"
                 "2026-01-01T00:00:00\tselect\t1\n"
                 "ni\t你\t0.3000\t2\t2\t2026-01-01T00:00:00\t"
                 "2026-01-01T00:00:00\tretract\t0\n");
        std::ostringstream err;
        std::ostringstream out;
        const bool dropped = learnDrop(root, "ni", "你", out, err) == kExitOk &&
                             out.str() == "removed=1\n";
        std::ostringstream listOut;
        const bool one = learnList(root, -1, listOut, err) == kExitOk &&
                         listOut.str().find("total=1\n") !=
                             std::string::npos &&
                         listOut.str().find("ni\t你") == std::string::npos;
        out.str("");
        out.clear();
        const bool again =
            learnDrop(root, "ni", "你", out, err) == kExitNotFound &&
            out.str() == "removed=0\n";
        harness.check("learn drop 再删返回 4", dropped && one && again);
    }

    std::filesystem::remove_all(home, ec);
    std::cout << "total=" << harness.total << " pass=" << harness.pass
              << " fail=" << harness.fail << '\n';
    return harness.fail == 0 ? kExitOk : kExitFail;
}

void usage(std::ostream &out) {
    out << "用法: huixin-settings <命令>\n"
           "  list\n"
           "  get <名称>\n"
           "  set <名称> <值>\n"
           "  reload\n"
           "  migrate --from <目录> [--to <数据根>] [--apply]\n"
           "  phrase list\n"
           "  phrase add <缩写> <内容>\n"
           "  phrase del <缩写> <内容>\n"
           "  learn list [--limit N]\n"
           "  learn drop <缩写> <词>（删不到时退出码 4）\n"
           "  --selftest\n"
           "名称认 PageSize 与 page-size 两种写法。set 不自动 reload。\n"
           "learn list 只读数据根下的 learning/weights.tsv，不改盘；\n"
           "learn drop 删一条并立即写盘。学习数据根认 XDG_DATA_HOME 或\n"
           "~/.local/share，再拼 huixin。\n";
}

int runPhrase(int argc, char **argv) {
    if (argc < 3) {
        usage(std::cerr);
        return kExitUsage;
    }
    const std::string command = argv[2];
    const std::string path = huixin::defaultPhrasesPath();
    if (path.empty()) {
        std::cerr << "找不到用户配置目录\n";
        return kExitFail;
    }
    if (command == "list") {
        if (argc != 3) {
            usage(std::cerr);
            return kExitUsage;
        }
        return phraseList(path, std::cout, std::cerr);
    }
    if (command == "add" || command == "del") {
        if (argc != 5) {
            usage(std::cerr);
            return kExitUsage;
        }
        if (command == "add") {
            return phraseAdd(path, argv[3], argv[4], std::cerr);
        }
        return phraseDel(path, argv[3], argv[4], std::cerr);
    }
    usage(std::cerr);
    return kExitUsage;
}

} // namespace

int main(int argc, char **argv) {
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
    if (command == "list") {
        if (argc != 2) {
            usage(std::cerr);
            return kExitUsage;
        }
        const std::string path = huixin::defaultConfigPath();
        if (path.empty()) {
            std::cerr << "找不到用户配置目录\n";
            return kExitFail;
        }
        return listConfig(path, std::cout);
    }
    if (command == "get" || command == "set") {
        if ((command == "get" && argc != 3) ||
            (command == "set" && argc != 4)) {
            usage(std::cerr);
            return kExitUsage;
        }
        const std::string path = huixin::defaultConfigPath();
        if (path.empty()) {
            std::cerr << "找不到用户配置目录\n";
            return kExitFail;
        }
        if (command == "get") {
            return getConfig(path, argv[2], std::cout, std::cerr);
        }
        return setConfig(path, argv[2], argv[3], std::cerr);
    }
    if (command == "reload") {
        if (argc != 2) {
            usage(std::cerr);
            return kExitUsage;
        }
        return reloadConfig(std::cout, std::cerr);
    }
    if (command == "phrase") {
        return runPhrase(argc, argv);
    }
    if (command == "learn") {
        return runLearn(argc, argv);
    }
    if (command == "migrate") {
        return runMigrateArgs(argc, argv);
    }
    usage(std::cerr);
    return kExitUsage;
}
