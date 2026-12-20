// huixin-money-key-probe：起真实 Engine，验证 j/ 金额候选的按键行为。
//   数字与小数点一律直通上屏，不进旧金额缓冲；
//   光标前尾部是数字时打 j/ 弹三条候选，数字键选中上屏、清掉 preedit；
//   Esc / 退格退出，密码框不介入，Money 配置不再影响数字与 j/。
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

void typeKeys(probe::ProbeEngine &engine,
              probe::ProbeInputContext &inputContext,
              const std::string &keys) {
    for (const char c : keys) {
        const huixin::KeySym sym =
            c == '.' ? probe::kKeyPeriod
                     : static_cast<huixin::KeySym>(c);
        press(engine, inputContext, sym);
    }
}

std::string candidateText(probe::ProbeInputContext &inputContext, int index) {
    return inputContext.panel.textAt(index);
}

std::string cands(probe::ProbeInputContext &inputContext) {
    std::string out = "[";
    for (int i = 0; i < inputContext.panel.size(); ++i) {
        if (i > 0) {
            out += ",";
        }
        out += inputContext.panel.textAt(i);
    }
    out += "]";
    return out;
}

bool triggerJ(probe::ProbeEngine &engine,
              probe::ProbeInputContext &inputContext) {
    press(engine, inputContext, static_cast<huixin::KeySym>('j'));
    return press(engine, inputContext, probe::kKeySlash);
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

        // 0. 默认配置：数字直通，没有旧金额候选。
        {
            typeKeys(engine, inputContext, "1231");
            const std::string forwarded = inputContext.takeForwarded();
            const std::string committed = inputContext.take();
            check("digits default direct",
                  inputContext.panel.empty() &&
                      !inputContext.state.moneyJActive &&
                      forwarded == "1231" && committed.empty(),
                  "forwarded=" + forwarded + " committed=" + committed +
                      " size=" +
                      std::to_string(inputContext.panel.size()));
            inputContext.state.contextTail.clear();
        }

        // 0b. 默认配置下 j/ 仍可用（Money 默认 false 不影响）。
        {
            probe::ProbeInputContext ctx;
            ctx.setSurroundingText("12.7");
            const bool filtered = triggerJ(engine, ctx);
            check("money default off j/ works",
                  filtered && ctx.state.moneyJActive &&
                      ctx.panel.preedit() == "j/" &&
                      ctx.panel.size() == 3 &&
                      candidateText(ctx, 0) == "壹拾贰元柒角",
                  "preedit=" + ctx.panel.preedit() + " cands=" + cands(ctx));
        }

        // 1. 12.7 → 三条候选；选中上屏并清掉 preedit。
        {
            probe::ProbeInputContext ctx;
            ctx.setSurroundingText("12.7");
            const bool filtered = triggerJ(engine, ctx);
            check("12.7 three candidates",
                  filtered && ctx.state.moneyJActive &&
                      ctx.panel.size() == 3 &&
                      ctx.panel.preedit() == "j/" &&
                      ctx.panel.labelAt(0) == "1" &&
                      ctx.panel.labelAt(1) == "2" &&
                      ctx.panel.labelAt(2) == "3" &&
                      candidateText(ctx, 0) == "壹拾贰元柒角" &&
                      candidateText(ctx, 1) == "¥12.70" &&
                      candidateText(ctx, 2) == "人民币壹拾贰元柒角整",
                  "cands=" + cands(ctx) +
                      " preedit=" + ctx.panel.preedit());
            const bool selected =
                press(engine, ctx, static_cast<huixin::KeySym>('1'));
            const std::string out = ctx.take();
            check("candidate 1 commits upper",
                  selected && out == "壹拾贰元柒角" &&
                      !ctx.state.moneyJActive && ctx.panel.empty() &&
                      ctx.panel.preedit().empty() &&
                      !ctx.state.hasLastCommit &&
                      ctx.surrounding == "12.7壹拾贰元柒角",
                  "out=" + out + " surrounding=" + ctx.surrounding +
                      " preedit=" + ctx.panel.preedit());
        }
        {
            probe::ProbeInputContext ctx;
            ctx.setSurroundingText("12.7");
            triggerJ(engine, ctx);
            press(engine, ctx, static_cast<huixin::KeySym>('2'));
            const std::string out = ctx.take();
            check("candidate 2 commits decimal",
                  out == "¥12.70" && ctx.panel.empty() &&
                      !ctx.state.moneyJActive,
                  "out=" + out);
        }
        {
            probe::ProbeInputContext ctx;
            ctx.setSurroundingText("12.7");
            triggerJ(engine, ctx);
            press(engine, ctx, static_cast<huixin::KeySym>('3'));
            const std::string out = ctx.take();
            check("candidate 3 commits rmb upper",
                  out == "人民币壹拾贰元柒角整" && ctx.panel.empty() &&
                      !ctx.state.moneyJActive,
                  "out=" + out);
        }

        // 2. 整数 / 两位小数 / 前缀 ¥。
        {
            probe::ProbeInputContext ctx;
            ctx.setSurroundingText("1234");
            triggerJ(engine, ctx);
            check("1234 candidates",
                  ctx.panel.size() == 3 &&
                      candidateText(ctx, 0) == "壹仟贰佰叁拾肆元整" &&
                      candidateText(ctx, 1) == "¥1234.00",
                  "cands=" + cands(ctx));
        }
        {
            probe::ProbeInputContext ctx;
            ctx.setSurroundingText("1234.56");
            triggerJ(engine, ctx);
            check("1234.56 candidates",
                  ctx.panel.size() == 3 &&
                      candidateText(ctx, 0) ==
                          "壹仟贰佰叁拾肆元伍角陆分" &&
                      candidateText(ctx, 1) == "¥1234.56",
                  "cands=" + cands(ctx));
        }
        {
            probe::ProbeInputContext ctx;
            ctx.setSurroundingText("¥12.7");
            triggerJ(engine, ctx);
            check("yuan prefix tail accepted",
                  ctx.panel.size() == 3 &&
                      candidateText(ctx, 0) == "壹拾贰元柒角",
                  "cands=" + cands(ctx));
        }

        // 3. 不符合条件不弹。
        {
            probe::ProbeInputContext ctx;
            ctx.setSurroundingText("abc");
            const bool filtered = triggerJ(engine, ctx);
            const std::string forwarded = ctx.takeForwarded();
            check("abc tail no money candidates",
                  !filtered && !ctx.state.moneyJActive &&
                      ctx.panel.preedit() != "j/" && forwarded == "/",
                  "filtered=" + std::to_string(filtered) +
                      " forwarded=" + forwarded +
                      " preedit=" + ctx.panel.preedit());
        }
        {
            probe::ProbeInputContext ctx;
            const bool filtered = triggerJ(engine, ctx);
            check("unavailable surrounding no candidates",
                  !filtered && !ctx.state.moneyJActive &&
                      ctx.panel.preedit() != "j/",
                  "filtered=" + std::to_string(filtered));
        }
        {
            probe::ProbeInputContext ctx;
            ctx.setSurroundingText(std::string(33, '9'));
            const bool filtered = triggerJ(engine, ctx);
            check("overlong tail no candidates",
                  !filtered && !ctx.state.moneyJActive &&
                      ctx.panel.preedit() != "j/",
                  "filtered=" + std::to_string(filtered));
        }
        {
            probe::ProbeInputContext ctx;
            ctx.setSurroundingText("12.");
            const bool filtered = triggerJ(engine, ctx);
            check("trailing dot tail no candidates",
                  !filtered && !ctx.state.moneyJActive,
                  "filtered=" + std::to_string(filtered));
        }

        // 4. 不是恰好 j 的拼音不触发。
        {
            probe::ProbeInputContext ctx;
            ctx.setSurroundingText("12.7");
            typeKeys(engine, ctx, "ji");
            const bool filtered = press(engine, ctx, probe::kKeySlash);
            check("ji/ does not trigger",
                  !filtered && !ctx.state.moneyJActive,
                  "filtered=" + std::to_string(filtered));
        }

        // 5. Esc 退出、退格逐步退出。
        {
            probe::ProbeInputContext ctx;
            ctx.setSurroundingText("12.7");
            triggerJ(engine, ctx);
            const bool filtered = press(engine, ctx, probe::kKeyEscape);
            check("escape exits j/",
                  filtered && !ctx.state.moneyJActive &&
                      ctx.panel.empty() &&
                      ctx.panel.preedit().empty(),
                  "filtered=" + std::to_string(filtered) +
                      " preedit=" + ctx.panel.preedit());
        }
        {
            probe::ProbeInputContext ctx;
            ctx.setSurroundingText("12.7");
            triggerJ(engine, ctx);
            const bool first = press(engine, ctx, probe::kKeyBackSpace);
            const bool left = !ctx.state.moneyJActive;
            const std::string preedit = ctx.panel.preedit();
            const bool second = press(engine, ctx, probe::kKeyBackSpace);
            const bool empty = ctx.panel.empty();
            const bool third = press(engine, ctx, probe::kKeyBackSpace);
            check("backspace clears j/ then passes",
                  first && left && preedit == "j" && second && empty &&
                      !third &&
                      (!ctx.panel.hasList() || ctx.panel.empty()),
                  "preedit=" + preedit + " empty=" +
                      std::to_string(empty) + " third=" +
                      std::to_string(third));
        }

        // 6. 密码框不介入。
        {
            probe::ProbeInputContext ctx;
            ctx.setSurroundingText("12.7");
            ctx.password = true;
            const bool filtered = triggerJ(engine, ctx);
            check("password field skips j/",
                  !filtered && !ctx.state.moneyJActive &&
                      ctx.panel.preedit() != "j/",
                  "filtered=" + std::to_string(filtered));
        }

        // 7. Money 设为 True：数字仍直通、j/ 仍可用。
        {
            probe::RawConfig raw;
            raw["PageSize"] = "5";
            raw["Punctuation"] = "False";
            raw["Money"] = "True";
            engine.setConfig(raw);
            probe::ProbeInputContext ctx;
            ctx.setSurroundingText("");
            typeKeys(engine, ctx, "1231");
            const std::string forwarded = ctx.takeForwarded();
            check("money config on digits still direct",
                  forwarded == "1231" && ctx.panel.empty() &&
                      !ctx.state.moneyJActive,
                  "forwarded=" + forwarded +
                      " size=" + std::to_string(ctx.panel.size()));
            probe::ProbeInputContext ctx2;
            ctx2.setSurroundingText("1234.56");
            triggerJ(engine, ctx2);
            check("money config on j/ still works",
                  ctx2.panel.size() == 3 &&
                      candidateText(ctx2, 0) ==
                          "壹仟贰佰叁拾肆元伍角陆分",
                  "cands=" + cands(ctx2));
        }
    }

    std::printf("total=%d pass=%d fail=%d\n", gTotal, gTotal - gFailures,
                gFailures);
    return gFailures == 0 ? 0 : 1;
}
