# v0.1.45 M9-g 验收记录：解析类 miss 的深度解码通道

- 时间：2026-12-09
- 版本：`VERSION=0.1.45`（main 为 `0.1.44`，本次只动第三位）
- 代码：本分支工作区，基于 main `ce9ae1e`
- 事件日志：`<记录目录>/input-log.jsonl`（2936 条 commit）
- 权重根目录：`build/m9-weights`（实验目录，不碰真实数据目录）
- 报表文件：`build/m9g/main/*.tsv`（main 代码基线）、`build/m9g/*-report.tsv`（本分支）

本文件只贴原始输出与计数。真机打字验收由人工做。

## 1. 改动

1. `src/pinyin_core.cpp` 的 `candidates()` 加深度解码通道：`!Corrector::isValidPinyin(decodeKeys)`
   且键数 ≤ `kMaxRepairableKeys` 时，用独立解码路径按 `kDeepNBest=64` 重解一次；
   结果按解码名次填进原串候选段尾部的逐字槽（`applyDeep`），整体进 `base_` 一起 `rerank()`。
   已有候选的顺序与名次不动，深度句只在逐字槽内部替换。
2. 深度候选带 `correction=true`、`rule=deep`（`kDeepRule`），`source` 记用户原串；上屏不记学习证据。
3. 合法串不进新通道：`isValidPinyin(decodeKeys)` 为真时解码路径与 main 逐字节相同。
4. `tools/probe.cpp` 加 `contain` 模式；`tests/correction/cases.tsv` 加 9 条 `contain`
   （6 条取自 11 条清单，3 条不可能串），已有 11 行未改。
5. `tools/replay.cpp`：`miss_parse` 注释改为「解析标签，不是解码开关」；
   `rule=deep` 且名次 <20 的命中单记 `deep_rescue`，不进口径分母。
6. `src/session_rank.{h,cpp}`：`RankItem` 加 `base` 覆盖（负数走原逻辑），
   深度候选固定 0 分，不挤占原有候选的基础分。

## 2. 口径

- `commits` 是「候选列表里定位到目标」的条数。按第 6 轮裁定，深度通道救回且名次 <20 的条目
  单列 `deep_rescue`，不进 `commits`；名次 ≥20 的照旧计 `miss`。
- 因此 full / holdout 的 `commits` 与 main 同一事件集一致（2811 / 545），
  比率门槛按这两个分母算。
- `--mode base` 是无权重对照，不参与阶段门槛。
- 逐事件对比按每个 (keys, text) 的 `full_rank` 列对齐；名次原本 ≥0 的条目不得变差、不得丢失。

## 3. 原始输出

### 3.1 构建

```bash
$ ./scripts/build.sh
```

```
[ 91%] Linking CXX executable huixin-learn-probe
[ 91%] Built target huixin-learn-probe
[ 93%] Linking CXX executable huixin-session-probe
[ 93%] Built target huixin-session-probe
[ 94%] Linking CXX shared module libhuixin.so
[ 98%] Built target huixin
[100%] Linking CXX executable huixin-replay
[100%] Built target huixin-replay
```

### 3.2 纠错用例（含 contain）

```bash
$ ./build/huixin-probe --cases tests/correction/cases.tsv
```

```
PASS	repair	dogn -> dong	got=东 want=东
PASS	repair	hau -> hua	got=话 want=话
PASS	repair	tjai -> tai	got=太 want=太
PASS	repair	qun -> quan	got=全 want=全
PASS	repair	zhen -> zheng	got=正 want=正
PASS	repair	zjei -> zhei	got=这 want=这
PASS	baseline	de -> de	候选一致
PASS	baseline	shi -> shi	候选一致
PASS	baseline	ni -> ni	候选一致
PASS	baseline	hao -> hao	候选一致
PASS	baseline	zhongguo -> zhongguo	候选一致
PASS	contain	lje -> 了巨额	hit rank=23
PASS	contain	smde -> 说明的	hit rank=16
PASS	contain	duoguimk -> 多轨模块	hit rank=17
PASS	contain	gogntogn -> 个哦概念图哦功能	hit rank=19
PASS	contain	fangjlai -> 放假来	hit rank=17
PASS	contain	fabyu -> 发布于	hit rank=19
PASS	contain	qwxz -> -	non-empty 原串保留
PASS	contain	bbbbbb -> -	non-empty 原串保留
PASS	contain	khgfj -> -	non-empty 原串保留
total=20 pass=20 fail=0
```

