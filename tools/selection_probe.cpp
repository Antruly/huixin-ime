// huixin-selection-probe：数字选择键的离线断言。
// 走只依赖 core 的探针引擎与假输入框：
//   PageSize=9：按 6–9 选中当页第 6–9 条；
//   PageSize=7：按 6–7 选中第 6–7 条；
//   PageSize=5：6–9 不吞键、不上屏候选，数字记进 contextTail，
//               缓冲非空时仍落 Passthrough 日志。
// 不连输入法、不碰用户配置：XDG 目录都指向临时目录。
// 逐条打印 PASS / FAIL，末行 total=<n> pass=<n> fail=<n>。
// 退出码：0 全过，1 有失败。

#include "probe_engine.h"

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

bool press(probe::ProbeEngine &engine, probe::ProbeInputContext &inputContext,
           huixin::KeySym sym) {
    return engine.keyEvent(inputContext, sym);
}

void typeWord(probe::ProbeEngine &engine,
              probe::ProbeInputContext &inputContext,
              const std::string &letters) {
    for (const char letter : letters) {
        press(engine, inputContext, static_cast<huixin::KeySym>(letter));
    }
}

/// 取消当前缓冲，保证每组从空串起。
void clearBuffer(probe::ProbeEngine &engine,
                 probe::ProbeInputContext &inputContext) {
    press(engine, inputContext, probe::kKeyEscape);
}

bool endsWith(const std::string &text, char tail) {
    return !text.empty() && text.back() == tail;
}

std::string candidateText(probe::ProbeInputContext &inputContext, int index) {
    return inputContext.panel.textAt(index);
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
    // 事件日志只写临时目录；退出前由探针引擎析构刷完。
    ::setenv("HUIXIN_LOG", "1", 1);

    {
        probe::ProbeEngine engine;
        probe::ProbeInputContext inputContext;

        auto setPageSize = [&engine](int size) {
            probe::RawConfig raw;
            raw["PageSize"] = std::to_string(size);
            engine.setConfig(raw);
        };

        auto selectDigit = [&](int digit) {
            return press(engine, inputContext,
                         static_cast<huixin::KeySym>('0' + digit));
        };

        // 1. PageSize=9：6–9 选中当前页第 6–9 条。
        setPageSize(9);
        {
            clearBuffer(engine, inputContext);
            typeWord(engine, inputContext, "ni");
            check("ps9 page has 9 candidates",
                  !inputContext.panel.empty() &&
                      inputContext.panel.size() >= 9,
                  "size=" + std::to_string(inputContext.panel.size()));
            for (int digit = 6; digit <= 9; ++digit) {
                clearBuffer(engine, inputContext);
                typeWord(engine, inputContext, "ni");
                const std::string expected =
                    candidateText(inputContext, digit - 1);
                const bool filtered = selectDigit(digit);
                const std::string out = inputContext.take();
                auto *state = &inputContext.state;
                const bool bufferEmpty = state && state->session()->empty();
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
            clearBuffer(engine, inputContext);
            typeWord(engine, inputContext, "ni");
            check("ps7 page has 7 candidates",
                  !inputContext.panel.empty() &&
                      inputContext.panel.size() >= 7,
                  "size=" + std::to_string(inputContext.panel.size()));
            for (int digit = 6; digit <= 7; ++digit) {
                clearBuffer(engine, inputContext);
                typeWord(engine, inputContext, "ni");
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
        clearBuffer(engine, inputContext);
        typeWord(engine, inputContext, "ni");
        {
            check("ps5 page has 5 candidates",
                  !inputContext.panel.empty() &&
                      inputContext.panel.size() == 5,
                  "size=" + std::to_string(inputContext.panel.size()));
            const bool filtered = selectDigit(6);
            const std::string out = inputContext.take();
            auto *state = &inputContext.state;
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
            auto *state = &inputContext.state;
            check(("ps5 digit" + std::to_string(digit) + " is passed through")
                      .c_str(),
                  !filtered && out.empty() && state &&
                      endsWith(state->contextTail,
                               static_cast<char>('0' + digit)),
                  "filtered=" + flag(filtered) + " out=" + out +
                      " tail=" + (state ? state->contextTail : std::string()));
        }
    }
    // 探针引擎已析构：事件日志线程刷完并停掉，可以读临时目录里的 JSONL。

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
