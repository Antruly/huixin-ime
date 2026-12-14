# 任务：b105 第 4 轮——插入类两条（henxiang/zhenyi）进前 3，其余 3 条不许退（b105-r4，Refs #647）

closes: no

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

## 背景

第 3 轮（`task-b105-r3.md`）整窗耗在 `/tmp` 的副本工程里做九组试验，
最后被信号杀掉（Exit 137），主工作区 `src/` 一次没改，调度器判「代理未产出改动」出队。
本单换口径：**只在主工作区改 `src/`，不在副本里试**。范围也收到最小——
只做插入类那两条，另 3 条原串解码顺位不动。

b105-r2（PR #654，`70cb4a2`）已把 `savable_top3` 从 38 抬到 40。issue 647 的 7 条里
剩 5 条停在 `rank=4`，分两类，本单只做第一类：

- 插入类（`rule=insert`）：`henxiang → 横向`、`zhenyi → 争议`，目标作为纠错候选
  排在 4 条原串解码结果之后；
- 原串解码类：`gdong → 滚动`、`lduang → 两段`、`xxibidui → 详细`，名次由词频顺位决定，
  **本单不碰**。

## 已核实事实

审查侧在 `origin/main = 0977d0e`（`VERSION` 0.3.19）用冻结数据根实测
（`weights.tsv` sha256 `82dd9e9b…a899`，`input-log.jsonl` sha256 `a4850070…3104`，
`XDG_DATA_HOME` 与 `--weights-dir` 均指该拷贝）：

```text
retype_audit total=189 truncated=46 extended=8 typo=17 redo=118
retype_audit_savable audited=143 savable=61 savable_top3=40
```

以上是写单时（`0977d0e`）的数字。开工时若 `origin/main` 已经前进
（比如 b106-r2 先合入），**改前基线换成任务分支起点那次提交**，按同一冻结口径先重量一遍，
两侧 sha 与两段原始输出都写进 §3.1；门槛里的 `savable=61`、`audited=143`、四桶计数
以你实测的改前值为准，与上面不同就先把差异写进 §4，再改代码。

两条插入类的 `--keys`（同一冻结数据根，名次 0 起算）：

```text
henxiang  0 很像  1 很想  2 分享  3 很香  4 横向  correction=true  rule=insert
zhenyi    0 真意  1 真义  2 珍惜  3 珍异  4 争议  correction=true  rule=insert
```

对照：r2 已经变好的 `shanc → 上传`、`yixiea → 一下` 现在都在第 2 名，
说明插入类候选的落位是可以调的，但当时只覆盖了「多打一位 / 删末位仍是合法全拼」那一支。

## 要做

1. 先判因，写进 `docs/verification/b105-r4.md` §1：这两条在
   `src/core/pinyin_core.cpp` 里走哪一处插入（`kMissingKeyPosition` / `kCorrectionItem` /
   学习目标那一支），被哪一个条件挡在第 4 名之后。逐条对得上代码行号，别只写结论。
2. 只改一处入口，让「音节内少一个字母」的插入候选落到 `rank <= 2`。
   不许按串特判：代码里不出现 `henxiang`、`zhenyi` 字面量，不加串表。
3. 每改一处就复跑这两条 `--keys`，把原始输出贴进 §3.2，再决定下一步；不许一次改五处再量。
4. 冻结口径跑改前（任务分支起点的构建）与改后的 `--retype-audit`，两段原始输出进 §3.1；
   full 与 `--holdout 0.2` 的 `--report-diff` 计数进 §3.3；21 组既有探针逐项进 §3.4；
   `./scripts/build.sh` 与 `./scripts/build.sh --deb` 末尾进 §3.5。

## 硬门槛

- `savable_top3 >= 42`；`savable = 61`、`audited = 143` 不减，四桶
  （`truncated=46`、`extended=8`、`typo=17`、`redo=118`）不变；
- `henxiang`、`zhenyi` 都进前 3（`rank <= 2`）；
- full 与 holdout 两侧 `moved_out_of_top3=0`；`duoguimk`、`quge` 名次与改前基线相同；
- 已变好的一条都不许退：`ydao` 1、`jping` 1、`shru` 2、`shanc` 2、`yixiea` 2、
  `gdong` 4、`lduang` 4、`xxibidui` 4、`shji` 16；
- 21 组既有探针 `total/pass` 与改前基线逐项相同；
- `VERSION` 开工先 `cat VERSION` 现读，只动第三位。

不达标就照实写进 §4 说明卡在哪条，不许改阈值、不许换数据根、不许只挑好看的子集。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不在 `/tmp` 或仓库外复制工程做试验：所有构建都在主工作区 `./scripts/build.sh`，
  探针用 `./build/` 下已构建的二进制。上一轮就是这样整窗耗光被杀的。
- 不改 `data/`、`assets/`、`tests/`；不动 `weights.tsv`；不留调试钩子（`getenv` / `fprintf`）。
- 不改原串解码顺位去凑数（`gdong` / `lduang` / `xxibidui` 三条本单不碰）。
- 文档里不出现本机绝对路径，不写「自动项全过」这类没有原始输出的结论。
- 文档、注释、提交信息里不出现代理/IDE 工具名。

## 交付物

- `src/` 的一处入口改动 + `VERSION` 第三位 +1。
- `docs/verification/b105-r4.md` 六节齐全，`## 3. 原始输出` 五小节全为真实输出，
  `## 4. 结论` 逐条核对上面 6 条硬门槛。
- `./scripts/build.sh` 与 `./scripts/build.sh --deb` 都能过，包名与 `VERSION` 一致。
- PR 正文写 `Refs #647`（7 条全进前 3 才允许 `Closes #647`）。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 2 轮，构建最多 3 次。工具预算：Bash 调用不超过 60 次。

- 第 6 次工具调用之前写出 `docs/verification/b105-r4.md` 骨架（六节标题 + 冻结口径命令写满）；
- 第 10 次工具调用之前必须已改过 `src/`（哪怕先改常数再量）；
- 第 1 轮结束前 §3.1、§3.2 必须落地；第 2 轮只补 §3.3–§3.5 与 §4。

到预算还没达标，就在 §4 写清卡在哪条门槛、为什么，不许留「待填」。
