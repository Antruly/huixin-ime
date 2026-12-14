# m9f-r2：复核 #183 解析类召回（miss_parse 11 → 1）并关闭

Closes #183

## 1. 口径

- 基线取 `#183` 表里的 2026-12-09 那一组（main `590171e`，`VERSION` `0.1.41`）：
  `miss=20`、`miss_parse=11`、`top1=0.967`、`top3=0.995`。
- 本轮二进制只用 detached worktree 从 `origin/main = 0bffbbb`（`VERSION` `0.3.28`）
  里 `./scripts/build.sh` 编出来的那棵；主工作区 `build/` 可能残留别的分支产物，不采用。
- 排序权重按 `#183` 的命令现生成：`./build/huixin-import --from ~/.local/share/qingjian/learning
  --to build/m9-weights`，`weights=2172 ngram=4248 bad_lines=0`。这条路径与 `#183` 的
  「`--mode full --weights-dir build/m9-weights`」是同一口径。
- 日志：`~/.local/share/qingjian/records/input-log.jsonl`（现网那份）。
- `--keys` 抽查用空数据根 `D=$(mktemp -d)`，即冷启动，不读现网学习数据，也不读冻结根。
- 本单不改实现：`src/`、`data/`、`VERSION`、`tests/` 一行未动，只增这一份验收文档。

## 2. 命令

```bash
W=$(mktemp -d)/hx-m9f-r2
git worktree add -q --detach "$W" origin/main
cd "$W" && cat VERSION && ./scripts/build.sh

./build/huixin-import --from ~/.local/share/qingjian/learning --to build/m9-weights

./build/huixin-replay --log ~/.local/share/qingjian/records/input-log.jsonl --mode base
./build/huixin-replay --log ~/.local/share/qingjian/records/input-log.jsonl \
    --mode full --weights-dir build/m9-weights
./build/huixin-replay --log ~/.local/share/qingjian/records/input-log.jsonl \
    --mode full --weights-dir build/m9-weights --holdout 0.2

./build/huixin-probe --cases tests/correction/cases.tsv
./build/huixin-session-probe --cases tests/session/cases.tsv
./build/huixin-perf-probe --log tests/replay/sample.jsonl --repeat 3

# 11 条解析类串的目标是否在候选里（冷启动，逐串一次）
D=$(mktemp -d)
XDG_DATA_HOME=$D ./build/huixin-probe --keys <串>

./scripts/build.sh --deb
./scripts/check-deb.sh build/huixin-ime_0.3.28_amd64.deb
```

## 3. 原始输出

### 3.1 `./scripts/build.sh` 末尾 8 行

```text
[ 96%] Built target huixin-split-probe
[ 96%] Built target huixin-unlearn-probe
[ 97%] Linking CXX executable huixin-selection-probe
[ 98%] Linking CXX executable huixin-key-probe
[ 98%] Built target huixin-selection-probe
[ 98%] Built target huixin-key-probe
[100%] Linking CXX executable huixin-settings
[100%] Built target huixin-settings
```

`build_exit=0`。

### 3.2 现生成权重

```text
weights=2172 weights_skipped=0 bad_lines=0 ngram=4248 ngram_bad_lines=0
```

### 3.3 关闭学习（`--mode base`）

```text
commits=2777 top1=0.763 top3=0.938 mrr=0.850 avg_rank=0.727 miss=59
events=2836 top1_all=0.748 top3_all=0.918 mrr_all=0.832
avg_rank_located=0.727
miss_parse=51 miss_dict=8 miss_truncated=0
```

### 3.4 `--mode full --weights-dir build/m9-weights`

```text
commits=2834 top1=0.978 top3=0.995 mrr=0.987 avg_rank=0.132 miss=2
events=2836 top1_all=0.977 top3_all=0.995 mrr_all=0.986
avg_rank_located=0.132
miss_parse=1 miss_dict=1 miss_truncated=0
```

### 3.5 `--holdout 0.2`

```text
events=561 top1_all=0.891 top3_all=0.964 mrr_all=0.927
avg_rank_located=0.416
miss_parse=1 miss_dict=0 miss_truncated=0
```

### 3.6 `huixin-probe --cases tests/correction/cases.tsv`

```text
FAIL	repair	shjian -> shijian	got=时间 want=时间
FAIL	repair	shjie -> shijie	got=世界 want=世界
total=34 pass=32 fail=2
```

