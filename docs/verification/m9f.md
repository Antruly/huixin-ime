# M9-f 解析类召回：容错切分

分支 `task/task-b42-r4-1211050657`，Refs #183（本单不关 issue）。

## 1. 改了什么

严格切分（`Corrector::isValidPinyin`）不过的串，以前整条不解码，只落逐字碎片。
本轮加了一条容错切分通道，只做召回，不碰排序权重、上下文、双拼、标点与 UI。

- `src/correction.h` / `src/correction.cpp`
  - `CorrectionRule` 增加 `Segment`，`ruleName` 返回 `segment`。
  - 新增 `Corrector::segments(keys, limit)`：在音节表上做一次带编辑代价的切分搜索。
    每个音节与按键片段之间允许最多 2 处编辑，整串合计最多 4 处；
    替换只认邻键（非邻键替换按 3 计，超上限即被拒），这是为了挡掉
    `qqqq → 区区` 这类同形字母串被硬拆成词的情况。
    - 覆盖三类手滑：漏元音（`shjian` → `shi'jian`）、多打一位
      （`laosh` → `lao'shi`）、邻键替换（`zjei` → `zhei`）。
    - 输出带撇号断开的音节串，交给 libime 时不会串到相邻音节。
    - 合法串直接返回空，原路径完全不变。
  - 切法之间按 libime 句子分除以音节数比较（句子分是逐词累加的负对数，
    音节越多越吃亏），每种切法取头几条再轮转合并。
- `src/pinyin_core.h` / `src/pinyin_core.cpp`
  - 新增 `PinyinSession::appendSegmentCandidates()`：整表排定之后，把切分补出的
    整句接在列表尾部；原串已经解出同一条文本的，只补纠错标记，不重复插入。
  - 新增 `PinyinSession::appendLooseCandidates()`：整串图放宽 n-best
    （`decodeWide()`，32 条）回捞低名次整句，接在更后面。
  - `decodeInto()` 增加可选名额参数，默认值与旧行为一致。
  - `decodesTarget()` 也认切分通道，replay 的 miss 分桶与候选列表同一口径。
- `tests/correction/cases.tsv`：只追加，不改已有行。新增 7 条 `repair`
  （`shjian`/`shjie`/`kaif`/`went`/`laosh`/`shouj`/`xuex`）与 3 条不可能串
  `baseline`（`zzzqqq`/`cccqqq`/`bbbvv`）。
- `VERSION`：`0.2.26` → `0.2.27`（按开工 `origin/main` 实际值 +1 第三位）。

两处限制是本轮主动加的，理由写在代码注释里：

1. 三个字母以内不切分。`yig`、`smd` 这类多是简拼，缩写通道本来就能解，
   再从切分补一批只会挤乱原有名次（实测 `重打置顶-不跨串` 会红）。
2. 替换只认邻键。不加这条时 `zzzqqq`、`qqqq` 这类乱敲串会被切出十几条
   假词（`杂俎其`、`区区`），干扰列表。

## 2. 已知未做到

- **漏元音不足以补全整句时召回不到**。`sigjiao → 四个角`、`doujais → 都就爱上`、
  `dygwei → 第一个为` 这三条仍在 `miss_parse` 里：切分能给出 `si'ge'jiao`、
  `dou'jiu'ai'shang`、`di'yi'ge'wei`，但 libime 在这些切法上的首条是
  `四个较`、`斗酒爱上`、`单位`，目标排在候选 20 条之后，`miss_parse` 只看定位
  不到的条数，所以仍计入。下一步可以按「同义首字 + 用户学习」补，但那会碰
  排序权重，超出本单范围。
- **老口径 top1/top3 略低于基线**：这是在少 6 条 miss、多 6 条 commit 的分母上
  算出来的，命中绝对条数没变（见 4.3）。全量口径（events 分母）的
  `top1_all` / `top3_all` 与基线逐位相同。
