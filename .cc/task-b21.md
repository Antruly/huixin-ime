你在仓库 ~/dev/huixin-ime 里工作。先读 `src/huixin.cpp`（`appendContextTail`、标点分支）、`src/punctuation.{h,cpp}`。

# 任务：B21 情境标点的尾巴录不全（URL 与数字两处实测）

closes: no

Refs #237（b20 后续轮；尾巴与 scheme 判定漏项，b20 已在 #237 结案，本轮只补漏洞）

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

0. **行级代码判定**（用户新增）：当前行从行首到光标全是 ASCII（字母/数字/`_ ( ) [ ] { } = < > + - * / & | ! . , : ; ' "` 及空格缩进），且不含任何 CJK，就判为「在写代码」——此时 `;` `,` `.` `:` `(` `)` `{` `}` `[` `]` 一律**半角**，不管尾巴是字母还是数字
   - 判定只需要本行可见文本，取 `surroundingText` 的光标前部分到最近一个换行；拿不到就退化为「本次会话已上屏的 ASCII 尾巴」
   - 行内出现任意汉字或中文标点 → 立刻不是代码行，恢复全角
   - 开关与 `SmartPunctuation` 共用，默认开
1. **尾巴统一录**：所有「直接放行给应用」的字符（数字、`/ & = ? . , : ; ( ) [ ] _ -` 等）都要 append 到 contextTail，一条路径不能漏
2. **scheme 判定**：尾词（小写）∈ {http, https, ws, wss} 且当前键是 `:` → 半角 `:`；随后 `//`、路径里的 `/?&=.:` 一律半角
3. **数字判定**：尾巴最后一个字符是 `0-9` 且当前键是 `.` → 半角 `.`；`, : ;` 同理给半角
4. **退格还原**（B20 已有）：半角被退格删掉后，同场景下次给全角
5. 开关 `SmartPunctuation` 默认 true

## 验收（硬指标）

`huixin-smartpunct-probe` 追加这些 case，逐条打印：
- `scheme: prev=http key=: out=: ok=1`
- `scheme: prev=ws key=: out=: ok=1`
- `url: prev=http: key=/ out=/ ok=1`（两次 `/` 后路径仍半角）
- `digit: prev=1 key=. out=. ok=1`
- `digit: prev=3.14 key=, out=, ok=1`
- `cjk: prev=中文 key=. out=。 ok=1`（不误伤）
- `bs: prev=1 bs=1 key=. out=。 ok=1`（退格后还原）
- `total=<n> pass=<n> fail=<n>`

另需：punct-probe 75/75 不回归、config 探针不回归、replay top1 ≥ 0.972、holdout ≥ 0.881、check-deb ≥ 29/29、`docs/verification/b21.md` 贴原始输出。

## 硬规则

- 不许碰用户桌面；不许 git commit / push / 开 PR / 合 PR
- `keyEvent` 里不许文件 IO
- `VERSION` 第三位 +1

## 交付物

- `src/huixin.cpp`（尾巴录入与 scheme / 数字 / 代码行判定）、`src/punctuation.{h,cpp}` 的相应改动。
- `huixin-smartpunct-probe` 追加上述 case，逐条 `PASS`/`FAIL`，末行 `total=<n> pass=<n> fail=<n>`。
- `docs/verification/b21.md`，`## 3. 原始输出` 里贴：build 末尾 8 行、smartpunct 全量输出、punct 75/75、config、session 30/30、`--deb` 与 `check-deb` 29/29、deb 名与 sha256、replay base/full/holdout 的 `commits=… top1=…` 行。
- `## 4. 结论` 逐条对照「验收（硬指标）」。
- 真机打字（`http` + `:`、`1.`）标「待人工」。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 3 轮，构建最多 4 次。第 1 轮先把尾巴录入与 scheme 判定做对并出探针输出，第 2 轮补代码行判定，第 3 轮只收口文档与回归数字。