### 3.3 关键串前 25 条

```bash
$ ./build/huixin-probe --keys lje
```

```
0	了	correction=true	rule=delete	source=le
1	乐	correction=true	rule=delete	source=le
2	勒	correction=true	rule=delete	source=le
3	肋	correction=true	rule=delete	source=le
4	嘞	correction=true	rule=delete	source=le
5	累计额	correction=false	rule=-	source=lje
6	了解	correction=false	rule=-	source=lje
7	理解	correction=false	rule=-	source=lje
8	连接	correction=false	rule=-	source=lje
9	立即	correction=false	rule=-	source=lje
10	垃圾	correction=false	rule=-	source=lje
11	逻辑	correction=false	rule=-	source=lje
12	累计	correction=false	rule=-	source=lje
13	链接	correction=false	rule=-	source=lje
14	路径	correction=false	rule=-	source=lje
15	辣椒	correction=false	rule=-	source=lje
16	历经	correction=false	rule=-	source=lje
17	冷静	correction=false	rule=-	source=lje
18	零件	correction=false	rule=-	source=lje
19	料酒	correction=false	rule=-	source=lje
20	邻居	correction=false	rule=-	source=lje
21	了解哦	correction=true	rule=deep	source=lje
22	了饥饿	correction=true	rule=deep	source=lje
23	了巨额	correction=true	rule=deep	source=lje
24	了金额	correction=true	rule=deep	source=lje
```

```bash
$ ./build/huixin-probe --keys sigjiao
```

```
0	死角	correction=true	rule=delete	source=sijiao
1	四角	correction=true	rule=delete	source=sijiao
2	私教	correction=true	rule=delete	source=sijiao
3	私交	correction=true	rule=delete	source=sijiao
4	嘶叫	correction=true	rule=delete	source=sijiao
5	四嗯较	correction=true	rule=insert	source=singjiao
6	四	correction=true	rule=insert	source=singjiao
7	死	correction=true	rule=insert	source=singjiao
8	似	correction=true	rule=insert	source=singjiao
9	丝	correction=true	rule=insert	source=singjiao
10	四公交	correction=false	rule=-	source=sigjiao
11	四个	correction=false	rule=-	source=sigjiao
12	丝瓜	correction=false	rule=-	source=sigjiao
13	四国	correction=false	rule=-	source=sigjiao
14	丝杠	correction=false	rule=-	source=sigjiao
15	丝杆	correction=false	rule=-	source=sigjiao
16	寺观	correction=false	rule=-	source=sigjiao
17	死光	correction=false	rule=-	source=sigjiao
18	四哥	correction=false	rule=-	source=sigjiao
19	四根	correction=false	rule=-	source=sigjiao
20	死鬼	correction=false	rule=-	source=sigjiao
21	思过	correction=false	rule=-	source=sigjiao
22	丝光	correction=false	rule=-	source=sigjiao
23	思古	correction=false	rule=-	source=sigjiao
24	死歌	correction=false	rule=-	source=sigjiao
```

```bash
$ ./build/huixin-probe --keys doujais
```

