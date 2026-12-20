你在仓库 ~/dev/huixin-ime 里工作。先读 `src/fcitx5/huixin.cpp` 的 `keyEvent`（参考金额通道 `moneyKeys` 那段的「preedit 只显示自建缓冲 + 候选一条」写法，约 1400 行前后；以及 `updateUI` 里 `preedit` 显示 `state->moneyKeys` 的处理）。

# 任务：B297 算式计算候选——打完 `12+12=` 弹两条候选：1 保留算式带结果、2 只留结果

## 用户原话

> 「还有数学计算，比如打 12+12= 按等于了，你可以显示2个选项，1是直接出计算数据，2是直接输出值前面的运算自动移除」

## 口径（照此实现）

**算式本身不拦，直接上屏到应用**（用户原话：「正常你是不是不需要显示输入法的显示框，直接上屏」）：打 `1`、`2`、`+`、`1`、`2` 这些键**不进 preedit、不弹候选**，就让它们正常落到文本框里（`12+12` 已经显示在应用中）。只有按到 `=` 时才介入：

- 按 `=`：读当前光标前的 surroundingText 尾部，匹配「由 `0-9 . + - * / ( ) %` 组成、以数字或 `)` 结尾」的算式（最长 64 字符）；**并且必须是真正的算式**（至少含一个运算符 `+ - * / %`，算出来不报错、不除零）→ 才**弹出候选**（preedit 不显示输入框，或只显示一条轻提示）：
  - **1 号**：`=24`（在已上屏算式后面**追加** `=结果`，不删除任何已有文本）
  - **2 号**：`24`（**替换**：删除已上屏的算式，写入结果；用 `deleteSurroundingText` 删掉算式长度，再 `commitString`）
  - **3 号**：`12+12`（保留原式、不带等号、也不计算——等于「我刚才就是写算式」，按它只补一个 `=` 或不做事，写清楚）
  - **4 号**：`二十四`（结果的中文读法，金额/发票场景）
- **不符合算式就不出现候选**（用户原话：「只有符合运算的时候才出现能不能」）：纯数字 `123=`、`abc=`、`12+`（不完整）、`12++=`、除零、超长、surroundingText 不可用 → **不弹任何候选**，`=` 直接按字面输出
- 按 `Esc` 或继续打别的 → 候选收起，`=` 键按字面输出
- 除不尽保留 4 位小数去尾零（`10/3=` → `3.3333`），整数不加 `.0`；支持括号、`* /` 优先、`%` 取余、负结果（`3-5=` → `-2`）
- **不写学习权重**；密码框内不介入（沿用 `loggable`/密码框判定）

## 要做的

1. `src/core/` 新增纯函数（如 `expr_eval.h/.cpp`）：`std::optional<std::string> evalArith(std::string_view expr)`，手写递归下降（**不得用 system()/shell/脚本**），拒绝非法字符与超长表达式（≤ 64 字符）
2. `huixin.cpp` 在 `keyEvent` 里加该通道的状态（`State` 新字段：`calcKeys`/`calcActive`/`calcResults`），仅在 `session->empty()` 且未进其它通道时生效；`updateUI` 里 preedit 用 `calcKeys`、候选两条（序号 1/2 可见，沿用现有候选组件与主题）
3. 探针：`huixin-probe --calc` 断言
   - 打 `12+12` 后的 surroundingText 为 `12+12` 且 **无候选**
   - 再打 `=`（surroundingText 尾为 `12+12`）→ 候选 `["=24","24","12+12","二十四"]`
   - 按 `1` → commit `=24`；按 `2` → deleteSurroundingText(4) + commit `24`；按 `4` → commit `二十四`
   - `keys=(3+5)*2=` 的 surroundingText → 候选第 1 条 `=16`、第 2 条 `16`
   - `10/3=` → 第 2 条 `3.3333`
   - `5/0=` → 无候选（不崩）
   - surroundingText 为空/不可用 → 无候选，`=` 字面输出
   - `12++=` → 无候选不崩；`3-5=` → `-2`
4. 文档 `docs/verification/b297.md` 写清口径、优先级/精度规则、探针原始输出

## 验收（硬指标，贴原始输出）

- `huixin-probe --calc` 全过（贴 `total=… pass=…`）
- 回归探针不倒退：`huixin-key-probe`、`huixin-session-probe`、`huixin-smartpunct-probe`、`huixin-money-probe` 各贴 total/pass
- `./scripts/build.sh`、`check-deb`、`check-cli-selftest` 全过
- `VERSION` 第三位 +1

## 硬规则

- 不许碰用户桌面；不许 git commit / push / 开 PR / 合 PR；提交只加本单文件
- 文档不出现工具名与家目录绝对路径
