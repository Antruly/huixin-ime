# m9g 验收记录：解析类 miss 的深度解码通道

- 时间：2026-12-10
- 版本：`VERSION=0.2.1`（从 main 的 `0.2.0` 第三位 +1，只动第三位一次）
- 分支基点：`origin/main` = `96ea376`（0.2.0）；深度通道代码取 `6927f49` 的 `src/`、`tools/`、`tests/`，一行未改
- 权重根目录：`build/m9-weights`（实验目录，不碰真实数据目录）
- 日志：`~/.local/share/qingjian/records/input-log.jsonl`（原始数据不入库）
- 构建：`./scripts/build.sh` 通过；`--deb` 出 `huixin-ime_0.2.1_amd64.deb`

本文件只贴原始输出与计数。真机打字验收由人工做。

## 1. 结论

**A 路线（0 变差前提下让救回条进前 3 并达到 #183 的 14 / 5）做不到。** 三条理由都能用本轮原始输出复查：

1. **名次上限**：11 条里只有 6 条的目标出现在最终候选表，其中 4 条可见（<20）：
   `smde` 16、`duoguimk` 17、`fangjlai` 18、`fabyu` 19；`gogntogn` 20（probe 19）、`lje` 21（probe 23）
   落在可见线外；`sigjiao`、`doujais`、`tiaoydian`、`jaingquang`、`dygwei` 的目标不在候选表里。
   深度通道只填原串段尾的 5 个单字槽，现有探针分不清这 5 条是落在 64-best 之外，还是排在
   5 个槽之后。0 条 ≤3。
   原始行：full `deep_rescue=4`、holdout `deep_rescue=2`（`./build/huixin-replay ... --mode full`）。

2. **约束冲突**：这些键同时是高频合法串的前缀，救回条只能落在段尾逐字槽，往前提就要压过同键已定位候选。
   本轮逐事件报表 full 2936 行、holdout 587 行，`rank0` 2724 / 482、`top3` 2801 / 527 与 main 一致
   （2724 里有 3 行是回车原样上屏的裸串，不在 top1 分母里，见 §2.10 的路径拆分），
   17 / 5 行差异全部是「-1→16..21」或「20→16..18」的改善，**0 变差、0 丢失**。
   也就是说，当前 0 变差的前提就是救回条排在所有已定位候选之后；把 `lje→了巨额` 提到前 3，
   必须把 `了`（日志里 `le` 键 40 次 commit、40 次都在 rank 0）、`累计额`、`了解` 一起后移，full 的 top1 会直接掉。
   审查记录里同向的实测：全体前插那版 holdout top1 0.881→0.751。
   原始行：`commits=2811 top1=0.968 top3=0.995 ... miss=16`（full）；`commits=545 top1=0.881 top3=0.963 ... miss=13`（holdout）。

3. **比率算术**：top1 的分母是已定位 commit。本轮 full `commits=2811`、命中 2721、`2721/2811=0.96798`。
   按第 6 轮口径救回条不进 commits，`miss=16 > 14`、`miss_parse=7 > 5`，各差 2 条；
   而这 11 条里已有 5 条的目标根本不在最终候选表，凑不出这 2 条。
   若改按 #183 的「救回也计入分母」口径：4 条可见救回（`smde` 16、`duoguimk` 17、`fangjlai` 18、
   `fabyu` 19）计入后 `commits=2815`、`miss=12`、`miss_parse=3`，14/5 这两条能过；
   但命中数仍是 2721，`2721/2815=0.96661 < 0.967`。要过 0.967 至少需 2723 次命中
   （`2815×0.967=2722.1`），即 4 条里**至少 2 条落 rank 0**；实测最好名次 16，0 条 ≤3。
   holdout 同构：`480/545=0.88073`；两条救回（`fangjlai` 18、`huix` 19）计入后
   `480/547=0.87751 < 0.881`，要两条都在 rank 0 才有 `482/547=0.88117`。
   原始行：`miss_parse=7 miss_dict=9 miss_truncated=0`（full）、`miss_parse=11 miss_dict=2`（holdout）。

附一条本轮新发现、与结论直接相关的回归：冻结代码在 `tests/session/cases.tsv` 上是 **29/30**
（`重打置顶-不跨串` 失败），裸 main `96ea376` 是 30/30。原因是 `yig` 的段尾单字槽
（`一,以,已,亦`）被深度句（`医改,易购,一更,以个`）替换，`./build/huixin-probe --keys yig` 的两列对照见
§3 末尾。这是冻结代码自身的行为，按本轮纪律未改。

## 2. 原始输出

### 2.1 `./scripts/build.sh`（末尾 8 行）

