你在仓库 ~/dev/huixin-ime 里工作。先读 `src/punctuation.{h,cpp}`、`src/huixin.cpp` 里 `keyEvent` 的标点分支、`src/config.h`。

# 任务：B20 情境标点——数字、英文、URL 后面自动用半角

## 用户要求（原话归纳）

1. 打完数字接 `.` 应该是 **半角小数点**（`3.14`），不是「。」
2. 打英文/代码时，后面接 `;` 应该是半角 `;`，并且不该被当成中文
3. `http` / `https` / `ws` / `wss` 后面接 `:` 和 `//` 应该是半角
4. 这类规则做成一个开关 `SmartPunctuation`，**默认开**
5. **用户如果打了英文又把标点退格删掉重打，说明他真要中文标点**——这时要还原成全角

## 判定规则（按上屏内容的末尾字符/末尾词判断）

| 上文末尾 | 输入键 | 输出 |
|---|---|---|
| 数字 `0-9` | `.` | `.`（小数点） |
| 数字 | `,` | `,`（千分位/列表） |
| ASCII 字母 `a-z/A-Z` | `;` `,` `.` `:` | 对应半角 |
| ASCII 字母 | 其它标点 | 保持全角（不激进） |
| 末尾词 ∈ {http, https, ws, wss} | `:` | `:` |
| 已在 URL 里（本行出现过 `://` 且未被空白打断） | `.` `/` `:` `?` `&` `=` | 全部半角 |
| 其它 | 任意 | 走现有全角规则 |

- 判断依据是**当前输入框里刚上屏的文本尾巴**（`lastCommitText` 尾部 + 本次会话未上屏部分不参与）
- 末尾是标点/空白/汉字 → 一律走全角
- 退格回退规则：若这次半角标点刚上屏就被退格删掉，1 次即把该场景记成「用户要全角」，同场景下次给全角（会话级，不写全局）

## 证据与验收

- 新增 `huixin-smartpunct-probe`，逐条断言：
  - `smart: prev=3 key=. out=. ok=1`
  - `smart: prev=abc key=; out=; ok=1`
  - `smart: prev=https key=: out=: ok=1`
  - `smart: prev=中文 key=, out=， ok=1`
  - `smart: backspaced=1 prev=3 key=. out=。 ok=1`（退格后还原中文）
  - `smart: off prev=3 key=. out=。 ok=1`（开关关掉）
  - `total=<n> pass=<n> fail=<n>`
- `huixin-punct-probe` 原 75 项仍全过
- `huixin-replay` top1 ≥ 0.968、holdout ≥ 0.881
- `check-deb` ≥ 29/29
- `docs/verification/b20.md` 贴原始输出

## 硬规则

- 不许碰用户桌面；不许 git commit / push / 开 PR / 合 PR
- `keyEvent` 里不许文件 IO
- `VERSION` 第三位 +1
