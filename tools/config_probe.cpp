// huixin-config-probe：设置项与学习清空的脚本化验收工具。
// 逐条执行用例，PASS / FAIL，末行汇总。
// 退出码：0 全过，1 有用例失败，3 配置路径不可用。
// 配置与学习数据一律落在 build/ 下，绝不写用户配置目录。

#include "../src/config.h"
#include "../src/global_learner.h"

#include <fcitx-config/iniparser.h>
#include <fcitx-config/rawconfig.h>

#include <algorithm>
#include <cstddef>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

constexpr int kExitOk = 0;
constexpr int kExitFail = 1;
constexpr int kExitUnavailable = 3;
constexpr char kDefaultBase[] = "build/config-db";

/// 去掉行尾空白和 \r。空行、注释行返回 false。
bool cleanLine(std::string &line) {
    while (!line.empty() && (line.back() == '\r' || line.back() == ' ' ||
                             line.back() == '\t')) {
        line.pop_back();
    }
    return !line.empty() && line.front() != '#';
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

bool parseBool(const std::string &text, bool &out) {
    std::string lower;
    lower.reserve(text.size());
    for (const char ch : text) {
        lower.push_back(static_cast<char>(
            ch >= 'A' && ch <= 'Z' ? ch - 'A' + 'a' : ch));
    }
    if (lower == "true" || lower == "1" || lower == "yes") {
        out = true;
        return true;
    }
    if (lower == "false" || lower == "0" || lower == "no") {
        out = false;
        return true;
    }
    return false;
}

bool parseInt(const std::string &text, int &out) {
    try {
        std::size_t used = 0;
        const auto parsed = std::stoi(text, &used);
        if (used != text.size()) {
            return false;
        }
        out = static_cast<int>(parsed);
        return true;
    } catch (...) {
        return false;
    }
}

/// 键名归一：大写驼峰与 kebab-case 都认。
std::string normalizeKey(std::string key) {
    std::string out;
    for (const char ch : key) {
        if (ch == '-' || ch == '_') {
            continue;
        }
        out.push_back(static_cast<char>(
            ch >= 'A' && ch <= 'Z' ? ch - 'A' + 'a' : ch));
    }
    return out;
}

/// 归一后的键名还原成配置文件里的写法；未知键返回空串。
std::string canonicalKey(const std::string &key) {
    const std::string name = normalizeKey(key);
    if (name == "pagesize") {
        return "PageSize";
    }
    if (name == "dualtrack") {
        return "DualTrack";
    }
    if (name == "learning") {
        return "Learning";
    }
    if (name == "eventlog") {
        return "EventLog";
    }
    if (name == "clearlearning") {
        return "ClearLearning";
    }
    if (name == "fuzzyzhichishi") {
        return "FuzzyZhiChiShi";
    }
    if (name == "fuzzynl") {
        return "FuzzyNL";
    }
    if (name == "fuzzynasal") {
        return "FuzzyNasal";
    }
    if (name == "punctuation") {
        return "Punctuation";
    }
    if (name == "assoc") {
        return "Assoc";
    }
    if (name == "shuangpin") {
        return "Shuangpin";
    }
    if (name == "showfullpinyin") {
        return "ShowFullPinyin";
    }
    return {};
}

/// 读出已有文件，再把一条原样写上去；没写过的键保持默认。
/// 坏值由 loadConfig 兜底，probe 断言的就是真实读盘路径。
bool writeRawValue(const std::string &path, const std::string &key,
                   const std::string &value) {
    fcitx::RawConfig raw;
    std::error_code ec;
    if (std::filesystem::exists(path, ec)) {
        fcitx::readAsIni(raw, path);
    }
    raw[key] = value;
    const std::filesystem::path target(path);
    if (!target.parent_path().empty()) {
        std::filesystem::create_directories(target.parent_path(), ec);
    }
    // safeSaveAsIni 从 5.0 起就有；ostream 版是 5.1.13 才加的。
    return fcitx::safeSaveAsIni(raw, path);
}

/// 写进当前配置对象，供单次模式的 --set 用。
void setRawValue(huixin::HuixinConfig &config, const std::string &key,
                 const std::string &value) {
    fcitx::RawConfig raw;
    config.save(raw);
    raw[key] = value;
    huixin::sanitizeConfigRaw(raw);
    config.load(raw, true);
}

/// 取一条用于断言的文本；未知键返回空串。
bool readKey(const huixin::HuixinConfig &config, const std::string &key,
             std::string &out) {
    const std::string name = normalizeKey(key);
    if (name == "pagesize") {
        out = std::to_string(config.PageSize.value());
        return true;
    }
    if (name == "dualtrack") {
        out = config.DualTrack.value() ? "true" : "false";
        return true;
    }
    if (name == "learning") {
        out = config.Learning.value() ? "true" : "false";
        return true;
    }
    if (name == "eventlog") {
        out = config.EventLog.value() ? "true" : "false";
        return true;
    }
    if (name == "clearlearning") {
        out = config.ClearLearning.value() ? "true" : "false";
        return true;
    }
    if (name == "fuzzyzhichishi") {
        out = config.FuzzyZhiChiShi.value() ? "true" : "false";
        return true;
    }
    if (name == "fuzzynl") {
        out = config.FuzzyNL.value() ? "true" : "false";
        return true;
    }
    if (name == "fuzzynasal") {
        out = config.FuzzyNasal.value() ? "true" : "false";
        return true;
    }
    if (name == "punctuation") {
        out = config.Punctuation.value() ? "true" : "false";
        return true;
    }
    if (name == "assoc") {
        out = config.Assoc.value() ? "true" : "false";
        return true;
    }
    if (name == "shuangpin") {
        switch (config.Shuangpin.value()) {
        case huixin::ShuangpinScheme::flypy:
            out = "flypy";
            return true;
        case huixin::ShuangpinScheme::ms:
            out = "ms";
            return true;
        case huixin::ShuangpinScheme::abc:
            out = "abc";
            return true;
        case huixin::ShuangpinScheme::none:
            out = "none";
            return true;
        }
        return false;
    }
    if (name == "showfullpinyin") {
        out = config.ShowFullPinyin.value() ? "true" : "false";
        return true;
    }
    return false;
}

struct Step {
    std::vector<std::string> fields;
};

struct Case {
    std::string name;
    std::vector<Step> steps;
};

std::vector<Case> loadCases(const std::string &path, bool &ok) {
    ok = false;
    std::ifstream input(path);
    if (!input) {
        std::cerr << "打不开用例文件: " << path << '\n';
        return {};
    }
    std::vector<Case> cases;
    std::string line;
    while (std::getline(input, line)) {
        if (!cleanLine(line)) {
            continue;
        }
        const auto fields = splitTabs(line);
        if (fields[0] == "case") {
            Case next;
            next.name = fields.size() > 1 ? fields[1] : "";
            cases.push_back(std::move(next));
            continue;
        }
        if (cases.empty()) {
            std::cerr << "第一条指令不是 case: " << line << '\n';
            return {};
        }
        cases.back().steps.push_back(Step{fields});
    }
    ok = true;
    return cases;
}

/// 配置路径必须在 build/ 下，且绝不能落进用户配置目录。
bool safePath(const std::string &raw, std::filesystem::path &out) {
    std::error_code ec;
    const auto absolute = std::filesystem::absolute(raw, ec);
    if (ec) {
        return false;
    }
    const auto normalized = absolute.lexically_normal();
    auto prefix = [](const std::filesystem::path &base,
                     const std::filesystem::path &path) {
        auto b = base.begin();
        auto p = path.begin();
        for (; b != base.end(); ++b, ++p) {
            if (p == path.end() || *b != *p) {
                return false;
            }
        }
        return true;
    };
    // 用户配置目录，一个字节都不碰。
    std::vector<std::filesystem::path> userConfig;
    if (const char *xdg = std::getenv("XDG_CONFIG_HOME"); xdg && *xdg) {
        userConfig.emplace_back(std::filesystem::path(xdg) / "fcitx5");
    }
    if (const char *home = std::getenv("HOME"); home && *home) {
        userConfig.emplace_back(std::filesystem::path(home) / ".config" /
                                "fcitx5");
    }
    for (const auto &root : userConfig) {
        if (prefix(root.lexically_normal(), normalized)) {
            return false;
        }
    }
    bool underBuild = false;
    for (const auto &part : normalized) {
        if (part == "build") {
            underBuild = true;
            break;
        }
    }
    if (!underBuild) {
        return false;
    }
    out = normalized;
    return true;
}

struct CaseResult {
    std::string name;
    std::vector<std::string> failures;
};

class Runner {
public:
    Runner(std::filesystem::path base, std::filesystem::path learnBase)
        : base_(std::move(base)), learnBase_(std::move(learnBase)) {}

    CaseResult run(const Case &testCase, std::size_t index) {
        CaseResult result;
        result.name = testCase.name;
        conf_ = base_ / ("case-" + std::to_string(index) + ".conf");
        learnDir_ = learnBase_ / ("case-" + std::to_string(index));
        std::error_code ec;
        std::filesystem::remove(conf_, ec);
        std::filesystem::remove_all(learnDir_, ec);
        config_ = huixin::HuixinConfig();
        learner_.reset();
        for (const auto &step : testCase.steps) {
            execute(step, result);
        }
        learner_.reset();
        return result;
    }

private:
    void fail(CaseResult &result, const std::string &message) {
        result.failures.push_back(message);
    }

    void reloadFromDisk() {
        config_ = huixin::HuixinConfig();
        huixin::loadConfig(config_, conf_.string());
    }

    std::string weightsPath() const {
        return (learnDir_ / "learning" / "weights.tsv").string();
    }

    void setLearning(bool on) {
        if (!on) {
            if (learner_) {
                learner_->setEnabled(false);
            }
            return;
        }
        if (!learner_) {
            huixin::LearnConfig config;
            config.enabled = true;
            config.dir = learnDir_.string();
            learner_ = std::make_unique<huixin::GlobalLearner>(config);
        } else {
            learner_->setEnabled(true);
        }
    }

    void execute(const Step &step, CaseResult &result) {
        const std::string &command = step.fields[0];
        const auto arg = [&step](std::size_t i) -> const std::string & {
            static const std::string empty;
            return i < step.fields.size() ? step.fields[i] : empty;
        };

        if (command == "case") {
            return;
        }
        if (command == "reload") {
            reloadFromDisk();
            return;
        }
        if (command == "defaults") {
            config_ = huixin::HuixinConfig();
            return;
        }
        if (command == "set") {
            const std::string &item = arg(1);
            const auto equal = item.find('=');
            if (equal == std::string::npos) {
                fail(result, "缺少 = : " + item);
                return;
            }
            const std::string key = canonicalKey(item.substr(0, equal));
            if (key.empty()) {
                fail(result, "未知键 " + item.substr(0, equal));
                return;
            }
            const std::string rawValue = item.substr(equal + 1);
            if (key == "PageSize") {
                int number = 0;
                if (!parseInt(rawValue, number)) {
                    fail(result, "PageSize 不是整数: " + rawValue);
                    return;
                }
            }
            // 原样写进文件，让 loadConfig 负责夹取与坏值兜底。
            if (!writeRawValue(conf_.string(), key, rawValue)) {
                fail(result, "配置写不进去: " + conf_.string());
                return;
            }
            reloadFromDisk();
            if (key == "Learning") {
                setLearning(config_.Learning.value());
            }
            return;
        }
        if (command == "expect") {
            const auto equal = arg(1).find('=');
            if (equal == std::string::npos) {
                fail(result, "expect 缺少 = : " + arg(1));
                return;
            }
            const std::string key = arg(1).substr(0, equal);
            std::string want = arg(1).substr(equal + 1);
            if (normalizeKey(key) != "pagesize") {
                bool flag = false;
                if (parseBool(want, flag)) {
                    want = flag ? "true" : "false";
                }
            }
            std::string got;
            if (!readKey(config_, key, got)) {
                fail(result, "未知键 " + key);
                return;
            }
            if (got != want) {
                fail(result, key + " got=" + got + " want=" + want);
            }
            return;
        }
        if (command == "badline") {
            std::ofstream out(conf_, std::ios::out | std::ios::trunc);
            out << "PageSize=abc\n";
            out << "[[[\n";
            out << "DualTrack=maybe\n";
            out << "this line has no equal\n";
            out.close();
            reloadFromDisk();
            return;
        }
        if (command == "unknown") {
            std::ofstream out(conf_, std::ios::out | std::ios::trunc);
            out << "PageSize=7\n";
            out << "NoSuchKey=1\n";
            out.close();
            reloadFromDisk();
            return;
        }
        if (command == "missing") {
            std::error_code ec;
            std::filesystem::remove(conf_, ec);
            config_ = huixin::HuixinConfig();
            reloadFromDisk();
            return;
        }
        if (command == "learn") {
            bool on = false;
            if (!parseBool(arg(1), on)) {
                fail(result, "learn 参数不对: " + arg(1));
                return;
            }
            setLearning(on);
            return;
        }
        if (command == "session") {
            // pattern:target:source
            std::vector<std::string> parts;
            std::string::size_type start = 0;
            const std::string &spec = arg(1);
            for (;;) {
                const auto colon = spec.find(':', start);
                if (colon == std::string::npos) {
                    parts.push_back(spec.substr(start));
                    break;
                }
                parts.push_back(spec.substr(start, colon - start));
                start = colon + 1;
            }
            if (parts.size() != 3 || !learner_) {
                fail(result, "session 参数不对或学习未开: " + spec);
                return;
            }
            huixin::LearnedEdge edge;
            edge.pattern = parts[0];
            edge.target = parts[1];
            edge.source = parts[2];
            learner_->endSession({edge});
            return;
        }
        if (command == "expect-count") {
            int want = 0;
            if (!parseInt(arg(1), want)) {
                fail(result, "expect-count 参数不对: " + arg(1));
                return;
            }
            const std::size_t got = learner_ ? learner_->size() : 0;
            if (got != static_cast<std::size_t>(want)) {
                fail(result, "学习条目 got=" + std::to_string(got) +
                                 " want=" + arg(1));
            }
            return;
        }
        if (command == "expect-file") {
            const bool exists = std::filesystem::exists(weightsPath());
            const bool want = arg(1) == "1";
            if (exists != want) {
                fail(result, std::string("weights.tsv got=") +
                                 (exists ? "1" : "0") + " want=" + arg(1));
            }
            return;
        }
        if (command == "flush") {
            if (learner_) {
                learner_->flush();
            }
            return;
        }
        if (command == "clear") {
            // 模拟设置页把 ClearLearning 写成 True 并落盘。
            if (!writeRawValue(conf_.string(), "ClearLearning", "True")) {
                fail(result, "ClearLearning 写不进去");
                return;
            }
            reloadFromDisk();
            if (!config_.ClearLearning.value()) {
                fail(result, "ClearLearning 读回不是 true");
                return;
            }
            if (!learner_) {
                // 学习关着也可能有上次留下的 weights.tsv，照样要清。
                huixin::LearnConfig config;
                config.enabled = false;
                config.dir = learnDir_.string();
                learner_ = std::make_unique<huixin::GlobalLearner>(config);
            }
            huixin::clearLearningData(config_, *learner_);
            huixin::saveConfig(config_, conf_.string());
            reloadFromDisk();
            return;
        }
        fail(result, "未知指令 " + command);
    }

    std::filesystem::path base_;
    std::filesystem::path learnBase_;
    std::filesystem::path conf_;
    std::filesystem::path learnDir_;
    huixin::HuixinConfig config_;
    std::unique_ptr<huixin::GlobalLearner> learner_;
};

void usage() {
    std::cerr << "用法: huixin-config-probe --conf <路径> [--set k=v] [--get k]\n"
                 "      huixin-config-probe --cases <tsv> [--conf <build 下路径>]\n"
                 "                            [--learn-dir <build 下目录>]\n"
                 "配置与数据一律写在 build/ 下，用户配置目录会被拒绝。\n";
}

} // namespace