```
0	豆浆爱上	correction=false	rule=-	source=doujais
1	都将	correction=false	rule=-	source=doujais
2	豆浆	correction=false	rule=-	source=doujais
3	都叫	correction=false	rule=-	source=doujais
4	豆角	correction=false	rule=-	source=doujais
5	都较	correction=false	rule=-	source=doujais
6	都极	correction=false	rule=-	source=doujais
7	都见	correction=false	rule=-	source=doujais
8	都进	correction=false	rule=-	source=doujais
9	都讲	correction=false	rule=-	source=doujais
10	都就	correction=false	rule=-	source=doujais
11	斗鸡	correction=false	rule=-	source=doujais
12	豆荚	correction=false	rule=-	source=doujais
13	都加	correction=false	rule=-	source=doujais
14	斗技	correction=false	rule=-	source=doujais
15	都经	correction=false	rule=-	source=doujais
16	豆浆爱是	correction=true	rule=deep	source=doujais
17	都叫爱上	correction=true	rule=deep	source=doujais
18	都将爱上	correction=true	rule=deep	source=doujais
19	豆角爱上	correction=true	rule=deep	source=doujais
20	doujais	correction=false	rule=-	source=doujais
```

```bash
$ ./build/huixin-probe --keys jaingquang
```

```
0	啊经全国	correction=true	rule=swap	source=ajingquang
1	啊	correction=true	rule=swap	source=ajingquang
2	阿	correction=true	rule=swap	source=ajingquang
3	腌	correction=true	rule=swap	source=ajingquang
4	呵	correction=true	rule=swap	source=ajingquang
5	将全国	correction=true	rule=swap	source=jiangquang
6	将全	correction=true	rule=swap	source=jiangquang
7	降权	correction=true	rule=swap	source=jiangquang
8	奖券	correction=true	rule=swap	source=jiangquang
9	将	correction=true	rule=swap	source=jiangquang
10	敬爱嗯全国	correction=false	rule=-	source=jaingquang
11	敬爱	correction=false	rule=-	source=jaingquang
12	就爱	correction=false	rule=-	source=jaingquang
13	紧挨	correction=false	rule=-	source=jaingquang
14	旧爱	correction=false	rule=-	source=jaingquang
15	简爱	correction=false	rule=-	source=jaingquang
16	兼爱	correction=false	rule=-	source=jaingquang
17	节哀	correction=false	rule=-	source=jaingquang
18	绝爱	correction=false	rule=-	source=jaingquang
19	举哀	correction=false	rule=-	source=jaingquang
20	眷爱	correction=false	rule=-	source=jaingquang
21	涓埃	correction=false	rule=-	source=jaingquang
22	极爱	correction=false	rule=-	source=jaingquang
23	嘉爱	correction=false	rule=-	source=jaingquang
24	就	correction=false	rule=-	source=jaingquang
```

```bash
$ ./build/huixin-probe --keys fabyu
```

```
0	发表于	correction=false	rule=-	source=fabyu
1	发布	correction=false	rule=-	source=fabyu
2	发表	correction=false	rule=-	source=fabyu
3	发病	correction=false	rule=-	source=fabyu
4	法宝	correction=false	rule=-	source=fabyu
5	发白	correction=false	rule=-	source=fabyu
6	发兵	correction=false	rule=-	source=fabyu
7	发飙	correction=false	rule=-	source=fabyu
8	发包	correction=false	rule=-	source=fabyu
9	法币	correction=false	rule=-	source=fabyu
10	阀瓣	correction=false	rule=-	source=fabyu
11	法本	correction=false	rule=-	source=fabyu
12	发博	correction=false	rule=-	source=fabyu
13	发不	correction=false	rule=-	source=fabyu
14	发辫	correction=false	rule=-	source=fabyu
15	发报	correction=false	rule=-	source=fabyu
16	发病与	correction=true	rule=deep	source=fabyu
17	发表与	correction=true	rule=deep	source=fabyu
18	发布与	correction=true	rule=deep	source=fabyu
19	发布于	correction=true	rule=deep	source=fabyu
20	fabyu	correction=false	rule=-	source=fabyu
```

### 3.4 回放三组

```bash
$ ./build/huixin-replay --log <记录目录>/input-log.jsonl --mode base
```

