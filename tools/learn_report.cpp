// huixin-learn-report：只读列出被提权的词。
// 条目走 GlobalLearner 的 listEntries() / listSuppressions()，本工具不打开、
// 不解析 weights.tsv，也不写盘、不建目录。
// 退出码：0 正常（含「没有学习数据」），2 用法错误，3 数据根读不了。

#include "learn_report.h"

#include <iostream>
#include <string>
#include <vector>

namespace {

constexpr int kExitOk = 0;
constexpr int kExitUsage = 2;
constexpr int kExitUnreadable = 3;

} // namespace

int main(int argc, char **argv) {
    for (int i = 1; i < argc; ++i) {
        if (std::string(argv[i]) == "--version") {
            std::cout << "huixin-learn-report " << HUIXIN_VERSION << '\n';
            return kExitOk;
        }
    }
    std::vector<std::string> args;
    args.reserve(static_cast<std::size_t>(argc));
    for (int i = 1; i < argc; ++i) {
        args.emplace_back(argv[i]);
    }
    huixin::learn_report::Options options;
    std::string error;
    switch (huixin::learn_report::parseArgs(args, options, error)) {
        case huixin::learn_report::ParseStatus::Help:
            std::cout << huixin::learn_report::helpText();
            return kExitOk;
        case huixin::learn_report::ParseStatus::Error:
            std::cerr << "huixin-learn-report: " << error << '\n';
            std::cerr << huixin::learn_report::helpText();
            return kExitUsage;
        case huixin::learn_report::ParseStatus::Ok:
            break;
    }

    const std::string root = huixin::learn_report::resolveDataRoot(options);
    const auto status = huixin::learn_report::inspect(root);
    if (status.kind == huixin::learn_report::DataStatus::Kind::Unreadable) {
        std::cerr << "huixin-learn-report: " << status.reason << '\n';
        return kExitUnreadable;
    }
    if (status.kind == huixin::learn_report::DataStatus::Kind::Missing) {
        // 没有数据不算错：不建目录、不写学习数据；JSON 给空两表，要 HTML 就写空报告。
        if (options.json) {
            huixin::learn_report::writeJson(std::cout, {}, {}, options);
            return kExitOk;
        }
        if (!options.html.empty()) {
            if (!huixin::learn_report::writeHtmlFile(options.html, {}, {},
                                                     options)) {
                std::cerr << "huixin-learn-report: 写不了报告: " << options.html
                          << '\n';
                return kExitUnreadable;
            }
            std::cout << "没有学习数据：" << status.path << '\n';
            return kExitOk;
        }
        std::cout << "没有学习数据：" << status.path << '\n';
        return kExitOk;
    }

    // 只读打开：enabled=true 让构造函数读盘；读路径不置脏，析构不会写回。
    huixin::LearnConfig config;
    config.enabled = true;
    config.dir = root;
    huixin::GlobalLearner learner(config);
    if (!learner.enabled()) {
        std::cerr << "huixin-learn-report: 读不了学习数据："
                  << learner.path() << '\n';
        return kExitUnreadable;
    }
    if (options.json) {
        const auto entries = learner.listEntries();
        const auto suppressions = learner.listSuppressions();
        huixin::learn_report::writeJson(std::cout, entries, suppressions,
                                        options);
        return kExitOk;
    }
    const auto rows = options.suppressed ? learner.listSuppressions()
                                         : learner.listEntries();
    const auto selected = huixin::learn_report::select(rows, options);
    if (!options.html.empty()) {
        // HTML 两节都要，不受 --suppressed 影响。
        const auto entries = learner.listEntries();
        const auto suppressions = learner.listSuppressions();
        if (!huixin::learn_report::writeHtmlFile(options.html, entries,
                                                 suppressions, options)) {
            std::cerr << "huixin-learn-report: 写不了报告: " << options.html
                      << '\n';
            return kExitUnreadable;
        }
        return kExitOk;
    }
    if (options.tsv) {
        huixin::learn_report::writeTsv(std::cout, selected);
    } else {
        huixin::learn_report::writeTable(std::cout, selected, options);
    }
    return kExitOk;
}
