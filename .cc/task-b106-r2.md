# 任务：b106 第 2 轮——接回 `af359e4` 的实现，把 `docs/verification/b106.md` 的原始输出补全（b106-r2，Refs #527）

closes: no

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 六节不要增减。

## 背景

第 1 轮 PR #656（commit `af359e4`）判废，原因不是实现，是**证据**：`docs/verification/b106.md`
整篇「待填」，§2、§3、§4 零原始输出，PR 正文因此也只有「待填」。实现本身（整串是合法单音节时
补一条 `tu|an` / `xi|an` 的受限双读切分）保留，本轮接回复核。

## 已核实事实

- 第 1 轮分支 `task/task-b106-1214094534`，commit `af359e4f58e07def954068eeb59638ee86fa031c`，
  改动 5 个文件：`src/core/correction.cpp`（+39，`appendSplitReadings`）、`src/core/correction.h`、
  `src/core/pinyin_core.cpp`（`kReadingSplitCandidates=10`、`kReadingSplitLead=1.0`、
  `kReadingSplitPosition=3`，并放开 `appendSegmentCandidates` 对合法单音节的早退）、`VERSION`、
  `docs/verification/b106.md`（只有骨架）。
- 第 1 轮构建与 CI 绿（build 22.04/24.04、lint、version-bump 全 pass），只有 review-gate 因缺标签失败。
- 冷启动基线（`XDG_DATA_HOME=$(mktemp -d)`，无 `weights.tsv`）在 `origin/main`（`ee8a0be`，0.3.19）上成立：
  `--keys tuan` 前 12 条无「图案」、`--keys xian` 前 12 条无「西安」；`--keys "tu'an"` 第 0 条是「图案」。
- `fangan`→方案、`jinan`→济南 改前即为第 0 条，属回归对照。

## 要做

1. 从 `origin/main` 开分支，`git cherry-pick af359e4^..af359e4` 只取 `src/` 与 `VERSION` 的改动
   （验收文档本轮重写，不要照抄第 1 轮的空骨架）。
2. `./scripts/build.sh` 跑通，按下面的口径实测并把**真实输出**写进 `docs/verification/b106.md`：
   - §2 改前基线：用 `origin/main` 的构建（可 `git stash`/副本）跑 `--keys tuan`、`--keys xian`
     前 12 条，附 `rule=`；
   - §3.1 改后 `--keys tuan`、`--keys xian` 前 12 条，逐行标出「图案」「西安」第几名；
   - §3.2 `--keys fangan`、`--keys jinan` 改后仍是第 0 条；
   - §3.3 `--keys "tu'an"`、`--keys "xi'an"` 对照；
   - §3.4 `--retype-audit` full 与 holdout 各一行 `retype_audit_savable`，`--report-diff`
     的 `moved_out_of_top3` 与 `moved`；
   - §3.5 `./scripts/build.sh` 末尾 8 行、`./scripts/build.sh --deb` 出包文件名。
3. §4 逐条核对：`tuan`/`xian` 第 0 条未变、图案/西安进前 10、`fangan`/`jinan` 未退、
   `moved_out_of_top3=0`。任一条没做到就写实测数字并说明原因，**不许写「待填」**。
4. 文档不得含「待填」「TODO」「（略）」字样；PR 正文只摘 §3，所以 §3 必须自成一体。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不改 `data/`、`assets/`、`tests/`；不动 `weights.tsv`。
- 不为凑指标改判据（不改 `savable_top3` 的 `rank <= 2` 口径、不改语料）。
- 不把第 1 轮的空骨架文档稍作填充就交。
- 文档、注释、提交信息里不出现代理/IDE 工具名。

## 交付物

- `src/` 下第 1 轮实现（cherry-pick 自 `af359e4`，可做最小修正）。
- 重写的 `docs/verification/b106.md`：§2 基线、§3 五小节原始输出、§4 结论，全部实数据。
- `VERSION` 第三位相对 `origin/main` +1。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 3 轮，构建最多 3 次。第 1 轮结束前 §3.1 必须已贴出改后两条串的原始输出（哪怕未达标）；
第 2 轮补齐 §3.2–§3.5；到预算没做到就把现状写进 §4，不许留「待填」。
