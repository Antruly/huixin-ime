# 任务：retype 逐条判因，给出退格率的可救回上界（b76，Refs #488）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

## 背景

M9 已收口（`docs/verification/m9f.md` 七项全过），真实日志里下一处可量化的痛点是返工：
`retype=189`（189 / 2832 = 6.7%，M8 目标 ≤5%）、`retract=17`（0.6%，目标 ≤0.3%）。
这些事件从来没逐条判过因，所以不知道该改召回、改交互还是改排序。本单只判因、给上界，不改行为。

## 已核实事实

- 日志只读，路径 `~/.local/share/qingjian/records/input-log.jsonl`（1028710 字节，mtime 2026-12-10 23:13）。
  retype 事件自带三个字段，实读两行：
  ```
  {"t":"2026-12-03T21:56:55+08:00","event":"retype","before":"yguai","after":"ygai","of":21}
  {"t":"2026-12-03T23:34:12+08:00","event":"retype","before":"tub","after":"tup","of":53}
  ```
- `tools/replay.cpp:683` 起是 `attachRetype()`，已把 retype 按 `of` 挂回对应 commit，
  写进 `commit.retypeBefore` / `commit.retypeAfter`（字段声明在 `:408-413`）。
- `tools/replay.cpp:1565`、`:1903`、`:2113` 三处各自 `++stats.retype`（每条模式各数一次），
  汇总行在 `:1313` 打成 `retype=189 retract=17`。新选项不要动这三处。
- 选项解析在 `tools/replay.cpp:524` 附近的 usage 字符串，`--stats` 写表在 `:1689`。
  已有 rank 计算函数可直接复用（`recordRank()` 在 `:1245` 调用，rank 语义 `0` = 第一条、负数 = 定位不到）。
- 本机基线（`--mode full --weights-dir build/m9-weights`，2026-12-12 main `069da9b`）：
  ```
  commits=2832 top1=0.978 top3=0.995 mrr=0.987 avg_rank=0.132 miss=4
  retype=189 retract=17
  ```
  `--stats` 是另一口径（`commits=2892`），本单两套都贴、不混用。
- `VERSION` 当前 `0.2.50`；本单不动 `VERSION`（CI 的 version-bump 只看 `src/`、`data/`、
  `assets/icons/png/`、`CMakeLists.txt`，见 `.github/workflows/ci.yml:94`）。

## 要做

1. `tools/replay.cpp` 新增选项 `--retype-audit`（无参数）：读完整个日志后，把每条 retype 事件判进
   **唯一一桶**，判定用 `before` / `after` 两个字符串（ASCII 小写字母串，允许中间有 `'`）：
   - `truncated`：`after` 是 `before` 的真前缀（打多了，删掉尾巴）；
   - `extended`：`before` 是 `after` 的真前缀（漏打，补上尾巴）；
   - `typo`：`before` 与 `after` 等长、且排序后完全相同（换位 / 邻键替换）；
   - `redo`：其余（改主意、整串重打）。
   末尾必须打一行，字段顺序固定：
   ```
   retype_audit total=<n> truncated=<n> extended=<n> typo=<n> redo=<n>
   ```
   四桶之和 != `total` 时退出码 `1`（`total` 以日志里 retype 事件条数为准，不许过滤）。
2. 对 `extended` / `typo` / `redo` 三桶（`truncated` 不参与，它本来就该重打），用现有解码路径
   判「`before` 串能不能给出该事件的最终目标文本」：
   - `savable=`：能给出（任意名次，含负名次以外的一切已定位情况）；
   - `savable_top3=`：名次 `<= 2`。
   实现方式：直接调现有的解码 + 定位函数（与 `miss-audit` 同一路），不要新写解码器、
   不要改权重、不要给具体键值加特判。汇总行接在上面那行之后：
   ```
   retype_audit_savable audited=<n> savable=<n> savable_top3=<n>
   ```
   `audited` = 三桶之和；`savable_top3 <= savable <= audited` 不成立时退出码 `1`。
3. 逐条明细，字段顺序固定（制表符分隔），条数必须等于 `total`：
   ```
   retype\tbucket=<桶>\tbefore=<串>\tafter=<串>\tof=<上屏号>\tkeys=<该 commit 的 keys>\ttext=<目标文本>\trank=<名次或 -1>
   ```
   `rank` 只对 `extended` / `typo` / `redo` 有值（判定不了就写 `-1`）；`truncated` 固定写 `-1`。
   明细写 stdout，汇总行也写 stdout，`--retype-audit` 与其它模式同时给出时互不影响已有输出。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不改 `src/`、`data/`、`tests/`、`VERSION`、`build/m9-weights/`、`.github/`。
- 不改已有输出行（`commits=` / `events=` / `session_signals` / `miss_*` / `retype=… retract=…`）的格式与数值。
- 不针对具体键值、具体汉字加特判；不按 `after` 串反查词典来「凑」可救回。
- 不许在仓库外写一次性脚本，统计只用仓库自带的 `build/*-probe|replay` 与 shell 内 `awk`。
- 文档、注释、提交信息里不出现代理/IDE 工具名，不写关闭关键字。

## 交付物

- `tools/replay.cpp`：`--retype-audit` 实现 + usage 行补该选项。
- `docs/verification/b76.md`，必须有 `## 3. 原始输出`（PR 正文会自动摘这一节）：
  - `./build/huixin-replay --log ~/.local/share/qingjian/records/input-log.jsonl --retype-audit | tail -5`
    的汇总行与至少 5 条明细（四桶各至少 1 条；某桶真为 0 就注明「本语料无该桶」）；
  - `./build/huixin-replay --log … --retype-audit | grep -c '^retype'`（应等于 `total`）；
  - `./build/huixin-replay --log … --mode full --weights-dir build/m9-weights`（应与基线 `commits=2832 top1=0.978 … retype=189 retract=17` 逐字一致）；
  - `./build/huixin-replay --log … --mode logged --stats /tmp/b76-stats.tsv` + `cat` 该表；
  - `./scripts/build.sh` 末尾 8 行。
- `## 4. 结论` 一节按下面表格逐项核对，每项标「是 / 否」并指向 §3 的具体输出行：

  | 项 | 要求 |
  |---|---|
  | 四桶和 | `truncated + extended + typo + redo == total` |
  | total | 等于日志里 retype 事件条数（用 `grep -c '"event":"retype"'` 自行核一遍） |
  | 明细条数 | `grep -c '^retype'` 等于 `total` |
  | savable | `savable_top3 <= savable <= audited` |
  | 已有输出 | full 的 `commits/top1/top3/miss` 与 `retype=189 retract=17` 一字未变 |

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 12 轮，构建最多 2 次。第 2 次写文件前必须已经跑过一次 `--retype-audit` 并看到汇总行；
到第 8 轮汇总行还打不出来，就只交判死文档（写清卡在哪一行、哪一步），不要继续试。
