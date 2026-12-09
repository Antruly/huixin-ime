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

## 第 2 轮（审查打回，只排文档与结论）

### 背景

第 1 轮 PR #239（分支 `task/task-b20-1210031706`，commit `480d325`）的代码与指标复核全过：

- `./scripts/build.sh` 通过；
- `huixin-smartpunct-probe` 33/33、`huixin-punct-probe` 75/75、`huixin-config-probe` 15/15；
- `huixin-session-probe --cases` 30/30、`huixin-actions-probe` 31/31、`huixin-retop-probe` 7/7、`huixin-assoc-probe` 14/14；
- replay full（用 main 的 `build/m9-weights` 权重）`commits=2811 top1=0.968 top3=0.995 miss=20`，holdout `top1=0.881`，base 与 session 模式与 main 逐行相同；
- deb `0.2.1`，`check-deb` 29/29。

打回原因只在交付记录：`docs/verification/b20.md` 没有按 `docs/DEVELOPMENT-PROCESS.md`
§8.2 / §8.4 分节，supervisor 抽不到原始输出，PR 正文「验证」段整段是空的；文档也没有逐条结论。

### 要做

1. 代码原样取第 1 轮，**不要重写实现**：
   `git checkout origin/task/task-b20-1210031706 -- src tools tests CMakeLists.txt VERSION docs/verification/b20.md`，
   VERSION 保持 `0.2.1`。
2. `docs/verification/b20.md` 改成四节（照 `docs/verification/b18.md`）：
   - `## 1. 改了什么`
   - `## 2. 命令`
   - `## 3. 原始输出`：构建、smartpunct、punct、config、replay full 与 holdout、deb + check-deb 的原始输出整段贴，不要只留 tail 两三行；
   - `## 4. 结论`：逐条对 issue #237 的 5 条用户要求与 4 条验收硬指标给判定，每条写明证据来自第 3 节哪一段。
   第 3 节标题必须一字不差 `## 3. 原始输出`，supervisor 按这个标题抽 PR 正文。
3. 第 4 节里把「引擎侧尾巴记录（数字键、大写字母、空格、回车直通后仍记得到）」标成
   **探针未覆盖、待人工**，写清人工怎么打字验证。

### 不许

- 改实现、改 VERSION 第二位、夹带 `.cc/` 运行态文件；
- 文档里写 `/tmp`、缓存目录或带工具名的路径。

### 交付物

- 四节齐全的 `docs/verification/b20.md`；
- `huixin-smartpunct-probe`、`huixin-punct-probe`、`huixin-config-probe`、replay、`check-deb` 的原始输出；
- PR 正文「验证」段非空。

### 预算

最多 6 轮，构建最多 2 次。第 1 轮内先落文档骨架。

## 第 3 轮（补 URL 那条路；`closes: no`）

### 背景

第 2 轮 PR #241（`9f156ce`，代码与第 1 轮 `480d325` 逐字节相同）已合并进 main
（`8062d44`）。自动项全过：build、smartpunct 33/33、punct 75/75、config 15/15、
session 30/30、deb 0.2.1、check-deb 29/29、replay full 0.968 / holdout 0.881。

但 issue #237 第 3 条（URL 里的标点）在引擎里走不通：

- `inUrl()` 要求尾巴里出现 `://`，但 `contextTail` 只在 13 处追加
  （`grep -n appendContextTail src/huixin.cpp`）：候选、联想、标点本身、数字键、
  空格、回车、大写字母。
- `/` `&` `=` 不在标点表里，直通应用，**一个字符都不进尾巴**，所以引擎能拼出的
  尾巴最多是 `https:`，`://` 永远不出现，URL 规则在真机上不可达。
- 实测（直接调 `punctuationForKey`，`previous` 取引擎真能给的值）：
  `prev=https:` `key=.` → `。`；`prev=http://x` `key=.` → `.`。
  探针那条 `prev=http://example` 是手填了引擎造不出来的尾巴。
- `prev=HTTP` `key=:` → `:` 走的是「字母后只认 `; , . :`」，结果对，别动。

### 要做

1. `keyEvent` 末尾「没接住的键原样交给客户端」那段：无修饰键时可打印 ASCII 字符
   （至少 `/ & =`，同类字符一并处理）追加进 `contextTail`，语法用 `key.sym()`
   判范围即可，不要为几个字符建大表。
2. 把「按键 → 尾巴追加」抽成一个能直接调的小函数（`src/huixin.cpp` 里的
   `appendContextTail` 旁边即可），不要只为探针加 `#ifdef`。
3. `huixin-smartpunct-probe` 加一组顺序断言：`http` → `:` → `/` → `/` → `x` → `.`，
   每步经这个函数追加，最后一步断言输出 `.`；再来一组 `https` 同上，以及
   「空白之后再按 `.` 回全角」。断言行沿用 `smart: prev=… key=… out=… ok=1`。
4. `docs/verification/b20.md` §4.1 第 3 条按新证据重判，§4.3 只留探针真证不了的
   （引擎里 keyEvent 的接线）；四节结构别动。
5. `VERSION` 第三位 +1（现在是 0.2.1，改完是 0.2.2）。

### 不许

- 不许动第 1 轮的判定规则表与其它场景行为（数字、字母、退格还原、开关）；
- 不许改 `Punctuation` 与 `SmartPunctuation` 的默认值；
- 不许在 `keyEvent` 里加容器分配或文件 IO；
- 不许把探针手填 tail 当证据写进 §4。

### 交付物

- 直通 ASCII 进尾巴的实现 + 顺序断言原始输出；
- 四节齐全的 `docs/verification/b20.md`，§4.1 第 3 条有可复现证据；
- PR 正文「验证」段非空。

### 预算

最多 4 轮，构建最多 2 次。第 1 轮内先把尾巴追加与顺序断言落地。
