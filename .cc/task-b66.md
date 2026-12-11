# task-b66：学习权重项按基础分差封顶

closes: no

Refs #183（阶段 issue，**不要**在 PR 正文写关闭关键字；合并时用 `Refs #183`）。

## 背景

b64 逐条判因（`docs/verification/b64.md`，基线 `2eebd4c`）：full 与 holdout 第 2–3 名共 61／38 条，
主导分项为 `global`（学习权重）的 41／20 条，是「差一名」的第一大来源。`penalty` 与 `suppress`
在 99 条里全为 0，与本单无关。

其中**单因**条目（目标基础分不低于头名、头名上下文加分为 0、来源项不反）共 6 条 full／6 条
holdout。样例（头名 ← 目标）：

```
zg | 中国 ← 这个   base 0.950 vs 1.000   global 1.000 vs 0.037
rw | 认为 ← 任务   base 0.900 vs 1.000   global 1.000 vs 0.200
ba | 把   ← 吧     base 0.947 vs 1.000   global 1.000 vs 0.600   （同串另有「吧」为目标的 3 条）
mei| 每   ← 没     base 0.947 vs 1.000   global 1.000 vs 0.200
zai| 在   ← 再     base 0.947 vs 1.000   global 1.000 vs 0.125
sm | 什么 ← 生命   base 0.950 vs 1.000   global 1.000 vs 0.000
shijian | 时间 ← 实践  0.947 vs 1.000   1.000 vs 0.000
zi | 自   ← 字     base 0.947 vs 1.000   global 1.000 vs 0.000
```

## 已核实事实（按 `2eebd4c` 核对，动手前先 `git fetch && git merge --ff-only origin/main`）

1. 总分公式在 `src/session_rank.cpp:1126`：
   `score = base + 0.20*source + 0.60*session − 0.50*penalty + globalWeight_*global + 1.70*context − 0.35*suppress`。
   `kSessionWeight=0.60`、`kPenaltyWeight=0.50` 在 `src/session_rank.cpp:20-21`。
2. `globalWeight_` 默认 `kGlobalWeight = 0.35`（`src/session_rank.h:336`），
   `global` 已归一到 `[0,1]`（`src/session_rank.h:96-97`、`rank()` 里 `ranked.global = globals[i]`）。
3. 收尾的 `std::stable_sort` 在 `src/session_rank.cpp:1136` 起，先按 `retop` 再按 `score` 降序；
   换位只发生在同键内部，不改候选集合。
4. full 基线：`commits=2826 top1=0.973(2751) top3=0.995(2812) miss=10`；
   holdout 基线：`commits=553 top1=0.866(479) top3=0.935(517) miss=8`。
   `--weights-dir` 指主工作区 `build/m9-weights`，`--holdout 0.2` 自算权重（打印 `rebuilt_weights=`）。
5. 同串冲突：`ba` 在 holdout 里既记「把」（3 条）又记「吧」，抬一个必压另一个；净收益必须按
   `--report` 绝对数看，不许只报命中键。

## 要做

只改一处：`SessionRanker::rank()` 里的学习权重项按基础分差封顶。

- 令 `baseGap = firstBase − thisBase`（同一次重排内基础分最高的候选为参照）；
  基础分为 0 或候选数不足 2 时照原逻辑。
- 建议口径：`effectiveGlobal = global × clamp(1 − baseGap/Δ, 0, 1)`，
  `Δ` 取常量（建议 0.10，即基础分低 0.10 以上就压满），常量写成 `constexpr` 并加中文注释说明推导。
- 其它七项、排序稳定性、`retop` 优先级、候选集合一律不动。
- 不做开关，不改 `data/`，不改默认配置。

## 验收（缺一不算过）

1. `./scripts/build.sh` 通过；`./scripts/build.sh --deb` 出包。
2. full 与 holdout 各一条 `--report`，贴 `commits= / events= / miss_parse=` 原始行，
   且绝对数 **top1 不减（2751／479）、top3 不减（2812／517）**。
3. 上表 8 个串：full 里 `zg` `rw` `mei` `zai` 至少 4 个进第 1，holdout 里 `sm` `shijian` `zi` 全部进第 1；
   `ba` 的变化照实写（「把」与「吧」各几条、净变化几）。
4. `tests/session/cases.tsv`（`huixin-session-probe`）、`tests/correction/cases.tsv`、
   `tests/punct/cases.tsv` 全量通过，贴 `total=… pass=… fail=0` 行。
5. `huixin-perf-probe` 连跑三次，p99 取最差一次，三行都贴，最差 ≤8 ms。
6. `VERSION` 第三位 +1。
7. `docs/verification/b66.md` 里贴上面全部原始输出，不手抄。

## 不许

- 不改 `src/` 以外的东西（`VERSION`、`docs/verification/b66.md` 除外）。
- 不动 `kContextWeight`、`eligible`、`kSourceWeight`、`suppress` 路径（那是别的单子）。
- 不按 holdout 调参；常量只许按 full 侧数据定，再用 holdout 交叉核对。
- 不写死键值或目标文本分支。
- 不写仓库外一次性脚本；数字只来自 `./build/huixin-*` 与一行 `awk`。
- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
  自己 commit 会让调度器的「工作区有无改动」判定看不到产出，被判成「代理未产出改动」。
- 文字、注释、提交信息里不出现代理 / IDE 工具名。

## 交付物

`docs/verification/b66.md`：改动点（`文件:函数:行`）、常量推导、验收 §1–§5 的原始输出、
`ba` 冲突的逐条变化、以及「净增几条、离 9 条还差几条」。

## 预算

最多 6 轮。第 2 轮前必须改过 `src/`；第 4 轮前 full／holdout 两条报表要跑出来；到预算没做到就停，
把已有实测写进文档，不硬撑。
