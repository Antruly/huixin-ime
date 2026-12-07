# v0.1.17 M9-d miss 三桶明细

- 时间：2026-12-08
- 版本：`VERSION=0.1.17`
- 日志：`~/.local/share/qingjian/records/input-log.jsonl`（3663 行，md5 `a7bdb9aa06c2365fe7f8630c4e2e80e1`）
- 权重根目录：`build/m9-weights`

`miss_parse / miss_dict / miss_truncated` 加总等于 miss。raw 与 other 单列，不计 miss。
完整命令与其余输出见 `docs/verification/m9d.md`。

## 1. 命令

```bash
HUIXIN_DEBUG_MISS=1 ./build/huixin-replay --log ~/.local/share/qingjian/records/input-log.jsonl \
    --mode full --weights-dir build/m9-weights 2> build/m9d-miss.tsv
```

## 2. 分桶计数

stdout：

```
session_signals retype=167 retract=13 split=0 evidence_peak=21
bigram_hits=2048 bigram_target_hits=2014 bigram_rows=4241
commits=2811 top1=0.967 top3=0.995 mrr=0.982 avg_rank=0.053 miss=20
miss_parse=11 miss_dict=9 miss_truncated=0
raw=97 hit=97
other=8 hit=3
retype=189 retract=17
```

计数：

```
miss_parse      11
miss_dict        9
miss_truncated   0
------------------
miss            20
```

`build/m9d-miss.tsv` 共 20 行，与 miss 相等。

## 3. 明细原文

### 3.1 miss_parse（11 行）

```
miss_parse	lje	了巨额
miss_parse	sigjiao	四个角
miss_parse	smde	说明的
miss_parse	doujais	都就爱上
miss_parse	tiaoydian	挑一点
miss_parse	duoguimk	多轨模块
miss_parse	gogntogn	个哦概念图哦功能
miss_parse	jaingquang	景区昂
miss_parse	fangjlai	放假来
miss_parse	dygwei	第一个为
miss_parse	fabyu	发布于
```

### 3.2 miss_dict（9 行）

```
miss_dict	weilianjie	为连接
miss_dict	dinshi	但是
miss_dict	zhutiyem	主题也没
miss_dict	soudao	都到
miss_dict	jiuma	就吗
miss_dict	nio	你噢
miss_dict	zuiyoujiu	最悠久
miss_dict	xuanbudao	选不到
miss_dict	quge	去个
```

### 3.3 miss_truncated（0 行）

无输出。`miss_truncated=0`，即没有「切分通过、宽口径解码能解出目标、
只是候选名额被截断」的样本。

## 4. raw 与 other

同一次运行的 stdout：

```
raw=97 hit=97
other=8 hit=3
```

- `raw=97 hit=97`：日志 `source=raw` 97 行，回车原样上屏，`text==keys` 97/97。
  不进 commits，不计 miss。
- `other=8 hit=3`：english 7 行 + emoji 1 行，走另一套候选通道。
  其中 3 行能在回放候选里找到，其余 5 行找不到，同样不计 miss。

`word`（2766 行）不在这两段里，按正常拼音候选通道进 commits / miss，
理由见 `docs/verification/m9d.md` 第 3 节。
