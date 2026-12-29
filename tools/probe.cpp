// huixin-probe：命令行验收工具。
//   --keys <串>            打印该串的候选
//   --segments <串>        打印容错切分的前 limit 条切法
//   --cases <tsv>          批量跑 repair / baseline 用例
//   --dict-lookup <词,...> 只读查词库成员，一个词一行
// 退出码：0 全过，1 有用例失败，3 词库或语言模型不可用。

#include "core/correction.h"
#include "core/global_learner.h"
#include "core/pinyin_core.h"

#include "core/platform.h"
#include "probe_engine.h"

#include <algorithm>
#include <cerrno>
#include <cstddef>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <limits>
#include <memory>
#include <sstream>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

namespace {

constexpr int kExitOk = 0;
constexpr int kExitFail = 1;
constexpr int kExitUnavailable = 3;
constexpr int kExitUsage = 2;

void printCandidates(const std::vector<huixin::Candidate> &candidates,
                     std::string_view keys,
                     const huixin::PinyinOfChar *chars) {
    for (std::size_t i = 0; i < candidates.size(); ++i) {
        const auto &candidate = candidates[i];
        const std::string_view shown =
            candidate.plainText.empty() ? std::string_view(candidate.text)
                                        : std::string_view(candidate.plainText);
        const bool full =
            chars != nullptr && !keys.empty() &&
            huixin::textConsumesKeys(shown, keys, *chars);
        std::cout << i << '\t' << candidate.text
                  << "\tcorrection=" << (candidate.correction ? "true" : "false")
                  << "\trule=" << (candidate.rule.empty() ? "-" : candidate.rule)
                  << "\tsource=" << candidate.source
                  << "\tfull_consume=" << (full ? "1" : "0") << '\n';
    }
}

/// 去掉行尾空白和 \r。空行、注释行返回 false。
bool cleanLine(std::string &line) {
    while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) {
        line.pop_back();
    }
    return !line.empty() && line.front() != '#';
}

/// 按 tab 拆列。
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

struct Case {
    std::string input;
    std::string correct;
    std::string mode;
};

/// 用例之间不共享缓冲，每条都新建会话；corrector 为空即关闭纠错。
/// prof：非空时挂专业词库，mask 决定开哪几包；空表示三包全关。
[[nodiscard]] std::unique_ptr<huixin::PinyinSession>
makeSession(huixin::PinyinCore &core, bool withCorrection,
            const huixin::ProfDict *prof = nullptr,
            huixin::ProfMask mask = {}) {
    auto session = std::make_unique<huixin::PinyinSession>(
        core.ime(), withCorrection ? &core.corrector() : nullptr);
    session->setAbbrevIndex(&core.abbrevIndex());
    session->setUserDict(&core.userDict());
    if (prof != nullptr) {
        session->setProfDict(prof, mask);
    }
    return session;
}

/// repair 要求 top1 等于正确串的 top1，且带 correction=true。
bool checkRepair(const std::vector<huixin::Candidate> &repairedList,
                 const std::vector<huixin::Candidate> &baselineList) {
    if (repairedList.empty() || baselineList.empty()) {
        return false;
    }
    return repairedList.front().text == baselineList.front().text &&
           repairedList.front().correction;
}

/// baseline 要求候选列表与关闭纠错时逐条相同。
bool checkBaseline(const std::vector<huixin::Candidate> &list,
                   const std::vector<huixin::Candidate> &rawList) {
    if (list.size() != rawList.size()) {
        return false;
    }
    for (std::size_t i = 0; i < list.size(); ++i) {
        if (list[i].text != rawList[i].text ||
            list[i].correction != rawList[i].correction ||
            list[i].rule != rawList[i].rule) {
            return false;
        }
    }
    return true;
}

bool selectFuzzy(const std::string &spec, huixin::FuzzyOptions &options) {
    options = {};
    if (spec.empty()) {
        return true;
    }
    std::string token;
    const auto apply = [&options](const std::string &name) {
        if (name == "zcs" || name == "zhichi" || name == "zhichishi") {
            options.zhiChiShi = true;
        } else if (name == "nl") {
            options.nl = true;
        } else if (name == "nasal") {
            options.nasal = true;
        } else if (name == "all") {
            options.zhiChiShi = true;
            options.nl = true;
            options.nasal = true;
        } else {
            return false;
        }
        return true;
    };
    for (std::size_t i = 0; i <= spec.size(); ++i) {
        if (i == spec.size() || spec[i] == ',' || spec[i] == '+') {
            if (!token.empty()) {
                if (!apply(token)) {
                    return false;
                }
                token.clear();
            }
        } else {
            token.push_back(spec[i]);
        }
    }
    return true;
}

int runKeys(huixin::PinyinCore &core, const std::string &keys,
            bool globalLookup, const std::string &weightsDir,
            const std::string &prof, const std::string &fuzzy,
            bool fuzzyDelay) {
    // --prof 只给验收用：把专业词库按名字挂上，缺省三包全关。
    huixin::ProfMask mask;
    for (const char ch : prof) {
        if (ch == 'c') {
            mask.code = true;
        } else if (ch == 'm') {
            mask.med = true;
        } else if (ch == 'l') {
            mask.law = true;
        }
    }
    // 真表只读：不建线程、不落盘，和 replay 的 --weights-dir 同一条路径。
    // 先于 session 构造，钩子引用它时生命周期覆盖整个会话。
    std::unique_ptr<huixin::GlobalLearner> learner;
    if (!weightsDir.empty()) {
        std::error_code ec;
        const auto table =
            std::filesystem::path(weightsDir) / "learning" / "weights.tsv";
        if (!std::filesystem::exists(table, ec) || ec) {
            std::cerr << "权重表不存在: " << table.string() << '\n';
            return kExitUnavailable;
        }
        huixin::LearnConfig config;
        config.enabled = false;
        config.dir = weightsDir;
        learner = std::make_unique<huixin::GlobalLearner>(config);
        if (!learner->reload()) {
            std::cerr << "读不了权重表: " << table.string() << '\n';
            return kExitUnavailable;
        }
    }
    auto session = makeSession(core, true, &core.profDict(), mask);
    if (!session->available()) {
        return kExitUnavailable;
    }
    // 与插件一致：挂字音表与词形表，完整匹配优先才判得了消费长度。
    session->setLearningEnabled(true);
    session->setCharPinyin(&core.charPinyin());
    session->setWordIndex(&core.wordIndex());
    huixin::FuzzyOptions fuzzyOptions;
    selectFuzzy(fuzzy, fuzzyOptions);
    session->setFuzzy(fuzzyOptions);
    session->setFuzzyDelay(fuzzyDelay);
    if (learner) {
        session->setGlobalLookup([&learner](std::string_view pattern,
                                           std::string_view target) {
            const auto record = learner->find(std::string(pattern),
                                              std::string(target));
            if (!record) {
                return 0.0;
            }
            return std::min(1.0, record->w);
        });
        session->setGlobalTargets([&learner](std::string_view pattern) {
            return learner->targets(pattern);
        });
        session->setGlobalPromotion(
            [&learner](std::string_view pattern, std::string_view target) {
                return learner->promotionLevel(std::string(pattern),
                                               std::string(target));
            });
    } else if (globalLookup) {
        // 插件在 keyEvent 里无条件挂这个钩子，钩子内部对 learning 关闭
        // 只返回 0。这里挂一个恒返回 0 的同形钩子，让 hasGlobalLookup()
        // 与真机一致，复现「钩子挂着但没数据」的会话条件。
        session->setGlobalLookup(
            [](std::string_view, std::string_view) { return 0.0; });
    }
    if (!keys.empty() && !session->type(keys)) {
        std::cerr << "无法输入: " << keys << '\n';
        return kExitFail;
    }
    // --fuzzy 走延迟模式时用翻页信号触发，与真机犹豫后出现的口径一致。
    if (!fuzzyOptions.any()) {
        // 无模糊规则，不动延迟状态。
    } else if (fuzzyDelay) {
        session->noteFuzzyPageTurn();
    }
    printCandidates(session->candidates(), keys, &core.charPinyin());
    return kExitOk;
}

/// 严格解析非负十进制整数：空串、符号、空白、尾随字符、溢出都返回 false。
bool parseSegmentLimit(std::string_view text, std::size_t &limit) {
    if (text.empty()) {
        return false;
    }
    constexpr std::size_t kMax = std::numeric_limits<std::size_t>::max();
    std::size_t result = 0;
    for (const char ch : text) {
        if (ch < '0' || ch > '9') {
            return false;
        }
        const auto digit = static_cast<std::size_t>(ch - '0');
        if (result > (kMax - digit) / 10) {
            return false;
        }
        result = result * 10 + digit;
    }
    limit = result;
    return true;
}

