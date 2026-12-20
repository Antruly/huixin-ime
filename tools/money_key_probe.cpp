// huixin-money-key-probe：起真实 Engine，验证数字金额通道的按键行为。
//   空缓冲时数字进缓冲、候选窗只挂一条大写；
//   1 上屏大写；Backspace 退缓冲；Esc / 字母先收窗再把键交给应用；
//   组句进行中数字键仍归候选，不进金额通道。
// 不连输入法、不碰用户配置：XDG 目录都指向临时目录。
// 逐条打印 PASS / FAIL，末行 total=<n> pass=<n> fail=<n>。
// 退出码：0 全过，1 有失败。

#include "probe_engine.h"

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

bool press(probe::ProbeEngine &engine, probe::ProbeInputContext &inputContext,
           huixin::KeySym sym) {
    const bool filtered = engine.keyEvent(inputContext, sym);
    if (!filtered) {
        inputContext.forwardKey(sym);
    }
    return filtered;
}

bool typeKeys(probe::ProbeEngine &engine,
              probe::ProbeInputContext &inputContext,
              const std::string &keys) {
    for (const char c : keys) {
        const huixin::KeySym sym =
            c == '.' ? probe::kKeyPeriod
                     : static_cast<huixin::KeySym>(c);
        press(engine, inputContext, sym);
    }
    return true;
}