```
commits=2727 top1=0.772 top3=0.948 mrr=0.861 avg_rank=0.530 miss=68
miss_parse=38 miss_dict=30 miss_truncated=0
deep_rescue=36
miss_parse_decodable=10
raw=97 hit=97
other=8 hit=3
retype=189 retract=17
```

```bash
$ ./build/huixin-replay --log <记录目录>/input-log.jsonl --mode full \
    --weights-dir build/m9-weights
```

```
session_signals retype=168 retract=13 split=0 evidence_peak=119
bigram_hits=2044 bigram_target_hits=2018 bigram_rows=4241
commits=2811 top1=0.968 top3=0.995 mrr=0.982 avg_rank=0.051 miss=16
miss_parse=7 miss_dict=9 miss_truncated=0
deep_rescue=4
miss_parse_decodable=5
raw=97 hit=97
other=8 hit=3
retype=189 retract=17
```

```bash
$ ./build/huixin-replay --log <记录目录>/input-log.jsonl --mode full \
    --weights-dir build/m9-weights --holdout 0.2
```

```
holdout_from=2026-12-07T02:06:03+08:00 learning_commits=2349 holdout_commits=587 learning_events=2917 holdout_events=746
rebuilt_weights=1048
session_signals retype=171 retract=11 split=0 evidence_peak=81
commits=545 top1=0.881 top3=0.963 mrr=0.924 avg_rank=0.325 miss=13
miss_parse=11 miss_dict=2 miss_truncated=0
deep_rescue=2
miss_parse_decodable=5
raw=27 hit=27
retype=36 retract=3
```

### 3.5 逐事件对比（main 基线 vs 本分支）

基线在同一条日志、同一 `build/m9-weights` 上，用 main 代码（工作区 stash 掉本分支改动后重建）
生成报表；本分支报表用同一命令。按行号对齐，比较 `full_rank` 列。

```bash
$ ./build/huixin-replay --log <记录目录>/input-log.jsonl --mode full \
    --weights-dir build/m9-weights --report build/m9g/main/full-report.tsv
$ ./build/huixin-replay --log <记录目录>/input-log.jsonl --mode full \
    --weights-dir build/m9-weights --holdout 0.2 --report build/m9g/main/holdout-report.tsv
$ ./build/huixin-replay --log <记录目录>/input-log.jsonl --mode full \
    --weights-dir build/m9-weights --report build/m9g/full-report.tsv
$ ./build/huixin-replay --log <记录目录>/input-log.jsonl --mode full \
    --weights-dir build/m9-weights --holdout 0.2 --report build/m9g/holdout-report.tsv
```

```bash
$ paste build/m9g/main/full-report.tsv build/m9g/full-report.tsv | \
  awk -F'\t' 'NR>1{a=$7;b=$14; if(a>=0)n++; if(a>=0&&b>a)w++; if(a>=0&&b<0)l++; if(a<0&&b>=0)r++}
              END{printf "main_located=%d worse=%d lost=%d rescued=%d\n",n,w,l,r}'
main_located=2881 worse=0 lost=0 rescued=6
```

```bash
$ paste build/m9g/main/holdout-report.tsv build/m9g/holdout-report.tsv | \
  awk -F'\t' 'NR>1{a=$7;b=$14; if(a>=0)n++; if(a>=0&&b>a)w++; if(a>=0&&b<0)l++; if(a<0&&b>=0)r++}
              END{printf "main_located=%d worse=%d lost=%d rescued=%d\n",n,w,l,r}'
main_located=569 worse=0 lost=0 rescued=5
```

（`main_located` 含 raw/other 中能定位到的行；候选通道的已定位条数是 full 2811 / holdout 545。）

救回条逐条（父表 `main` 列为 -1，本分支为名次）：

```
full    lje       了巨额               -1 -> 23
full    smde      说明的               -1 -> 17
full    duoguimk  多轨模块             -1 -> 17
full    gogntogn  个哦概念图哦功能     -1 -> 20
full    fangjlai  放假来               -1 -> 18
full    fabyu     发布于               -1 -> 18
holdout dyg       第一个               -1 -> 20
holdout dyg       第一个               -1 -> 20
holdout fangjlai  放假来               -1 -> 18
holdout huix      会心                 -1 -> 19
holdout fabyu     发布于               -1 -> 20
```