int runSegments(huixin::PinyinCore &core, const std::string &keys,
                std::size_t limit) {
    const auto variants = core.corrector().segments(keys, limit);
    for (std::size_t i = 0; i < variants.size(); ++i) {
        std::cout << i << '\t' << variants[i].keys
                  << "\trule=" << huixin::ruleName(variants[i].rule) << '\n';
    }
    std::cout << "count=" << variants.size() << '\n';
    return kExitOk;
}

int runCases(huixin::PinyinCore &core, const std::string &path) {
    std::ifstream input(path);
    if (!input) {
        std::cerr << "打不开用例文件: " << path << '\n';
        return kExitUnavailable;
    }

    std::size_t passed = 0;
    std::size_t failed = 0;
    std::string line;
    while (std::getline(input, line)) {
        if (!cleanLine(line)) {
            continue;
        }
        const auto fields = splitTabs(line);
        if (fields.size() != 3) {
            std::cout << "FAIL\t" << line << "\t列数不是 3\n";
            ++failed;
            continue;
        }
        Case test{fields[0], fields[1], fields[2]};
        auto repaired = makeSession(core, true);
        auto baseline = makeSession(core, false);

        bool ok = false;
        std::string detail;
        if (test.mode == "repair") {
            if (!repaired->type(test.input) || !baseline->type(test.correct)) {
                std::cout << "FAIL\t" << test.input << " -> " << test.correct
                          << "\t无法输入\n";
                ++failed;
                continue;
            }
            const auto repairedList = repaired->candidates();
            const auto baselineList = baseline->candidates();
            ok = checkRepair(repairedList, baselineList);
            const std::string got =
                repairedList.empty() ? "(空)" : repairedList.front().text;
            const std::string want =
                baselineList.empty() ? "(空)" : baselineList.front().text;
            detail = "got=" + got + " want=" + want;
        } else if (test.mode == "baseline") {
            // 同一串，一份开纠错一份关纠错，逐条比较。
            if (!repaired->type(test.input) || !baseline->type(test.input)) {
                std::cout << "FAIL\t" << test.input << " -> " << test.correct
                          << "\t无法输入\n";
                ++failed;
                continue;
            }
            ok = checkBaseline(repaired->candidates(), baseline->candidates());
            detail = ok ? "候选一致" : "候选不一致";
        } else {
            std::cout << "FAIL\t" << test.input << " -> " << test.correct
                      << "\t未知模式 " << test.mode << '\n';
            ++failed;
            continue;
        }

        std::cout << (ok ? "PASS" : "FAIL") << '\t' << test.mode << '\t'
                  << test.input << " -> " << test.correct << '\t' << detail
                  << '\n';
        if (ok) {
            ++passed;
        } else {
            ++failed;
        }
    }

    std::cout << "total=" << (passed + failed) << " pass=" << passed
              << " fail=" << failed << '\n';
    return failed == 0 ? kExitOk : kExitFail;
}

/// 一个词按 UTF-8 算几个字。非法字节也各算一个，不在这里纠错。
std::size_t utf8Length(std::string_view text) {
    std::size_t count = 0;
    for (const char ch : text) {
        if ((static_cast<unsigned char>(ch) & 0xC0) != 0x80) {
            ++count;
        }
    }
    return count;
}

/// 首字的字节数，取词库首字桶的键用。
std::size_t firstUnitBytes(std::string_view text) {
    if (text.empty()) {
        return 0;
    }
    const auto lead = static_cast<unsigned char>(text.front());
    if ((lead & 0x80) == 0) {
        return 1;
    }
    if ((lead & 0xE0) == 0xC0) {
        return 2;
    }
    if ((lead & 0xF0) == 0xE0) {
        return 3;
    }
    return 4;
}

/// 按逗号拆词表，空项跳过。
std::vector<std::string> splitCommas(const std::string &line) {
    std::vector<std::string> words;
    std::string::size_type start = 0;
    for (;;) {
        const auto comma = line.find(',', start);
        const std::string word = line.substr(
            start, comma == std::string::npos ? std::string::npos
                                              : comma - start);
        if (!word.empty()) {
            words.push_back(word);
        }
        if (comma == std::string::npos) {
            return words;
        }
        start = comma + 1;
    }
}

int runDictLookup(huixin::PinyinCore &core, const std::string &list) {
    const auto &chars = core.charPinyin();
    const auto &index = core.wordIndex();
    for (const auto &word : splitCommas(list)) {
        // 只读查询：单字查读音表，多字查首字桶。
        const bool single = utf8Length(word) == 1;
        std::vector<std::string> pinyin;
        if (single) {
            if (const auto it = chars.find(word); it != chars.end()) {
                pinyin = it->second;
            }
        } else if (const auto it =
                       index.find(word.substr(0, firstUnitBytes(word)));
                   it != index.end()) {
            for (const auto &form : it->second) {
                if (form.text == word) {
                    pinyin.push_back(form.pinyin);
                }
            }
        }
        std::string joined;
        for (std::size_t i = 0; i < pinyin.size(); ++i) {
            if (i != 0) {
                joined.push_back(',');
            }
            joined += pinyin[i];
        }
        std::cout << "word=" << word << "\tsingle=" << (single ? 1 : 0)
                  << "\tforms=" << pinyin.size() << "\tpinyin=" << joined
                  << '\n';
    }
    return kExitOk;
}

struct Options {
    bool run = false;
    std::string mode;
    std::string arg;
    std::string segmentKeys;
    std::size_t segmentLimit = 8;
    bool globalLookup = false;
    std::string weightsDir;
    std::string dataDir;
    std::string prof;
    std::string fuzzy;
    bool fuzzyDelay = true;
};

struct Harness {
    explicit Harness(std::ostream &stream) : out(stream) {}

    std::ostream &out;
    int total = 0;
    int pass = 0;
    int fail = 0;

    void check(const std::string &name, bool ok,
               const std::string &detail = std::string()) {
        ++total;
        if (ok) {
            ++pass;
            out << "PASS\t" << name << '\n';
            return;
        }
        ++fail;
        out << "FAIL\t" << name;
        if (!detail.empty()) {
            out << '\t' << detail;
        }
        out << '\n';
    }
};

