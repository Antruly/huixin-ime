// huixin-import：把关输入法的本机选择史导成会心的权重表。
//   --from <dir>     源 learning 目录（只读）
//   --to <root>      数据根目录，产物写 <root>/learning/weights.tsv
//   --data-dir <dir> 与 --to 同义，--to 优先
//   --replace        覆盖已有 weights.tsv；默认跳过
//   --json           汇总打成单行 JSON；不带则输出文本行
// 只打印计数，不打印学到的内容。不联网。

#include "import_core.h"

#include <iostream>
#include <string>

namespace {

struct Options {
    std::string from;
    std::string to;
    std::string dataDir;
    bool replace = false;
    bool json = false;
};

void printUsage() {
    std::cerr << "用法: huixin-import --from <dir> [--to <root>] [--data-dir <dir>] [--replace] [--json]\n"
              << "  --version        打版本号\n"
              << "  --data-dir <dir> 与 --to 同义，--to 优先\n"
              << "  --json           汇总打成单行 JSON；不带则输出文本行\n";
}

} // namespace

int main(int argc, char **argv) {
    for (int i = 1; i < argc; ++i) {
        if (std::string(argv[i]) == "--version") {
            std::cout << "huixin-import " << HUIXIN_VERSION << '\n';
            return 0;
        }
    }
    Options options;
    for (int i = 1; i < argc; ++i) {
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
                printUsage();
                return 2;
            }
        } else if (arg.rfind("--from=", 0) == 0) {
            options.from = arg.substr(7);
        } else if (arg == "--to") {
            if (!value(options.to)) {
                printUsage();
                return 2;
            }
        } else if (arg.rfind("--to=", 0) == 0) {
            options.to = arg.substr(5);
        } else if (arg == "--data-dir") {
            if (!value(options.dataDir) || options.dataDir.empty()) {
                printUsage();
                return 2;
            }
        } else if (arg.rfind("--data-dir=", 0) == 0) {
            options.dataDir = arg.substr(11);
            if (options.dataDir.empty()) {
                printUsage();
                return 2;
            }
        } else if (arg == "--replace") {
            options.replace = true;
        } else if (arg == "--json") {
            options.json = true;
        } else if (arg == "--help" || arg == "-h") {
            printUsage();
            return 0;
        } else {
            std::cerr << "未知参数: " << arg << '\n';
            printUsage();
            return 2;
        }
    }
    if (options.from.empty()) {
        printUsage();
        return 2;
    }
    if (options.to.empty() && !options.dataDir.empty()) {
        options.to = options.dataDir;
    }
    if (options.to.empty()) {
        options.to = huixin::importer::defaultDataHome();
    }
    if (options.to.empty()) {
        std::cerr << "找不到数据目录：给 --to\n";
        return 2;
    }

    huixin::importer::ImportOptions import;
    import.from = options.from;
    import.to = options.to;
    import.replace = options.replace;
    huixin::importer::ImportResult result;
    std::string error;
    if (!huixin::importer::runImport(import, result, error)) {
        std::cerr << error << '\n';
        return 2;
    }

    const std::size_t weights = result.wroteWeights ? result.words : 0;
    const std::size_t weightsSkipped = result.wroteWeights ? 0 : result.words;
    const std::size_t ngram = result.wroteNgram ? result.ngram : 0;
    if (options.json) {
        std::cout << "{\"weights\":" << weights
                  << ",\"weights_skipped\":" << weightsSkipped
                  << ",\"bad_lines\":" << result.badLines
                  << ",\"ngram\":" << ngram
                  << ",\"ngram_bad_lines\":" << result.ngramBadLines << "}\n";
    } else {
        std::cout << "weights=" << weights
                  << " weights_skipped=" << weightsSkipped
                  << " bad_lines=" << result.badLines
                  << " ngram=" << ngram
                  << " ngram_bad_lines=" << result.ngramBadLines << '\n';
    }
    if (!result.wroteWeights && result.words > 0) {
        std::cerr << "已有产物未覆盖；加 --replace 重写\n";
    }
    return 0;
}
