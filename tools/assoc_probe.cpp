// huixin-assoc-probe：联想的离线断言。
// 自建临时 ngram 夹具，不读用户真实数据；只走内存与固定前缀输出：
//   assoc: ctx=我们 count=3 first=的 ok=1
//   assoc: ctx=<无历史> count=0 ok=1
//   chain: ctx=我们 first=的 then=时候 ok=1
//   off: enabled=0 count=0 ok=1
// 末行 total=<n> pass=<n> fail=<n>。
// 退出码：0 全过，1 有失败，3 词库不可用。

#include "../src/config.h"
#include "../src/pinyin_core.h"
#include "../src/session_rank.h"

#include <fcitx/candidatelist.h>

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

int gTotal = 0;
int gFailures = 0;
bool report(const std::string &line, bool ok) {
    ++gTotal;
    if (!ok) {
        ++gFailures;
    }
    std::printf("%s ok=%d\n", line.c_str(), ok ? 1 : 0);
    return ok;
}

/// 联想开关与密码框的门。与引擎 startAssoc 同一条件，probe 直接断言。
bool assocAllowed(const huixin::HuixinConfig &config, bool loggable) {
    return config.Assoc.value() && loggable;
}

std::string joinCtx(std::string_view ctx) {
    return ctx.empty() ? std::string("<无历史>") : std::string(ctx);
}

const std::string &at(const std::vector<std::string> &words, std::size_t i) {
    static const std::string none = "<none>";
    return i < words.size() ? words[i] : none;
}

/// 最小候选：只用来让 CommonCandidateList 读回标签。
class AssocWord final : public fcitx::CandidateWord {
public:
    AssocWord(std::string text, std::string label)
        : fcitx::CandidateWord(fcitx::Text(std::move(text))) {
        setCustomLabel(fcitx::Text(std::move(label)));
    }

    void select(fcitx::InputContext *) const override {}
};

/// 写临时夹具：<root>/learning/ngram.tsv。返回 false 表示写不进去。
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
    // 前文<TAB>后词<TAB>次数。3 列是 unigram 前文。
    out << "# 前文\t后词\t次数\n";
    out << "我们\t的\t5\n";
    out << "我们\t在\t3\n";
    out << "我们\t已经\t2\n";
    out << "今天\t下午\t4\n";
    out << "今天\t晚上\t4\n";
    out << "的\t时候\t3\n";
    out << "天\t天气\t3\n";
    out << "多\t一\t2\n";
    out << "多\t二\t2\n";
    out << "多\t三\t2\n";
    out << "多\t四\t2\n";
    out << "多\t五\t2\n";
    out << "多\t六\t2\n";
    out << "少\t孤\t1\n";
    // 上屏「你好」之后不该再把「你好」当下一词推回来。
    out << "你好\t你好\t5\n";
    out << "你好\t世界\t3\n";
    return static_cast<bool>(out);
}