```text
[ 71%] Built target huixin-assoc-probe
[ 71%] Built target huixin-retop-probe
[ 75%] Built target huixin-emoji-probe
[ 81%] Built target huixin
[ 85%] Built target huixin-actions-probe
[ 88%] Built target huixin-shuangpin-probe
[ 91%] Built target huixin-phrase-probe
[100%] Built target huixin-panel
```

### 2.2 `./build/huixin-replay --log ~/.local/share/qingjian/records/input-log.jsonl --mode base`

```text
commits=2727 top1=0.772 top3=0.948 mrr=0.861 avg_rank=0.530 miss=68
miss_parse=38 miss_dict=30 miss_truncated=0
deep_rescue=36
miss_parse_decodable=10
raw=97 hit=97
other=8 hit=3
retype=189 retract=17
```

### 2.3 `./build/huixin-replay --log ~/.local/share/qingjian/records/input-log.jsonl --mode full --weights-dir build/m9-weights`

```text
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

### 2.4 `... --mode full --weights-dir build/m9-weights --holdout 0.2`

```text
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

### 2.5 `./build/huixin-probe --cases tests/correction/cases.tsv`

```text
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

### 2.6 `./build/huixin-probe --keys <键>`（各前 25 行）

```text
$ ./build/huixin-probe --keys lje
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

$ ./build/huixin-probe --keys sigjiao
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

$ ./build/huixin-probe --keys doujais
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

$ ./build/huixin-probe --keys jaingquang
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

$ ./build/huixin-probe --keys fabyu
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

### 2.7 `./build/huixin-session-probe --cases tests/session/cases.tsv`

```text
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
label: index=0 label=1● digits=1
PASS	重打置顶-一次即顶
FAIL	重打置顶-不跨串	expect-list got=一个,一根,一共,一句,一改,乙肝,一股,一贯,衣柜,一过,一锅,一干,一国,义工,异国,一高,医改,易购,一更,以个,yig
PASS	重打置顶-同串换目标覆盖
PASS	重打置顶-90 秒过期
PASS	重打置顶-撤回也置顶
PASS	重打置顶-目标不在候选里不造词
total=30 pass=29 fail=1
```

同一命令在裸 main `96ea376`（独立工作区）连跑三次均为 `total=30 pass=30 fail=0`。

### 2.8 `./build/huixin-perf-probe --log tests/replay/sample.jsonl --repeat 3`

```text
round=1/3 p50=0.28ms p95=2.36ms p99=2.85ms first_p50=1 first_p95=1 none=0
round=2/3 p50=0.28ms p95=2.31ms p99=2.79ms first_p50=1 first_p95=1 none=0
round=3/3 p50=0.28ms p95=2.42ms p99=2.78ms first_p50=1 first_p95=1 none=0
keys=342 samples=342 p50=0.28ms p95=2.36ms p99=2.79ms first_p50=1 first_p95=1 none=0 commits=54
```

### 2.9 `./scripts/build.sh --deb` 与 `./scripts/check-deb.sh`

```text
CPack: - Run preinstall target for: huixin
CPack: - Install project: huixin []
CPack: Create package
CPack: - package: /home/zwy/dev/huixin-ime/build/huixin-ime_0.2.1_amd64.deb generated.
build/huixin-ime_0.2.1_amd64.deb
```

```text
total=29 pass=29 fail=0
```

### 2.10 逐事件报表对比（补充证据）

命令（新码在工作区，main 在独立工作区，同一日志、同一 `build/m9-weights`）：

```bash
./build/huixin-replay --log ~/.local/share/qingjian/records/input-log.jsonl \
    --mode full --weights-dir build/m9-weights --report build/m9g-report-full-new.tsv
./build/huixin-replay --log ~/.local/share/qingjian/records/input-log.jsonl \
    --mode full --weights-dir build/m9-weights --report build/m9g-report-full-main.tsv   # main 分支
# holdout 同上加 --holdout 0.2，输出 build/m9g-report-hold-main.tsv / build/m9g-holdout-new.tsv
diff build/m9g-report-full-main.tsv build/m9g-report-full-new.tsv
```

计数：full 2936 行，`rank0` 2724→2724，`top3` 2801→2801，未定位 55→49，17 行差异；
holdout 587 行，`rank0` 482→482，`top3` 527→527，未定位 18→13，5 行差异。
差异全部为「-1→可见」或「20→16..18」，无一行名次变差、无一行丢失。

报表按日志的 `source` 拆开（回车原样上屏 raw、英文 english、表情 emoji 不进候选通道，
也不进 top1 分母）：

```text
full    candidate n=2831 unlocated=14 rank0=2721 top3=2798
        raw n=97 unlocated=30（rank0 3，均为裸串原样上屏）
        english n=7 unlocated=4 · emoji n=1 unlocated=1
holdout candidate n=560 unlocated=10 rank0=480 top3=525
        raw n=27 unlocated=3（rank0 2）
```

