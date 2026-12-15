# 任务：复核 #467 两条少键串产出并出处置结论（b133，closes: no，Refs #467）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

## 背景

`#467` 的验收点写死两条串：`wrzs`、`wurzs` 的目标「无人值守」要进候选表、至少一条第 1、两条都进前 5。
b127 那轮只把探针的真权重表开关补上了（`--weights-table`），没有动引擎就判废关单；此后 b128／b129-r2
把末段缺键与裸声母展开补进生成层，`#731` 复核时三条串已达标（PR #754）。本轮只复核 `#467`
这两条，不再改引擎，把结论留档。

## 已核实事实

- 口径：`origin/main = a7b62d9`，`VERSION=0.3.36`，干净构建 `./scripts/build.sh`。
- 裸探针现状（本单落单前实测）：

  ```text
  $ ./build/huixin-probe --keys wrzs
  0	无人值守	correction=false	rule=-	source=wrzs
  1	污染指数	correction=true	rule=-	source=wrzs
  2	我日杂	correction=true	rule=segment	source=wrzs
  3	污染砸	correction=true	rule=segment	source=wrzs

  $ ./build/huixin-probe --keys wurzs
  0	无人值守	correction=false	rule=-	source=wurzs
  1	污染指数	correction=true	rule=-	source=wurzs
  2	污染在	correction=true	rule=segment	source=wurzs
  3	污染四	correction=true	rule=segment	source=wurzs
  ```

- 真权重表口径同结果：`--weights-table ~/.local/share/huixin`，两条串第 0 名都是「无人值守」。
- 数据根：`~/.local/share/huixin`（`XDG_DATA_HOME` 未设置），`learning/weights.tsv` 150711 字节，
  `learning/undo.tsv` 1844 字节。
- 探针开关（`tools/probe.cpp` 用法行）：`--global-lookup` 是恒返回 0 的桩，
  `--weights-table <dir>` 读 `<dir>/learning/weights.tsv` 作真权重表，两者同给以 `--weights-table` 为准。
- 回放日志：`~/.local/share/huixin/logs/events-20261214.jsonl`（68638 字节），
  性能口径日志 `~/.local/share/qingjian/records/input-log.jsonl`（1028831 字节）。

## 要做

1. 裸探针 + 真权重表两套口径各跑 `--keys wrzs`、`--keys wurzs`、`--keys chul`（对照），
   逐条记名次、`correction`、`rule`、`source`。名次从 0 起算，写清口径。
2. 回归口径：`./build/huixin-replay --log ~/.local/share/qingjian/records/input-log.jsonl` 跑
   holdout 与 full 两套统计，记 `top1`／`top3`／`mrr`／`avg_rank`／`miss_parse`／`miss_dict`，
   与 `#467` 正文里的旧数（holdout commits=554 top1=0.883 miss=7／miss_parse=6）对照；
   若数字对不上，照实写「口径不同」，不要改数字凑。
3. 性能：`./build/huixin-perf-probe --repeat 1` 与 `--repeat 3` 各跑一遍，贴 `worst_p99` 与
   `len=4/5/6` 的 bucket 行。只记录，不设本轮门槛（b130-r3 正在收冷启动，别抢口径结论）。
4. 结论：达标就写「#467 达标，可关」，并指出「目标词 `correction=false`、`rule=-`」这一形态说明
   它由非纠正路径带出；不达标就写清缺口与下一轮改法（具体到 `Corrector::segments()` 的代价项）。

## 不许

- 不改 `src/`、`tools/`、`data/`、`VERSION`：本单只复核、只落文档。
- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不关 issue，不在文档里写「已修复」而不贴命令输出。
- 文档、注释、提交信息里不出现代理/IDE 工具名。

## 交付物

- `docs/verification/b133.md`，必须有 `## 3. 原始输出`（PR 正文会自动摘这一节）：
  - 口径块：`git rev-parse --short HEAD`、`git rev-parse --short origin/main`、`cat VERSION`、
    `uptime` 前后各一次；
  - 3.x 两条串 × 两套口径的 `--keys` 原始输出，`chul` 对照；
  - 3.x `--retype-audit` 与 holdout／full 统计原文；
  - 3.x `--repeat 1`、`--repeat 3` 的 perf 原文；
  - `./scripts/build.sh` 末尾 8 行。
- `## 4. 结论` 逐条核对 `#467` 的四项验收；`## 5. 遗留` 写是否建议关单。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 2 轮，构建最多 1 次。第 10 分钟前先建 `docs/verification/b133.md` 骨架（节标题 + 口径写满），
再跑探针。交付自检只认 `docs/verification/` 本轮有改动：文档缺失时整轮判废。
数字边跑边填，收尾必须给真实输出，不许只写「自动项全过」。
