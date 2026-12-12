# 任务：retype 可救回缺口判因——102 条「目标解不出」分成两路（b77，Closes #491）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

## 背景

b76 已把 189 条 retype 判成四桶并给出可救回上界（`docs/verification/b76.md`，PR #490 已合）：
`audited=143 savable=41 savable_top3=13`，最乐观退格率 `(189-41)/2832 = 5.23%` 仍高于 M8 目标 5%。
剩下 102 条从 `before` 串根本解不出目标文本，但现在只有一个 `rank=-1`，分不清是「串自己解不出候选」
还是「有候选但目标不在表里」——前者要动解码/切分，后者是词典/生成缺口。本单只把原因分开，不改行为。

## 已核实事实

- 语料只读：`~/.local/share/qingjian/records/input-log.jsonl`（1028710 字节，mtime 2026-12-10 23:13），
  `retype` 事件 189 条，`commit` 事件 2941 条，`session` 4 条。
- 本机基线（2026-12-12 main `43f0df8`，`--retype-audit`）：
  ```
  retype_audit total=189 truncated=46 extended=8 typo=17 redo=118
  retype_audit_savable audited=143 savable=41 savable_top3=13
  退出码 0
  ```
  明细 189 条、每行 8 列，`truncated` 的 `rank` 恒为 `-1`。
- `tools/replay.cpp:714` 是 `long locate(const std::vector<huixin::Candidate> &, …)`：
  返回 `0` 起的下标，找不到返回 `-1`。
- `tools/replay.cpp:1803-1818` 是 b76 的 `retypeRank()`：先拒非小写字母（`'` 除外）直接返回 `-1`，
  再 `huixin::PinyinSession session(core.ime(), &core.corrector())`、
  `session.setLearningEnabled(false)`、`typeKeys(session, spellLetters(before))`，最后 `locate(...)`。
  本单复用这一段，不要另写解码器。
- `tools/replay.cpp:1869` 起是 `runRetypeAudit()`，四桶计数与 `savable` / `savableTop3` 在这里累加，
  两行汇总在 `:1927-1934`。新选项只加行，不动这些计数与已有输出。
- 选项解析在 `:3193-3205`（`--miss-audit` / `--retype-audit` 相邻），usage 串在 `:528-535`，
  互斥校验在 `:3374`，审计入口在 `:3490-3520`。
- `VERSION` 当前 `0.2.50`；本单不动 `VERSION`（`version-bump` 只看 `src/`、`data/`、
  `assets/icons/png/`、`CMakeLists.txt`，见 `.github/workflows/ci.yml:94`）。
- 102 是算术结果：`audited 143 - located 41`，不是抓来的常数。

## 要做

1. `tools/replay.cpp` 新增选项 `--retype-unlocated`（无参数，可与 `--retype-audit` 同时给，
   单独给时等价于「只跑审计 + 缺口判因」）。对 `extended` / `typo` / `redo` 三桶里
   `retypeRank()` 返回 `-1` 的事件逐条判**唯一**一类，按下面顺序，先命中先算：
   - `invalid_keys`：`before` 去掉 `'` 后不是纯小写 ASCII 字母（即 `retypeRank()` 第一段就返回的那种）；
   - `empty_decode`：建会话、`typeKeys()` 之后 `candidates()` 为空；
   - `target_missing`：有候选，但 `locate()` 找不到该事件的最终文本（与 `retypeRank()` 用同一个目标）；
   - `other`：其余。
   判定必须复用 `retypeRank()` 的同一路径（同一个会话构造方式、同一次 `spellLetters`），
   不许为了分类另造一条解码路径，也不许改 `savable` 的口径。
2. 末尾打一行，字段顺序固定：
   ```
   retype_unlocated audited=<n> located=<n> invalid_keys=<n> empty_decode=<n> target_missing=<n> other=<n>
   ```
   `audited` 取 `retype_audit_savable` 的 `audited`（本语料 143），`located` 取 `savable`（41）；
   四类之和 != `audited - located`（102）时退出码 `1`。该行在 `retype_audit_savable` 之后打印。
3. 逐条明细，制表符分隔，字段顺序固定，条数必须等于 `audited - located`：
   ```
   retype_unlocated_line\tbucket=<桶>\tbefore=<串>\treason=<类>\tkeys=<该 commit 的 keys>
   ```
   `bucket` 用 b76 已有的桶名；`keys` 取 b76 认到的那个 commit。明细打 stdout；
   与 `--retype-audit` 同时给时不得改变 b76 的明细顺序与两行汇总。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不改 `src/`、`data/`、`tests/`、`VERSION`、`build/m9-weights/`、`.github/`。
- 不改 b76 已有输出行（`retype\t…` 明细、`retype_audit`、`retype_audit_savable`、
  `commits=` / `events=` / `session_signals` / `miss_*` / `retype=… retract=…`）的格式与数值。
- 不针对具体键值、具体汉字加特判；不按 `after` 串反查词典来「凑」分类。
- 不许在仓库外写一次性脚本，统计只用 `build/*-probe|replay` 与 shell 内 `awk`。
- 文档、注释、提交信息里不出现代理/IDE 工具名，不写关闭关键字。

## 交付物

- `tools/replay.cpp`：`--retype-unlocated` 实现 + usage 行补该选项。
- `docs/verification/b77.md`，必须有 `## 3. 原始输出`（PR 正文会自动摘这一节）：
  - `./build/huixin-replay --log ~/.local/share/qingjian/records/input-log.jsonl --retype-audit --retype-unlocated | tail -3`
    的两行汇总与至少 3 条 `retype_unlocated_line` 明细；
  - `./build/huixin-replay --log … --retype-audit --retype-unlocated | grep -cP '^retype_unlocated_line\t'`（应等于 102）；
  - `./build/huixin-replay --log … --retype-audit`（单独给时仍与 b76 基线
    `total=189 truncated=46 extended=8 typo=17 redo=118`、`audited=143 savable=41 savable_top3=13` 逐字一致）；
  - `./build/huixin-replay --log … --mode full --weights-dir build/m9-weights`（应与 b76 基线
    `commits=2832 top1=0.978 top3=0.995 mrr=0.987 avg_rank=0.132 miss=4`、`retype=189 retract=17` 逐字一致）；
  - 同一命令连跑两次输出 `cmp` 相同；
  - `./scripts/build.sh` 末尾 8 行。
- `## 4. 结论` 一节按下面表格逐项核对，每项标「是 / 否」并指向 §3 的具体输出行：

  | 项 | 要求 |
  |---|---|
  | audited / located | `audited=143`、`located=41`，与 `retype_audit_savable` 同值 |
  | 四类和 | `invalid_keys + empty_decode + target_missing + other == 102` |
  | 明细条数 | `grep -cP '^retype_unlocated_line\t'` = 102 |
  | b76 口径不变 | `--retype-audit` 单独给时两行汇总与 b76 基线逐字一致 |
  | 已有输出 | full 的 `commits/top1/top3/miss` 与 `retype=189 retract=17` 一字未变 |

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 12 轮，构建最多 2 次。第 2 次写文件前必须已经跑过一次 `--retype-unlocated` 并看到汇总行；
到第 8 轮汇总行还打不出来，就只交判死文档（写清卡在哪一行、哪一步），不要继续试。