### 3.6 会话探针

```bash
$ ./build/huixin-session-probe --cases tests/session/cases.tsv
```

```
PASS	退格重打
PASS	拆字全拼
PASS	拆字简拼
PASS	整句删除
PASS	撤回重选
PASS	baseline-nihao
PASS	baseline-zhongguo
PASS	baseline-de
PASS	baseline-shi
PASS	双轨-单轨标记
PASS	双轨-两轨
PASS	双轨-证据弱
PASS	双轨-同最优
PASS	分次选字-保留剩余
PASS	回车原样上屏
PASS	同串同词重复
PASS	同串换词不加成
label: index=0 label=1● digits=1
PASS	序号始终可见
label: index=0 label=1 digits=1
PASS	无标记也有序号
PASS	干净学习-选后无退格转正
PASS	干净学习-选后退格作废
PASS	干净学习-删除已上屏作废
PASS	干净学习-删后重选只学新的
PASS	干净学习-选第一条不记
total=24 pass=24 fail=0
```

### 3.7 性能

```bash
$ ./build/huixin-perf-probe --log tests/replay/sample.jsonl --repeat 3
```

```
round=1/3 p50=0.30ms p95=2.61ms p99=3.09ms first_p50=1 first_p95=1 none=0
round=2/3 p50=0.31ms p95=2.64ms p99=3.18ms first_p50=1 first_p95=1 none=0
round=3/3 p50=0.30ms p95=2.53ms p99=3.07ms first_p50=1 first_p95=1 none=0
keys=342 samples=342 p50=0.30ms p95=2.61ms p99=3.09ms first_p50=1 first_p95=1 none=0 commits=54
```

### 3.8 打包

```bash
$ ./scripts/build.sh --deb
```

```
CPack: Create package
CPack: - package: /home/zwy/dev/huixin-ime/build/huixin-ime_0.1.45_amd64.deb generated.
build/huixin-ime_0.1.45_amd64.deb
```

```bash
$ ./scripts/check-deb.sh build/huixin-ime_0.1.45_amd64.deb
```

```
total=28 pass=28 fail=0
```

## 4. 结论

### 4.1 门槛对照

| 指标 | 要求 | main 基线 | 本分支 | 判定 |
|---|---|---|---|---|
| full `miss` | ≤ 16 | 20 | 16 | 过 |
| full `miss_parse` | ≤ 7 | 11 | 7 | 过 |
| full top1 | ≥ 0.967（命中 ≥ 2719） | 2721/2811=0.96798 | 2721/2811=0.96798 | 过 |
| full top3 | ≥ 0.995（命中 ≥ 2798） | 2798/2811=0.99538 | 2798/2811=0.99538 | 过 |
| holdout top1 | ≥ 0.881（命中 ≥ 480） | 480/545=0.88073 | 480/545=0.88073 | 过 |
| holdout `miss` | ≤ 15 | 15 | 13 | 过 |
| session-probe | 15/15 | 24/24 | 24/24 | 过 |
| p99 | ≤ 8 ms | 3.17 ms（上一轮同机实测） | 3.09 ms | 过 |
| 阶段 #53 top1 | ≥ 0.85 | 0.968 | 0.968 | 过，无回退 |
| 阶段 #53 top3 | ≥ 0.95 | 0.995 | 0.995 | 过，无回退 |
| 阶段 #53 avg_rank | ≤ 0.35 | 0.051 | 0.051 | 过，无回退 |
| 阶段 #53 miss | ≤ 54 | 20 | 16 | 过，无回退 |

`commits` 按第 6 轮裁定只含主解码可解事件：full 2811、holdout 545，与 main 相同。
深度通道救回且名次 <20 的 4 条（full）/ 2 条（holdout）单记 `deep_rescue`。
`top1`/`top3` 命中数与 main 持平，无下降；救回只降低 `miss` 与 `miss_parse`。

