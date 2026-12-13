# #462（B72）收口：三条纠错目标在 0.3.10 的实测

issue #462 的三条目标是纠错通道漏捞：`dinshi → 但是`、`soudao → 都到`、`zuiyo → 最优`。
b72-r2（`a17b99c`，PR #477）落地了 `rule=typo` 这条通道，之后 main 又合入多处召回与排序改动。
本文件用当前 `origin/main` 的实测结果核对 issue 的验收条目，作为收口依据。

## 1. 环境与命令

```text
main      = 754f90d（docs(cc): b98 任务单——savable_top3 18→≥21（Refs #496） (#606)）
VERSION   = 0.3.10
worktree  = detached，基于 origin/main，重新 ./scripts/build.sh 全量构建（exit=0）
语料      = ~/.local/share/qingjian/records/input-log.jsonl
权重      = build/m9-weights（主工作区 m9 学习权重）
```

```bash
./build/huixin-probe --keys dinshi
./build/huixin-probe --keys soudao
./build/huixin-probe --keys zuiyo
./build/huixin-replay --log ~/.local/share/qingjian/records/input-log.jsonl \
    --mode full --weights-dir build/m9-weights --report /tmp/hx-main-full.tsv
./build/huixin-replay --log ~/.local/share/qingjian/records/input-log.jsonl \
    --mode full --holdout 0.2 --report /tmp/hx-main-holdout.tsv
```

## 2. 原始输出

`--keys`（前四条，制表符分隔：名次 / 文本 / 是否纠错 / 规则 / 来源）：

```text
--- dinshi
0	但是	correction=true	rule=typo	source=danshi
1	胆识	correction=true	rule=typo	source=danshi
2	单式	correction=true	rule=typo	source=danshi
3	单是	correction=true	rule=typo	source=danshi
--- soudao
0	都到	correction=true	rule=typo	source=doudao
1	都倒	correction=true	rule=typo	source=doudao
2	窦道	correction=true	rule=typo	source=doudao
3	斗倒	correction=true	rule=typo	source=doudao
--- zuiyo
0	最有	correction=true	rule=typo	source=zuiyou
1	最优	correction=true	rule=typo	source=zuiyou
2	最右	correction=true	rule=typo	source=zuiyou
3	最	correction=true	rule=typo	source=zuiyou
```

`--report` 里这三条事件的行（第 1 行列头，第 7 列是 `full_rank`）：

```text
keys	pinyin	text	logged_rank	base_rank	session_rank	full_rank	events	top1_all
dinshi	dan'shi	但是					0	1	1
soudao	sou'dao	都到					1	1	0
soudao	sou'dao	搜到					0	1	1
zuiyo	zui'yo	最优					0	1	1
```

汇总行：

```text
commits=2834 top1=0.978 top3=0.995 mrr=0.987 avg_rank=0.131 miss=2
miss_parse=1 miss_dict=1 miss_truncated=0
```

```text
full     rows=2941 rank0=2792 <=2=2843 <0=31
holdout  rows=588  rank0=516  <=2=548  <0=2
holdout: commits=560 top1=0.893 top3=0.948 mrr=0.925 avg_rank=0.543 miss=1
```

行数按第 7 列 `full_rank` 统计（`==0` / `0<=r<=2` / `<0`）。

## 3. 对照 issue 验收

| issue 条目 | 要求 | 实测（0.3.10） | 判定 |
| --- | --- | --- | --- |
| `dinshi → 但是` | 离开 `-1`，≥1 条进前 5 | 候选第 0、报表 `full_rank=0` | 达 |
| `soudao → 都到` | 同上 | 候选第 0、报表 `full_rank=1` | 达 |
| `zuiyo → 最优` | 同上 | 候选第 1、报表 `full_rank=0` | 达 |
| 三条里 ≥2 条离开 `-1` | ≥2 | 3 条全部落位 | 达 |
| 三条里 ≥1 条进前 5 | ≥1 | 3 条全部在前 2 | 达 |
| full `full_rank==0` / `<=2` 绝对条数不减少 | ≥2780 / ≥2828 | 2792 / 2843 | 达 |
| holdout `full_rank==0` / `<=2` 不减少 | ≥490 / ≥522 | 516 / 548 | 达 |
| `avg_rank` 不升高 | ≤0.136（issue 实测值） | 0.131 | 达 |

逐行 `worse` 不适用：本次没有任何代码改动，比较对象是 issue 基线与当前 main 的同一份语料。

## 4. 结论

三条目标全部落位（两条首条、一条第 2），full 与 holdout 的首选/前三绝对条数都比 issue 基线高，
`avg_rank` 低于 issue 基线。issue #462 的召回缺口已由已合并的纠错通道改动满足，收口关闭。

后续缺口不在本 issue 范围：冷启动（无学习权重）下 `suca → 素材`、`qunju → 全局` 仍解不出，
由 #527 跟踪。