引擎打印的 `commits=2811` 与候选通道的已定位条数 `2831−14=2817` 相差 6：
深度候选不进 commits（`tools/replay.cpp` 的 `recordCandidate`），其中 4 条可见救回、
2 条（`lje` 21、`gogntogn` 20）落在可见线外记 miss，所以 `miss=14+2=16`。
holdout 同理：`560−10=550`，减 5 条深度候选（2 条救回、3 条可见线外）得 `commits=545`、
`miss=10+3=13`。两套分母在 main 与新码上逐项相同，比较口径一致。

```text
98c98
< lje	l'j'e	了巨额				-1
---
> lje	l'j'e	了巨额				21
296c296
< cc	c'c	cc				20
---
> cc	c'c	cc				17
1179c1179
< xx	x'x	xx				20
---
> xx	x'x	xx				17
1185c1185
< smde	s'm'de	说明的				-1
---
> smde	s'm'de	说明的				16
1533c1533
< duoguimk	duo'gui'm'k	多轨模块				-1
---
> duoguimk	duo'gui'm'k	多轨模块				17
1659c1659
< pp	p'p	pp				20
---
> pp	p'p	pp				17
1730c1730
< gogntogn	g'o'g'n't'o'g'n	个哦概念图哦功能				-1
---
> gogntogn	g'o'g'n't'o'g'n	个哦概念图哦功能				20
1872c1872
< fx	f'x	fx				20
---
> fx	f'x	fx				17
2217c2217
< wj	w'j	wj				20
---
> wj	w'j	wj				17
2228c2228
< wj	w'j	wj				20
---
> wj	w'j	wj				17
2540c2540
< md	m'd	md				20
---
> md	m'd	md				17
2565c2565
< md	m'd	md				20
---
> md	m'd	md				18
2576c2576
< md	m'd	md				20
---
> md	m'd	md				16
2580c2580
< fangjlai	fang'j'lai	放假来				-1
---
> fangjlai	fang'j'lai	放假来				18
2742c2742
< fabyu	fa'b'yu	发布于				-1
---
> fabyu	fa'b'yu	发布于				19
2796c2796
< cc	c'c	cc				20
---
> cc	c'c	cc				17
2844c2844
< cc	c'c	cc				20
---
> cc	c'c	cc				17
```

holdout：

```text
22c22
< dyg	d'y'g	第一个				-1
---
> dyg	d'y'g	第一个				20
80c80
< dyg	d'y'g	第一个				-1
---
> dyg	d'y'g	第一个				20
231c231
< fangjlai	fang'j'lai	放假来				-1
---
> fangjlai	fang'j'lai	放假来				18
318c318
< huix	hui'x	会心				-1
---
> huix	hui'x	会心				19
393c393
< fabyu	fa'b'yu	发布于				-1
---
> fabyu	fa'b'yu	发布于				20
```

### 2.11 `HUIXIN_DEBUG_MISS=1` 的 miss 明细

full：

```text
miss_dict	dinshi	但是
miss_dict	jiuma	就吗
miss_dict	nio	你噢
miss_dict	quge	去个
miss_dict	soudao	都到
miss_dict	weilianjie	为连接
miss_dict	xuanbudao	选不到
miss_dict	zhutiyem	主题也没
miss_dict	zuiyoujiu	最悠久
miss_parse	doujais	都就爱上
miss_parse	dygwei	第一个为
miss_parse	gogntogn	个哦概念图哦功能
miss_parse	jaingquang	景区昂
miss_parse	lje	了巨额
miss_parse	sigjiao	四个角
miss_parse	tiaoydian	挑一点
```

holdout：

```text
miss_dict	quge	去个
miss_dict	zuiyo	最优
miss_parse	bw	帮我
miss_parse	dyg	第一个
miss_parse	dyg	第一个
miss_parse	dygwei	第一个为
miss_parse	fabyu	发布于
miss_parse	qugemz	取个名字
miss_parse	tognc	通常
miss_parse	wrzs	无人值守
miss_parse	wurzs	无人值守
miss_parse	xuxy	虚席以待
miss_parse	zuiyoi	最优
```

full 的 11 条里，`smde`、`duoguimk`、`fangjlai`、`fabyu` 已不在 miss 名单（可见救回），
其余 7 条仍在 `miss_parse`；holdout 里 `fangjlai` 救回、`fabyu` 仍 miss。

## 3. 11 条矩阵

名次列：`probe` 是 `--cases` / `--keys` 的列表下标；`replay` 是 full 回放报表里的名次（会话状态与全局权重参与重排，可能差 1–2 位）。
`-` 表示目标不在候选列表里。可见线 20，`replay ≥20` 记 miss。
full 的 11 条逐行名次原样（`build/m9g-report-full-new.tsv`，依次为 keys/目标/replay 名次）：

