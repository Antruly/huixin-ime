# 任务：新增 `scripts/measure.sh` 统一度量入口（b136，Closes #767）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

## 背景

复核侧每一轮都手工拼同一套命令（建 worktree、生成权重、`--mode full`、`--holdout`、perf、session、24 键 md5、`--deb`），
命令散在任务单/PR 正文/验收文档里各写一遍，数字口径跟着写的人变，最近三轮判废（b130、b130-r2、b130-r3）都直接源于此。
本单只做**度量入口**：一条命令把全套原始输出落进一份 markdown，不改引擎、不改排序、不碰候选生成。

## 已核实事实

- 口径：`origin/main = 3206a41`，`VERSION = 0.3.36`。本机构建走本地前缀 `~/.local/opt/huixin-deps/usr`。
- 两处数据根本来就分叉（本机实测，2026-12-15）：

  ```text
  -rw-rw-r-- 1 zwy zwy 1028831 Dec 13 20:11 ~/.local/share/qingjian/records/input-log.jsonl   3670 行
  -rw------- 1 zwy zwy  150711 Dec 14 21:06 ~/.local/share/huixin/learning/weights.tsv         2074 行
  md5: 834027700d419afe7e6eb0dd357f6767  input-log.jsonl
       5eed26deded98aee0c19dc1ff9edf8fc  weights.tsv
  ```

  `src/core/platform.h:11` 注释：数据根「Linux 上等于 `$XDG_DATA_HOME/huixin`，缺省 `~/.local/share/huixin`」；
  回放日志仍在旧品牌目录 `qingjian`。`docs/verification/b119.md` §2 用 `qingjian` 根、`b133.md` §1 用 `huixin` 根，两套写法并存。
- `huixin-replay` 用法第一行（`./build/huixin-replay --help`）：`--log <path> [--mode logged|base|session|full] [--report <tsv>] [--report-detail] … [--weights-dir <dir>] [--holdout <ratio>] … [--retype-audit]`。
  `--weights-dir <dir>` 读的是 `<dir>/learning/weights.tsv`（`tools/replay.cpp:2364-2367`：`std::filesystem::path(options.weightsDir) / "learning" / …`）。
  `--retype-audit` **不吃** `--weights-dir`，候选表来自 `platform::dataDir()`（`$XDG_DATA_HOME/huixin`）。
- 权重夹具生成入口是 `huixin-import`（`CMakeLists.txt:149`）：
  `用法: huixin-import --from <dir> [--to <root>] [--replace]`，`--from` 是**源 learning 目录**，产物写 `<root>/learning/weights.tsv`。
  实测：`./build/huixin-import --from ~/.local/share/qingjian/learning --to <临时根> --replace` →
  `weights=2172 weights_skipped=0 bad_lines=0 ngram=4248 ngram_bad_lines=0`，产物 `<临时根>/learning/weights.tsv` 2172 行（退出 0）。
- `huixin-perf-probe` 判 p99 要 `--repeat 3` 取最差轮；样本量写清（本机全量 11014 样本）。
- `huixin-session-probe --cases tests/session/cases.tsv`，当前基线 38/38。
- `scripts/` 现有 `build.sh`、`check-deb.sh`、`check-core-purity.sh`、`check-delivery.sh`、`review-gate.sh`、`merge-pr.sh` 等，**没有**统一度量入口。
- `docs/DEVELOPMENT-PROCESS.md` §4「门禁（合并前必须全绿）」是 markdown 表格（第 42–55 行，8 行门禁），最后一行是「审查放行标签」。
- `version-bump` 只对 `^(src/|data/|assets/icons/png/|CMakeLists.txt)` 的改动要求 `VERSION` 变更；**本单不动这些**，
  所以 `VERSION` 保持 `0.3.36`，不许抬。

## 要做

1. 新增 `scripts/measure.sh`（`chmod +x`，`set -euo pipefail`，`cd "$(dirname "$0")/.."`）：
   - 参数 `--log <jsonl>`、`--weights-root <dir>`、`--out <md>`。缺省：`--log` 先看 `$XDG_DATA_HOME/qingjian/records/input-log.jsonl`，
     不存在退到 `$HOME/.local/share/qingjian/records/input-log.jsonl`，再退到 `$HOME/.local/share/huixin/records/input-log.jsonl`；
     `--weights-root` 缺省取 `huixin-import` 的临时根（见第 2 条），`--out` 缺省 `build/measure-$(date +%Y%m%d-%H%M%S).md`。
   - 开头把解析结果、存在性、字节数、行数、`md5sum` 原文打进输出；任何一个必需文件缺失就打印**一行**
     `measure: 缺 <路径>` 到 stderr 并 `exit 2`，不写半截报告。
