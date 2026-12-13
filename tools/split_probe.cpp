// huixin-split-probe：撇号分词与跨形态复用的离线断言。
// 撇号早已是音节边界：ji'an / xi'an / chang'e 首选即目标词，撇号不上屏，
// 退格先删字符再删分隔符。本探针把这几条锁成回归，并验证本单的跨形态复用：
//   a. 学习键串归一：带分隔符的 pattern 存成无分隔符写法，两种写法都查得到；
//   b. 老格式（pattern 带 `'`）的权重文件读回时归一；
//   c. 真实 Engine：学过 `ji'an → 吉安` 后打 `jian`，吉安落前 2、无修正标记，
//      且第 1 条仍是解码原序的「见」。
// 学过的记录由 GlobalLearner::noteSelection 写入——与引擎取干净选择的入口相同；
// 选中第 1 条是默认，不产选择信号，所以探针直接调这一入口，再让真实 Engine 读盘。
// 全程临时 XDG 目录，不连通输入法、不碰用户配置。
// 末行 total=<n> pass=<n> fail=<n>。退出码：0 全过，1 有失败，3 词库不可用。

#include "core/global_learner.h"
#include "fcitx5/huixin.h"
#include "core/pinyin_core.h"
#include "core/session_rank.h"

#include <fcitx-utils/key.h>
#include <fcitx-utils/keysym.h>
#include <fcitx-utils/log.h>
#include <fcitx/candidatelist.h>
#include <fcitx/inputcontext.h>
#include <fcitx/inputcontextmanager.h>
#include <fcitx/inputmethodentry.h>
#include <fcitx/inputpanel.h>
#include <fcitx/instance.h>
#include <fcitx-config/rawconfig.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>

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

std::string firstOf(const huixin::PinyinSession &session) {
    const auto &candidates = session.candidates();
    return candidates.empty() ? std::string() : candidates.front().text;
}

long rankOf(const huixin::PinyinSession &session, const std::string &text) {
    const auto &candidates = session.candidates();
    for (std::size_t i = 0; i < candidates.size(); ++i) {
        if (candidates[i].text == text) {
            return static_cast<long>(i);
        }
    }
    return -1;
}

/// 探针自己的输入框，只记上屏文本。
class FakeInputContext final : public fcitx::InputContext {
public:
    explicit FakeInputContext(fcitx::InputContextManager &manager)
        : fcitx::InputContext(manager, "huixin-split-probe") {
        created();
    }
    ~FakeInputContext() override { destroy(); }

    const char *frontend() const override { return "probe"; }
    void commitStringImpl(const std::string &text) override {
        committed += text;
    }
    void deleteSurroundingTextImpl(int, unsigned int) override {}
    void forwardKeyImpl(const fcitx::ForwardKeyEvent &) override {}
    void updatePreeditImpl() override {}

    const std::string &committedText() const { return committed; }

private:
    std::string committed;
};

void press(huixin::Engine &engine, const fcitx::InputMethodEntry &entry,
           fcitx::InputContext &inputContext, FcitxKeySym sym) {
    fcitx::KeyEvent event(&inputContext, fcitx::Key(sym));
    engine.keyEvent(entry, event);
}

void typeWord(huixin::Engine &engine, const fcitx::InputMethodEntry &entry,
              fcitx::InputContext &inputContext, const std::string &letters) {
    for (const char letter : letters) {
        press(engine, entry, inputContext, static_cast<FcitxKeySym>(letter));
    }
}

huixin::State *stateOf(fcitx::InputContext &inputContext) {
    return static_cast<huixin::State *>(
        inputContext.property("huixinState"));
}

std::string panelText(fcitx::InputContext &inputContext, int index) {
    const auto list = inputContext.inputPanel().candidateList();
    if (!list || index < 0 || index >= list->size()) {
        return {};
    }
    return list->candidate(index).text().toString();
}

/// 写一份老格式权重文件：pattern 带撇号，读回时应当归一。
bool writeLegacyWeights(const std::filesystem::path &dir) {
    std::error_code ec;
    std::filesystem::create_directories(dir / "learning", ec);
    if (ec) {
        return false;
    }
    std::ofstream out(dir / "learning" / "weights.tsv");
    if (!out) {
        return false;
    }
    out << "ji'an\t吉安\t0.0500\t1\t1\t2026-12-10T11:00:00\t"
           "2026-12-10T11:00:00\tselect\t1\n";
    return static_cast<bool>(out);
}

} // namespace