```text
lje	了巨额	21
sigjiao	四个角	-1
smde	说明的	16
smde	什么的	0
doujais	都就爱上	-1
tiaoydian	挑一点	-1
duoguimk	多轨模块	17
gogntogn	个哦概念图哦功能	20
jaingquang	景区昂	-1
fangjlai	放假来	18
dygwei	第一个为	-1
fabyu	发布于	19
```

同一批键在同一时刻的 holdout 报表（`build/m9g-holdout-new.tsv`）：

```text
fangjlai	放假来	18
dygwei	第一个为	-1
fabyu	发布于	20
```

| 键 | 目标 | probe 名次 | replay 名次 | 是否救回 | 通道 | 类别 |
|---|---|---|---|---|---|---|
| `lje` | 了巨额 | 23 | 21 | 否（在列表，线外） | deep | 缺元音（le/ju/e 丢字母） |
| `sigjiao` | 四个角 | - | - | 否（目标未进 deep 前 5 槽） | deep | 缺元音（g→ge） |
| `smde` | 说明的 | 16 | 16 | 是 | deep | 缩写 + 尾音节（s/m/de） |
| `doujais` | 都就爱上 | - | - | 否（目标未进 deep 前 5 槽） | deep | 多打（doujais 多 a、s 代 shang） |
| `tiaoydian` | 挑一点 | - | - | 否（目标未进 deep 前 5 槽） | deep | 中段缩写（tiao/y/dian） |
| `duoguimk` | 多轨模块 | 17 | 17 | 是 | deep | 中段缩写（duo/gui/m/k） |
| `gogntogn` | 个哦概念图哦功能 | 19 | 20 | 否（replay 线外） | deep | 全缩写（g/o/g/n/t/o/g/n） |
| `jaingquang` | 景区昂 | - | - | 否（目标未进 deep 前 5 槽） | deep | 邻键/多打（jaing→jing） |
| `fangjlai` | 放假来 | 17 | 18 | 是 | deep | 中段缩写（fang/j/lai） |
| `dygwei` | 第一个为 | - | - | 否（目标未进 deep 前 5 槽） | deep | 全缩写（d/y/g/wei） |
| `fabyu` | 发布于 | 19 | 19 | 是 | deep | 中段缩写（fa/b/yu） |

holdout 段（545 条 commit）里的 11 条：`fangjlai` 18 救回、`fabyu` 20 未救回、`dygwei` 无；
另 `huix→会心` 19 救回、`dyg→第一个` 20 未救回（`deep_rescue=2`）。

11 条之外的旁证：`yig` 的尾槽被深度句占掉，旧的第 17–20 位 `一,以,已,亦` 变成 `医改,易购,一更,以个`，
这就是 §2.7 那条 session 失败的直接来源：

```text
$ ./build/huixin-probe --keys yig        # main 96ea376 的第 16–20 位：一,以,已,亦
16	医改	correction=true	rule=deep	source=yig
17	易购	correction=true	rule=deep	source=yig
18	一更	correction=true	rule=deep	source=yig
19	以个	correction=true	rule=deep	source=yig
20	yig	correction=false	rule=-	source=yig
```

## 4. 留给人工

`#183` 的门槛数字本轮没有改，也不在本单权限内。两种处置请人定：

- **处置一：按判死收尾。** 接受「解析类 miss 记入已知缺口」，把 #183 的 `miss ≤14 / miss_parse ≤5`
  与「救回条进前 3」挪到下一阶段重设。依据是 §1 三条：5/11 的目标没进最终候选表；6 条入表的名次被
  段尾槽钉在 16–21；0 变差与进前 3 不可兼得，比率算术也不允许。
- **处置二：保留门槛，换方向。** 要么补词库/语言模型（当前 full 的 `miss_dict=9` 那批），
  要么改排序权重与解码 n-best，让目标句先出现在 64-best 里。两条都需要人先定方向；
  本轮只证明「在当前解码器 + 当前落位下，A 不可达」。

另外两条需要人决定的事实：

1. 冻结的深度通道让 `tests/session/cases.tsv` 从 30/30 掉到 29/30（`重打置顶-不跨串`，`yig` 尾槽被占）。
   任务单第 12 轮写的是 main `14d5c04` 本就 29/30，本轮在 `96ea376` 上复测是 30/30，无法复现该前提。
   若合并这份代码，这条用例会真退，需人决定是接受、修用例期望，还是先修落位。
2. `#183` 原写「`Closes` 才关」，本单是 `closes: no`，合并只 `Refs`，不自动关 issue。
