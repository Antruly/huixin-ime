// huixin-probe：命令行验收工具。
//   --keys <串>            打印该串的候选
//   --segments <串>        打印容错切分的前 limit 条切法
//   --cases <tsv>          批量跑 repair / baseline 用例
//   --dict-lookup <词,...> 只读查词库成员，一个词一行
// 退出码：0 全过，1 有用例失败，3 词库或语言模型不可用。

#include "core/correction.h"
#include "core/global_learner.h"
#include "core/pinyin_core.h"

#include <fcitx-utils/log.h>

#include <algorithm>
#include <cstddef>
#include <exception>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace {

constexpr int kExitOk = 0;
constexpr int kExitFail = 1;
constexpr int kExitUnavailable = 3;

void printCandidates(const std::vector<huixin::Candidate> &candidates) {
    for (std::size_t i = 0; i < candidates.size(); ++i) {
        const auto &candidate = candidates[i];
        std::cout << i << '\t' << candidate.text
                  << "\tcorrection=" << (candidate.correction ? "true" : "false")
                  << "\trule=" << (candidate.rule.empty() ? "-" : candidate.rule)
                  << "\tsource=" << candidate.source << '\n';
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

int runKeys(huixin::PinyinCore &core, const std::string &keys,
            bool globalLookup, const std::string &weightsDir,
            const std::string &prof) {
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
    if (learner) {
        // 真机会话还会挂字音表和词形表，这里一并接上。
        session->setLearningEnabled(true);
        session->setCharPinyin(&core.charPinyin());
        session->setWordIndex(&core.wordIndex());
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
    printCandidates(session->candidates());
    return kExitOk;
}

int runSegments(huixin::PinyinCore &core, const std::string &arg) {
    // 串[:limit]，不写 limit 时按引擎主路径的 8 条。
    std::string keys = arg;
    std::size_t limit = 8;
    const auto colon = arg.rfind(':');
    if (colon != std::string::npos) {
        keys = arg.substr(0, colon);
        try {
            limit = static_cast<std::size_t>(std::stoul(arg.substr(colon + 1)));
        } catch (const std::exception &) {
            std::cerr << "切法数不是数字: " << arg.substr(colon + 1) << '\n';
            return kExitFail;
        }
    }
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

void usage() {
    std::cerr << "用法: huixin-probe --keys <串> | --segments <串>[:切法数]"
                 " | --cases <tsv> | --dict-lookup <词>[,<词>...]\n"
                 "  --global-lookup  挂一个恒返回 0 的全局权重钩子，"
                 "复现插件的会话条件（只对 --keys 生效）\n"
                 "  --weights-table <dir>  读 <dir>/learning/weights.tsv 作真权重表，"
                 "替代 0 钩子（只对 --keys 生效；与 --global-lookup 同给时以本开关为准）\n"
                 "  --data-dir <dir> 用 <dir> 作 PinyinCore 的数据根（缺省用默认数据目录）\n"
                 "  --prof <cml>     挂专业词库包：c 编程、m 医学、l 法律，"
                 "可组合（只对 --keys 生效）\n";
}

} // namespace

int main(int argc, char **argv) {
    // 命令行输出要能直接比对，日志只留告警。
    fcitx::Log::setLogRule("default=3");
    std::vector<std::string> args;
    bool globalLookup = false;
    std::string weightsDir;
    std::string dataDir;
    std::string prof;
    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        if (arg == "--global-lookup") {
            globalLookup = true;
            continue;
        }
        if (arg == "--weights-table" && i + 1 < argc) {
            weightsDir = argv[++i];
            continue;
        }
        if (arg.rfind("--weights-table=", 0) == 0) {
            weightsDir = arg.substr(16);
            continue;
        }
        if (arg == "--data-dir") {
            if (i + 1 >= argc || std::string(argv[i + 1]).empty()) {
                usage();
                return kExitFail;
            }
            dataDir = argv[++i];
            continue;
        }
        if (arg.rfind("--data-dir=", 0) == 0) {
            dataDir = arg.substr(11);
            if (dataDir.empty()) {
                usage();
                return kExitFail;
            }
            continue;
        }
        if (arg == "--prof" && i + 1 < argc) {
            prof = argv[++i];
            continue;
        }
        args.push_back(arg);
    }
    if (args.size() != 2) {
        usage();
        return kExitFail;
    }
    const std::string mode = args[0];
    if (mode != "--keys" && mode != "--segments" && mode != "--cases" &&
        mode != "--dict-lookup") {
        usage();
        return kExitFail;
    }

    if (!dataDir.empty()) {
        std::error_code ec;
        const bool exists = std::filesystem::exists(dataDir, ec);
        const bool directory = !ec && std::filesystem::is_directory(dataDir, ec);
        if (ec || !exists || !directory) {
            std::cerr << "数据目录不存在: " << dataDir << '\n';
            return kExitFail;
        }
    }

    // 词库/模型缺了什么都不用往下走。
    huixin::PinyinCore core(dataDir);
    if (!core.available()) {
        std::cerr << "词库或语言模型不可用\n";
        return kExitUnavailable;
    }
    core.setupCorrection();

    const std::string arg = args[1];
    if (mode == "--keys") {
        return runKeys(core, arg, globalLookup, weightsDir, prof);
    }
    if (!prof.empty()) {
        std::cerr << "--prof 只对 --keys 生效\n";
        return kExitFail;
    }
    if (!weightsDir.empty()) {
        std::cerr << "--weights-table 只对 --keys 生效\n";
        return kExitFail;
    }
    if (globalLookup) {
        std::cerr << "--global-lookup 只对 --keys 生效\n";
        return kExitFail;
    }
    if (mode == "--segments") {
        return runSegments(core, arg);
    }
    if (mode == "--cases") {
        return runCases(core, arg);
    }
    return runDictLookup(core, arg);
}
