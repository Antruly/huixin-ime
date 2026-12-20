// huixin-context-probe：上文重排的离线断言。
//   （无参数）      自建临时 ngram 夹具，不读用户真实数据。
//   --ngram <path>  直接读该文件当 ngram（user-ngram.tsv 原格式或导入产物）。
//   --dump=<dal,dl> 额外打印这些串的上文完整候选与逐项得分，算例用。
// 每行：case: name=then-dal ctx=然后 keys=dal first=打了 ok=1
// 末行 total=<n> pass=<n> fail=<n>。
// 退出码：0 全过，1 有失败，2 参数错，3 词库或 ngram 不可用。

#include "core/pinyin_core.h"
#include "core/session_rank.h"

#include "core/platform.h"

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace {

int gTotal = 0;
int gFailures = 0;

bool report(const std::string &line, bool ok) {
    ++gTotal;
    if (!ok) {
        ++gFailures;
    }
    std::printf("case: %s ok=%d\n", line.c_str(), ok ? 1 : 0);
    return ok;
}

std::string firstText(const huixin::PinyinSession &session) {
    const auto &candidates = session.candidates();
    return candidates.empty() ? std::string() : candidates.front().text;
}

std::string join(const std::string &ctx, const std::string &keys) {
    std::string out;
    if (!ctx.empty()) {
        out += "ctx=" + ctx + " ";
    }
    out += "keys=" + keys;
    return out;
}

/// 写夹具：<root>/learning/ngram.tsv。数量与真实数据同量级，
/// 「大量」也留在表里，确认不是靠删掉对手才赢。
bool writeFixture(const std::filesystem::path &root) {
    const auto learning = root / "learning";
    std::error_code ec;
    std::filesystem::remove_all(root, ec);
    std::filesystem::create_directories(learning, ec);
    if (ec) {
        return false;
    }
    std::ofstream out(learning / "ngram.tsv", std::ios::out | std::ios::trunc);
    if (!out) {
        return false;
    }
    out << "# 前文\t后词\t次数\n";
    // 与真实数据同形：「然后」的后词很多，最高是「还有」；
    // 「打」排在后面，「大量」根本不是「然后」的后词。
    out << "然后\t还有\t8\n";
    out << "然后\t帮\t4\n";
    out << "然后\t这个\t4\n";
    out << "然后\t打\t2\n";
    // 「打」再接「了」，让二阶链能把 `dal` / `dl` 接到「打了」。
    out << "打\t了\t2\n";
    out << "打\t字\t2\n";
    // 另一个前文，防止夹具只有一个上下文时误判成通用规则。
    out << "大量\t的\t3\n";
    return static_cast<bool>(out);
}

/// 与引擎一致：上下文查询、补词、单字读音表与词形表都接上。
void wire(huixin::PinyinSession &session,
          const huixin::BigramModel *model,
          const huixin::PinyinCore &core,
          bool withPredict = true) {
    if (model) {
        session.setContextLookup(
            [model](std::string_view previous, std::string_view candidate) {
                return model->score(previous, candidate);
            });
        if (withPredict) {
            session.setContextPredict(
                [model](std::string_view previous) {
                    return model->successors(previous);
                });
        }
    }
    session.setCharPinyin(&core.charPinyin());
    session.setWordIndex(&core.wordIndex());
    session.setAbbrevIndex(&core.abbrevIndex());
}

bool checkCase(huixin::PinyinCore &core,
               const huixin::BigramModel *model, const std::string &name,
               const std::string &ctx, const std::string &keys,
               const std::string &expect) {
    huixin::PinyinSession session(core.ime(), &core.corrector());
    session.setLearningEnabled(true);
    wire(session, model, core);
    if (!ctx.empty()) {
        // 与真实上屏一样写进 tracker：lastCommittedText 只在整段上屏后更新。
        session.tracker().noteCommit(ctx, "ranhou",
                                     huixin::SourceKind::Full);
    }
    if (!session.type(keys)) {
        report("name=" + name + " " + join(ctx, keys) + " first=<无法输入>",
               false);
        return false;
    }
    const std::string first = firstText(session);
    const bool ok = first == expect;
    report("name=" + name + " " + join(ctx, keys) + " first=" + first, ok);
    return ok;
}

/// 列出首条与 target 的逐项得分，文档里的算例直接用这里打印的数字。
void printRow(const huixin::PinyinSession &session, const std::string &target) {
    const auto &candidates = session.candidates();
    const auto &scores = session.rankScores();
    for (std::size_t i = 0; i < candidates.size(); ++i) {
        if (i >= scores.size()) {
            break;
        }
        if (candidates[i].text != target && i != 0) {
            continue;
        }
        const auto &row = scores[i];
        std::printf("row: rank=%zu text=%s base=%.4f source=%.4f "
                    "session=%.4f global=%.4f context=%.4f score=%.4f "
                    "baseIdx=%zu\n",
                    i, candidates[i].text.c_str(), row.base, row.source,
                    row.session, row.global, row.context, row.score,
                    row.baseIndex);
    }
}

/// 全列表逐条打印，算例要看清目标与对手各自落在哪一名。
void dumpAll(const huixin::PinyinSession &session, const std::string &keys) {
    const auto &candidates = session.candidates();
    const auto &scores = session.rankScores();
    std::printf("dump: keys=%s count=%zu\n", keys.c_str(), candidates.size());
    for (std::size_t i = 0; i < candidates.size(); ++i) {
        if (i >= scores.size()) {
            break;
        }
        const auto &row = scores[i];
        std::printf("dump: rank=%zu text=%s base=%.4f source=%.4f "
                    "session=%.4f global=%.4f context=%.4f score=%.4f "
                    "baseIdx=%zu\n",
                    i, candidates[i].text.c_str(), row.base, row.source,
                    row.session, row.global, row.context, row.score,
                    row.baseIndex);
    }
}

} // namespace