bool contains(const std::string &text, const std::string &needle) {
    return text.find(needle) != std::string::npos;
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

int selftest(std::ostream &out);

void printUsage(std::ostream &out) {
    out << "用法: huixin-probe --keys <串> | --segments <串>[:切法数]"
           " | --cases <tsv> | --dict-lookup <词>[,<词>...] | --calc"
           " | --money-j\n"
           "  --calc            跑算式计算候选的引擎级断言\n"
           "  --money-j         跑 j/ 金额大写候选的引擎级断言\n"
           "  --segments <串>[:切法数]  打印容错切分；"
           "切法数是非负整数（省略时为 8）\n"
           "  --global-lookup  挂一个恒返回 0 的全局权重钩子，"
           "复现插件的会话条件（只对 --keys 生效）\n"
           "  --weights-table <dir>  读 <dir>/learning/weights.tsv 作真权重表，"
           "替代 0 钩子（只对 --keys 生效；与 --global-lookup 同给时以本开关为准）\n"
           "  --data-dir <dir> 用 <dir> 作 PinyinCore 的数据根（缺省用默认数据目录）\n"
           "  --prof <cml>     挂专业词库包：c 编程、m 医学、l 法律，"
           "可组合（只对 --keys 生效）\n"
           "  --fuzzy <规格>   打开模糊音：zcs / nl / nasal / all，"
           "可用逗号组合（只对 --keys 生效）\n"
           "  --fuzzy-delay <on|off>  模糊候选延迟模式，默认 on（只对 --keys 生效）\n"
           "  --version          打版本号（配合 --json 输出单行 JSON {\"version\":\"…\"}）\n"
           "  --selftest         在临时目录里跑内置自检\n"
           "  退出码: 0 成功，1 参数值不合法或探测失败，2 用法错误，3 词库或语言模型不可用\n";
}

int runCli(int argc, char **argv, std::ostream &out, std::ostream &err,
           Options &opts) {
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
            out << "{\"version\":\"" << HUIXIN_VERSION << "\"}\n";
        } else {
            out << "huixin-probe " << HUIXIN_VERSION << '\n';
        }
        return kExitOk;
    }
    bool help = false;
    bool wantSelftest = false;
    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        if (arg == "--help" || arg == "-h") {
            help = true;
        } else if (arg == "--selftest") {
            wantSelftest = true;
        }
    }
    if (help) {
        printUsage(out);
        return kExitOk;
    }
    if (wantSelftest) {
        if (argc == 2) {
            return selftest(out);
        }
        err << "--selftest 不能和别的参数一起用\n";
        return kExitUsage;
    }

    std::vector<std::string> args;
    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        if (arg == "--global-lookup") {
            opts.globalLookup = true;
            continue;
        }
        if (arg == "--weights-table" && i + 1 < argc) {
            opts.weightsDir = argv[++i];
            continue;
        }
        if (arg.rfind("--weights-table=", 0) == 0) {
            opts.weightsDir = arg.substr(16);
            continue;
        }
        if (arg == "--data-dir") {
            if (i + 1 >= argc || std::string(argv[i + 1]).empty()) {
                printUsage(err);
                return kExitUsage;
            }
            opts.dataDir = argv[++i];
            continue;
        }
        if (arg.rfind("--data-dir=", 0) == 0) {
            opts.dataDir = arg.substr(11);
            if (opts.dataDir.empty()) {
                printUsage(err);
                return kExitUsage;
            }
            continue;
        }
        if (arg == "--prof" && i + 1 < argc) {
            opts.prof = argv[++i];
            continue;
        }
        if (arg == "--fuzzy" && i + 1 < argc) {
            opts.fuzzy = argv[++i];
            continue;
        }
        if (arg.rfind("--fuzzy=", 0) == 0) {
            opts.fuzzy = arg.substr(8);
            continue;
        }
        if (arg == "--fuzzy-delay" && i + 1 < argc) {
            const std::string value = argv[++i];
            if (value == "on" || value == "1" || value == "true") {
                opts.fuzzyDelay = true;
            } else if (value == "off" || value == "0" || value == "false") {
                opts.fuzzyDelay = false;
            } else {
                err << "--fuzzy-delay 只接受 on|off: " << value << '\n';
                return kExitUsage;
            }
            continue;
        }
        args.push_back(arg);
    }
    if (args.size() == 1 && args[0] == "--calc") {
        opts.mode = "--calc";
        opts.run = true;
        return kExitOk;
    }
    if (args.size() == 1 && args[0] == "--money-j") {
        opts.mode = "--money-j";
        opts.run = true;
        return kExitOk;
    }
    if (args.size() != 2) {
        printUsage(err);
        return kExitUsage;
    }
    const std::string mode = args[0];
    if (mode != "--keys" && mode != "--segments" && mode != "--cases" &&
        mode != "--dict-lookup") {
        printUsage(err);
        return kExitUsage;
    }
    if (mode == "--keys") {
        for (unsigned char ch : args[1]) {
            if (ch >= 0x80 || ch < 0x20 || ch == 0x7f) {
                err << "--keys 只接受 ASCII 按键串\n";
                return kExitUsage;
            }
        }
    }
    if (mode == "--segments") {
        // 串[:limit]，不写 limit 时按引擎主路径的 8 条。
        const auto colon = args[1].rfind(':');
        if (colon == std::string::npos) {
            opts.segmentKeys = args[1];
            opts.segmentLimit = 8;
        } else {
            const std::string text = args[1].substr(colon + 1);
            std::size_t limit = 0;
            if (!parseSegmentLimit(text, limit)) {
                err << "切法数不是数字: " << text << '\n';
                return kExitFail;
            }
            opts.segmentKeys = args[1].substr(0, colon);
            opts.segmentLimit = limit;
        }
    }

    if (!opts.dataDir.empty()) {
        std::error_code ec;
        const bool exists = std::filesystem::exists(opts.dataDir, ec);
        const bool directory = !ec && std::filesystem::is_directory(opts.dataDir, ec);
        if (ec || !exists || !directory) {
            err << "数据目录不存在: " << opts.dataDir << '\n';
            return kExitFail;
        }
    }
    if (mode != "--keys") {
        if (!opts.prof.empty()) {
            err << "--prof 只对 --keys 生效\n";
            return kExitUsage;
        }
        if (!opts.fuzzy.empty()) {
            err << "--fuzzy 只对 --keys 生效\n";
            return kExitUsage;
        }
        if (!opts.weightsDir.empty()) {
            err << "--weights-table 只对 --keys 生效\n";
            return kExitUsage;
        }
        if (opts.globalLookup) {
            err << "--global-lookup 只对 --keys 生效\n";
            return kExitUsage;
        }
    }

    if (mode == "--keys") {
        for (const char ch : opts.prof) {
            if (ch != 'c' && ch != 'm' && ch != 'l') {
                err << "--prof 只接受 c/m/l 组合: " << opts.prof << '\n';
                return kExitUsage;
            }
        }
        huixin::FuzzyOptions parsed;
        if (!selectFuzzy(opts.fuzzy, parsed)) {
            err << "--fuzzy 只接受 zcs/nl/nasal/all 组合: " << opts.fuzzy
                << '\n';
            return kExitUsage;
        }
    }

    opts.mode = mode;
    opts.arg = args[1];
    opts.run = true;
    return kExitOk;
}

int runCliArgs(const std::vector<std::string> &args, std::ostream &out,
               std::ostream &err, Options &opts) {
    std::vector<std::string> storage = args;
    std::vector<char *> argv;
    argv.reserve(storage.size() + 2);
    argv.push_back(const_cast<char *>("huixin-probe"));
    for (auto &arg : storage) {
        argv.push_back(arg.data());
    }
    argv.push_back(nullptr);
    const int argc = static_cast<int>(storage.size()) + 1;
    return runCli(argc, argv.data(), out, err, opts);
}