int main() {
    // 输出要能直接比对，日志只留告警。
    fcitx::Log::setLogRule("default=3");

    // 全部 XDG 目录指向临时目录：不读也不写用户的配置、数据与缓存。
    const std::filesystem::path work =
        std::filesystem::temp_directory_path() / "huixin-split-probe";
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
    // 学习与日志只走本探针自己开的入口，环境变量不参与。
    ::unsetenv("HUIXIN_LEARN");
    ::unsetenv("HUIXIN_DUAL");
    ::unsetenv("HUIXIN_LOG");

    huixin::PinyinCore core;
    if (!core.available()) {
        std::fprintf(stderr, "词库或语言模型不可用\n");
        return 3;
    }

    // 1–4. 撇号分词的既有行为，原样锁成回归。
    {
        const std::pair<const char *, const char *> cases[] = {
            {"ji'an", "吉安"}, {"xi'an", "西安"},
            {"chang'e", "嫦娥"}, {"jian", "见"},
        };
        for (const auto &[keys, want] : cases) {
            huixin::PinyinSession session(core.ime(), &core.corrector());
            const bool typed = session.available() && session.type(keys);
            const std::string first = typed ? firstOf(session) : std::string();
            report(std::string("split: keys=") + keys + " first=" + first,
                   typed && first == want);
        }
    }

    // 5. 撇号不上屏：整段选完只是目标词，不带分隔符。
    {
        huixin::PinyinSession session(core.ime(), &core.corrector());
        std::string text;
        bool complete = false;
        const bool selected =
            session.available() && session.type("ji'an") &&
            session.select(0, text, &complete);
        const bool clean =
            text.find(huixin::kKeySeparator) == std::string::npos;
        report("split: apostrophe_not_committed out=" + text,
               selected && complete && clean && text == "吉安");
    }

    // 6. 退格先删字符再删分隔符。
    {
        huixin::PinyinSession session(core.ime(), &core.corrector());
        const bool typed = session.available() && session.type("ji'an");
        const bool erased = typed && session.backspace();
        const std::string buffer = erased ? session.keys() : std::string();
        report("split: bs_after_sep keys=ji'an bs=1 buffer=" + buffer,
               erased && buffer == "ji'a");
    }

    // 7. 归一：带分隔符写进去，两种写法都读得到。
    bool wrotePlain = false;
    {
        huixin::LearnConfig config;
        config.enabled = true;
        config.dir = (dataHome / "huixin").string();
        huixin::GlobalLearner seed(config);
        huixin::WeakSelection selection;
        selection.pattern = "ji'an";
        selection.target = "吉安";
        selection.session = 1;
        seed.noteSelection(selection);
        seed.flush();
        wrotePlain = seed.find("jian", "吉安").has_value() &&
                     seed.find("ji'an", "吉安").has_value();
    }
    // 老格式文件（pattern 带撇号）读回后同样按无分隔符写法命中。
    {
        const std::filesystem::path legacy = work / "legacy";
        huixin::LearnConfig config;
        config.enabled = false;
        config.dir = legacy.string();
        huixin::GlobalLearner reader(config);
        const bool reloaded = writeLegacyWeights(legacy) && reader.reload();
        wrotePlain = wrotePlain && reloaded &&
                     reader.find("jian", "吉安").has_value() &&
                     reader.find("ji'an", "吉安").has_value();
    }

    // 8. 真实会话路径：打过一次 ji'an 并从候选里选中（第 2 条，非默认），
    // 结算待定选择、入表；换新会话直接打 jian，目标要落前 2 且第 1 条不变。
    bool flowOk = false;
    {
        huixin::PinyinSession learn(core.ime(), &core.corrector());
        std::string chosen;
        bool complete = false;
        const bool selected =
            learn.available() && learn.type("ji'an") &&
            learn.select(1, chosen, &complete) && complete &&
            chosen == "积案";
        learn.tracker().settlePendingSelections(true);
        const auto clean = learn.tracker().takeCleanSelections();

        huixin::LearnConfig config;
        config.enabled = true;
        config.dir = (work / "flow").string();
        huixin::GlobalLearner learner(config);
        for (const auto &selection : clean) {
            huixin::WeakSelection weak;
            weak.pattern = selection.pattern;
            weak.target = selection.target;
            weak.session = selection.session;
            learner.noteSelection(weak);
        }
        learner.flush();

        learn.clear();
        huixin::PinyinSession replay(core.ime(), &core.corrector());
        replay.setGlobalLookup(
            [&learner](std::string_view pattern, std::string_view candidate) {
                const auto record = learner.find(std::string(pattern),
                                                 std::string(candidate));
                return record ? std::min(1.0, record->w) : 0.0;
            });
        replay.setGlobalTargets([&learner](std::string_view pattern) {
            return learner.targets(pattern);
        });
        replay.setGlobalPromotion(
            [&learner](std::string_view pattern, std::string_view candidate) {
                return learner.promotionLevel(std::string(pattern),
                                              std::string(candidate));
            });
        const bool typed = replay.available() && replay.type("jian");
        const long rank = typed ? rankOf(replay, "积案") : -1;
        flowOk = selected && !clean.empty() && typed && rank >= 0 &&
                 rank <= static_cast<long>(huixin::kLearnedInsertPosition) &&
                 firstOf(replay) == "见";
    }

    // 9–10. 真实 Engine：学习开，读上面写下的权重；打 jian 验证补候选。
    bool learnedOk = false;
    bool keepsFirst = false;
    {
        char arg0[] = "huixin-split-probe";
        char *argv[] = {arg0, nullptr};
        fcitx::Instance instance(1, argv);
        const fcitx::InputMethodEntry entry("huixin", "会心", "zh_CN", "huixin");

        huixin::Engine engine(&instance);
        fcitx::RawConfig raw;
        raw["Learning"] = "True";
        engine.setConfig(raw);

        FakeInputContext inputContext(instance.inputContextManager());
        typeWord(engine, entry, inputContext, "jian");

        huixin::State *state = stateOf(inputContext);
        const auto &candidates = state->session()->candidates();
        const std::string first = candidates.empty() ? std::string()
                                                     : candidates.front().text;
        const long rank = rankOf(*state->session(), "吉安");
        const bool plain =
            rank >= 0 &&
            !candidates[static_cast<std::size_t>(rank)].correction;
        learnedOk = wrotePlain && flowOk && rank >= 0 &&
                    rank <= static_cast<long>(huixin::kLearnedInsertPosition) &&
                    plain;
        keepsFirst = first == "见" && panelText(inputContext, 0) == "见";
        report("split: learned_plain keys=jian after_select=吉安 rank<=1",
               learnedOk);
        report("split: learned_plain_keeps_jian_0 contains=见", keepsFirst);

        // 11–14. 撇号原位显示、回车按 1 号候选上屏。
        for (const char *keys : {"jian'", "ji'an"}) {
            huixin::PinyinSession session(core.ime(), &core.corrector());
            const bool typed = session.available() && session.type(keys);
            const std::string preedit = typed ? session.preedit() : std::string();
            report(std::string("split: preedit keys=") + keys +
                       " preedit=" + preedit,
                   typed && preedit == keys);
        }
        {
            FakeInputContext splitContext(instance.inputContextManager());
            typeWord(engine, entry, splitContext, "jian");
            press(engine, entry, splitContext, FcitxKey_apostrophe);
            const std::string first = panelText(splitContext, 0);
            press(engine, entry, splitContext, FcitxKey_Return);
            const std::string committed = splitContext.committedText();
            report("split: enter keys=jian' first=" + first +
                       " committed=" + committed,
                   first == "见" && committed == "见");
        }
        {
            FakeInputContext plainContext(instance.inputContextManager());
            typeWord(engine, entry, plainContext, "nihao");
            press(engine, entry, plainContext, FcitxKey_Return);
            const std::string committed = plainContext.committedText();
            report("split: enter keys=nihao committed=" + committed,
                   committed == "nihao");
        }
    }

    // 8b. 学习权重表里出现过的键：缩写路径让位。同一份数据根，只多一条
    // `wrzs` 的学习记录，`segments()` 里就不该再出 `wu'r'z'shou`。
    {
        const std::filesystem::path learned = work / "learned-key";
        std::error_code ec;
        std::filesystem::create_directories(learned / "huixin" / "learning",
                                            ec);
        std::ofstream out(learned / "huixin" / "learning" / "weights.tsv");
        out << "wrzs\t无人值守\t1.0000\t1\t1\t2026-12-10T11:00:00\t"
               "2026-12-10T11:00:00\timport\t0\n";
        const bool wrote = !ec && static_cast<bool>(out);
        out.close();

        // 纠错器从 XDG 数据根读权重，换根再建（探针自己的临时目录）。
        ::setenv("XDG_DATA_HOME", learned.c_str(), 1);
        huixin::PinyinCore learnedCore;
        learnedCore.setupCorrection();
        ::setenv("XDG_DATA_HOME", dataHome.c_str(), 1);

        const auto variants = learnedCore.corrector().segments("wrzs", 8);
        bool hasAbbrev = false;
        for (const auto &variant : variants) {
            if (variant.keys == "wu'r'z'shou" ||
                variant.keys == "wu'r'zhi'shou") {
                hasAbbrev = true;
                break;
            }
        }
        report("split: learned_key skips_abbrev keys=wrzs count=" +
                   std::to_string(variants.size()),
               wrote && learnedCore.available() && !variants.empty() &&
                   !hasAbbrev);
    }

    std::filesystem::remove_all(work);
    const int passed = gTotal - gFailures;
    std::printf("total=%d pass=%d fail=%d\n", gTotal, passed, gFailures);
    return gFailures == 0 ? 0 : 1;
}