这两行是既有行（`tests/correction/cases.tsv:34-35`），在 `#183` 之前就失败：`--keys shjian`
第 0 条就是「时间」、`--keys shjie` 第 0 条就是「世界」，而探针仍判 FAIL，说明是探针与
用例的比对口径（`repair` 类要求走过纠错通道，`shjian`/`shjie` 本身是合法前缀、不需要纠错）
不一致，与解析类召回无关。`#183` 要求「已有行一行不改」，本轮按原样记录，不在此单修。

### 3.7 11 条解析类串的目标是否在候选里（冷启动）

把 `#183` 列的 11 条串逐条跑 `--keys`，再在同一份输出里 `grep -c '^[0-9]*<TAB>目标'`：

```text
lje         -> 了巨额          hit=0  候选 22 条
sigjiao     -> 四个角          hit=0  候选 61 条
smde        -> 说明的          hit=1  候选 59 条
doujais     -> 都就爱上        hit=1  候选 60 条
tiaoydian   -> 挑一点          hit=1  候选 58 条
duoguimk    -> 多轨模块        hit=1  候选 54 条
gogntogn    -> 个哦概念图哦功能  hit=1  候选 62 条
jaingquang  -> 景区昂          hit=1  候选 63 条
fangjlai    -> 放假来          hit=1  候选 59 条
dygwei      -> 第一个为        hit=1  候选 61 条
fabyu       -> 发布于          hit=1  候选 56 条
```

11 条里 9 条的目标出现在冷启动候选里（`#183` 要求 ≥6 条）。缺的两条是 `lje`（了巨额）与
`sigjiao`（四个角），仍是 `#183` 基线里那 11 条的残余；全量 full 口径下 `miss_parse` 只剩 1 条。

### 3.8 `huixin-probe --cases tests/correction/cases.tsv` 里的解析类样例

```text
PASS	repair	smde -> shenmede	got=什么的 want=什么的
PASS	repair	sjtu -> shejitu	got=设计图 want=设计图
PASS	repair	wmde -> womende	got=我们的 want=我们的
PASS	repair	zgdm -> zhongguodongman	got=中国动漫 want=中国动漫
```

### 3.9 `huixin-session-probe --cases tests/session/cases.tsv`

```text
total=38 pass=38 fail=0
```

### 3.10 `huixin-perf-probe --repeat 3`

```text
round=1/3 p50=0.86ms p95=4.78ms p99=7.74ms first_p50=1 first_p95=1 none=0
round=2/3 p50=0.83ms p95=4.79ms p99=7.50ms first_p50=1 first_p95=1 none=0
round=3/3 p50=0.84ms p95=4.76ms p99=7.59ms first_p50=1 first_p95=1 none=0
keys=342 samples=342 p50=0.84ms p95=4.78ms p99=7.59ms first_p50=1 first_p95=1 none=0 commits=54
worst_p99=7.74ms worst_round=1/3 worst_first_p95=1 gate_ms=8.00 rounds_over=0 gate=1
```

### 3.11 打包与 deb 校验

```text
CPack: - package: <worktree>/build/huixin-ime_0.3.28_amd64.deb generated.
```

```text
PASS Depends 含 libfcitx5config6
PASS Recommends 含 fcitx5-config-qt
PASS 存在 usr/share/doc/huixin-ime/copyright
total=36 pass=36 fail=0
```

## 4. 结论

对照 `#183` 的验表逐条：

| 指标 | 要求 | 本轮实测 | 判定 |
|---|---|---|---|
| full `miss` | ≤14（基线 20） | 2 | 过 |
| full `miss_parse` | ≤5（基线 11） | 1 | 过 |
| full `top1` | ≥0.967 | 0.978 | 过 |
| full `top3` | ≥0.995 | 0.995 | 过 |
| holdout `top1` | ≥0.881 | 0.891 | 过 |
| session-probe | 15/15 | 38/38 | 过 |
| p99 | ≤8 ms | 7.74 ms | 过 |
| 11 条里目标在候选 | ≥6 条 | 9 条 | 过 |
| `miss_dict` | 不变差即可 | 1（`--mode base` 8） | 过 |

- 解析类 miss 从 11 条降到 1 条，`miss=20` 降到 `miss=2`，`top1` 0.967→0.978，
  `top3` 保持 0.995，holdout `top1` 0.891 高于门槛。
- `tests/correction/cases.tsv` 的 2 条既有 FAIL（`shjian`/`shjie`）与单条串解析无关，
  属探针对 `repair` 用例的判定口径问题，本轮只记录、不改用例。
- `#53` 与 M9 收口按 `#183` 的「不在范围」第 3 条仍走人工验收，本单不涉及。