int selftest(std::ostream &out) {
    std::error_code ec;
    const std::string tempBase =
        std::filesystem::temp_directory_path(ec).string();
    if (ec) {
        out << "FAIL\t建临时目录\t拿不到临时目录\n";
        return kExitFail;
    }
    std::string tmpl = tempBase + "/huixin-probe-selftest-XXXXXX";
    std::vector<char> buffer(tmpl.begin(), tmpl.end());
    buffer.push_back('\0');
    if (::mkdtemp(buffer.data()) == nullptr) {
        out << "FAIL\t建临时目录\t" << std::strerror(errno) << '\n';
        return kExitFail;
    }
    const std::string tempRoot(buffer.data());
    const std::string homeDir = tempRoot + "/home";
    const std::string xdgData = tempRoot + "/xdg-data";
    const std::string xdgConfig = tempRoot + "/xdg-config";
    std::filesystem::create_directories(homeDir, ec);
    std::filesystem::create_directories(xdgData, ec);
    std::filesystem::create_directories(xdgConfig, ec);

    const SavedEnv oldHome = saveEnv("HOME");
    const SavedEnv oldXdgData = saveEnv("XDG_DATA_HOME");
    const SavedEnv oldXdgConfig = saveEnv("XDG_CONFIG_HOME");
    ::setenv("HOME", homeDir.c_str(), 1);
    ::setenv("XDG_DATA_HOME", xdgData.c_str(), 1);
    ::setenv("XDG_CONFIG_HOME", xdgConfig.c_str(), 1);

    const std::string missingRoot = tempRoot + "/missing-root";
    const std::string weightsArg = "--weights-table=" + tempRoot + "/w";
    const std::string expectedVersion =
        "huixin-probe " + std::string(HUIXIN_VERSION) + "\n";

    Harness harness(out);

    const auto run = [](const std::vector<std::string> &args,
                        std::string &outText, std::string &errText) {
        std::ostringstream outStream;
        std::ostringstream errStream;
        Options opts;
        const int code = runCliArgs(args, outStream, errStream, opts);
        outText = outStream.str();
        errText = errStream.str();
        return code;
    };

    {
        std::string outText;
        std::string errText;
        const int code = run({"--version"}, outText, errText);
        harness.check("--version 输出",
                      code == kExitOk && errText.empty() &&
                          outText == expectedVersion,
                      outText + errText);
    }
    {
        std::string outText;
        std::string errText;
        const int code = run({"--bogus", "--version"}, outText, errText);
        harness.check("--version 优先于非法参数",
                      code == kExitOk && outText == expectedVersion,
                      outText + errText);
    }
    std::string helpOut;
    {
        std::string outText;
        std::string errText;
        const int code = run({"--help"}, outText, errText);
        helpOut = outText;
        harness.check("--help 退 0",
                      code == kExitOk && errText.empty() &&
                          contains(outText, "--version") &&
                          contains(outText, "--selftest") &&
                          contains(outText, "退出码: "),
                      outText + errText);
    }
    {
        std::string outText;
        std::string errText;
        const int code = run({"-h"}, outText, errText);
        harness.check("-h 退 0",
                      code == kExitOk && errText.empty() && outText == helpOut,
                      outText + errText);
    }
    {
        std::string outText;
        std::string errText;
        const int code = run({}, outText, errText);
        harness.check("无参数退 2",
                      code == kExitUsage && outText.empty() &&
                          contains(errText, "用法: huixin-probe"),
                      outText + errText);
    }
    {
        std::string outText;
        std::string errText;
        const int code = run({"--bogus", "x"}, outText, errText);
        harness.check("未知模式退 2",
                      code == kExitUsage && outText.empty() &&
                          contains(errText, "用法: huixin-probe"),
                      outText + errText);
    }
    {
        std::string outText;
        std::string errText;
        const int code = run({"--selftest", "--keys", "a"}, outText, errText);
        harness.check("--selftest 与别的参数互斥退 2",
                      code == kExitUsage &&
                          contains(errText, "--selftest 不能和别的参数一起用"),
                      outText + errText);
    }
    {
        std::string outText;
        std::string errText;
        const int code =
            run({"--data-dir", missingRoot, "--keys", "a"}, outText, errText);
        harness.check("--data-dir 不存在退 1",
                      code == kExitFail && outText.empty() &&
                          contains(errText, "数据目录不存在: " + missingRoot),
                      outText + errText);
    }
    {
        std::string out1;
        std::string err1;
        std::string out2;
        std::string err2;
        const int codeMissing = run({"--data-dir"}, out1, err1);
        const int codeEmpty = run({"--data-dir=", "--keys", "a"}, out2, err2);
        harness.check("--data-dir 缺值或空退 2",
                      codeMissing == kExitUsage && out1.empty() &&
                          contains(err1, "用法: huixin-probe") &&
                          codeEmpty == kExitUsage && out2.empty() &&
                          contains(err2, "用法: huixin-probe"),
                      out1 + err1 + out2 + err2);
    }
    {
        std::string outText;
        std::string errText;
        const int code =
            run({"--prof", "c", "--segments", "ab"}, outText, errText);
        harness.check("--prof 仅对 --keys 生效退 2",
                      code == kExitUsage &&
                          contains(errText, "--prof 只对 --keys 生效"),
                      outText + errText);
    }
    {
        std::string outText;
        std::string errText;
        const int code = run({weightsArg, "--segments", "ab"}, outText, errText);
        harness.check("--weights-table 仅对 --keys 生效退 2",
                      code == kExitUsage &&
                          contains(errText, "--weights-table 只对 --keys 生效"),
                      outText + errText);
    }
    {
        std::string outText;
        std::string errText;
        const int code =
            run({"--global-lookup", "--segments", "ab"}, outText, errText);
        harness.check("--global-lookup 仅对 --keys 生效退 2",
                      code == kExitUsage &&
                          contains(errText, "--global-lookup 只对 --keys 生效"),
                      outText + errText);
    }
    {
        std::string outText;
        std::string errText;
        const int code = run({"--keys", "hello中国"}, outText, errText);
        harness.check("--keys 非 ASCII 退 2 且不 abort",
                      code == kExitUsage && outText.empty() &&
                          contains(errText, "ASCII") &&
                          !contains(errText, "terminate"),
                      outText + errText);
    }
    {
        std::string outText;
        std::string errText;
        const int code =
            run({"--keys", std::string("a\x01" "b", 3)}, outText, errText);
        harness.check("--keys 控制字符退 2",
                      code == kExitUsage && outText.empty() &&
                          !errText.empty(),
                      outText + errText);
    }

    {
        const std::string expectedJson =
            std::string("{\"version\":\"") + HUIXIN_VERSION + "\"}\n";
        bool ok = true;
        std::string detail;
        for (const auto &argv :
             {std::vector<std::string>{"--version", "--json"},
              std::vector<std::string>{"--json", "--version"},
              std::vector<std::string>{"--version", "--json", "--quiet"},
              std::vector<std::string>{"--json", "nihao", "--version"}}) {
            std::string outText;
            std::string errText;
            const int code = run(argv, outText, errText);
            if (code != kExitOk || !errText.empty() ||
                outText != expectedJson) {
                ok = false;
                detail += outText + errText;
            }
        }
        for (const auto &argv :
             {std::vector<std::string>{"--version"},
              std::vector<std::string>{"--version", "--json=1"}}) {
            std::string outText;
            std::string errText;
            const int code = run(argv, outText, errText);
            if (code != kExitOk || !errText.empty() ||
                outText != expectedVersion) {
                ok = false;
                detail += outText + errText;
            }
        }
        {
            std::string outText;
            std::string errText;
            const int code = run({"--version=1"}, outText, errText);
            if (code != kExitUsage || !outText.empty() || errText.empty()) {
                ok = false;
                detail += outText + errText;
            }
        }
        const std::string verConf = tempRoot + "/ver-conf";
        const std::string verData = tempRoot + "/ver-data";
        const SavedEnv oldVerConf = saveEnv("XDG_CONFIG_HOME");
        const SavedEnv oldVerData = saveEnv("XDG_DATA_HOME");
        ::setenv("XDG_CONFIG_HOME", verConf.c_str(), 1);
        ::setenv("XDG_DATA_HOME", verData.c_str(), 1);
        {
            std::string outText;
            std::string errText;
            const int code = run({"--version", "--json"}, outText, errText);
            if (code != kExitOk || !errText.empty() ||
                outText != expectedJson) {
                ok = false;
                detail += outText + errText;
            }
        }
        std::error_code existsEc;
        if (std::filesystem::exists(verConf, existsEc) ||
            std::filesystem::exists(verData, existsEc)) {
            ok = false;
            detail += "建了目录";
        }
        restoreEnv("XDG_CONFIG_HOME", oldVerConf);
        restoreEnv("XDG_DATA_HOME", oldVerData);
        harness.check("--version --json 输出裸版本号单行 JSON 且不建目录",
                      ok, detail);
    }
    {
        std::string outText;
        std::string errText;
        const int code = run({"--segments", "nihao:-1"}, outText, errText);
        harness.check("--segments 切法数拒绝负数",
                      code == kExitFail && outText.empty() &&
                          contains(errText, "切法数不是数字: -1"),
                      outText + errText);
    }
    {
        std::string outText;
        std::string errText;
        const int code = run({"--segments", "nihao:2abc"}, outText, errText);
        harness.check("--segments 切法数拒绝尾随字符",
                      code == kExitFail && outText.empty() &&
                          contains(errText, "切法数不是数字: 2abc"),
                      outText + errText);
    }
    {
        std::string outText;
        std::string errText;
        const int code = run({"--segments", "nihao:+2"}, outText, errText);
        harness.check("--segments 切法数拒绝正号",
                      code == kExitFail && outText.empty() &&
                          contains(errText, "切法数不是数字: +2"),
                      outText + errText);
    }
    {
        std::string outText;
        std::string errText;
        const int code = run({"--segments", "nihao: 2"}, outText, errText);
        harness.check("--segments 切法数拒绝前导空格",
                      code == kExitFail && outText.empty() &&
                          contains(errText, "切法数不是数字:  2"),
                      outText + errText);
    }
    {
        std::string outText;
        std::string errText;
        const int code = run({"--segments", "nihao:"}, outText, errText);
        harness.check("--segments 切法数拒绝空串",
                      code == kExitFail && outText.empty() &&
                          contains(errText, "切法数不是数字:"),
                      outText + errText);
    }
    {
        std::string outText;
        std::string errText;
        const int code = run({"--segments", "nihao:99999999999999999999"},
                             outText, errText);
        harness.check("--segments 切法数拒绝溢出",
                      code == kExitFail && outText.empty() &&
                          contains(errText, "切法数不是数字: 99999999999999999999"),
                      outText + errText);
    }
    {
        std::string outText;
        std::string errText;
        const int code = run({"--segments", "nihao:0"}, outText, errText);
        harness.check("--segments 接受切法数 0",
                      code == kExitOk && outText.empty() && errText.empty(),
                      outText + errText);
    }
    {
        std::string outText;
        std::string errText;
        const int code = run({"--segments", "nihao:2"}, outText, errText);
        harness.check("--segments 接受切法数 2",
                      code == kExitOk && outText.empty() && errText.empty(),
                      outText + errText);
    }
    {
        std::string outText;
        std::string errText;
        const int code = run({"--segments", "nihao:007"}, outText, errText);
        harness.check("--segments 接受切法数前导零 007",
                      code == kExitOk && outText.empty() && errText.empty(),
                      outText + errText);
    }
    {
        std::string outText;
        std::string errText;
        const int code = run({"--prof", "z", "--keys", "nihao"}, outText, errText);
        harness.check("--prof 拒绝未知字符 z",
                      code == kExitUsage && outText.empty() &&
                          contains(errText, "--prof 只接受 c/m/l 组合: z"),
                      outText + errText);
    }
    {
        std::string outText;
        std::string errText;
        const int code = run({"--prof", "C", "--keys", "nihao"}, outText, errText);
        harness.check("--prof 拒绝大写 C",
                      code == kExitUsage && outText.empty() &&
                          contains(errText, "--prof 只接受 c/m/l"),
                      outText + errText);
    }
    {
        std::string outText;
        std::string errText;
        const int code =
            run({"--prof", "c m", "--keys", "nihao"}, outText, errText);
        harness.check("--prof 拒绝空格",
                      code == kExitUsage && outText.empty() &&
                          contains(errText, "--prof 只接受 c/m/l"),
                      outText + errText);
    }
    {
        std::string outText;
        std::string errText;
        const int code =
            run({"--prof", "x1", "--keys", "nihao"}, outText, errText);
        harness.check("--prof 拒绝 x1",
                      code == kExitUsage && outText.empty() &&
                          contains(errText, "--prof 只接受 c/m/l 组合: x1"),
                      outText + errText);
    }
    {
        std::string outText;
        std::string errText;
        const int code =
            run({"--prof", "cm", "--keys", "nihao"}, outText, errText);
        harness.check("--prof 接受组合 cm",
                      code == kExitOk && outText.empty() && errText.empty(),
                      outText + errText);
    }
    {
        std::string outText;
        std::string errText;
        const int code = run({"--prof", "", "--keys", "nihao"}, outText, errText);
        harness.check("--prof 接受空串",
                      code == kExitOk && outText.empty() && errText.empty(),
                      outText + errText);
    }
    {
        std::string outText;
        std::string errText;
        const int code =
            run({"--prof", "z", "--segments", "ab"}, outText, errText);
        harness.check("--prof 未知字符且非 --keys 仍报只对 --keys 生效",
                      code == kExitUsage &&
                          contains(errText, "--prof 只对 --keys 生效"),
                      outText + errText);
    }
    {
        std::string outText;
        std::string errText;
        const int code =
            run({"--fuzzy", "zcs", "--segments", "ab"}, outText, errText);
        harness.check("--fuzzy 仅对 --keys 生效退 2",
                      code == kExitUsage &&
                          contains(errText, "--fuzzy 只对 --keys 生效"),
                      outText + errText);
    }
    {
        std::string outText;
        std::string errText;
        const int code =
            run({"--fuzzy", "bogus", "--keys", "nihao"}, outText, errText);
        harness.check("--fuzzy 拒绝未知规格",
                      code == kExitUsage &&
                          contains(errText, "--fuzzy 只接受"),
                      outText + errText);
    }
    {
        std::string outText;
        std::string errText;
        const int code = run({"--fuzzy-delay", "maybe", "--keys", "nihao"},
                             outText, errText);
        harness.check("--fuzzy-delay 拒绝未知取值",
                      code == kExitUsage &&
                          contains(errText, "--fuzzy-delay 只接受 on|off"),
                      outText + errText);
    }

    {
        // B342：单音节合法全拼放宽原始串候选上限，璟 / 轲不再被 20 条截断；
        // 常见字仍排在前列，首条顺序不变。
        huixin::PinyinCore core(tempRoot);
        const bool available = core.available();
        std::string detail;
        bool jingOk = false;
        bool keOk = false;
        bool frontOk = false;
        if (available) {
            auto session = makeSession(core, true);
            session->setLearningEnabled(true);
            session->setCharPinyin(&core.charPinyin());
            session->setWordIndex(&core.wordIndex());
            auto rankOf = [](const huixin::PinyinSession &target,
                             const std::string &text) -> long {
                const auto &candidates = target.candidates();
                for (std::size_t i = 0; i < candidates.size(); ++i) {
                    if (candidates[i].text == text) {
                        return static_cast<long>(i);
                    }
                }
                return -1;
            };
            if (session->type("jing")) {
                const long jing = rankOf(*session, "京");
                const long jingJade = rankOf(*session, "璟");
                jingOk = jing >= 0 && jing < 20 && jingJade >= 0;
                detail += "jing 京=" + std::to_string(jing) +
                          " 璟=" + std::to_string(jingJade);
            }
            session->clear();
            if (session->type("ke")) {
                const long ke = rankOf(*session, "科");
                const long keChe = rankOf(*session, "轲");
                keOk = ke >= 0 && ke < 20 && keChe >= 0;
                detail += " ke 科=" + std::to_string(ke) +
                          " 轲=" + std::to_string(keChe);
            }
            session->clear();
            session->type("jing");
            const auto &candidates = session->candidates();
            frontOk = !candidates.empty() && candidates.front().text == "经";
        }
        harness.check("B342 单音节候选放宽 jing/ke",
                      available && jingOk && keOk && frontOk, detail);
    }

    std::error_code cleanupEc;
    std::filesystem::remove_all(tempRoot, cleanupEc);
    restoreEnv("HOME", oldHome);
    restoreEnv("XDG_DATA_HOME", oldXdgData);
    restoreEnv("XDG_CONFIG_HOME", oldXdgConfig);

    out << "total=" << harness.total << " pass=" << harness.pass
        << " fail=" << harness.fail << '\n';
    return harness.fail == 0 ? kExitOk : kExitFail;
}

