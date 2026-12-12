你在仓库 ~/dev/huixin-ime 里工作。先读 `src/core/pinyin_core.{h,cpp}`（候选组装、`matchesKeys()`）、`src/fcitx5/huixin.cpp`（`keyEvent` 字母分支）、`AGENTS.md`。

# 任务：B91 中英混输（M12 第一单）

## 目标

一段输入里同时有英文和中文时，不用切输入法、不用手动分段，直接混着打。

例：
- `hello中国` → 一次上屏就能出「hello中国」
- `用vim写代码` → 「用vim写代码」
- `npm install` → 空格分隔的两段英文原样上屏

## 规则（必须写死，不许自由发挥）

1. **英文词判定**：连续 ASCII 字母 ≥2 个，且不构成任何合法拼音音节切分时，按英文处理（例如 `vim`、`npm`、`ok`、`api`）
2. **混合串切分**：把输入串按「英文片段 / 拼音片段」切开，各自走各自的通道：
   - 拼音片段 → 现有候选通道
   - 英文片段 → 原样小写输出（首字母大写保持用户输入的大小写）
3. **不许因此变慢**：只在检测到「串里含不合法拼音片段」时才走混输路径，纯拼音输入路径一个分支都不许多
4. 现有纯拼音行为**一字节不许变**：`nihao`、`zhongguo`、`ji'an` 结果与 main 完全一致
5. 大小写：用户按 Shift 打的大写要保留（`Vim` 上屏 `Vim`，不转小写）

## 节奏硬约束（本轮特别要求，违反即判废）

- **第 6 分钟前**必须有一次对 `src/core/` 或 `src/fcitx5/` 的写入（不许只读不写）
- **Bash 调用上限 40 次**，Write/Edit 至少 8 次
- **第 10 分钟前**必须落 `docs/verification/b91.md` 骨架（五节齐全）

## 验收（硬指标，逐行贴原始输出）

新增 `huixin-mixed-probe`：
- `mixed: keys=hello中国 first=hello中国 ok=1`
- `mixed: keys=vim first=vim ok=1`（不译成「为吗」之类）
- `mixed: keys=Vim first=Vim ok=1`（大小写保留）
- `mixed: keys=npm first=npm ok=1`
- `pure: keys=nihao first=你好 ok=1`（纯拼音不回归）
- `pure: keys=zhongguo first=中国 ok=1`
- `pure: keys=ji'an first=吉安 ok=1`（撇号分词仍生效）
- `total=<n> pass=<n> fail=<n>`

另需：replay full `top1` 与 main 逐项相同（纯拼音不许动）；session 37/37、correction 34/34、split 12/12、smartpunct 99/99 不回归；`check-core-purity: ok`；check-deb ≥ 36/36；`docs/verification/b91.md` 含五节与原始输出。

## 硬规则

- 不许碰用户桌面；不许 git commit / push / 开 PR / 合 PR
- `src/core/` 不许 include fcitx5 头文件（b90 之后已分层，别破坏）
- `keyEvent` 里不许文件 IO
- 提交只加本单文件（不许 `git add -A`）
- `VERSION` 第三位 +1
