# 任务：b105 第 3 轮——剩下 5 条 rank=4 少键串进前 3（b105-r3，Refs #647）

closes: no

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

## 背景

b105-r2（PR #654，`70cb4a2`）接回了第 1 轮实现：`savable_top3` 38 → 40，
`shanc → 上传`、`yixiea → 一下` 从第 4 名进到第 2 名。issue 647 列的 7 条里
还剩 5 条停在 `rank=4`，`docs/verification/b105-r2.md` §6 已把它们记成遗留。
本单只做这 5 条。

## 已核实事实

审查侧在 `origin/main = 70cb4a2`（`VERSION` 0.3.19）的独立 worktree 完整构建后，
用冻结数据根实测（`weights.tsv` sha256 `82dd9e9b…a899`，
`input-log.jsonl` sha256 `a4850070…3104`）：

```text
$ XDG_DATA_HOME=/tmp/hx-b105-r2-frozen ./build/huixin-replay \
    --log "$HOME/.local/share/qingjian/records/input-log.jsonl" \
    --retype-audit --weights-dir /tmp/hx-b105-r2-frozen
retype_audit total=189 truncated=46 extended=8 typo=17 redo=118
retype_audit_savable audited=143 savable=61 savable_top3=40
```

5 条目标串的 `--keys`（同一冻结数据根，0 起算）：

```text
henxiang  0 很像  1 很想  2 分享  3 很香  4 横向  correction=true   rule=insert
zhenyi    0 真意  1 真义  2 珍惜  3 珍异  4 争议  correction=true   rule=insert
gdong     0 广东  1 股东  2 主动  3 感动  4 滚动  correction=false
lduang    0 路段个 1 路段 2 垄断  3 两端  4 两段  correction=false
xxibidui  0 信息比对 1 信息 2 学习 3 消息 4 详细  correction=false
```

分两类：

- `henxiang`、`zhenyi`：目标是 `rule=insert` 的纠错候选，排在 4 条原串解码结果之后；
- `gdong`、`lduang`、`xxibidui`：目标本身就是原串解码候选，名次由词频顺位决定。

b105-r2 改的「多打一位、删末位仍是合法全拼就跳过召回」只作用于插入类召回，
这两类都碰不到——所以本轮不能再沿那条路加条件。

## 要做

1. 先判因：这 5 条各自走哪条通道（插入类召回 / 原串解码），被哪一处判定、
   或哪一种顺位挡住，写进 `docs/verification/b105-r3.md` §1，逐条对得上。
2. 只挑**一类**通道落地最小改动，不许按串特判（代码里不许出现 `henxiang`、
   `gdong`、`xxibidui` 这类字面量，也不许加一张串表）。
3. 冻结口径跑改前（`70cb4a2`）/改后两套 `--retype-audit`，原始输出整段进 §3.1；
   5 条逐条名次进 §3.2；full 与 holdout 的 `--report-diff` 计数进 §3.3；
   21 组探针逐项进 §3.4；`./scripts/build.sh` 与 `--deb` 末尾进 §3.5。

## 硬门槛

- 5 条里**至少 2 条**进前 3（`rank <= 2`），`savable_top3 ≥ 42`；
- `savable = 61`、`audited = 143` 不减，四桶计数
  （`truncated=46`、`extended=8`、`typo=17`、`redo=118`）不变；
- full 与 holdout 两侧 `moved_out_of_top3=0`、`moved=0`；
  `duoguimk`、`quge` 名次与 `70cb4a2` 相同；
- b103-r4 已变好的七条（`ydao` 1、`jping` 1、`shru` 2、`gdong` 4、
  `lduang` 4、`xxibidui` 4、`shji` 16）一条都不许变差；
- 21 组既有探针 `total/pass` 与 `70cb4a2` 逐项相同；
- `VERSION` 只动第三位（0.3.19 → 0.3.20），第二位、第一位不动。

不达标就照实写进 §4 说明卡在哪，不许改阈值、不许换数据根、不许只挑好看的子集。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不改 `data/`、`assets/`、`tests/`；不动 `weights.tsv`；不新增留在 `src/` 里的调试钩子。
- 不在文档里写「自动项全过」这类没有原始输出的结论。
- 文档、注释、提交信息里不出现代理/IDE 工具名。

## 交付物

- `src/` 的最小改动（一类通道，一处入口）。
- `docs/verification/b105-r3.md` 六节齐全，`## 3. 原始输出` 五小节全有真实输出，
  `## 4. 结论` 逐条核对上面 6 条硬门槛。
- `./scripts/build.sh` 与 `./scripts/build.sh --deb` 都能过，包名与 `VERSION` 一致。
- PR 正文：只有 7 条全部进前 3（`savable_top3=45`）才写 `Closes #647`，
  否则写 `Refs #647`。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 2 轮，构建最多 3 次。第 10 分钟前先建 `docs/verification/b105-r3.md` 骨架
（六节标题与冻结口径命令写满），再动 `src/`。第 1 轮结束前 §3.1、§3.2 必须落地；
第 2 轮只补 §3.3–§3.5 与 §4。到预算还没达标，就在 §4 写清卡在哪条门槛、为什么。