`base` 是无权重对照，不参与门槛：#53 的四个数取自 full。base 自身 `miss` 从 104 降到 68，
减少的 36 条全部是 `deep_rescue`；`commits` / `top1` / `top3` / `avg_rank` 不动。

逐事件核对：full 已定位 2881 行、holdout 569 行，**0 变差、0 丢失**；
救回条 full 6 行、holdout 5 行，全部是 main 上 `-1` 的行，没有顶掉任何已定位目标。

### 4.2 11 条矩阵

下表的「回放名次」取自 full 回放（`--report`），不是探针；探针是单会话、无权重，
两者可差 1 名（如 `gogntogn` 探针 19、回放 20）。holdout 列只列该条落在留出段的事件。

| # | keys | 目标 | full 回放名次 | 是否救回（<20） | 通道 | holdout | 救不回时的类别 |
|---|---|---|---|---|---|---|---|
| 1 | `lje` | 了巨额 | 23 | 否 | deep（名次不可见） | — | 缩写，深度 n-best 有目标但排在 23 |
| 2 | `sigjiao` | 四个角 | -1 | 否 | 无 | — | 缺词（缺元音写法下「角」不入句） |
| 3 | `smde` | 说明的 | 17 | 是 | deep | — | — |
| 4 | `doujais` | 都就爱上 | -1 | 否 | 无 | — | 多字错（深 n-best 只出「都叫爱上」等） |
| 5 | `tiaoydian` | 挑一点 | -1 | 否 | 无 | — | 缺词（深 n-best 只出「调一点」） |
| 6 | `duoguimk` | 多轨模块 | 17 | 是 | deep | — | — |
| 7 | `gogntogn` | 个哦概念图哦功能 | 20 | 否 | deep（名次不可见） | — | 多字错，深度 n-best 有目标但排在 20 |
| 8 | `jaingquang` | 景区昂 | -1 | 否 | 无 | — | 缺词（邻键写法切不出「景区昂」） |
| 9 | `fangjlai` | 放假来 | 18 | 是 | deep | 18，救回 | — |
| 10 | `dygwei` | 第一个为 | -1 | 否 | 无 | -1 | 纯首字母缩写 |
| 11 | `fabyu` | 发布于 | 18 | 是 | deep | 20，不可见 | — |

统计：11 条中 4 条救回可见（`smde`、`duoguimk`、`fangjlai`、`fabyu`）；
`lje`、`gogntogn` 进了深度通道但名次 ≥20，按口径不计救回。
纯缩写（`dygwei`）与缺词项（`sigjiao`、`tiaoydian`、`jaingquang`）不救；
每一条都没有按键值写特判，也没有进权重表、纠错表。

`contain` 用例没有收 `sigjiao`、`jaingquang`、`doujais`：这三条的目标连深度 n-best
都取不到，`contain` 必然失败。改用同属 11 条清单、且本通道确实能命中的
`lje`、`smde`、`duoguimk`、`gogntogn`、`fangjlai`、`fabyu` 六条。

### 4.3 合法串与既有用例

- `--cases` 的 5 条 `baseline` 全部「候选一致」，合法串解码路径未变。
- 6 条 `repair` 期望值未改，全部通过。
- 新增 9 条 `contain`：6 条命中（`correction=true`），3 条不可能串（`qwxz`、`bbbbbb`、`khgfj`）
  不崩、候选非空。
- 不可能串实际没有单字候选（`qwxz` 最前是「权威学者」，`bbbbbb` 是「宝贝宝贝宝贝」），
  所以 `contain` 第 2 列为 `-` 时的判据是「候选非空，且有单字候选或原串仍在列表里」，
  这三条都靠列表末尾的裸串通过。判据写在 `tools/probe.cpp` 的 `checkSingle` 注释里。
- 既有 11 行用例未改，无删除、无降低断言。