int main(int argc, char **argv) {
    std::string confArg;
    std::string casesPath;
    std::string learnDirArg;
    std::vector<std::string> sets;
    std::string getKey;

    for (int i = 1; i < argc; ++i) {
        const std::string_view arg(argv[i]);
        const auto value = [&]() -> std::string {
            return i + 1 < argc ? std::string(argv[++i]) : std::string();
        };
        if (arg == "--conf") {
            confArg = value();
        } else if (arg == "--cases") {
            casesPath = value();
        } else if (arg == "--set") {
            sets.push_back(value());
        } else if (arg == "--get") {
            getKey = value();
        } else if (arg == "--learn-dir") {
            learnDirArg = value();
        } else {
            usage();
            return kExitFail;
        }
    }

    std::filesystem::path confPath;
    if (!confArg.empty()) {
        if (!safePath(confArg, confPath)) {
            std::cerr << "配置路径不可用（必须落在 build/ 下，且不能是用户配置目录）: "
                      << confArg << '\n';
            return kExitUnavailable;
        }
    }

    // ---- 单次模式：--set / --get ----
    if (!sets.empty() || !getKey.empty()) {
        if (confPath.empty()) {
            std::cerr << "--set / --get 必须配 --conf\n";
            return kExitUnavailable;
        }
        huixin::HuixinConfig config;
        huixin::loadConfig(config, confPath.string());
        bool wrote = false;
        for (const auto &item : sets) {
            const auto equal = item.find('=');
            if (equal == std::string::npos) {
                std::cerr << "缺少 = : " << item << '\n';
                return kExitFail;
            }
            const std::string key = canonicalKey(item.substr(0, equal));
            if (key.empty()) {
                std::cerr << "未知键: " << item.substr(0, equal) << '\n';
                return kExitFail;
            }
            const std::string rawValue = item.substr(equal + 1);
            if (key == "PageSize") {
                int number = 0;
                if (!parseInt(rawValue, number)) {
                    std::cerr << "PageSize 不是整数: " << rawValue << '\n';
                    return kExitFail;
                }
            }
            setRawValue(config, key, rawValue);
            wrote = true;
        }
        if (wrote) {
            if (!huixin::saveConfig(config, confPath.string())) {
                std::cerr << "配置写不进去: " << confPath.string() << '\n';
                return kExitUnavailable;
            }
            huixin::loadConfig(config, confPath.string());
        }
        if (!getKey.empty()) {
            std::string value;
            if (!readKey(config, getKey, value)) {
                std::cerr << "未知键: " << getKey << '\n';
                return kExitFail;
            }
            std::cout << value << '\n';
        }
        return kExitOk;
    }

    if (casesPath.empty()) {
        usage();
        return kExitFail;
    }

    bool ok = false;
    const auto cases = loadCases(casesPath, ok);
    if (!ok) {
        return kExitUnavailable;
    }

    std::filesystem::path base;
    if (confPath.empty()) {
        if (!safePath(kDefaultBase, base)) {
            std::cerr << "默认数据目录不可用\n";
            return kExitUnavailable;
        }
    } else {
        base = confPath;
        // --conf 指向文件时取它的父目录，当成本次用例的根。
        if (base.has_extension()) {
            base = base.parent_path();
        }
    }
    std::error_code ec;
    std::filesystem::remove_all(base, ec);
    std::filesystem::create_directories(base, ec);
    if (ec) {
        std::cerr << "数据目录建不出来: " << base.string() << ": "
                  << ec.message() << '\n';
        return kExitUnavailable;
    }
    if (!learnDirArg.empty()) {
        std::filesystem::path checked;
        if (!safePath(learnDirArg, checked)) {
            std::cerr << "学习目录不可用（必须落在 build/ 下，且不能是用户目录）: "
                      << learnDirArg << '\n';
            return kExitUnavailable;
        }
        learnDirArg = checked.string();
    }

    const auto learnBase = learnDirArg.empty()
                               ? base / "learn"
                               : std::filesystem::path(learnDirArg);

    Runner runner(base, learnBase);
    std::size_t passed = 0;
    std::size_t failed = 0;
    std::size_t index = 0;
    for (const auto &testCase : cases) {
        ++index;
        const auto result = runner.run(testCase, index);
        if (result.failures.empty()) {
            std::cout << "PASS\t" << result.name << '\n';
            ++passed;
        } else {
            std::cout << "FAIL\t" << result.name;
            for (const auto &failure : result.failures) {
                std::cout << '\t' << failure;
            }
            std::cout << '\n';
            ++failed;
        }
    }
    std::cout << "total=" << (passed + failed) << " pass=" << passed
              << " fail=" << failed << '\n';
    return failed == 0 ? kExitOk : kExitFail;
}
