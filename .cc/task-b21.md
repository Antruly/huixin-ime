你在仓库 ~/dev/huixin-ime 里工作。先读 `src/huixin.cpp`（`appendContextTail`、标点分支）、`src/punctuation.{h,cpp}`。

# 任务：整行 ASCII 时代码标点一律半角——行级判定只加不压（b21 第 2 轮，Closes #255）

Refs #237、#257（b20 后续轮；尾巴、scheme、数字判定已在 #250 落地，本单只剩行级代码判定，
外加把它对 b20 尾巴规则的影响收回到「只加不压」）

## 上一轮为什么被打回（PR #258，分支 `task/task-b21-1210053513`）

工程项全过（build、smartpunct 53/53、punct 75/75、config 15/15、session 30/30、deb 0.2.5、
check-deb 29/29、VERSION 只进第三位、范围无夹带）。打回是因为 `punctuationForKey` 里写了：

```cpp
if (!context.hasLine && !punctuationScenario(key, context.previous).empty()) {
```

只要客户端给了 `surroundingText`、这一行里有汉字或中文标点，八个键就直接落全角，
`digit:` / `letter:` / URL 规则整条不参与。审查用 `pressLine()` 补三条实测：

```text
cjkdigit:      line=价格 3     key=. out=。  (期望 .)
cjkdigitspace: line=价格 3.1   key=. out=。  (期望 .)
cjkletter:     line=中文 abc   key=; out=；  (期望 ;)
```

main 上 `smart: prev=3 key=. out=. ok=1`，所以这是上一轮引入的变化，正好落回 #257 第 3 条
（数字后 `.` 半角）要修的症状：中文行里的 `地址：https://…` 冒号、中文句子里的 `3.14` 仍出全角。

#255 的说法是「行内出现任意汉字或中文标点 → 立刻**按非代码行处理**」，不是「强制全角」。

## 实测现象

1. 打 `http` 再按 `:` → 出的是「：」，应该是 `:`。`ws` 同理。
2. 数字后面接 `.` 还是「。」（`1.` 打成 `1。`），小数点用不了。

## 根因（已定位，照着改）

1. `appendContextTail` 在 13 个调用点里没有把 `/`、`&`、`=` 这类**不进拼音缓冲**的字符记进去，尾巴最长只能到 `https:`，`//` 之后就没上下文了，URL 判定失效。
2. 数字键在「有候选/无候选」两条路径里都只记了单个 digit，标点分支却按「尾巴最后一个字符」判断，取到的不是刚上屏的数字。
3. scheme 判定只比对了带冒号的形式，`http` 本身没进尾词表。

## 现状（b20 第 3 轮合并后再核一遍，别重做）

b20 第 3 轮（PR #250，`1f948de`，`VERSION=0.2.4`）落地后，下面第 1–3 条已经从引擎侧解决，本轮**只补断言、不重写实现**：

- 第 1 条「尾巴统一录」：`Engine::keyEvent` 末尾的直通分支对非数字键调 `appendTailKey(state->contextTail, key)`，可见 ASCII（`0x21–0x7e`）一律进尾巴；`/ & =` 都通了，探针 `smart: chain prev=http://x key=. out=.` 是这条的证据。
- 第 2 条「scheme 判定」：`src/punctuation.cpp` 已有 `kSchemes = {https, http, wss, ws}` 与 `inUrl()`；`prev=http key=:`、`prev=https://a key=:` 已出半角。
- 第 3 条「数字判定」：`punctuationForKey` 里已有 `digit:` 分支，`prev=3 key=.`、`prev=1 key=,` 已出半角。
- 第 4、5 条（退格还原、开关默认开）b20 第 1 轮就有，探针里有断言。

真正没做的是**第 0 条行级代码判定**，以及把上面这些在 `huixin-smartpunct-probe` 里钉成与 `keyEvent` 同路径的断言（现在 `chain` 系列调的是 `appendTailKey()` 本身，`keyEvent` 的接线仍只有人工能验）。

## 要做的

