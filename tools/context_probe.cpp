// huixin-context-probe：上文重排的离线断言。
// 自建临时 ngram 夹具，不读用户真实数据。每行：
//   case: name=then-dal ctx=然后 keys=dal first=打了 ok=1
//   case: name=then-dl  ctx=然后 keys=dl  first=打了 ok=1
//   case: name=no-ctx    keys=dal first=大量 base=大量 ok=1
// 末行 total=<n> pass=<n> fail=<n>。
// 退出码：0 全过，1 有失败，3 词库不可用。

#include "../src/pinyin_core.h"
#include "../src/session_rank.h"

#include <fcitx-utils/log.h>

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

/// 写夹具：<root>/learning/ngram.tsv。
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
    // 「然后」后面接动词的概率远高于「大量」：打了 8，大量只有 1。
    out << "然后\t打了\t8\n";
    out << "然后\t打通\t4\n";
    out << "然后\t打算\t3\n";
    out << "然后\t大量\t1\n";
    // 另一个前文，防止夹具只有一个上下文时误判成通用规则。
    out << "大量\t的\t3\n";
    return static_cast<bool>(out);
}

/// 与引擎一致：上下文查询、预测补词与单字声母表都接上。
void wire(huixin::PinyinSession &session,
          const huixin::BigramModel *model,
          const huixin::InitialMasks *masks) {
    if (model) {
        session.setContextLookup(
            [model](std::string_view previous, std::string_view candidate) {
                return model->score(previous, candidate);
            });
        session.setContextPredict(
            [model](std::string_view previous) {
                return model->predict(previous, 6);
            });
    }
    session.setInitialMasks(masks);
}

bool checkCase(huixin::PinyinCore &core,
               const huixin::BigramModel *model, const std::string &name,
               const std::string &ctx, const std::string &keys,
               const std::string &expect) {
    huixin::PinyinSession session(core.ime(), &core.corrector());
    session.setLearningEnabled(true);
    wire(session, model, &core.initialMasks());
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

} // namespace

int main() {
    // 命令行输出要能直接比对，日志只留告警。
    fcitx::Log::setLogRule("default=3");

    // 夹具固定落在 build/ 下，不读也不碰用户数据目录。
    const std::filesystem::path root("build/context-fixture");
    if (!writeFixture(root)) {
        std::fprintf(stderr, "夹具写不进去: %s\n", root.string().c_str());
        return 3;
    }

    huixin::PinyinCore core(root.string());
    if (!core.available()) {
        std::fprintf(stderr, "词库或语言模型不可用\n");
        return 3;
    }
    core.setupCorrection();
    const huixin::BigramModel *model = core.bigram();
    if (!model) {
        std::fprintf(stderr, "夹具模型没加载上\n");
        return 3;
    }

    checkCase(core, model, "then-dal", "然后", "dal", "打了");
    checkCase(core, model, "then-dl", "然后", "dl", "打了");

    // 无上文：不接上下文钩子，必须回到语言模型的原始顺序。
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
        wire(session, model, &core.initialMasks());
        session.type("dal");
        const std::string first = firstText(session);
        report("name=no-ctx keys=dal first=" + first + " base=" + baseline,
               !first.empty() && first == baseline);
    }

    std::printf("total=%d pass=%d fail=%d\n", gTotal, gTotal - gFailures,
                gFailures);
    return gFailures == 0 ? 0 : 1;
}