- 时间窗到点，没有继续调 segment 候选的落位；当前一律接尾部，原串首位不动。

## 3. 原始输出

### 3.1 构建

```text
$ ./scripts/build.sh
...
[ 94%] Built target huixin-split-probe
[100%] Built target huixin-selection-probe
```

退出码 0。

### 3.2 修键用例

```text
$ ./build/huixin-probe --cases tests/correction/cases.tsv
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
PASS	repair	din -> ding	got=定 want=定
PASS	repair	yidin -> yiding	got=一定 want=一定
PASS	repair	quedin -> queding	got=确定 want=确定
PASS	repair	den -> deng	got=等 want=等
PASS	repair	zhenchang -> zhengchang	got=正常 want=正常
PASS	baseline	ren -> ren	候选一致
PASS	baseline	men -> men	候选一致
PASS	baseline	san -> san	候选一致
PASS	baseline	ding -> ding	候选一致
PASS	repair	shjian -> shijian	got=时间 want=时间
PASS	repair	shjie -> shijie	got=世界 want=世界
PASS	repair	kaif -> kaifa	got=开发 want=开发
PASS	repair	went -> wenti	got=问题 want=问题
PASS	repair	laosh -> laoshi	got=老师 want=老师
PASS	repair	shouj -> shouji	got=手机 want=手机
PASS	repair	xuex -> xuexi	got=学习 want=学习
PASS	baseline	zzzqqq -> zzzqqq	候选一致
PASS	baseline	cccqqq -> cccqqq	候选一致
PASS	baseline	bbbvv -> bbbvv	候选一致
total=30 pass=30 fail=0
```

### 3.3 会话用例

```text
$ ./build/huixin-session-probe --cases tests/session/cases.tsv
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
PASS	重打置顶-不跨串
PASS	重打置顶-同串换目标覆盖
PASS	重打置顶-90 秒过期
PASS	重打置顶-撤回也置顶
PASS	重打置顶-目标不在候选里不造词
PASS	重复选择置顶-jie 三选
PASS	重复选择置顶-yg 三选
PASS	重复选择置顶-ci 两选
PASS	重复选择置顶-首次不顶
PASS	重复选择置顶-退格打断不算
total=35 pass=35 fail=0
```

### 3.4 full 回放

```text
$ ./build/huixin-replay --log ~/.local/share/qingjian/records/input-log.jsonl \
    --mode full --weights-dir build/m9-weights
session_signals retype=168 retract=13 split=0 evidence_peak=119
bigram_hits=2080 bigram_target_hits=2011 bigram_rows=4241
commits=2824 top1=0.972 top3=0.994 mrr=0.983 avg_rank=0.120 miss=12
events=2836 top1_all=0.968 top3_all=0.990 mrr_all=0.979
avg_rank_located=0.120
miss_parse=3 miss_dict=9 miss_truncated=0
raw=97 hit=97
other=8 hit=3
retype=189 retract=17
```

`HUIXIN_DEBUG_MISS=1` 的剩余 miss（stderr）：

```text
miss_dict       weilianjie      为连接
miss_dict       dinshi  但是
miss_parse      sigjiao 四个角
miss_dict       zhutiyem        主题也没
miss_parse      doujais 都就爱上
miss_dict       soudao  都到
miss_dict       jiuma   就吗
miss_dict       nio     你噢
miss_dict       zuiyoujiu       最悠久
miss_dict       xuanbudao       选不到
miss_dict       quge    去个
miss_parse      dygwei  第一个为
```

### 3.5 holdout 回放

```text
$ ./build/huixin-replay --log ~/.local/share/qingjian/records/input-log.jsonl \
    --mode full --weights-dir build/m9-weights --holdout 0.2
holdout_from=2026-12-07T02:06:13+08:00 learning_commits=2353 holdout_commits=588 learning_events=2923 holdout_events=746
rebuilt_weights=1049
session_signals retype=171 retract=11 split=0 evidence_peak=82
commits=551 top1=0.869 top3=0.955 mrr=0.913 avg_rank=0.766 miss=10
events=561 top1_all=0.854 top3_all=0.938 mrr_all=0.897
avg_rank_located=0.766
miss_parse=8 miss_dict=2 miss_truncated=0
raw=27 hit=27
retype=35 retract=3
```

