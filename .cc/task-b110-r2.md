# 任务：retype 少键串落位重做——两条进前 3 且不许倒扣（b110-r2，Refs #675）

closes: no

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

## 背景

`#675` 的终点是 `savable_top3 49 → ≥53`。b109 做到 51，b110（PR #683）没做到：改后反而
51 → 49，把原本第 2 名的 `两段`、`详细` 压到第 4，七条目标一条没进前 3。已打回，本单重做，
判据不变，另加一条「不许倒扣」的硬门槛。

## 已核实事实

本轮在 `origin/main = d70a8da`（`VERSION` 0.3.26）上实测，命令原样可跑。冻结根
`/tmp/hx-frozen-b110` 的 `sha256` 与 b110 任务单一致，对不上就不是同一份数据：

```text
4029eeb513c371914273380db5308009462502530927e3740f23f51cee3321c6  ngram.tsv
98eeffd172214aa510e62878f1507d6b3746b3881e18c76f410f7f7101ceaa88  weights.tsv
```

基线尾两行（`origin/main`，2026-12-14 18:40 实测）：

```text
retype_audit total=189 truncated=46 extended=8 typo=17 redo=118
retype_audit_savable audited=143 savable=65 savable_top3=51
```

七条目标的当前 `rank`（同一命令的 `retype` 行，行尾最后一列）：

```text
before=gdong    after=gundong    keys=gundong    text=滚动    rank=2
before=yxji     after=youxianji  keys=youxianji  text=优先级  rank=2
before=zieng    after=zhineng    keys=zhineng    text=智能    rank=5
before=bjiqi    after=bianji     keys=bianji     text=编辑    rank=8
before=jianc    after=jiance     keys=jiance     text=检测    rank=8
before=kaifjiad after=kaifa      keys=kaifa      text=开发    rank=8
before=lje      after=ljie       keys=ljie       text=连接    rank=9
```

即七条里已有两条在前 3（`滚动`、`优先级`），还差两条：从 `智能`(5)、`编辑`(8)、`检测`(8)、
`开发`(8)、`连接`(9) 里挑。

b110 的做法与结果（别再走这一条路）：把 `kLearnedGoalPosition + 1` 起的扫描深度放到第 10 名
（`kMissingKeyGoalDeepPosition = 9`），凡 `containsAsSubsequence` 命中就挪进第 3。同口径实测
51 → 49，退步两条：

```text
before=lduang   after=liangduan keys=liangduan text=两段 rank=2 → rank=4
before=xxibidui after=xiangxi    keys=xiangxi   text=详细 rank=2 → rank=4
```

原因：被插队的候选挤掉了解码器已经排在第 2 的原串目标。深位扫描里同音误读多，「整句读音学过」
这一判据在第 6 名以后不成立。

## 要做

1. 先按上面命令重测，把基线四行（尾两行 + 七条 `retype` 行）原样写进 `docs/verification/b110.md`
   的 `## 3.1`、`## 3.2`，改完再写一份改后的。
2. 只挑一处与具体键串无关的改动，让 `智能`/`编辑`/`检测`/`开发`/`连接` 里至少两条进前 3
   （审计 `rank ≤2`，且 `--keys` 在默认与 `--global-lookup` 两种条件下都在前 3），
   交付要求 `savable_top3 ≥ 53`。不许 `if (keys == "...")` 一类特判。
3. 硬约束，逐条自测：
   - `savable` 65 不减；
   - 开工时 `rank ≤3` 的条目一条都不许掉出前 3（b110 就是在这里翻的，贴改动前后全部
     `rank ≤3` 的行做对照）；
   - `--mode full` 与 `--holdout 0.2` 的 `--report-diff` 末行 `moved_out_of_top3=0`；
   - `duoguimk`/`quge` 名次与开工相同。
4. 全部探针的 `total/pass` 与 main 逐项相同；改了排序就同时贴两侧 `--keys` 前三条逐字对比。
5. `VERSION` 第三位 +1（开工 `cat VERSION` 现读，别写死）。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不改 `build/m9-weights/`、不改冻结根、不改 `data/typos.tsv`、不新增按串特判。
- 不动学习链路与 UI；不改 `--retype-audit` 的判据口径（`tools/replay.cpp`）。
- 文档、注释、提交信息里不出现代理/IDE 工具名；文档里不写 `/home/<用户>/.*` 绝对路径。

## 交付物

- `src/` 里那一处改动 + `VERSION` 第三位 +1。
- `docs/verification/b110.md` 六节原始输出全部填满（`b110` 被打回的原因之一就是六节全是空
  代码块和「待填」，这次缺一节即判废）：
  - 改前/改后各一次 `--retype-audit` 尾两行 + 七条 `retype` 行；
  - 改后 `--keys` 前六条（被推进的两条串 + `duoguimk`/`quge` 对照），推进的两条要默认与
    `--global-lookup` 两套都贴；
  - `--mode full` 与 `--holdout 0.2` 的 `--report-diff` 末行；
  - 29 组探针的 `total/pass` 逐项（与 main 对照）；
  - `./scripts/build.sh` 末尾 8 行、`./scripts/build.sh --deb` 的产物名。
- `## 4. 结论` 逐条核对 `## 要做` 第 3、4 条，未达的写「否」并说清差多少。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 40 轮，构建最多 2 次。**第 3 次 Bash 之前先写出 `docs/verification/b110.md` 骨架**
（七节标题 + 口径写满），第 8 次 Bash 之前必须改过 `src/`。交付自检只认
`docs/verification/` 本轮有改动：文档缺失时整轮判废，代码连同分支一起丢。
第 20 轮还没出现「两条进前 3 且 `savable_top3` 不降」的苗头就停，把已经测到的名次写进文档，
不硬撑。
