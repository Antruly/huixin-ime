# 任务：数字后 `:` `;` 与大写 scheme 收半角（b23，Closes #257）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。

## 背景

issue #257 的 5 条要求里，第 1、2、4、5 条已在 b20 第 3 轮（#250）与 b21 第 2 轮（#260）落地：
直通 ASCII 全部经 `appendTailKey()` 进尾巴、`://` 之后的 URL 判定、行级代码判定、默认开启。
本单只补剩下两条缺口，别重做已落地的部分，也别扩大范围。

## 已核实事实（2026-12-10 06:45，main `47aeff4`，VERSION `0.2.5`）

1. `src/punctuation.cpp:285-291` 数字分支只认两个键：

   ```cpp
   if (asciiDigit(last)) {
       if (sym == FcitxKey_period || sym == FcitxKey_comma) {
           return std::string("digit:") + keyChar;
       }
       return {};
   }
   ```

   `3` 后按 `:` 或 `;` 走 `return {}`，没有场景，输出全角 `：` `；`。
   issue #257 第 3 条要求「尾巴末字符是 `0-9` 且当前键是 `.` `,` `:` `;` → 半角」。

2. `src/punctuation.cpp:94-112` `endsWithScheme()` 逐字节比 `"https" "http" "wss" "ws"`，
   没有小写化。`HTTP` + `:` 不匹配，出全角 `：`。issue #257 第 2 条写「尾词**小写** ∈ {http, https, ws, wss}」，
   大写输入不应被这条打回。

3. 现状探针：`./build/huixin-smartpunct-probe` → `total=57 pass=57 fail=0`（main `47aeff4`）。
   已有 `smart: prev=3 key=.`、`smart: chain prev=http://x key=.`、`https://a` + `:` 等断言，
   说明第 1、2、4、5 条已过；上面两条没有任何断言覆盖。

## 要做的（只做这两件）

1. 数字分支：数字尾巴后 `:` `;` 也进 `digit:` 场景，半角。确认 `scenarioChar()` 对
   `FcitxKey_colon` / `FcitxKey_semicolon` 有返回值；`ruleOf()` 里这两个键的 ASCII 是 `:` `;`。
2. scheme 判定改成大小写不敏感：比较前把尾巴末尾这段转小写（只转比较用的这几个字节，
   不改 `previous` 本体）；`isAsciiAlnum(前一个字节)` 的边界判断保持不变，
   仍不许把 `news`、`myhttp` 当协议。

## 不许做

- 不动 `codeLine()` / `allAscii()` / `currentLine()`（b21 刚收口，行级判定只加不压）。
- 不动 `inUrl()` 的 `://` 口径、不动 `appendTailKey()` 的修饰键过滤。
- 不动 `SmartPunctuation` 与 `Punctuation` 默认值、不动学习链路。
- 不改 `tests/correction/cases.tsv`、不动 `src/tools/tests` 以外的东西。

## 版本

`src/` 有改动 → `VERSION` 第三位 +1：`0.2.5` → `0.2.6`。

## 验收（原始输出贴 `docs/verification/b23.md` 的 `## 3. 原始输出`）

```bash
./scripts/build.sh
./build/huixin-smartpunct-probe
./build/huixin-punct-probe
./build/huixin-config-probe
./build/huixin-session-probe --cases tests/session/cases.tsv
./scripts/build.sh --deb
./scripts/check-deb.sh build/huixin-ime_*.deb
```

| 指标 | 要求 |
|---|---|
| `huixin-smartpunct-probe` | `fail=0`，且总数比 57 至少多 6 条（本单新增断言） |
| `huixin-punct-probe` | 不减（现状 75/75） |
| `huixin-session-probe` | 30/30 |
| `check-deb.sh` | 29/29 |
| `VERSION` | `0.2.6`，只进第三位 |

新增断言至少这 5 条，逐条打印：

```
smart: digit=3 key=: out=:
smart: digit=3 key=; out=;
smart: digit=3 key=. out=.          （回归，不许变）
smart: prev=HTTP key=: out=:
smart: prev=中文 key=: out=：       （汉字后仍全角）
```

再加一条反向断言：`prev=news key=: out=：`——`news` 末尾虽然似 `ws`，但前一字节是字母，
不许当协议。

## 交付

- 分支 `task/task-b23-<时间戳>`，PR 正文写 `Closes #257`，贴上面命令的原始输出。
- `docs/verification/b23.md` 必须在本 PR 里，四节齐全：改了什么 / 命令 / 原始输出 / 留给人工。
- 真机打字验收由人做，不写「已通过」。
