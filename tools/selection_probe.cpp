// huixin-selection-probe：数字选择键的离线断言。
// 起一个真实 Engine 与假输入框，只从 Engine::keyEvent 走：
//   PageSize=9：按 6–9 选中当页第 6–9 条；
//   PageSize=7：按 6–7 选中第 6–7 条；
//   PageSize=5：6–9 不吞键、不上屏候选，数字记进 contextTail，
//               缓冲非空时仍落 Passthrough 日志。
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
#include <fstream>
#include <set>
#include <string>
#include <vector>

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
        : fcitx::InputContext(manager, "huixin-selection-probe") {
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
        press(engine, entry, inputContext, static_cast<FcitxKeySym>(letter));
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

} // namespace

int main() {
    // 全部 XDG 目录指向临时目录，不读也不写用户的配置、数据与缓存。
    const std::filesystem::path work =
        std::filesystem::temp_directory_path() / "huixin-selection-probe";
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
    // 事件日志只写临时目录；退出前由 Engine 析构刷完。
    ::setenv("HUIXIN_LOG", "1", 1);

    char arg0[] = "huixin-selection-probe";
    char *argv[] = {arg0, nullptr};
    fcitx::Instance instance(1, argv);
    const fcitx::InputMethodEntry entry("huixin", "会心", "zh_CN", "huixin");

    {
        huixin::Engine engine(&instance);
        FakeInputContext inputContext(instance.inputContextManager());

        auto setPageSize = [&engine](int size) {
            fcitx::RawConfig raw;
            raw["PageSize"] = std::to_string(size);
            engine.setConfig(raw);
        };

        auto selectDigit = [&](int digit) {
            return press(engine, entry, inputContext,
                         static_cast<FcitxKeySym>(FcitxKey_0 + digit));
        };

        // 1. PageSize=9：6–9 选中当前页第 6–9 条。
        setPageSize(9);
        {
            clearBuffer(engine, entry, inputContext);
            typeWord(engine, entry, inputContext, "ni");
            const auto list = inputContext.inputPanel().candidateList();
            check("ps9 page has 9 candidates",
                  list && list->size() >= 9,
                  "size=" + std::to_string(list ? list->size() : -1));
            for (int digit = 6; digit <= 9; ++digit) {
                clearBuffer(engine, entry, inputContext);
                typeWord(engine, entry, inputContext, "ni");
                const std::string expected =
                    candidateText(inputContext, digit - 1);
                const bool filtered = selectDigit(digit);
                const std::string out = inputContext.take();
                huixin::State *state = stateOf(inputContext);
                const bool bufferEmpty =
                    state && state->session()->empty();
                check(("ps9 digit" + std::to_string(digit) + " selects #" +
                       std::to_string(digit))
                          .c_str(),
                      !expected.empty() && filtered && out == expected,
                      "expected=" + expected + " out=" + out +
                          " filtered=" + flag(filtered) +
                          " bufferEmpty=" + std::to_string(bufferEmpty));
            }
        }

        // 2. PageSize=7：6–7 选中第 6–7 条。
        setPageSize(7);
        {
            clearBuffer(engine, entry, inputContext);
            typeWord(engine, entry, inputContext, "ni");
            const auto list = inputContext.inputPanel().candidateList();
            check("ps7 page has 7 candidates",
                  list && list->size() >= 7,
                  "size=" + std::to_string(list ? list->size() : -1));
            for (int digit = 6; digit <= 7; ++digit) {
                clearBuffer(engine, entry, inputContext);
                typeWord(engine, entry, inputContext, "ni");
                const std::string expected =
                    candidateText(inputContext, digit - 1);
                const bool filtered = selectDigit(digit);
                const std::string out = inputContext.take();
                check(("ps7 digit" + std::to_string(digit) + " selects #" +
                       std::to_string(digit))
                          .c_str(),
                      !expected.empty() && filtered && out == expected,
                      "expected=" + expected + " out=" + out +
                          " filtered=" + flag(filtered));
            }
        }

        // 3. PageSize=5：6 不上屏候选，键交给应用，尾巴记下 6。
        setPageSize(5);
        clearBuffer(engine, entry, inputContext);
        typeWord(engine, entry, inputContext, "ni");
        {
            const auto list = inputContext.inputPanel().candidateList();
            check("ps5 page has 5 candidates",
                  list && list->size() == 5,
                  "size=" + std::to_string(list ? list->size() : -1));
            const bool filtered = selectDigit(6);
            const std::string out = inputContext.take();
            huixin::State *state = stateOf(inputContext);
            check("ps5 digit6 is passed through",
                  !filtered && out.empty(),
                  "filtered=" + flag(filtered) + " out=" + out);
            check("ps5 digit6 recorded in contextTail",
                  state && endsWith(state->contextTail, '6'),
                  "tail=" + (state ? state->contextTail : std::string()));
            check("ps5 buffer stays composed",
                  state && !state->session()->empty(),
                  "buffer=" + (state ? state->session()->keys()
                                     : std::string()));
        }

        // 4. PageSize=5 且缓冲非空：7–9 同样不吞键，尾巴逐位记下。
        for (int digit = 7; digit <= 9; ++digit) {
            const bool filtered = selectDigit(digit);
            const std::string out = inputContext.take();
            huixin::State *state = stateOf(inputContext);
            check(("ps5 digit" + std::to_string(digit) + " is passed through")
                      .c_str(),
                  !filtered && out.empty() && state &&
                      endsWith(state->contextTail,
                               static_cast<char>('0' + digit)),
                  "filtered=" + flag(filtered) + " out=" + out +
                      " tail=" + (state ? state->contextTail : std::string()));
        }
    }
    // Engine 已析构：事件日志线程刷完并停掉，可以读临时目录里的 JSONL。

    int passthrough = 0;
    std::set<std::string> passthroughKeys;
    std::vector<std::string> passthroughLines;
    const std::filesystem::path logDir = dataHome / "huixin" / "logs";
    std::error_code ec;
    if (std::filesystem::exists(logDir, ec)) {
        for (const auto &entry : std::filesystem::directory_iterator(logDir,
                                                                      ec)) {
            std::ifstream input(entry.path());
            std::string line;
            while (std::getline(input, line)) {
                if (line.find("\"event\":\"passthrough\"") ==
                    std::string::npos) {
                    continue;
                }
                ++passthrough;
                passthroughLines.push_back(line);
                const auto keyAt = line.find("\"key\":\"");
                if (keyAt != std::string::npos) {
                    const auto start = keyAt + 7;
                    const auto end = line.find('"', start);
                    if (end != std::string::npos) {
                        passthroughKeys.insert(line.substr(start, end - start));
                    }
                }
            }
        }
    }

    for (const auto &line : passthroughLines) {
        std::printf("log\t%s\n", line.c_str());
    }
    check("ps5 digits 6-9 logged as Passthrough", passthrough == 4,
          "count=" + std::to_string(passthrough));
    const bool allKeys = passthroughKeys.count("6") == 1 &&
                         passthroughKeys.count("7") == 1 &&
                         passthroughKeys.count("8") == 1 &&
                         passthroughKeys.count("9") == 1;
    check("ps5 passthrough keys are 6,7,8,9", allKeys,
          "keys=" + [&passthroughKeys] {
              std::string joined;
              for (const auto &key : passthroughKeys) {
                  if (!joined.empty()) {
                      joined += ',';
                  }
                  joined += key;
              }
              return joined;
          }());

    std::filesystem::remove_all(work);
    const int passed = gTotal - gFailures;
    std::printf("total=%d pass=%d fail=%d\n", gTotal, passed, gFailures);
    return gFailures == 0 ? 0 : 1;
}
