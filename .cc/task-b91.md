你在仓库 ~/dev/huixin-ime 里工作。先读 `src/core/pinyin_core.{h,cpp}`（候选组装、`matchesKeys()`、`Corrector` 入口）、`src/fcitx5/huixin.cpp`（`keyEvent` 字母分支）、`AGENTS.md`。

# 任务：B91 中英混输（M12 第一单）

## 目标

一段输入里同时有英文和中文时，不用切输入法、不用手动分段，直接混着打。

例（左边是现 main 的实测结果，右边是本单要达到的）：

| keys | main 现状 | 本单目标 |
| --- | --- | --- |
| `vim` | `避免`（`rule=neighbor source=bim`） | `vim` |
| `hello` | `和来咯`（`rule=-`） | `hello` |
| `npm` | `那么`（`rule=delete source=nm`） | `npm` |
| `nihaovim` | `你好避免` | `你好vim` |

基线出处：`./build/huixin-probe --keys <串>` 在 `origin/main = 0.3.1` 上逐条跑出来的首条，开工先复跑核对。

## 缓冲区只接受 ASCII（写死，不许绕）

`PinyinSession` 的 ascii buffer 对非 ASCII 直接抛 `std::invalid_argument`——实测
`./build/huixin-probe --keys 'hello中国'` 打印 `terminate called after throwing an instance of 'std::invalid_argument'` /
`what():  ascii only buffer only accept ascii only string`。

所以：

- 「中英混输」一律用 **ASCII 串** 表达，禁在探针里给含中文的 keys，禁为它加 catch/旁路/特判；
- 不许把上屏后的文本反喂回 buffer 来假装覆盖了 `hello中国`；
- 验收只用 ASCII 串，中文只出现在期望的上屏结果里。

## 规则（必须写死，不许自由发挥）

1. **英文片段判定**：连续 ASCII 字母 ≥2 个，且在该位置不构成任何合法拼音音节切分时，按英文处理（`vim`、`npm`、`ok`、`api`、`hello`）
2. **混合串切分**：按「拼音片段 / 英文片段」切开，各自走各自通道：
   - 拼音片段 → 现有候选通道
   - 英文片段 → 原样输出，保留用户输入的大小写
   - 切分取**最长合法拼音前缀**（`nihaovim` → `nihao` + `vim`），不许切成 `ni` + `haovim`
3. **不许因此变慢**：只在串里出现「不合法拼音片段」时才走混输路径，纯拼音路径一个分支都不许多
4. **纠错/模糊通道不许抢**：`vim` 现在被 `Corrector` 改成 `bim` 再给「避免」，混输判定必须先于纠错生效
5. 现有纯拼音行为**一字节不许变**：`nihao`、`zhongguo`、`ji'an` 结果与 main 完全一致
6. 大小写：用户按 Shift 打的大写要保留（`Vim` 上屏 `Vim`，不转小写）

## 节奏硬约束（本轮特别要求，违反即判废）

- **第 6 分钟前**必须有一次对 `src/core/` 或 `src/fcitx5/` 的写入（不许只读不写）
- **第 8 次 Bash 之前必须改过 `src/`**；Bash 总调用上限 **30 次**，Write/Edit 至少 8 次，一次 Bash 只跑一条命令
- **第 10 分钟前**必须落 `docs/verification/b91.md` 五节骨架（节标题 + 口径写满）
- 到第 40 分钟还没达标：把实测值与差值写进 §5 交判死文档，收工，不许继续试、不许改范围

## 验收（硬指标，逐行贴原始输出）

新增 `huixin-mixed-probe`：

- `mixed: keys=vim first=vim ok=1`
- `mixed: keys=Vim first=Vim ok=1`（大小写保留）
- `mixed: keys=npm first=npm ok=1`
- `mixed: keys=hello first=hello ok=1`
- `mixed: keys=nihaovim first=你好vim ok=1`
- `mixed: keys=vimnihao first=vim你好 ok=1`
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
- `VERSION` 第三位 +1（开工时 `cat VERSION` 现读，别照抄文中的 0.3.1）