2. 固定序列，**每步的完整原始 stdout/stderr 落进 `--out` 的 markdown 围栏代码块**，节标题带步骤名：
   1. `huixin-import --from <日志同级的 learning 目录> --to "$tmp" --replace`（`mktemp -d` 临时根，`trap` 清理；
      **绝不写真实 `~/.local/share/huixin/`**）；
   2. `./build/huixin-replay --log <log> --mode full --weights-dir "$tmp" --report "$tmp/full.tsv"`；
   3. `./build/huixin-replay --log <log> --mode full --holdout 0.2 --weights-dir "$tmp" --report "$tmp/holdout.tsv"`；
   4. `./build/huixin-perf-probe --log <log> --repeat 3`；
   5. `./build/huixin-session-probe --cases tests/session/cases.tsv`；
   6. `./build/huixin-replay --log <log> --retype-audit`；
   7. 24 键 `--keys | md5sum` 逐行（清单与 `docs/verification/b135.md` 一致：
      `nihao women jintian gongzuo xiexie shijian zhongguo panduan huixin shurufa beijing tongxue kaifa
      wancheng xiangmu diaoshi ruanjian ceshi wangluo xitong anquan sudu tishi wenzhang`）；
   8. `./scripts/build.sh` 与 `./scripts/build.sh --deb`、`./scripts/check-deb.sh build/huixin-ime_*.deb`。
3. 每节前后写同机环境：`uptime`、`/proc/pressure/cpu`、`/proc/pressure/io`、`VERSION`、`git rev-parse HEAD`、
   日志与权重表的前后 `md5sum`（证明没写真实学习表）。
4. 收尾一行 `MEASURE_DONE=1`；任一步退出码非零则写 `MEASURE_FAILED=<步骤名>` 并以非零退出，
   **后续步骤不再跑**，不许把半截数字当结论。
5. `docs/DEVELOPMENT-PROCESS.md` §4 门禁表加一行：度量统一走 `scripts/measure.sh`（覆盖 full/holdout 两侧与 `--report-diff` 基线）。
6. 全程不执行 `fcitx5`、`dpkg -i`、`apt`、`systemctl`；产物只落 `build/` 与 `--out` 指定路径。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不改 `src/`、`data/`、`CMakeLists.txt`、`VERSION`、`.github/`（本单只动 `scripts/` + 一份文档）。
- 不往 `~/.local/share/huixin/learning/` 写任何东西；不修改 `~/.config/fcitx5/`。
- 文档、注释、提交信息里不出现代理/IDE 工具名。

## 交付物

- `scripts/measure.sh`（含上面 8 节序列与失败短路）、`docs/DEVELOPMENT-PROCESS.md` §4 新行。
- `docs/verification/b136.md`，必须有 `## 3. 原始输出`（PR 正文自动摘这一节）：
  - `./scripts/measure.sh --out /tmp/m1.md` 的完整终端输出 + `/tmp/m1.md` 里 `MEASURE_DONE=1` 与 8 个节标题的行号清单；
  - 连跑两次的 `--keys` 24 行 md5 与 `full` 报表 `md5sum`（两次相同），以及 `weights.tsv` 前后 md5 相同；
  - `./scripts/measure.sh --log /nonexistent.jsonl` → 退出 2、只有一行 `measure: 缺 …`（贴 `echo $?`）；
  - 把 `check-deb.sh` 临时换成 `exit 1` 的那次 → `MEASURE_FAILED=` 原文与退出码（改完立刻还原，贴 `git status` 证明干净）；
  - `./scripts/build.sh` 末尾 8 行。
- `## 4. 结论` 一节逐条核对上面每个验收点，缺一条就写「否」并说明卡在哪。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 30 轮，构建最多 3 次。**第 3 次 Bash 之前先写出 `docs/verification/b136.md` 骨架**（节标题 + 口径写满），
第 8 次 Bash 之前 `scripts/measure.sh` 必须已经落盘并跑通一次。交付自检只认 `docs/verification/` 本轮有改动：
文档缺失时整轮判废，代码连同分支一起丢。数字边跑边填，收尾必须给真实输出，不许只写「自动项全过」。
