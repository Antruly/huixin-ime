// huixin-key-probe：翻页到头与标点还原的引擎级断言。
// 起一个真实 Engine 与假输入框，只从 Engine::keyEvent 走：
//   翻到末页按 =、翻回首页按 -：键必须被吞掉，不上屏、不进 contextTail；
//   没有候选时同样两个键照常交给应用；
//   标点走「一次退格 → 全角一次 → 回半角」。
// 不连输入法、不碰用户配置：XDG 目录都指向临时目录。
// 逐条打印 PASS / FAIL，末行 total=<n> pass=<n> fail=<n>。
// 退出码：0 全过，1 有失败。

#include "../src/huixin.h"

#include <fcitx-utils/key.h>
#include <fcitx-utils/keysym.h>
#include <fcitx/candidatelist.h>
#include <fcitx/event.h>
#include <fcitx/inputcontext.h>
#include <fcitx/inputcontextmanager.h>
#include <fcitx/inputmethodentry.h>
#include <fcitx/inputpanel.h>
#include <fcitx/instance.h>
#include <fcitx-config/rawconfig.h>

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <string>

namespace {

int gTotal = 0;
int gFailures = 0;

void check(const char *name, bool ok, const std::string &detail) {
    ++gTotal;
    if (!ok) {
        ++gFailures;
    }
    std::printf("%s\t%s\t%s\n", ok ? "PASS" : "FAIL", name, detail.c_str());
}

std::string flag(bool value) { return value ? "1" : "0"; }

/// 探针自己的输入框，只记上屏文本。
class FakeInputContext final : public fcitx::InputContext {
public:
    explicit FakeInputContext(fcitx::InputContextManager &manager)
        : fcitx::InputContext(manager, "huixin-key-probe") {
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

    std::string take() {
        std::string out = std::move(committed);
        committed.clear();
        return out;
    }

private:
    std::string committed;
};

/// 一把按键：engine.keyEvent 之后返回事件是否被输入法吞下。
bool press(huixin::Engine &engine, const fcitx::InputMethodEntry &entry,
           fcitx::InputContext &inputContext, FcitxKeySym sym) {
    fcitx::KeyEvent event(&inputContext, fcitx::Key(sym));
    engine.keyEvent(entry, event);
    return event.filtered();
}

void typeWord(huixin::Engine &engine, const fcitx::InputMethodEntry &entry,
              fcitx::InputContext &inputContext, const std::string &letters) {
    for (const char letter : letters) {
        press(engine, entry, inputContext,
              static_cast<FcitxKeySym>(letter));
    }
}

/// 取消当前缓冲，保证每组从空串起。
void clearBuffer(huixin::Engine &engine,
                 const fcitx::InputMethodEntry &entry,
                 fcitx::InputContext &inputContext) {
    press(engine, entry, inputContext, FcitxKey_Escape);
}

huixin::State *stateOf(fcitx::InputContext &inputContext) {
    return static_cast<huixin::State *>(
        inputContext.property("huixinState"));
}

bool endsWith(const std::string &text, char tail) {
    return !text.empty() && text.back() == tail;
}

std::string candidateText(fcitx::InputContext &inputContext, int index) {
    const auto list = inputContext.inputPanel().candidateList();
    if (!list || index < 0 || index >= list->size()) {
        return {};
    }
    return list->candidate(index).text().toString();
}

fcitx::PageableCandidateList *pageable(fcitx::InputContext &inputContext) {
    const auto list = inputContext.inputPanel().candidateList();
    return list ? list->toPageable() : nullptr;
}

} // namespace

int main() {
    // 全部 XDG 目录指向临时目录，不读也不写用户的配置、数据与缓存。
    const std::filesystem::path work =
        std::filesystem::temp_directory_path() / "huixin-key-probe";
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

    char arg0[] = "huixin-key-probe";
    char *argv[] = {arg0, nullptr};
    fcitx::Instance instance(1, argv);
    const fcitx::InputMethodEntry entry("huixin", "会心", "zh_CN", "huixin");

    {
        huixin::Engine engine(&instance);
        FakeInputContext inputContext(instance.inputContextManager());

        fcitx::RawConfig raw;
        raw["PageSize"] = "5";
        raw["Punctuation"] = "True";
        raw["SmartPunctuation"] = "True";
        engine.setConfig(raw);

        // 1. 翻到末页，再按 =：吞键，不上屏，不写尾巴。
        clearBuffer(engine, entry, inputContext);
        typeWord(engine, entry, inputContext, "ni");
        int guard = 0;
        while (auto *list = pageable(inputContext)) {
            if (!list->hasNext() || ++guard > 40) {
                break;
            }
            press(engine, entry, inputContext, FcitxKey_equal);
        }
        huixin::State *state = stateOf(inputContext);
        auto *lastPage = pageable(inputContext);
        const bool atLast = lastPage && !lastPage->hasNext();
        const std::string before = candidateText(inputContext, 0);
        const bool filteredLast =
            press(engine, entry, inputContext, FcitxKey_equal);
        const std::string leakedLast = inputContext.take();
        const std::string tailAfter = state ? state->contextTail : "";
        check("paging at_last hasNext=0", atLast,
              "hasNext=" + flag(lastPage && lastPage->hasNext()));
        check("paging at_last equal filtered", filteredLast,
              "filtered=" + flag(filteredLast));
        check("paging at_last no leak",
              leakedLast.empty() && !endsWith(tailAfter, '='),
              "leak=" + leakedLast + " tail=" + tailAfter);
        check("paging at_last page unchanged",
              before == candidateText(inputContext, 0),
              "before=" + before + " after=" +
                  candidateText(inputContext, 0));

        // 2. 翻回首页，再按 -：同样吞键，尾巴不变。
        guard = 0;
        while (auto *list = pageable(inputContext)) {
            if (!list->hasPrev() || ++guard > 40) {
                break;
            }
            const bool moved = press(engine, entry, inputContext,
                                     FcitxKey_minus);
            if (!moved) {
                break;
            }
        }
        auto *firstPage = pageable(inputContext);
        const bool atFirst = firstPage && !firstPage->hasPrev();
        const std::string tailBeforeFirst = state ? state->contextTail : "";
        const bool filteredFirst =
            press(engine, entry, inputContext, FcitxKey_minus);
        const std::string leakedFirst = inputContext.take();
        const std::string tailAfterFirst = state ? state->contextTail : "";
        check("paging at_first hasPrev=0", atFirst,
              "hasPrev=" + flag(firstPage && firstPage->hasPrev()));
        check("paging at_first minus filtered", filteredFirst,
              "filtered=" + flag(filteredFirst));
        check("paging at_first no leak",
              leakedFirst.empty() && !endsWith(tailAfterFirst, '-'),
              "leak=" + leakedFirst + " tail=" + tailAfterFirst);
        check("paging at_first tail untouched",
              tailAfterFirst == tailBeforeFirst,
              "before=" + tailBeforeFirst + " after=" + tailAfterFirst);

        // 3. 没有候选列表时翻页键照常交给应用。
        clearBuffer(engine, entry, inputContext);
        state->contextTail.clear();
        const bool filteredIdle =
            press(engine, entry, inputContext, FcitxKey_equal);
        const std::string leakedIdle = inputContext.take();
        check("paging no-candidates equal passed",
              !filteredIdle && leakedIdle.empty() &&
                  endsWith(state->contextTail, '='),
              "filtered=" + flag(filteredIdle) + " leak=" + leakedIdle +
                  " tail=" + state->contextTail);

        // 4. 标点：一次退格只让下一次全角，再下一次回半角。
        state->contextTail.clear();
        state->restoreMarks.clear();
        state->punctPending = false;
        press(engine, entry, inputContext,
              static_cast<FcitxKeySym>('3'));
        const bool filteredFirstDot =
            press(engine, entry, inputContext, FcitxKey_period);
        const std::string firstDot = inputContext.take();
        const bool filteredBack =
            press(engine, entry, inputContext, FcitxKey_BackSpace);
        const std::string backOut = inputContext.take();
        press(engine, entry, inputContext, FcitxKey_period);
        const std::string restored = inputContext.take();
        // 换一行重新起句：尾巴又以数字结尾，这次该回到半角。
        press(engine, entry, inputContext, FcitxKey_Return);
        inputContext.take();
        press(engine, entry, inputContext,
              static_cast<FcitxKeySym>('3'));
        press(engine, entry, inputContext, FcitxKey_period);
        const std::string halfAgain = inputContext.take();
        check("punct first dot halfwidth",
              filteredFirstDot && firstDot == ".",
              "filtered=" + flag(filteredFirstDot) + " out=" + firstDot);
        check("punct backspace passed to app",
              !filteredBack && backOut.empty(),
              "filtered=" + flag(filteredBack) + " out=" + backOut);
        check("punct after delete fullwidth once", restored == "。",
              "out=" + restored);
        check("punct next dot back to halfwidth", halfAgain == ".",
              "out=" + halfAgain);

        // 5. 同场景连续两次「删掉 → 重打」：升到会话级，之后一直全角。
        state->contextTail.clear();
        state->restoreMarks.clear();
        state->punctPending = false;
        press(engine, entry, inputContext,
              static_cast<FcitxKeySym>('3'));
        press(engine, entry, inputContext, FcitxKey_period);
        inputContext.take();
        press(engine, entry, inputContext, FcitxKey_BackSpace);
        press(engine, entry, inputContext, FcitxKey_period);
        const std::string once = inputContext.take();
        // 删掉刚才那次全角：窗口内第二下，升到会话级。
        press(engine, entry, inputContext, FcitxKey_BackSpace);
        inputContext.take();
        press(engine, entry, inputContext, FcitxKey_Return);
        press(engine, entry, inputContext,
              static_cast<FcitxKeySym>('3'));
        press(engine, entry, inputContext, FcitxKey_period);
        const std::string session = inputContext.take();
        press(engine, entry, inputContext, FcitxKey_Return);
        press(engine, entry, inputContext,
              static_cast<FcitxKeySym>('3'));
        press(engine, entry, inputContext, FcitxKey_period);
        const std::string keep = inputContext.take();
        check("punct second delete upgrades to session",
              once == "。" && session == "。",
              "once=" + once + " session=" + session);
        check("punct session level keeps fullwidth", keep == "。",
              "out=" + keep);
    }
    // Engine 已析构：日志线程刷完并停掉。

    std::filesystem::remove_all(work);
    const int passed = gTotal - gFailures;
    std::printf("total=%d pass=%d fail=%d\n", gTotal, passed, gFailures);
    return gFailures == 0 ? 0 : 1;
}