int runCalc(std::ostream &out) {
    int total = 0;
    int pass = 0;
    int fail = 0;
    const auto check = [&](const std::string &name, bool ok,
                           const std::string &detail) {
        ++total;
        if (ok) {
            ++pass;
        } else {
            ++fail;
        }
        out << (ok ? "PASS" : "FAIL") << '\t' << name << '\t' << detail
            << '\n';
    };

    // 全部 XDG 目录指向临时目录，不读也不写用户的配置、数据与缓存。
    const std::filesystem::path work =
        std::filesystem::temp_directory_path() / "huixin-probe-calc";
    std::filesystem::remove_all(work);
    const std::filesystem::path configHome = work / "config";
    const std::filesystem::path dataHome = work / "data";
    const std::filesystem::path cacheHome = work / "cache";
    std::filesystem::create_directories(configHome);
    std::filesystem::create_directories(dataHome);
    std::filesystem::create_directories(cacheHome);
    ::setenv("XDG_CONFIG_HOME", configHome.c_str(), 1);
    ::setenv("XDG_DATA_HOME", dataHome.c_str(), 1);
    ::setenv("XDG_CACHE_HOME", cacheHome.c_str(), 1);

    probe::ProbeEngine engine;
    probe::RawConfig raw;
    // 算式里的括号与符号按 ASCII 直通，测试的是算式通道本身。
    raw["Punctuation"] = "False";
    raw["Money"] = "False";
    engine.setConfig(raw);

    const auto press = [](probe::ProbeEngine &eng,
                          probe::ProbeInputContext &ctx,
                          huixin::KeySym sym) {
        const bool filtered = eng.keyEvent(ctx, sym);
        if (!filtered) {
            ctx.forwardKey(sym);
        }
        return filtered;
    };
    const auto type = [&](probe::ProbeEngine &eng,
                          probe::ProbeInputContext &ctx,
                          const std::string &keys) {
        for (const char ch : keys) {
            press(eng, ctx,
                  static_cast<huixin::KeySym>(
                      static_cast<unsigned char>(ch)));
        }
    };
    const auto fresh = [] {
        probe::ProbeInputContext ctx;
        ctx.setSurroundingText("");
        return ctx;
    };
    const auto cands = [](probe::ProbeInputContext &ctx) {
        std::string out = "[";
        for (int i = 0; i < ctx.panel.size(); ++i) {
            if (i > 0) {
                out += ",";
            }
            out += ctx.panel.textAt(i);
        }
        out += "]";
        return out;
    };

    // 1. 打 12+12：直接落到应用，无候选；再按 = 弹两条。
    {
        auto ctx = fresh();
        type(engine, ctx, "12+12");
        check("type 12+12 goes to surrounding", ctx.surrounding == "12+12",
              "surrounding=" + ctx.surrounding);
        check("type 12+12 has no candidates",
              ctx.panel.empty() && !ctx.state.calcActive &&
                  ctx.panel.preedit().empty(),
              "panel=" + std::to_string(ctx.panel.size()) +
                  " preedit=" + ctx.panel.preedit());
        ctx.takeClientOrder();
        const bool filtered = press(engine, ctx, probe::kKeyEqual);
        check("equals shows two candidates",
              filtered && ctx.panel.size() == 2 &&
                  ctx.panel.textAt(0) == "=24" &&
                  ctx.panel.textAt(1) == "24" &&
                  ctx.panel.labelAt(0) == "1:" &&
                  ctx.panel.labelAt(1) == "2:" && ctx.state.calcActive &&
                  ctx.state.calcKeys == "12+12" &&
                  ctx.panel.preedit() == "12+12" &&
                  ctx.surrounding == "12+12" && ctx.take().empty(),
              "candidates=" + cands(ctx) +
                  " labels=" + ctx.panel.labelAt(0) + ctx.panel.labelAt(1) +
                  " preedit=" + ctx.panel.preedit() +
                  " surrounding=" + ctx.surrounding);
        const bool filtered1 =
            press(engine, ctx, static_cast<huixin::KeySym>('1'));
        const std::string committed = ctx.take();
        check("candidate 1 appends =24",
              filtered1 && committed == "=24" &&
                  ctx.surrounding == "12+12=24" && ctx.panel.empty() &&
                  !ctx.state.calcActive && !ctx.state.hasLastCommit,
              "commit=" + committed + " surrounding=" + ctx.surrounding);
    }

    // 1b. 空格选默认第一条：12+12= + 空格 → 12+12=24（空格不上屏）。
    {
        auto ctx = fresh();
        type(engine, ctx, "12+12");
        ctx.takeClientOrder();
        ctx.takeForwarded();
        press(engine, ctx, probe::kKeyEqual);
        ctx.take();
        const bool filteredSpace =
            press(engine, ctx, static_cast<huixin::KeySym>(0x20));
        const std::string committed = ctx.take();
        const std::string forwarded = ctx.takeForwarded();
        check("space commits default calc result",
              filteredSpace && committed == "=24" &&
                  ctx.surrounding == "12+12=24" && ctx.panel.empty() &&
                  !ctx.state.calcActive && !ctx.state.hasLastCommit &&
                  forwarded.empty(),
              "commit=" + committed + " surrounding=" + ctx.surrounding +
                  " forwarded=" + forwarded);
    }

    // 2. 候选 2：删掉算式再写结果。
    {
        auto ctx = fresh();
        type(engine, ctx, "12+12");
        ctx.takeClientOrder();
        press(engine, ctx, probe::kKeyEqual);
        ctx.take();
        ctx.deletes.clear();
        const bool filtered2 =
            press(engine, ctx, static_cast<huixin::KeySym>('2'));
        const std::string committed = ctx.take();
        std::string del = "none";
        if (ctx.deletes.size() == 1) {
            del = std::to_string(ctx.deletes[0].offset) + "," +
                  std::to_string(ctx.deletes[0].size);
        }
        check("candidate 2 replaces expression",
              filtered2 && committed == "24" && ctx.deletes.size() == 1 &&
                  ctx.deletes[0].offset == -5 && ctx.deletes[0].size == 5 &&
                  ctx.surrounding == "24" && ctx.panel.empty() &&
                  !ctx.state.calcActive && !ctx.state.hasLastCommit,
              "delete=" + del + " commit=" + committed +
                  " surrounding=" + ctx.surrounding);
    }

    // 3. 括号与优先级：(3+5)*2= → 16。
    {
        auto ctx = fresh();
        type(engine, ctx, "(3+5)*2");
        check("paren expression lands in surrounding",
              ctx.surrounding == "(3+5)*2",
              "surrounding=" + ctx.surrounding);
        press(engine, ctx, probe::kKeyEqual);
        check("paren expression candidates",
              ctx.panel.size() == 2 && ctx.panel.textAt(0) == "=16" &&
                  ctx.panel.textAt(1) == "16",
              "candidates=" + cands(ctx));
    }

    // 4. 除不尽保留 4 位小数去尾零。
    {
        auto ctx = fresh();
        type(engine, ctx, "10/3");
        press(engine, ctx, probe::kKeyEqual);
        check("10/3 rounds to 3.3333",
              ctx.panel.size() == 2 && ctx.panel.textAt(0) == "=3.3333" &&
                  ctx.panel.textAt(1) == "3.3333",
              "candidates=" + cands(ctx));
        auto ctx2 = fresh();
        type(engine, ctx2, "10%3");
        press(engine, ctx2, probe::kKeyEqual);
        check("10%3 takes remainder",
              ctx2.panel.size() == 2 && ctx2.panel.textAt(0) == "=1" &&
                  ctx2.panel.textAt(1) == "1",
              "candidates=" + cands(ctx2));
    }

    // 5. 除零不出候选，= 字面输出。
    {
        auto ctx = fresh();
        type(engine, ctx, "5/0");
        ctx.takeForwarded();
        const bool filtered = press(engine, ctx, probe::kKeyEqual);
        const std::string forwarded = ctx.takeForwarded();
        check("5/0 has no candidates and equals literal",
              !filtered && ctx.panel.empty() && !ctx.state.calcActive &&
                  ctx.take().empty() && forwarded == "=" &&
                  ctx.surrounding == "5/0=",
              "filtered=" + std::to_string(filtered) + " candidates=" +
                  cands(ctx) + " forwarded=" + forwarded +
                  " surrounding=" + ctx.surrounding);
    }

    // 6. surroundingText 为空 / 不可用：不出候选，= 字面输出。
    {
        auto ctx = fresh();
        ctx.takeForwarded();
        const bool filtered = press(engine, ctx, probe::kKeyEqual);
        const std::string forwarded = ctx.takeForwarded();
        check("empty surrounding equals literal",
              !filtered && ctx.panel.empty() && !ctx.state.calcActive &&
                  ctx.take().empty() && forwarded == "=" &&
                  ctx.surrounding == "=",
              "candidates=" + cands(ctx) + " forwarded=" + forwarded +
                  " surrounding=" + ctx.surrounding);
    }
    {
        probe::ProbeInputContext ctx;
        ctx.surrounding = "12+12";
        ctx.surroundingCursor = ctx.surrounding.size();
        ctx.surroundingText = false;
        const bool filtered = press(engine, ctx, probe::kKeyEqual);
        const std::string forwarded = ctx.takeForwarded();
        check("unavailable surrounding equals literal",
              !filtered && ctx.panel.empty() && !ctx.state.calcActive &&
                  ctx.take().empty() && forwarded == "=",
              "candidates=" + cands(ctx) + " forwarded=" + forwarded);
    }

    // 7. 不完整 / 非法算式：不出候选不崩，= 字面输出。
    {
        auto ctx = fresh();
        type(engine, ctx, "12++");
        ctx.takeForwarded();
        const bool filtered = press(engine, ctx, probe::kKeyEqual);
        const std::string forwarded = ctx.takeForwarded();
        check("12++ has no candidates",
              !filtered && ctx.panel.empty() && !ctx.state.calcActive &&
                  ctx.take().empty() && forwarded == "=" &&
                  ctx.surrounding == "12++=",
              "candidates=" + cands(ctx) + " forwarded=" + forwarded +
                  " surrounding=" + ctx.surrounding);
    }
    {
        auto ctx = fresh();
        type(engine, ctx, "12+");
        ctx.takeForwarded();
        const bool filtered = press(engine, ctx, probe::kKeyEqual);
        check("12+ has no candidates",
              !filtered && ctx.panel.empty() && !ctx.state.calcActive &&
                  ctx.takeForwarded() == "=",
              "candidates=" + cands(ctx) + " surrounding=" + ctx.surrounding);
    }
    {
        auto ctx = fresh();
        type(engine, ctx, "123");
        ctx.takeForwarded();
        const bool filtered = press(engine, ctx, probe::kKeyEqual);
        check("123 has no candidates",
              !filtered && ctx.panel.empty() && !ctx.state.calcActive &&
                  ctx.takeForwarded() == "=",
              "candidates=" + cands(ctx) + " surrounding=" + ctx.surrounding);
    }
    {
        auto ctx = fresh();
        ctx.setSurroundingText("abc");
        const bool filtered = press(engine, ctx, probe::kKeyEqual);
        check("abc has no candidates",
              !filtered && ctx.panel.empty() && !ctx.state.calcActive &&
                  ctx.takeForwarded() == "=" &&
                  ctx.surrounding == "abc=",
              "candidates=" + cands(ctx) + " surrounding=" + ctx.surrounding);
    }
    {
        auto ctx = fresh();
        const std::string longExpr = std::string(63, '1') + "+1";
        ctx.setSurroundingText(longExpr);
        const bool filtered = press(engine, ctx, probe::kKeyEqual);
        check("overlong expression has no candidates",
              !filtered && ctx.panel.empty() && !ctx.state.calcActive &&
                  ctx.takeForwarded() == "=",
              "len=" + std::to_string(longExpr.size()) + " candidates=" +
                  cands(ctx));
    }

    // 8. 负结果。
    {
        auto ctx = fresh();
        type(engine, ctx, "3-5");
        press(engine, ctx, probe::kKeyEqual);
        check("3-5 gives -2",
              ctx.panel.size() == 2 && ctx.panel.textAt(0) == "=-2" &&
                  ctx.panel.textAt(1) == "-2",
              "candidates=" + cands(ctx));
    }

    // 9. Esc / 继续打别的：收起候选，= 字面输出。
    {
        auto ctx = fresh();
        type(engine, ctx, "12+12");
        press(engine, ctx, probe::kKeyEqual);
        const bool filtered = press(engine, ctx, probe::kKeyEscape);
        const std::string committed = ctx.take();
        check("escape flushes literal equals",
              !filtered && committed == "=" && ctx.panel.empty() &&
                  !ctx.state.calcActive && ctx.surrounding == "12+12=",
              "commit=" + committed + " surrounding=" + ctx.surrounding);
    }
    {
        auto ctx = fresh();
        type(engine, ctx, "12+12");
        press(engine, ctx, probe::kKeyEqual);
        ctx.takeForwarded();
        const bool filtered =
            press(engine, ctx, static_cast<huixin::KeySym>('+'));
        const std::string committed = ctx.take();
        const std::string forwarded = ctx.takeForwarded();
        check("other key flushes literal equals",
              !filtered && committed == "=" && forwarded == "+" &&
                  ctx.panel.empty() && !ctx.state.calcActive &&
                  ctx.surrounding == "12+12=+",
              "commit=" + committed + " forwarded=" + forwarded +
                  " surrounding=" + ctx.surrounding);
    }

    // 10. 密码框不介入。
    {
        auto ctx = fresh();
        ctx.password = true;
        type(engine, ctx, "12+12");
        ctx.takeForwarded();
        const bool filtered = press(engine, ctx, probe::kKeyEqual);
        check("password field skips calc",
              !filtered && ctx.panel.empty() && !ctx.state.calcActive &&
                  ctx.take().empty() && ctx.takeForwarded() == "=" &&
                  ctx.surrounding == "12+12=",
              "candidates=" + cands(ctx) + " surrounding=" + ctx.surrounding);
    }

    // 11. 默认中文标点下的全角括号也认；2 号按字符数删掉整个算式。
    {
        probe::RawConfig punctRaw;
        punctRaw["Punctuation"] = "True";
        punctRaw["SmartPunctuation"] = "True";
        punctRaw["Money"] = "False";
        engine.setConfig(punctRaw);
        auto ctx = fresh();
        type(engine, ctx, "(3+5)*2");
        check("fullwidth parens land in surrounding",
              ctx.surrounding == "（3+5）*2",
              "surrounding=" + ctx.surrounding);
        press(engine, ctx, probe::kKeyEqual);
        check("fullwidth parens candidates",
              ctx.panel.size() == 2 && ctx.panel.textAt(0) == "=16" &&
                  ctx.panel.textAt(1) == "16",
              "candidates=" + cands(ctx));
        ctx.take();
        ctx.takeClientOrder();
        ctx.deletes.clear();
        const bool filtered2 =
            press(engine, ctx, static_cast<huixin::KeySym>('2'));
        const std::string committed = ctx.take();
        std::string del = "none";
        if (ctx.deletes.size() == 1) {
            del = std::to_string(ctx.deletes[0].offset) + "," +
                  std::to_string(ctx.deletes[0].size);
        }
        check("fullwidth parens candidate 2 replaces",
              filtered2 && committed == "16" && ctx.deletes.size() == 1 &&
                  ctx.deletes[0].offset == -7 && ctx.deletes[0].size == 7 &&
                  ctx.surrounding == "16" && ctx.panel.empty(),
              "delete=" + del + " commit=" + committed +
                  " surrounding=" + ctx.surrounding);
    }

    std::filesystem::remove_all(work);
    out << "total=" << total << " pass=" << pass << " fail=" << fail << '\n';
    return fail == 0 ? kExitOk : kExitFail;
}