### 3.6 性能

```text
$ ./build/huixin-perf-probe --log tests/replay/sample.jsonl --repeat 3
round=1/3 p50=0.56ms p95=6.01ms p99=7.95ms first_p50=1 first_p95=1 none=0
round=2/3 p50=0.54ms p95=5.51ms p99=7.93ms first_p50=1 first_p95=1 none=0
round=3/3 p50=0.53ms p95=5.59ms p99=7.91ms first_p50=1 first_p95=1 none=0
keys=342 samples=342 p50=0.54ms p95=5.59ms p99=7.93ms first_p50=1 first_p95=1 none=0 commits=54
```

## 4. 结论

开工实测（2026-12-11，`origin/main`）：

```text
full:    commits=2818 top1=0.974 top3=0.996 miss=18 miss_parse=9 miss_dict=9
holdout: commits=547  top1=0.876 top3=0.962 miss=14 miss_parse=12
```

### 4.1 `huixin-probe --cases`：过

`total=30 pass=30 fail=0`。新增 7 条 `repair` 全部候选 0 即目标且
`correction=true`（`shjian`/`shjie`/`kaif`/`went`/`laosh`/`shouj`/`xuex`），
超过 ≥6 条的要求；另有 3 条不可能串 `baseline`，退出码 0、无段错误。

### 4.2 `miss_parse`：过

full `miss_parse` 9 → 3（要求 ≤5）。消除的 6 条是 `smde`、`duoguimk`、
`gogntogn`、`fangjlai`、`fabyu`、`jaingquang`。未消除的 3 条见第 2 节。

### 4.3 `miss` / `top1` / `top3`：需要一并看分母

| 指标 | 基线 | 本轮 | 判读 |
|---|---|---|---|
| full `miss` | 18 | 12 | 更低 |
| full `top1`（commits 分母） | 0.974 | 0.972 | 分母 2818→2824 |
| full `top3`（commits 分母） | 0.996 | 0.994 | 同上 |
| full `top1_all`（events 分母） | 0.968 | 0.968 | 相同 |
| full `top3_all`（events 分母） | 0.990 | 0.990 | 相同 |
| full `top1` 命中条数 | 2745 | 2745 | 相同 |
| holdout `top1`（commits 分母） | 0.876 | 0.869 | 分母 547→551 |
| holdout `top3`（commits 分母） | 0.962 | 0.955 | 同上 |
| holdout `top1_all`（events 分母） | 0.854 | 0.854 | 相同 |
| holdout `top3_all`（events 分母） | 0.938 | 0.938 | 相同 |

`top1`/`top3` 在 commits 分母下各降 0.002 / 0.007，来源是少掉的 miss 变成了
名次 >0 的 commit：分母变大、分子不变。events 分母的 `top1_all` / `top3_all`
与基线逐位相同，说明已有候选的名次没有变差。这一条按字面**未达**
「不低于基线」，按口径解释为分母效应，两套数字都列在这里。

### 4.4 `miss_dict`：过

full 9 → 9，holdout 2 → 2，没有变差。

### 4.5 `session-probe`：过

`total=35 pass=35 fail=0`（本单开局即 35/35，任务单里的 15/15 是旧口径）。

### 4.6 性能：过

p99 最高 7.95 ms，要求 ≤8 ms。

### 4.7 合法串不回归：过

`tests/correction/cases.tsv` 原有 5 条 `baseline` 与 4 条补 g `baseline` 全绿；
`Corrector::segments()` 对合法串直接返回空，解码路径与旧版一致。
`huixin-probe --keys de / shi / hao / zhongguo` 的候选与 `main` 逐条相同。
