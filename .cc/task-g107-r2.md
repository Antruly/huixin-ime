# 任务：原串解码类三条少键串进前 3，且钩子挂着时也生效（g107-r2，Refs #647）

closes: no

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

## 背景

g107（PR #664，`842a978`）把 `gdong → 滚动`、`lduang → 两段`、`xxibidui → 详细`
按「原串解码」提到第 2 名，`savable_top3` 42 → 45，自动项全过，但审查实测**插件里不生效**：
新块的门里有 `!ranker_.hasGlobalLookup()`，而插件的权重钩子是无条件挂的。
真机会话形状下三条仍停在第 5 名，改动等于死代码，指标是在没有钩子的会话里量出来的。
这一轮要的是「钩子挂着也把这三条提上来」。

## 已核实事实

- `src/fcitx5/huixin.cpp:1218` 与 `:1231` 无条件 `setGlobalLookup` / `setGlobalTargets`；
  学习器没开时回调返回 0，但钩子存在，`SessionRanker::hasGlobalLookup()` 恒为真。
- 插件条件可以用探针复现：`./build/huixin-probe --keys <串> --global-lookup`。
  审查侧 `9c3287b` 与 `842a978` 两棵树实测，三条两侧逐行相同（0 起算，前 6）：

```text
gdong     0 广东  1 股东  2 主动  3 感动  4 gdong  5 滚动
lduang    0 路段个 1 路段 2 垄断  3 lduang 4 两端   5 两段
xxibidui  0 信息比对 1 信息 2 学习 3 xxibidui 4 消息 5 详细
```

- 不带钩子时（`XDG_DATA_HOME=/tmp/hx-b105-r4-frozen`）三条现在是第 2 名：
  `gdong` 0 广东 1 股东 2 滚动 / `lduang` 0 路段个 1 路段 2 两段 /
  `xxibidui` 0 信息比对 1 信息 2 详细；`retype_audit_savable` 为
  `audited=143 savable=61 savable_top3=45`。这一份是 g107 留下的现状，不许退。
- 对照：b105-r4 的插入提位（`src/core/pinyin_core.cpp:3050` 一带，没有这道门）在
  `--global-lookup` 下仍然是 `henxiang → 横向` 第 1、`zhenyi → 争议` 第 1。能在插件里
  看见的改动长这样。
- 钩子挂着时多出 `gdong`/`lduang`/`xxibidui` 一条按键原串候选（第 3、4 名位置），
  目标因此退到第 5；这是「同单键回捞」的落位口径，不是本轮要改的东西。
- full 报表口径（`--mode full --report` + `--weights-dir`）改前改后
  `rows=2941 a_top1=2175 a_top3=2590 a_miss=45 / b_*` 全同、`moved=0`；
  holdout `rows=588 a_top1=516 a_top3=550 a_miss=2` 同样全同。
- 冻结数据根：`weights.tsv` sha256 `82dd9e9b…ba899`，`input-log.jsonl` sha256
  `a4850070…13104`（`XDG_DATA_HOME` 与 `--weights-dir` 共用
  `/tmp/hx-b105-r4-frozen`，日志在 `~/.local/share/qingjian/records/input-log.jsonl`）。

## 要做

1. 先判因写进 `docs/verification/g107-r2.md` §1：钩子挂着时，三条各自的候选表里
   谁占了前 4（给出 `--global-lookup` 的前 6 行），新块的门为什么在这条路径上恒假，
   要逐条对到 `src/core/pinyin_core.cpp` 的行号。
2. 改判据，让「钩子挂着」这条路径也能提位：至少两条落到 `rank <= 2`。挂钩子后
   `ranker_` 已经按权重排过序，提位必须和它一致——不许把权重更高的候选挤下去，
   不许按位置硬挪出前两名。
3. 不带钩子的路径必须保持现在的结果（三条第 2 名，`savable_top3 = 45`），不许为了
   挂钩子把旧口径改坏。两条路径都要在 §3 贴原始输出。
4. 不许按串特判：代码里不出现 `gdong`、`lduang`、`xxibidui` 字面量，不加串表，
   不动 `weights.tsv`。
5. 每改一处复跑两条路径的 `--keys` 再决定下一步，不许一次改五处再量。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不改 `data/`、`assets/`、`tests/`；不动 `weights.tsv`、不改 `input-log.jsonl`。
- 不改 `rank <= 2` 的达标口径，不换数据根，不挑子集，不靠「钩子挂着不生效」换报表 0 位移。
- 不在 `/tmp` 的副本工程里做多组试验（上一轮耗在副本里被信号杀掉，判「未产出改动」）。
- 文档、注释、提交信息里不出现代理/IDE 工具名。

## 交付物

- `src/core/` 下的最小改动 + `VERSION` 第三位 +1（0.3.22 → 0.3.23）。
- `docs/verification/g107-r2.md`，必须有 `## 3. 原始输出`（PR 正文会自动摘这一节）：
  - 两种形状各三条 `--keys` 前 6 行：不带钩子、带 `--global-lookup`，改前 / 改后都要；
  - `--retype-audit --weights-dir` 改前 / 改后的 `retype_audit_savable` 原始行；
  - full 与 `--holdout 0.2` 的 `--report-diff` 全部计数；
  - 21 组探针逐项 `exit/total/pass/fail`；
  - `./scripts/build.sh` 末尾 8 行、`--deb` 出包文件名与 sha256。
- `## 4. 结论` 逐条核对硬门槛。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 60 轮，构建最多 8 次。第 10 分钟前先建 `docs/verification/g107-r2.md` 骨架
（节标题 + 口径写满），再动 `src/`；第 30 分钟前必须有第一份 `--global-lookup` 改后输出落地。
到预算还没达标，就在 §4 写清卡在哪条门槛、为什么，不许留「待填」。

硬门槛（缺一条即打回）：

- `--global-lookup` 下三条里至少两条 `rank <= 2`，且第 0、1 名不因提位换人；
- 不带钩子时三条仍是第 2 名，`savable = 61`、`audited = 143`、四桶
  `truncated=46 / extended=8 / typo=17 / redo=118`、`savable_top3 >= 45` 不变；
- full 与 holdout `moved_out_of_top3=0`，`top1`/`top3`/`miss` 不退（`moved>0` 允许，
  但落到前 3 之外的必须为 0）；
- `henxiang`/`zhenyi`/`shanc`/`yixiea`/`fanda` 各在第 2 名以内，`ydao`/`jping`/`shru`/`shji` 不退；
- 21 组探针 `total/pass` 与 `842a978` 逐项相同。