void runModel(const huixin::BigramModel *model) {
    const std::vector<huixin::SessionBigram> empty;
    const huixin::BigramModel emptyModel;

    // 1. 一个字查不到时退到两个字，结果按次数排，不足 2 次不出。
    {
        const auto words = huixin::suggestAssoc(model, empty, "我们");
        report("assoc: ctx=我们 count=" + std::to_string(words.size()) +
                   " first=" + at(words, 0),
               words.size() == 3 && at(words, 0) == "的");
    }

    // 2. 没有任何上下文就没有联想。
    {
        const auto words = huixin::suggestAssoc(model, empty, "");
        report(std::string("assoc: ctx=") + joinCtx("") +
                   " count=" + std::to_string(words.size()),
               words.empty());
    }
    {
        const auto words = huixin::suggestAssoc(model, empty, "无此上下文");
        report(std::string("assoc: ctx=") + joinCtx("无此上下文") +
                   " count=" + std::to_string(words.size()),
               words.empty());
    }

    // 3. 链式：选中「的」之后按「的」再查一次。
    {
        const auto first = huixin::suggestAssoc(model, empty, "我们");
        const std::string picked = at(first, 0);
        const auto next = huixin::suggestAssoc(model, empty, picked);
        report(std::string("chain: ctx=我们 first=") + picked +
                   " then=" + at(next, 0),
               picked == "的" && at(next, 0) == "时候");
    }

    // 4. 配置关掉时不出联想。
    {
        huixin::HuixinConfig off;
        off.Assoc.setValue(false);
        const bool enabled = assocAllowed(off, true);
        const auto words = enabled ? huixin::suggestAssoc(model, empty, "我们")
                                   : std::vector<std::string>();
        report(std::string("off: enabled=") + (enabled ? "1" : "0") +
                   " count=" + std::to_string(words.size()),
               !enabled && words.empty());
    }

    // 5. 一个字优先：天 能命中「今天」的前文，连同后词一起给出。
    {
        const auto words = huixin::suggestAssoc(model, empty, "今天");
        report("assoc: ctx=今天 count=" + std::to_string(words.size()) +
                   " first=" + at(words, 0),
               words.size() == 3 && at(words, 0) == "晚上");
    }

    // 6. 同分按最近使用优先：表中靠后的「晚上」排在「下午」前。
    {
        const auto words = huixin::suggestAssoc(model, empty, "今天");
        report("tie: ctx=今天 second=" + at(words, 1) +
                   " third=" + at(words, 2),
               at(words, 1) == "下午" && at(words, 2) == "天气");
    }

    // 7. 最多 3 条：宁可少也不要重复。
    {
        const auto words = huixin::suggestAssoc(model, empty, "多");
        report("limit: ctx=多 count=" + std::to_string(words.size()) +
                   " first=" + at(words, 0),
               words.size() <= huixin::kAssocLimit &&
                   words.size() == huixin::kAssocLimit &&
                   at(words, 0) == "六");
    }

    // 8. 去重：刚上屏的词与上次上屏的词都不再推。
    {
        const std::vector<std::string> exclude = {"你好"};
        const auto words =
            huixin::suggestAssoc(model, empty, "你好", huixin::kAssocLimit,
                                 exclude);
        std::size_t self = 0;
        for (const auto &word : words) {
            if (word == "你好") {
                ++self;
            }
        }
        report("nodup: ctx=你好 count=" + std::to_string(words.size()) +
                   " self=" + std::to_string(self),
               self == 0 && words.size() <= huixin::kAssocLimit);
    }

    // 9. 标记只拼在序号后，不并入候选文本；按 classic UI 的取法读回标签。
    {
        const std::vector<std::string> exclude = {"你好"};
        const auto words =
            huixin::suggestAssoc(model, empty, "你好", huixin::kAssocLimit,
                                 exclude);
        const std::string first = at(words, 0);
        // 与引擎一样放进 CommonCandidateList：有 custom label 用它的，
        // 否则用列表给的序号，正是 classic UI 的显示口径。
        fcitx::CommonCandidateList list;
        list.setPageSize(static_cast<int>(huixin::kAssocLimit));
        list.setSelectionKey({fcitx::Key(FcitxKey_1), fcitx::Key(FcitxKey_2),
                              fcitx::Key(FcitxKey_3)});
        for (std::size_t i = 0; i < words.size(); ++i) {
            list.append<AssocWord>(words[i],
                                   huixin::candidateLabel(i,
                                                          huixin::kAssocBadge));
        }
        std::string label;
        std::string candidate;
        if (!list.empty()) {
            const auto &word = list.candidate(0);
            label = word.hasCustomLabel() ? word.customLabel().toString()
                                          : list.label(0).toString();
            candidate = word.text().toString();
        }
        // 序号打头；去掉开头的数字就是标记部分。
        const std::size_t digits = label.find_first_not_of("0123456789");
        const std::string badge =
            digits == std::string::npos ? std::string() : label.substr(digits);
        const bool ok = !label.empty() && label.front() == '1' &&
                        badge == huixin::kAssocBadge &&
                        badge.find(candidate) == std::string::npos &&
                        candidate.find(badge) == std::string::npos;
        report("marker: first=" + first + " badge=" + badge, ok);
    }

    // 10. 只出现 1 次的不出。
    {
        const auto words = huixin::suggestAssoc(model, empty, "少");
        report("rare: ctx=少 count=" + std::to_string(words.size()),
               words.empty());
    }

    // 11. 会话内历史：本次上屏的搭配也进候选，次数按会话累计。
    {
        std::vector<huixin::SessionBigram> history;
        history.push_back({"我们", "好的", 1});
        history.push_back({"我们", "是的", 2});
        history.push_back({"我们", "好的", 3});
        history.push_back({"我们", "是的", 4});
        history.push_back({"我们", "是的", 5});
        const auto words = huixin::suggestAssoc(&emptyModel, history, "我们");
        report("session: ctx=我们 count=" + std::to_string(words.size()) +
                   " first=" + at(words, 0),
               words.size() == 2 && at(words, 0) == "是的");
    }

    // 12. 表为空、历史为空时联想关闭，不报错。
    {
        const auto words = huixin::suggestAssoc(&emptyModel, empty, "我们");
        report("empty: model=0 history=0 count=" +
                   std::to_string(words.size()),
               words.empty());
    }

    // 13. 配置开关，默认为关。
    {
        huixin::HuixinConfig config;
        report(std::string("assoc: config=default enabled=") +
                   (config.Assoc.value() ? "1" : "0"),
               !config.Assoc.value());
    }
}

} // namespace

int main() {
    // 夹具固定落在 build/ 下，不读也不碰用户数据目录。
    const std::filesystem::path root("build/assoc-fixture");
    if (!writeFixture(root)) {
        std::fprintf(stderr, "夹具写不进去: %s\n", root.string().c_str());
        return 3;
    }

    huixin::PinyinCore core(root.string());
    if (!core.available()) {
        std::printf("assoc: core unavailable\n");
        return 3;
    }
    const huixin::BigramModel *model = core.bigram();
    if (!model) {
        std::printf("assoc: fixture model missing\n");
        return 3;
    }

    runModel(model);

    std::printf("total=%d pass=%d fail=%d\n", gTotal, gTotal - gFailures,
                gFailures);
    return gFailures == 0 ? 0 : 1;
}