int main(int argc, char **argv) {
    // 命令行输出要能直接比对，日志只留告警。
    huixin::platform::setLogLevel(huixin::platform::LogLevel::Error);

    std::string ngramPath;
    std::vector<std::string> dumpKeys;
    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        if (arg == "--ngram" && i + 1 < argc) {
            ngramPath = argv[++i];
        } else if (arg.rfind("--ngram=", 0) == 0) {
            ngramPath = arg.substr(std::string("--ngram=").size());
        } else if (arg.rfind("--dump=", 0) == 0) {
            std::string list = arg.substr(std::string("--dump=").size());
            std::string::size_type start = 0;
            for (;;) {
                const auto comma = list.find(',', start);
                const std::string item = list.substr(start, comma - start);
                if (!item.empty()) {
                    dumpKeys.push_back(item);
                }
                if (comma == std::string::npos) {
                    break;
                }
                start = comma + 1;
            }
        } else {
            std::fprintf(stderr, "用法: huixin-context-probe [--ngram <path>]"
                                 " [--dump=<串,串>]\n");
            return 2;
        }
    }
    if (argc > 1 && ngramPath.empty() && dumpKeys.empty()) {
        std::fprintf(stderr, "用法: huixin-context-probe [--ngram <path>]"
                             " [--dump=<串,串>]\n");
        return 2;
    }

    // 真实 ngram 也拷进 build/ 下的临时根，不读也不碰用户数据目录。
    // 夹具固定落在 build/ 下。
    const std::filesystem::path root("build/context-fixture");
    const std::filesystem::path learning = root / "learning";
    std::error_code ec;
    std::filesystem::remove_all(root, ec);
    std::filesystem::create_directories(learning, ec);
    if (ec) {
        std::fprintf(stderr, "夹具目录建不出来: %s\n", root.string().c_str());
        return 3;
    }
    const std::filesystem::path target = learning / "ngram.tsv";
    if (ngramPath.empty()) {
        if (!writeFixture(root)) {
            std::fprintf(stderr, "夹具写不进去: %s\n", target.string().c_str());
            return 3;
        }
        std::printf("ngram=自造夹具\n");
    } else {
        if (!std::filesystem::is_regular_file(ngramPath, ec) || ec) {
            std::fprintf(stderr, "读不到 ngram: %s\n", ngramPath.c_str());
            return 3;
        }
        std::filesystem::copy_file(ngramPath, target,
                                   std::filesystem::copy_options::overwrite_existing,
                                   ec);
        if (ec) {
            std::fprintf(stderr, "ngram 拷不进临时根: %s\n",
                         ngramPath.c_str());
            return 3;
        }
        std::printf("ngram=%s\n", ngramPath.c_str());
    }

    huixin::PinyinCore core(root.string());
    if (!core.available()) {
        std::fprintf(stderr, "词库或语言模型不可用\n");
        return 3;
    }
    core.setupCorrection();
    const huixin::BigramModel *model = core.bigram();
    if (!model) {
        std::fprintf(stderr, "ngram 没加载上\n");
        return 3;
    }
    std::printf("ngram_rows=%zu\n", model->size());

    checkCase(core, model, "then-dal", "然后", "dal", "打了");
    checkCase(core, model, "then-dl", "然后", "dl", "打了");
    // 合法全拼：只有整串吃完按键的候选才拿上下文分，「打」吃不下 `le`。
    checkCase(core, model, "then-dale", "然后", "dale", "打了");

    // 逐项算例：上下文接上后的首条与目标的得分明细。
    // 先接全部钩子跑一遍（生产路径），再只接打分、不接补词跑一遍，
    // 分清「候选原本就在」与「补词补进来」两条来源。
    // 每块先打一行标签，文档里的算例直接对得上号。
    std::printf("trace: name=then-dal-full ctx=然后 keys=dal\n");
    {
        huixin::PinyinSession session(core.ime(), &core.corrector());
        session.setLearningEnabled(true);
        wire(session, model, core);
        session.tracker().noteCommit("然后", "ranhou",
                                     huixin::SourceKind::Full);
        session.type("dal");
        printRow(session, "打了");
    }
    std::printf("trace: name=then-dl-full ctx=然后 keys=dl\n");
    {
        huixin::PinyinSession session(core.ime(), &core.corrector());
        session.setLearningEnabled(true);
        wire(session, model, core);
        session.tracker().noteCommit("然后", "ranhou",
                                     huixin::SourceKind::Full);
        session.type("dl");
        printRow(session, "打了");
    }
    std::printf("trace: name=then-dal-noinject ctx=然后 keys=dal\n");
    {
        huixin::PinyinSession session(core.ime(), &core.corrector());
        session.setLearningEnabled(true);
        wire(session, model, core, /*withPredict=*/false);
        session.tracker().noteCommit("然后", "ranhou",
                                     huixin::SourceKind::Full);
        session.type("dal");
        printRow(session, "打了");
    }

    // --dump：整个列表逐条打印，含上文的同一会话里跑一遍。
    for (const auto &keys : dumpKeys) {
        huixin::PinyinSession session(core.ime(), &core.corrector());
        session.setLearningEnabled(true);
        wire(session, model, core);
        session.tracker().noteCommit("然后", "ranhou",
                                     huixin::SourceKind::Full);
        if (!session.type(keys)) {
            std::printf("dump: keys=%s 无法输入\n", keys.c_str());
            continue;
        }
        dumpAll(session, keys);
    }

    // 无上文：不接任何钩子，必须回到语言模型的原始顺序。
    std::string baseline;
    {
        huixin::PinyinSession bare(core.ime(), &core.corrector());
        bare.setLearningEnabled(true);
        bare.type("dal");
        baseline = firstText(bare);
    }
    {
        huixin::PinyinSession session(core.ime(), &core.corrector());
        session.setLearningEnabled(true);
        wire(session, model, core);
        session.type("dal");
        const std::string first = firstText(session);
        report("name=no-ctx keys=dal first=" + first + " base=" + baseline,
               !first.empty() && first == baseline);
    }

    std::printf("total=%d pass=%d fail=%d\n", gTotal, gTotal - gFailures,
                gFailures);
    return gFailures == 0 ? 0 : 1;
}
