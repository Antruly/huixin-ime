// huixin-money-key-probe：起真实 Engine，验证数字金额通道的按键行为。
//   空缓冲时数字进缓冲、候选窗只挂一条大写；
//   1 上屏大写；Backspace 退缓冲；Esc / 字母先收窗再把键交给应用；
//   组句进行中数字键仍归候选，不进金额通道。
// 不连输入法、不碰用户配置：XDG 目录都指向临时目录。
// 逐条打印 PASS / FAIL，末行 total=<n> pass=<n> fail=<n>。
// 退出码：0 全过，1 有失败。

#include "fcitx5/huixin.h"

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

class FakeInputContext final : public fcitx::InputContext {
public:
    explicit FakeInputContext(fcitx::InputContextManager &manager)
        : fcitx::InputContext(manager, "huixin-money-key-probe") {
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

bool press(huixin::Engine &engine, const fcitx::InputMethodEntry &entry,
           fcitx::InputContext &inputContext, FcitxKeySym sym) {
    fcitx::KeyEvent event(&inputContext, fcitx::Key(sym));
    engine.keyEvent(entry, event);
    return event.filtered();
}

bool typeKeys(huixin::Engine &engine, const fcitx::InputMethodEntry &entry,
              fcitx::InputContext &inputContext, const std::string &keys) {
    for (const char c : keys) {
        const FcitxKeySym sym = c == '.'
                                    ? FcitxKey_period
                                    : static_cast<FcitxKeySym>(c);
        press(engine, entry, inputContext, sym);
    }
    return true;
}

std::string candidateText(fcitx::InputContext &inputContext, int index) {
    const auto list = inputContext.inputPanel().candidateList();
    if (!list || index < 0 || index >= list->size()) {
        return {};
    }
    return list->candidate(index).text().toString();
}

} // namespace

int main() {
    const std::filesystem::path work =
        std::filesystem::temp_directory_path() / "huixin-money-key-probe";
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

    char arg0[] = "huixin-money-key-probe";
    char *argv[] = {arg0, nullptr};
    fcitx::Instance instance(1, argv);
    const fcitx::InputMethodEntry entry("huixin", "会心", "zh_CN", "huixin");

    {
        huixin::Engine engine(&instance);
        FakeInputContext inputContext(instance.inputContextManager());

        // 1. 空缓冲敲数字：候选窗只挂一条大写，序号 1。
        {
            typeKeys(engine, entry, inputContext, "1234");
            const auto list = inputContext.inputPanel().candidateList();
            const std::string first = candidateText(inputContext, 0);
            check("money candidate appears",
                  list && list->size() == 1 &&
                      first == "壹仟贰佰叁拾肆元整",
                  "size=" + std::to_string(list ? list->size() : -1) +
                      " first=" + first);
        }

        // 2. 没按 1 就不上屏。
        check("no auto commit", inputContext.take().empty(), "before press 1");

        // 3. 按 1 上屏大写。
        {
            const bool filtered = press(engine, entry, inputContext, FcitxKey_1);
            const std::string out = inputContext.take();
            check("press 1 commits upper",
                  filtered && out == "壹仟贰佰叁拾肆元整",
                  "out=" + out + " filtered=" + std::to_string(filtered));
        }
        // 上屏后缓冲清空、候选收起。
        {
            const auto list = inputContext.inputPanel().candidateList();
            check("committed closes window", !list || list->empty(),
                  "size=" + std::to_string(list ? list->size() : -1));
        }

        // 4. 小数点与角分。
        {
            typeKeys(engine, entry, inputContext, "1234.56");
            const std::string first = candidateText(inputContext, 0);
            check("money with fraction",
                  first == "壹仟贰佰叁拾肆元伍角陆分", "first=" + first);
            press(engine, entry, inputContext, FcitxKey_1);
            const std::string out = inputContext.take();
            check("fraction commits", out == "壹仟贰佰叁拾肆元伍角陆分",
                  "out=" + out);
        }

        // 5. Backspace 退缓冲，删空即收窗。
        {
            typeKeys(engine, entry, inputContext, "1234");
            press(engine, entry, inputContext, FcitxKey_BackSpace);
            const std::string first = candidateText(inputContext, 0);
            check("backspace trims buffer", first == "壹佰贰拾叁元整",
                  "first=" + first);
            press(engine, entry, inputContext, FcitxKey_BackSpace);
            press(engine, entry, inputContext, FcitxKey_BackSpace);
            press(engine, entry, inputContext, FcitxKey_BackSpace);
            check("backspace to empty closes",
                  inputContext.inputPanel().candidateList() == nullptr ||
                      inputContext.inputPanel().candidateList()->empty(),
                  "buffer emptied");
            check("backspace never commits digits", inputContext.take().empty(),
                  "nothing committed");
        }

        // 6. Esc 收窗，缓冲里的数字原样交给应用。
        {
            typeKeys(engine, entry, inputContext, "99");
            const bool filtered = press(engine, entry, inputContext,
                                        FcitxKey_Escape);
            const std::string out = inputContext.take();
            check("escape flushes raw", out == "99" &&
                                            !filtered,
                  "out=" + out + " filtered=" + std::to_string(filtered));
        }

        // 7. 字母键先收窗再把键交给应用。
        {
            typeKeys(engine, entry, inputContext, "55");
            press(engine, entry, inputContext, FcitxKey_a);
            const std::string out = inputContext.take();
            check("letter flushes raw", out == "55", "out=" + out);
            // 字母本身走拼音缓冲，Esc 收掉。
            press(engine, entry, inputContext, FcitxKey_Escape);
            inputContext.take();
        }

        // 8. 组句进行中数字键仍归候选，不进金额通道。
        {
            typeKeys(engine, entry, inputContext, "nihao");
            press(engine, entry, inputContext, FcitxKey_2);
            const std::string out = inputContext.take();
            check("composing digit selects", !out.empty(),
                  "out=" + out);
            press(engine, entry, inputContext, FcitxKey_Escape);
            inputContext.take();
        }

        // 9. 第二个小数点不入缓冲，键被吞下后继续收数字：
        //    1.2.3 的缓冲实际是 1.23。
        {
            typeKeys(engine, entry, inputContext, "1.2.3");
            const std::string first = candidateText(inputContext, 0);
            check("second dot ignored", first == "壹元贰角叁分",
                  "first=" + first);
            press(engine, entry, inputContext, FcitxKey_Escape);
            inputContext.take();
        }

        // 10. 全零仍出「零元整」这一条。
        {
            typeKeys(engine, entry, inputContext, "0");
            const std::string first = candidateText(inputContext, 0);
            check("zero shows candidate", first == "零元整", "first=" + first);
            press(engine, entry, inputContext, FcitxKey_Escape);
            inputContext.take();
        }

        // 11. 开头的 `.` 不归金额通道，仍按中文标点判定；只有先有数字，
        //     后面的 `.` 才进金额缓冲。`.5` 因此是「。」+「伍元整」。
        {
            typeKeys(engine, entry, inputContext, ".5");
            const std::string out = inputContext.take();
            const std::string first = candidateText(inputContext, 0);
            check("leading dot stays punctuation",
                  !out.empty() && first == "伍元整",
                  "out=" + out + " first=" + first);
            press(engine, entry, inputContext, FcitxKey_Escape);
            inputContext.take();
        }

        // 12. 候选窗开着时 2–9 没有对应候选，按继续输入收进缓冲。
        {
            typeKeys(engine, entry, inputContext, "12");
            press(engine, entry, inputContext, FcitxKey_3);
            const std::string first = candidateText(inputContext, 0);
            check("digit 2-9 keeps typing", first == "壹佰贰拾叁元整",
                  "first=" + first);
            check("digit 2-9 no commit", inputContext.take().empty(),
                  "nothing committed");
            press(engine, entry, inputContext, FcitxKey_Escape);
            inputContext.take();
        }

        // 13. 缓冲原样交给应用之后，数字仍在尾巴里：`,` 按数字场景半角。
        {
            typeKeys(engine, entry, inputContext, "3");
            press(engine, entry, inputContext, FcitxKey_comma);
            const std::string out = inputContext.take();
            check("flush keeps digit in tail", out == "3,", "out=" + out);
        }
    }

    std::printf("total=%d pass=%d fail=%d\n", gTotal, gTotal - gFailures,
                gFailures);
    return gFailures == 0 ? 0 : 1;
}