std::string candidateText(probe::ProbeInputContext &inputContext, int index) {
    return inputContext.panel.textAt(index);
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

    {
        probe::ProbeEngine engine;
        probe::ProbeInputContext inputContext;

        // 0. 默认关闭段：空配置起 Engine，不设 Money。
        {
            typeKeys(engine, inputContext, "127.0");
            const std::string first = candidateText(inputContext, 0);
            const std::string forwarded = inputContext.takeForwarded();
            const std::string committed = inputContext.take();
            const std::string client = inputContext.takeClientOrder();
            check("money default off 127.0",
                  inputContext.panel.empty() && forwarded == "1270" &&
                      committed == "." && client == "127.0" &&
                      first.find("金额：") == std::string::npos,
                  "client=" + client + " forwarded=" + forwarded +
                      " committed=" + committed +
                      " size=" + std::to_string(inputContext.panel.size()) +
                      " first=" + first);

            typeKeys(engine, inputContext, "ip");
            const std::string ipFirst = candidateText(inputContext, 0);
            std::string ipLower = ipFirst;
            for (char &ch : ipLower) {
                if (ch >= 'A' && ch <= 'Z') {
                    ch = static_cast<char>(ch - 'A' + 'a');
                }
            }
            check("money default off ip candidate",
                  ipLower.rfind("ip", 0) == 0,
                  "first=" + ipFirst);
            press(engine, inputContext, probe::kKeyEscape);
            inputContext.take();
            inputContext.takeForwarded();
            inputContext.takeClientOrder();

            typeKeys(engine, inputContext, "1234");
            const std::string first2 = candidateText(inputContext, 0);
            const std::string forwardedTyped = inputContext.takeForwarded();
            const std::string committedTyped = inputContext.take();
            bool noMoney = inputContext.panel.empty() &&
                           first2.find("金额：") == std::string::npos &&
                           forwardedTyped == "1234" && committedTyped.empty();
            std::string digitForwarded;
            for (int d = 1; d <= 9; ++d) {
                press(engine, inputContext,
                      static_cast<huixin::KeySym>('0' + d));
            }
            digitForwarded = inputContext.takeForwarded();
            const std::string digitCommitted = inputContext.take();
            check("money default off digits no select",
                  noMoney && digitForwarded == "123456789" &&
                      digitCommitted.empty(),
                  "forwarded=" + forwardedTyped + " committed=" +
                      committedTyped + " digits=" + digitForwarded +
                      " digitCommit=" + digitCommitted + " first=" + first2);
            press(engine, inputContext, probe::kKeyEscape);
            inputContext.take();
            inputContext.takeForwarded();
            inputContext.takeClientOrder();
            probe::ProbeState &state = inputContext.state;
            state.moneyKeys.clear();
            state.moneyActive = false;
            state.moneyText.clear();
            state.contextTail.clear();
            state.restoreMarks.clear();
            state.punctPending = false;
        }

        // 显式开启段：同一个 Engine 上把 Money 设为 True，保留原有配置。
        {
            probe::RawConfig raw;
            raw["PageSize"] = "5";
            raw["Punctuation"] = "True";
            raw["SmartPunctuation"] = "True";
            raw["Money"] = "True";
            engine.setConfig(raw);
        }

        // 1. 空缓冲敲数字：候选窗只挂一条大写，序号 1。
        {
            typeKeys(engine, inputContext, "1234");
            const std::string first = candidateText(inputContext, 0);
            check("money candidate appears",
                  !inputContext.panel.empty() &&
                      inputContext.panel.size() == 1 &&
                      first == "壹仟贰佰叁拾肆元整",
                  "size=" + std::to_string(inputContext.panel.size()) +
                      " first=" + first);
        }

        // 2. 没按 1 就不上屏。
        check("no auto commit", inputContext.take().empty(), "before press 1");

        // 3. 按 1 上屏大写。
        {
            const bool filtered = press(engine, inputContext, static_cast<huixin::KeySym>('1'));
            const std::string out = inputContext.take();
            check("press 1 commits upper",
                  filtered && out == "壹仟贰佰叁拾肆元整",
                  "out=" + out + " filtered=" + std::to_string(filtered));
        }
        // 上屏后缓冲清空、候选收起。
        {
            check("committed closes window", inputContext.panel.empty(),
                  "size=" + std::to_string(inputContext.panel.size()));
        }

        // 4. 小数点与角分。
        {
            typeKeys(engine, inputContext, "1234.56");
            const std::string first = candidateText(inputContext, 0);
            check("money with fraction",
                  first == "壹仟贰佰叁拾肆元伍角陆分", "first=" + first);
            press(engine, inputContext, static_cast<huixin::KeySym>('1'));
            const std::string out = inputContext.take();
            check("fraction commits", out == "壹仟贰佰叁拾肆元伍角陆分",
                  "out=" + out);
        }

        // 5. Backspace 退缓冲，删空即收窗。
        {
            typeKeys(engine, inputContext, "1234");
            press(engine, inputContext, probe::kKeyBackSpace);
            const std::string first = candidateText(inputContext, 0);
            check("backspace trims buffer", first == "壹佰贰拾叁元整",
                  "first=" + first);
            press(engine, inputContext, probe::kKeyBackSpace);
            press(engine, inputContext, probe::kKeyBackSpace);
            press(engine, inputContext, probe::kKeyBackSpace);
            check("backspace to empty closes", inputContext.panel.empty(),
                  "buffer emptied");
            check("backspace never commits digits", inputContext.take().empty(),
                  "nothing committed");
        }

        // 6. Esc 收窗，缓冲里的数字原样交给应用。
        {
            typeKeys(engine, inputContext, "99");
            const bool filtered = press(engine, inputContext,
                                        probe::kKeyEscape);
            const std::string out = inputContext.take();
            check("escape flushes raw", out == "99" &&
                                            !filtered,
                  "out=" + out + " filtered=" + std::to_string(filtered));
        }

        // 7. 字母键先收窗再把键交给应用。
        {
            typeKeys(engine, inputContext, "55");
            press(engine, inputContext, static_cast<huixin::KeySym>('a'));
            const std::string out = inputContext.take();
            check("letter flushes raw", out == "55", "out=" + out);
            // 字母本身走拼音缓冲，Esc 收掉。
            press(engine, inputContext, probe::kKeyEscape);
            inputContext.take();
        }

        // 8. 组句进行中数字键仍归候选，不进金额通道。
        {
            typeKeys(engine, inputContext, "nihao");
            press(engine, inputContext, static_cast<huixin::KeySym>('2'));
            const std::string out = inputContext.take();
            check("composing digit selects", !out.empty(),
                  "out=" + out);
            press(engine, inputContext, probe::kKeyEscape);
            inputContext.take();
        }

        // 9. 第二个小数点不入缓冲，键被吞下后继续收数字：
        //    1.2.3 的缓冲实际是 1.23。
        {
            typeKeys(engine, inputContext, "1.2.3");
            const std::string first = candidateText(inputContext, 0);
            check("second dot ignored", first == "壹元贰角叁分",
                  "first=" + first);
            press(engine, inputContext, probe::kKeyEscape);
            inputContext.take();
        }

        // 10. 全零仍出「零元整」这一条。
        {
            typeKeys(engine, inputContext, "0");
            const std::string first = candidateText(inputContext, 0);
            check("zero shows candidate", first == "零元整", "first=" + first);
            press(engine, inputContext, probe::kKeyEscape);
            inputContext.take();
        }

        // 11. 开头的 `.` 不归金额通道，仍按中文标点判定；只有先有数字，
        //     后面的 `.` 才进金额缓冲。`.5` 因此是「。」+「伍元整」。
        {
            typeKeys(engine, inputContext, ".5");
            const std::string out = inputContext.take();
            const std::string first = candidateText(inputContext, 0);
            check("leading dot stays punctuation",
                  !out.empty() && first == "伍元整",
                  "out=" + out + " first=" + first);
            press(engine, inputContext, probe::kKeyEscape);
            inputContext.take();
        }

        // 12. 候选窗开着时 2–9 没有对应候选，按继续输入收进缓冲。
        {
            typeKeys(engine, inputContext, "12");
            press(engine, inputContext, static_cast<huixin::KeySym>('3'));
            const std::string first = candidateText(inputContext, 0);
            check("digit 2-9 keeps typing", first == "壹佰贰拾叁元整",
                  "first=" + first);
            check("digit 2-9 no commit", inputContext.take().empty(),
                  "nothing committed");
            press(engine, inputContext, probe::kKeyEscape);
            inputContext.take();
        }

        // 13. 缓冲原样交给应用之后，数字仍在尾巴里：`,` 按数字场景半角。
        {
            typeKeys(engine, inputContext, "3");
            press(engine, inputContext, probe::kKeyComma);
            const std::string out = inputContext.take();
            check("flush keeps digit in tail", out == "3,", "out=" + out);
        }
    }

    std::printf("total=%d pass=%d fail=%d\n", gTotal, gTotal - gFailures,
                gFailures);
    return gFailures == 0 ? 0 : 1;
}
