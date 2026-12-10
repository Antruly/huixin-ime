你在仓库 ~/dev/huixin-ime 里工作。先读 `src/huixin.cpp` 里 smartset 的 preedit 标记、`src/smartset.{h,cpp}`。

# 任务：B43 备用集标记改成符号，不用汉字「备」

## 问题

智能备用集激活时，preedit 尾部显示「·备」。用户反馈：汉字「备」会被误读成输入内容的一部分（和候选字混在一起分不清）。

## 要做的

1. 标记换成**符号**，且只占一个字符宽：`⌥`（首选）。备选 `◇`、`⇧`。选定一个常量，集中定义，方便以后改。
2. 标记与前文之间**不加空格**，直接贴附，例如 `jian⌥`
3. 标记颜色/样式不做要求（fcitx5 preedit 不支持分段着色），只保证**不与拼音粘连误读**
4. 退出备用集时标记必须干净移除，不留残字符
5. 不许影响主候选路径的 preedit（平时不出现任何标记）

## 验收（硬指标）

`huixin-smartset-probe` 追加，逐行打印原始输出：
- `mark: idle=3500 preedit=jian⌥ ok=1`
- `mark: exit timeout=10500 preedit=jian ok=1`（标记清除干净）
- `mark: none normal preedit=jian ok=1`（未激活时不出现标记）
- 原有 smart 断言全过；`total=<n> pass=<n> fail=<n>`

另需：punct 75/75、smartpunct 99/99、session 35/35、split 12/12 不回归；`--mode full` 的
`events` / `top1_all` / `top3_all` 与 main 逐项相同或更好（老口径 `top1` 命中数不降，分母变化
要在文档里算清），`--holdout 0.2` 两侧数字都贴；check-deb ≥ 31/31；
`docs/verification/b43.md` 贴原始输出。

## 硬规则

- 不许碰用户桌面；不许 git commit / push / 开 PR / 合 PR
- 提交只加本单文件（不许 `git add -A`）
- `VERSION` 第三位 +1
