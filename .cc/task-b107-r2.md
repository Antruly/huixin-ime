# 任务：冷启动 `jdie → 记得` 要落在「钩子挂着也跑」的通道（b107-r2，Refs #527）

closes: no

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

## 背景

上一轮（PR #667，`f2c9c47`）把换位补位加在 `src/core/pinyin_core.cpp` 的换位落位段，
判据只在 `!ranker_.hasGlobalLookup()` 的会话里成立。插件每次按键**无条件**挂全局权重钩子
（`src/fcitx5/huixin.cpp:1218`），学习器没开时钩子返回 0，但 `hasGlobalLookup()` 仍为真。
所以装到机器上，`--keys jdie` 与 `main` 逐字节相同（46 条、无「记得」），
#527 的症状（新装 / 换机 / 清过学习）一点没变。

## 已核实事实

- `huixin-probe --help` 原文：`--global-lookup  挂一个恒返回 0 的全局权重钩子，复现插件的会话条件`。
  冷启动判据必须带这个开关；不带它的 `--keys` 输出**不代表**插件。
- `src/core/pinyin_core.cpp:2355-2396` 的注释自己写着「插件与回放总是挂着钩子…真机上整段换位
  补读等于不存在」；`!ranker_.hasGlobalLookup()` 的门在 `:2356`。
- 钩子口径下（空数据根）`origin/main` = `aba983a` 实测（`--keys <串> --global-lookup`，行号 0 起算）：

  ```text
  dianda   颠倒  rank=1   total=56
  tuan     图案  rank=3   total=30
  suca     素材  rank=1   total=57
  qunju    全局  rank=1   total=55
  jiek     即可  absent   total=39     # 收在 接口/节看/截开/jiek/借口
  laingji  量级  absent   total=52     # 收在 来嗯及/来/赖/莱/赉
  jdie     记得  absent   total=46     # 收在 间谍/金蝶/急跌/jdie/交叠/蛱蝶/鹣鲽/戒牒
  jide     记得  rank=0
  ```

  也就是说 #527 七条在插件口径下还有三条解不出（`即可`、`量级`、`记得`），本轮至少要收掉 `jdie`。
- 钩子挂着时仍在跑的换位通道是 `:2391` 起那块（「末尾补全的换位读法」），它只收
  「换位后严格切分不过、只差末尾半个音节」的读法。`jdie → jide` 换位后 `ji'de` 严格切得开，
  于是被这块排除，钩子口径下 `jdie` 一条换位候选都没有。挡点具体是这块里的哪一行，
  自己读代码确认，不要照这段文字下结论。
- 上一轮已核过、不许回退的部分：`f2c9c47` 在不带钩子的探针下 `jdie` 第 8 名「记得」，
  前 8 条与 `main` 逐条相同；工程项（build、`--deb` 0.3.22 sha256 `8485ae9a…`、check-deb 36/36、
  core-purity ok、26 项探针全绿）全过。这些不用重做，也不要改掉。

## 要做

1. 判因写进 `docs/verification/b107-r2.md` §1：钩子挂着时 `jdie` 为什么拿不到 `jide`——
   给 `src/core/pinyin_core.cpp` 的具体行号，并说明上一轮那段落位在插件里为什么等于死代码。
2. 只改一处，让 `--keys jdie --global-lookup` 的前 10 条里出现「记得」。不许按串特判：
   代码里不出现 `jdie`、`jide`、`记得` 字面量，不加串表，不动 `weights.tsv`。
   上一轮已通过的两种槽位优先级（容错切分串、合法全拼的逐字碎片）保持不动。
3. 每改一处就复跑 `--keys jdie --global-lookup` 与八条对照
   （`dianda`/`tuan`/`suca`/`jiek`/`laingji`/`qunju`/`jide`，全部带 `--global-lookup`），
   改前 / 改后各一次，原始前 12 条与目标名次进 §3.2。
4. 报表要真跑：`--report-diff` 的 full 与 `--holdout 0.2` 两侧五段计数进 §3.3，
   要求 `moved_out_of_top3=0`、`moved=0`。**如果两份报表仍然逐字节相同**，
   说明改动还是没走到插件口径，按未达标处理，不能拿「全等」当无回归证据。
5. 探针全表逐项 `exit/total/pass/fail` 进 §3.4，必须覆盖 26 项：
   `actions assemble assoc coexist context emoji fuzzy jianpin key mixed money-key money
   paging phrase punct retop selection session shuangpin smartpunct smartset split t2s undo
   unlearn xrep`；`config` / `learn` 需参数，写清两侧同样 exit=1 即可。
   `./scripts/build.sh`、`./scripts/build.sh --deb` 末尾、`check-deb.sh` 的 `total=` 行与 deb sha256 进 §3.5。
6. §4 逐条核对本文「硬门槛」，不留「待填」。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不改 `data/`、`assets/`、`tests/`；不动 `weights.tsv`、不改 `input-log.jsonl`。
- 不换数据根、不挑子集、不放宽任何既有判据；不按串特判。
- **不许只用不带 `--global-lookup` 的探针输出结案**（上一轮就是这样打回的）。
- 不在 `/tmp` 的副本工程里做多组试验：副本里跑整窗容易被信号杀掉、判「未产出改动」。
- 文档、注释、提交信息里不出现代理/IDE 工具名。

## 交付物

- `src/core/` 下的最小改动 + `VERSION` 第三位相对开工时 `origin/main` +1。
- `docs/verification/b107-r2.md`，必须有 `## 3. 原始输出`（PR 正文自动摘这一节）：
  - 钩子口径下改前 / 改后 `--keys jdie --global-lookup` 各前 12 条，标出「记得」名次；
  - 八条对照（带 `--global-lookup`）改前 / 改后首条与目标名次，逐项；
  - full 与 holdout 的 `--report-diff` 五段计数；
  - 26 项探针逐项 `exit/total/pass/fail`；
  - `./scripts/build.sh` 末尾 8 行、`--deb` 出包名与 sha256、`check-deb.sh` 的 `total=` 行。
- `## 4. 结论` 逐条核对验收点。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 45 轮，构建最多 8 次。第 10 分钟前先建 `docs/verification/b107-r2.md` 骨架
（节标题 + 口径写满），再动 `src/`；第 25 分钟前必须有 `--keys jdie --global-lookup`
的改后输出落地。到预算还没达标，就在 §4 写清卡在哪一条门槛、为什么，不许留「待填」。

硬门槛：

1. `--keys jdie --global-lookup` 前 10 条含「记得」；
2. 钩子口径下 `dianda`/`tuan`/`suca`/`qunju` 的目标名次不比 `1 / 3 / 1 / 1` 差（`jiek`、`laingji`
   目前 absent，允许仍 absent，但不许把它们的现有首条换成别的）；
3. `jide` 第 0 条仍是「记得」；
4. full 与 holdout 两侧 `moved_out_of_top3=0`、`moved=0`，且报表相对 `main` **不是**逐字节相同；
5. 26 项探针 `total/pass` 与 `origin/main` 逐项相同。
