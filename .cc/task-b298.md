你在仓库 ~/dev/huixin-ime 里工作。先读 `src/core/money.h/.cpp`（`moneyUpper()` 把数字串转大写金额）、`src/fcitx5/huixin.cpp` 的金额通道（`moneyKeys`/`refreshMoney`/`commitMoney`/`flushMoneyRaw`/`kMoneyBadge`，约 790–860 行与 1200–1230 行）与 `data`/`config.h` 里的 `Money` 选项，以及 `tools/money_probe.cpp`、`tools/money_key_probe.cpp`。

# 任务：B298 金额改成显式触发 `j/`——数字先正常上屏，打 `j/` 时读光标前数字弹出金额大写

## 用户原话

> 「包括你金额的也是可以这样处理啊，输入 12.7j/ 就出现金额转换」

## 目标（与 B297 算式同一套「数字先直通、触发符才介入」思路）

1. **删掉老的金额拦截**：现在打数字会被 `moneyKeys` 吞进缓冲、弹「金额：」候选、按 1 上屏大写，用户抱怨「1231 打不出来因为选 1 就上屏了」。改成：**数字与小数点一律正常直通上屏**，不再有 `moneyKeys` 缓冲通道和那个「金额：」候选。`Money` 配置项保留（默认 false）只为兼容旧配置，不再吞数字键、也不影响 `j/` 通道；`j/` 金额通道始终启用
2. **显式触发 `j/`**：在未组句（`session->empty()`）时打 `j` 再打 `/`（preedit 显示 `j/`），读当前光标前的 surroundingText 尾部的数字（支持整数、小数：`12.7`、`1234`、`1234.56`；最长 32 位；允许前面带 `¥`/`￥`），转大写金额：
   - **候选 1**：`壹拾贰元柒角`（`moneyUpper` 现有格式；如果现有函数只支持元整，补上角/分）
   - **候选 2**：`¥12.70`（数字格式化两位小数，可选）
   - **候选 3**：`人民币壹拾贰元柒角整`（带前缀版本）
   - 按数字选中 → `commitString` 上屏（文本记 `appendContextTail`；**不写学习权重**）
   - 选中后把 preedit 里的 `j/` 清掉（不留字符）
3. **不符合条件不弹**：光标前尾部不是数字、surroundingText 不可用、数字超长 → 不弹候选，`j/` 按原样（`j` 拼音 + `/` 分隔符）走普通输入
4. **`Esc` / 退格删 `j/`** → 退出该状态，行为同 B296（`v/` 菜单）那套状态机；密码框不介入
5. 探针：`huixin-probe --money-j`（或扩 `money_probe`）断言
   - surroundingText 尾 `12.7`，preedit `j/` → 候选 1 = `壹拾贰元柒角`
   - `1234` → `壹仟贰佰叁拾肆元整`（或现有口径，写清）
   - `1234.56` → `壹仟贰佰叁拾肆元伍角陆分`
   - surroundingText 尾 `abc` → 无候选
   - 打数字不在被吞：`keys=1231` → 立刻上屏 `1231`（无候选、无缓冲）
   - 原 `money_probe` 的老断言里被推翻的（默认关、数字直出）保留；新增断言全过
6. 文档 `docs/verification/b298.md`：写清新交互（数字直通 → `j/` 触发）、金额格式表、老通道已移除

## 验收（硬指标，贴原始输出）

- 新探针 / `money_probe` 全过（贴 total/pass）
- `huixin-key-probe`、`huixin-session-probe`、`huixin-smartpunct-probe` 不回归
- `./scripts/build.sh`、`check-deb`、`check-cli-selftest` 全过
- `VERSION` 第三位 +1

## 硬规则

- 不许碰用户桌面；不许 git commit / push / 开 PR / 合 PR；提交只加本单文件
- 文档不出现工具名与家目录绝对路径