int runMoneyJ(std::ostream &out) {
    int total = 0;
    int pass = 0;
    int fail = 0;
    const auto check = [&](const std::string &name, bool ok,
                           const std::string &detail) {
        ++total;
        if (ok) {
            ++pass;
        } else {
            ++fail;
        }
        out << (ok ? "PASS" : "FAIL") << '\t' << name << '\t' << detail
            << '\n';
    };

    const std::filesystem::path work =
        std::filesystem::temp_directory_path() / "huixin-probe-money-j";
    std::filesystem::remove_all(work);
    const std::filesystem::path configHome = work / "config";
    const std::filesystem::path dataHome = work / "data";
    const std::filesystem::path cacheHome = work / "cache";
    std::filesystem::create_directories(configHome);
    std::filesystem::create_directories(dataHome);
    std::filesystem::create_directories(cacheHome);
    ::setenv("XDG_CONFIG_HOME", configHome.c_str(), 1);
    ::setenv("XDG_DATA_HOME", dataHome.c_str(), 1);
    ::setenv("XDG_CACHE_HOME", cacheHome.c_str(), 1);

    probe::ProbeEngine engine;
    probe::RawConfig raw;
    raw["Punctuation"] = "False";
    raw["Money"] = "False";
    engine.setConfig(raw);

    const auto press = [](probe::ProbeEngine &eng,
                          probe::ProbeInputContext &ctx,
                          huixin::KeySym sym) {
        const bool filtered = eng.keyEvent(ctx, sym);
        if (!filtered) {
            ctx.forwardKey(sym);
        }
        return filtered;
    };
    const auto type = [&](probe::ProbeInputContext &ctx,
                          const std::string &keys) {
        for (const char ch : keys) {
            press(engine, ctx,
                  static_cast<huixin::KeySym>(
                      static_cast<unsigned char>(ch)));
        }
    };
    const auto fresh = [](const std::string &surrounding) {
        probe::ProbeInputContext ctx;
        ctx.setSurroundingText(surrounding);
        return ctx;
    };
    const auto cands = [](probe::ProbeInputContext &ctx) {
        std::string out = "[";
        for (int i = 0; i < ctx.panel.size(); ++i) {
            if (i > 0) {
                out += ",";
            }
            out += ctx.panel.textAt(i);
        }
        out += "]";
        return out;
    };
    const auto trigger = [&](probe::ProbeInputContext &ctx) {
        type(ctx, "j");
        const bool filtered =
            press(engine, ctx, probe::kKeySlash);
        return filtered;
    };

    // 1. 数字直通：打 1231 立刻落到应用，无缓冲、无候选。
    {
        auto ctx = fresh("");
        type(ctx, "1231");
        const std::string forwarded = ctx.takeForwarded();
        const std::string committed = ctx.take();
        check("digits pass through",
              forwarded == "1231" && committed.empty() &&
                  ctx.panel.empty() && !ctx.state.moneyJActive &&
                  ctx.surrounding == "1231",
              "forwarded=" + forwarded + " committed=" + committed +
                  " surrounding=" + ctx.surrounding +
                  " panel=" + std::to_string(ctx.panel.size()));
    }

    // 2. 12.7 + j/ → 三条候选，preedit = j/。
    {
        auto ctx = fresh("12.7");
        const bool filtered = trigger(ctx);
        check("12.7 j/ shows three candidates",
              filtered && ctx.state.moneyJActive &&
                  ctx.panel.size() == 3 &&
                  ctx.panel.textAt(0) == "壹拾贰元柒角" &&
                  ctx.panel.textAt(1) == "¥12.70" &&
                  ctx.panel.textAt(2) == "人民币壹拾贰元柒角整" &&
                  ctx.panel.preedit() == "j/" &&
                  ctx.panel.labelAt(0) == "1" &&
                  ctx.panel.labelAt(1) == "2" &&
                  ctx.panel.labelAt(2) == "3" &&
                  ctx.takeForwarded().empty() && ctx.take().empty(),
              "candidates=" + cands(ctx) +
                  " preedit=" + ctx.panel.preedit() +
                  " filtered=" + std::to_string(filtered));
        const bool selected =
            press(engine, ctx, static_cast<huixin::KeySym>('1'));
        const std::string committed = ctx.take();
        check("candidate 1 commits upper",
              selected && committed == "壹拾贰元柒角" &&
                  ctx.panel.empty() && !ctx.state.moneyJActive &&
                  ctx.panel.preedit().empty() && !ctx.state.hasLastCommit &&
                  ctx.surrounding == "12.7壹拾贰元柒角",
              "commit=" + committed +
                  " surrounding=" + ctx.surrounding +
                  " preedit=" + ctx.panel.preedit() +
                  " hasLastCommit=" +
                  std::to_string(ctx.state.hasLastCommit));
    }

    // 3. 候选 2 / 候选 3。
    {
        auto ctx = fresh("12.7");
        trigger(ctx);
        press(engine, ctx, static_cast<huixin::KeySym>('2'));
        const std::string committed = ctx.take();
        check("candidate 2 commits decimal",
              committed == "¥12.70" && ctx.panel.empty() &&
                  !ctx.state.moneyJActive &&
                  ctx.surrounding == "12.7¥12.70",
              "commit=" + committed +
                  " surrounding=" + ctx.surrounding);
    }
    {
        auto ctx = fresh("12.7");
        trigger(ctx);
        press(engine, ctx, static_cast<huixin::KeySym>('3'));
        const std::string committed = ctx.take();
        check("candidate 3 commits rmb upper",
              committed == "人民币壹拾贰元柒角整" && ctx.panel.empty() &&
                  !ctx.state.moneyJActive,
              "commit=" + committed);
    }

    // 4. 整数与两位小数。
    {
        auto ctx = fresh("1234");
        trigger(ctx);
        check("1234 candidates",
              ctx.panel.size() == 3 &&
                  ctx.panel.textAt(0) == "壹仟贰佰叁拾肆元整" &&
                  ctx.panel.textAt(1) == "¥1234.00" &&
                  ctx.panel.textAt(2) == "人民币壹仟贰佰叁拾肆元整",
              "candidates=" + cands(ctx));
    }
    {
        auto ctx = fresh("1234.56");
        trigger(ctx);
        check("1234.56 candidates",
              ctx.panel.size() == 3 &&
                  ctx.panel.textAt(0) == "壹仟贰佰叁拾肆元伍角陆分" &&
                  ctx.panel.textAt(1) == "¥1234.56",
              "candidates=" + cands(ctx));
    }

    // 5. 前缀 ¥ / ￥ 也认。
    {
        auto ctx = fresh("¥12.7");
        trigger(ctx);
        check("yuan prefix accepted",
              ctx.panel.size() == 3 &&
                  ctx.panel.textAt(0) == "壹拾贰元柒角",
              "candidates=" + cands(ctx));
    }
    {
        auto ctx = fresh("￥1234");
        trigger(ctx);
        check("fullwidth yuan prefix accepted",
              ctx.panel.size() == 3 &&
                  ctx.panel.textAt(0) == "壹仟贰佰叁拾肆元整",
              "candidates=" + cands(ctx));
    }

    // 6. 尾部不是数字：不弹金额候选，/ 按普通输入给应用。
    {
        auto ctx = fresh("abc");
        const bool filtered = trigger(ctx);
        const std::string forwarded = ctx.takeForwarded();
        check("abc tail no candidates",
              !filtered && !ctx.state.moneyJActive &&
                  ctx.panel.preedit() != "j/" &&
                  forwarded == "/" && ctx.surrounding == "abc/",
              "filtered=" + std::to_string(filtered) +
                  " preedit=" + ctx.panel.preedit() +
                  " forwarded=" + forwarded +
                  " surrounding=" + ctx.surrounding);
    }

    // 7. surroundingText 不可用：不弹。
    {
        probe::ProbeInputContext ctx;
        const bool filtered = trigger(ctx);
        check("unavailable surrounding no candidates",
              !filtered && !ctx.state.moneyJActive &&
                  ctx.panel.preedit() != "j/",
              "filtered=" + std::to_string(filtered) +
                  " preedit=" + ctx.panel.preedit());
    }

    // 8. 数字超长（33 位）不弹。
    {
        auto ctx = fresh(std::string(33, '9'));
        const bool filtered = trigger(ctx);
        check("overlong tail no candidates",
              !filtered && !ctx.state.moneyJActive &&
                  ctx.panel.preedit() != "j/",
              "filtered=" + std::to_string(filtered) +
                  " preedit=" + ctx.panel.preedit());
    }

    // 9. Esc 退出：候选收起，preedit 清空。
    {
        auto ctx = fresh("12.7");
        trigger(ctx);
        const bool filtered = press(engine, ctx, probe::kKeyEscape);
        check("escape exits j/",
              filtered && !ctx.state.moneyJActive && ctx.panel.empty() &&
                  ctx.panel.preedit().empty() && ctx.take().empty(),
              "filtered=" + std::to_string(filtered) +
                  " preedit=" + ctx.panel.preedit());
    }

    // 10. 退格删 j/：先回拼音 j，再删空，第三次交还应用。
    {
        auto ctx = fresh("12.7");
        trigger(ctx);
        const bool first = press(engine, ctx, probe::kKeyBackSpace);
        const bool firstLeft = !ctx.state.moneyJActive;
        const std::string firstPreedit = ctx.panel.preedit();
        const bool second = press(engine, ctx, probe::kKeyBackSpace);
        const bool emptyPanel = ctx.panel.empty();
        const bool third = press(engine, ctx, probe::kKeyBackSpace);
        check("backspace steps out of j/",
              first && firstLeft && firstPreedit == "j" && second &&
                  emptyPanel && !third,
              "first_preedit=" + firstPreedit +
                  " empty=" + std::to_string(emptyPanel) +
                  " third_filtered=" + std::to_string(third));
    }

    // 11. 密码框不介入：不弹金额候选，/ 直通。
    {
        auto ctx = fresh("12.7");
        ctx.password = true;
        const bool filtered = trigger(ctx);
        const std::string forwarded = ctx.takeForwarded();
        check("password field skips money-j",
              !filtered && !ctx.state.moneyJActive &&
                  ctx.panel.preedit() != "j/" && forwarded == "/",
              "filtered=" + std::to_string(filtered) +
                  " preedit=" + ctx.panel.preedit() +
                  " forwarded=" + forwarded);
    }

    // 12. Money 配置打开也不影响：数字仍直通，j/ 仍可用。
    {
        probe::RawConfig on;
        on["Punctuation"] = "False";
        on["Money"] = "True";
        engine.setConfig(on);
        auto ctx = fresh("");
        type(ctx, "1231");
        const std::string forwarded = ctx.takeForwarded();
        check("money config on keeps digits direct",
              forwarded == "1231" && ctx.panel.empty() &&
                  !ctx.state.moneyJActive,
              "forwarded=" + forwarded +
                  " panel=" + std::to_string(ctx.panel.size()));
        auto ctx2 = fresh("1234.56");
        trigger(ctx2);
        check("money config on still triggers j/",
              ctx2.panel.size() == 3 &&
                  ctx2.panel.textAt(0) == "壹仟贰佰叁拾肆元伍角陆分",
              "candidates=" + cands(ctx2));
    }

    std::filesystem::remove_all(work);
    out << "total=" << total << " pass=" << pass << " fail=" << fail << '\n';
    return fail == 0 ? kExitOk : kExitFail;
}

} // namespace

int main(int argc, char **argv) {
    // 命令行输出要能直接比对，日志只留告警。
    huixin::platform::setLogLevel(huixin::platform::LogLevel::Error);
    Options opts;
    const int cliCode = runCli(argc, argv, std::cout, std::cerr, opts);
    if (!opts.run) {
        return cliCode;
    }
    if (opts.mode == "--calc") {
        return runCalc(std::cout);
    }
    if (opts.mode == "--money-j") {
        return runMoneyJ(std::cout);
    }

    // 词库/模型缺了什么都不用往下走。
    huixin::PinyinCore core(opts.dataDir);
    if (!core.available()) {
        std::cerr << "词库或语言模型不可用\n";
        return kExitUnavailable;
    }
    core.setupCorrection();

    if (opts.mode == "--keys") {
        return runKeys(core, opts.arg, opts.globalLookup, opts.weightsDir,
                       opts.prof, opts.fuzzy, opts.fuzzyDelay);
    }
    if (opts.mode == "--segments") {
        return runSegments(core, opts.segmentKeys, opts.segmentLimit);
    }
    if (opts.mode == "--cases") {
        return runCases(core, opts.arg);
    }
    return runDictLookup(core, opts.arg);
}