0. **行级代码判定**（本轮唯一要实现的新行为）：当前行从行首到光标全是 ASCII（字母/数字/`_ ( ) [ ] { } = < > + - * / & | ! . , : ; ' " ` ~ @ # $ % ^ \` 及空格缩进），且不含任何 CJK，就判为「在写代码」——此时 `;` `,` `.` `:` `(` `)` `{` `}` `[` `]` 一律**半角**，不管尾巴是字母还是数字
   - 判定只需要本行可见文本，取 `surroundingText` 的光标前部分到最近一个换行；拿不到就退化为「本次会话已上屏的 ASCII 尾巴」
   - 行内出现任意汉字或中文标点 → 立刻不是代码行，**回落到 b20 的尾巴规则**（`digit:`／`letter:`／URL／其余全角）。
     不许写成「拿得到行就直接全角」——那会把中文句子里的 `3.14`、中文行里的 URL 冒号一起压成全角
   - 开关与 `SmartPunctuation` 共用，默认开；关掉时与现在完全一致
1. ~~**尾巴统一录**~~：b20 第 3 轮已做（`Engine::keyEvent` 直通分支调 `appendTailKey`），只需在探针里确认，别重写
2. ~~**scheme 判定**~~：b20 第 3 轮已做（`kSchemes` + `inUrl()`），只需确认
3. ~~**数字判定**~~：b20 已做（`digit:` 分支），只需确认
4. ~~**退格还原**~~：b20 第 1 轮已做，探针有断言
5. ~~开关 `SmartPunctuation` 默认 true~~：已在

## 验收（硬指标）

`huixin-smartpunct-probe` 追加这些 case，逐条打印：

- `code: line=int a = f(x key=; out=; ok=1`
- `code: line=  if (x) { key=( out=( ok=1`
- `code: line=int a = 1 key=. out=. ok=1`
- `code: line=  printf("%d" key=( out=( ok=1`（引号/百分号在同一行里仍算代码行）
- `cjk: line=中文 int key=; out=; ok=1`（行内有汉字：回到尾巴规则，尾巴是英文字母 → 半角）
- `cjk: line=价格 3 key=. out=. ok=1`（中文行 + 数字尾巴 → 半角，不许被行级判定压掉）
- `cjk: line=地址:https://x key=: out=: ok=1`（中文行里的 URL → 半角）
- `cjk: line=中文 key=; out=； ok=1`（尾巴是汉字 → 仍全角，不误伤）
- `empty: no-surrounding key=; out=； ok=1`（拿不到 surroundingText 时退化，不崩不吞键）
- `off: code key=; out=； ok=1`（开关关掉时行为不变）
- `total=<n> pass=<n> fail=<n>`

另需：smartpunct 现有 39 条一条不少（总数只增）、punct-probe 75/75、config 15/15、session 30/30 不回归、`VERSION` 第三位 +1、`--deb` 出包且 `check-deb` ≥ 29/29、`docs/verification/b21.md` 四节齐全并贴原始输出。

## 硬规则

- 不许碰用户桌面；不许 git commit / push / 开 PR / 合 PR
- `keyEvent` 里不许文件 IO
- `VERSION` 第三位 +1

## 交付物

- `src/huixin.cpp`（尾巴录入与 scheme / 数字 / 代码行判定）、`src/punctuation.{h,cpp}` 的相应改动。
- `huixin-smartpunct-probe` 追加上述 case，逐条 `PASS`/`FAIL`，末行 `total=<n> pass=<n> fail=<n>`。
- `docs/verification/b21.md`，`## 3. 原始输出` 里贴：build 末尾 8 行、smartpunct 全量输出、punct 75/75、config、session 30/30、`--deb` 与 `check-deb` 29/29、deb 名与 sha256、replay base/full/holdout 的 `commits=… top1=…` 行。
- `## 4. 结论` 逐条对照「验收（硬指标）」。
- 真机打字（VS Code 里一行 `int a = f(x);`、中文句里的 `1.`、中文行里的 `https://…`）标「待人工」。
  这三条只有探针证据，不许在文档里写成「已真机验证」。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 2 轮，构建最多 3 次。第 1 轮就改完 `punctuationForKey` 的条件并补齐断言与文档；
第 2 轮只收口回归数字。上一轮的实现已经能用，**不要重写 `lineBeforeCursor` 与 `allAscii`**，只改那一处回落逻辑。
