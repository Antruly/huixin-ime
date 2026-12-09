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
