# v0.1.17 M9-d 验收记录

- 时间：2026-12-08
- 版本：`VERSION=0.1.17`（从 main 的 `0.1.16` 第三位 +1）
- 日志：`~/.local/share/qingjian/records/input-log.jsonl`（3663 行，md5 `a7bdb9aa06c2365fe7f8630c4e2e80e1`）
- 权重根目录：`build/m9-weights`（实验目录，不碰真实数据目录）

本文件只贴原始输出与计数。真机打字验收由人工做。

## 1. 数据与命令

- 语料：`~/.local/share/qingjian/records/input-log.jsonl`
- 导入目录：`~/.local/share/qingjian/learning`
- 日志按 `source` 分布：

| source | 行数 |
|---|---:|
| `word` | 2766 |
| 无 `source`（老行） | 727 |
| `raw` | 97 |
| `sentence` | 65 |
| `english` | 7 |
| `emoji` | 1 |
| 合计 | 3663 |

逐条命令原文（下文每节贴对应输出）：

```bash
./scripts/build.sh
./build/huixin-import --from ~/.local/share/qingjian/learning --to build/m9-weights --replace
./build/huixin-replay --log ~/.local/share/qingjian/records/input-log.jsonl --mode base
./build/huixin-replay --log ~/.local/share/qingjian/records/input-log.jsonl --mode full --weights-dir build/m9-weights
./build/huixin-replay --log ~/.local/share/qingjian/records/input-log.jsonl --mode full --weights-dir build/m9-weights --holdout 0.2
./build/huixin-replay --log ~/.local/share/qingjian/records/input-log.jsonl --mode full --weights-dir build/m9-weights --holdout 0.2 --exclude-known
HUIXIN_DEBUG_MISS=1 ./build/huixin-replay --log ~/.local/share/qingjian/records/input-log.jsonl \
    --mode full --weights-dir build/m9-weights 2> build/m9d-miss.tsv
./build/huixin-session-probe --cases tests/session/cases.tsv
./build/huixin-perf-probe --log tests/replay/sample.jsonl --repeat 3
./scripts/build.sh --deb && ./scripts/check-deb.sh build/huixin-ime_*.deb
```

构建前 `build/` 里留着旧版本 deb，`build/huixin-ime_*.deb` 会展开成多个参数，
`check-deb.sh` 报用法错误。先删旧产物再跑：

```bash
rm -f build/huixin-ime_*.deb
```

## 2. 原始输出

### 2.1 构建

```bash
./scripts/build.sh
```

```
[build] 使用本地前缀 /home/zwy/.local/opt/huixin-deps/usr
CMake Warning (dev) at /usr/share/cmake-4.3/Modules/CMakeFindDependencyMacro.cmake:93 (find_package):
  Policy CMP0167 is not set: the FindBoost module is removed.  Run "cmake
  --help-policy CMP0167" for policy details.  Use the cmake_policy command to
  set the policy and suppress this warning.

Call Stack (most recent call first):
  /usr/share/cmake-4.3/Modules/CMakeFindDependencyMacro.cmake:125 (__find_dependency_common)
  /home/zwy/.local/opt/huixin-deps/usr/lib/x86_64-linux-gnu/cmake/LibIMECore/LibIMECoreConfig.cmake:39 (find_dependency)
  CMakeLists.txt:20 (find_package)
This warning is for project developers.  Use -Wno-dev to suppress it.

-- Configuring done (0.0s)
-- Generating done (0.0s)
-- Build files have been written to: /home/zwy/dev/huixin-ime/build
[  8%] Built target huixin-import
[ 34%] Built target huixin-core
[ 43%] Built target huixin-learn-probe
[ 52%] Built target huixin-replay
[ 60%] Built target huixin-perf-probe
[ 69%] Built target huixin-session-probe
[ 78%] Built target huixin-probe
[ 86%] Built target huixin-config-probe
[100%] Built target huixin
```

### 2.2 导入

```bash
./build/huixin-import --from ~/.local/share/qingjian/learning --to build/m9-weights --replace
```

```
weights=2167 weights_skipped=0 bad_lines=0 ngram=4241 ngram_bad_lines=0
```

冷启动（空目录、不带 `--replace`）：

```bash
/usr/bin/time -f "elapsed=%e s maxrss=%M KB" ./build/huixin-import \
    --from ~/.local/share/qingjian/learning --to build/m9d-cold-weights
```

```
weights=2167 weights_skipped=0 bad_lines=0 ngram=4241 ngram_bad_lines=0
elapsed=0.00 s maxrss=5500 KB
```

毫秒级再量一次（`/usr/bin/time` 只到百分之一秒，显示 0.00）：

```bash
rm -rf build/m9d-cold-weights
start=$(date +%s%N); ./build/huixin-import --from ~/.local/share/qingjian/learning --to build/m9d-cold-weights; end=$(date +%s%N)
echo "elapsed_ms=$(( (end-start)/1000000 ))"
```

```
weights=2167 weights_skipped=0 bad_lines=0 ngram=4241 ngram_bad_lines=0
elapsed_ms=12
```

冷启动 12 ms，远低于 3 s 门槛。

### 2.3 base

```bash
./build/huixin-replay --log ~/.local/share/qingjian/records/input-log.jsonl --mode base
```

```
commits=2727 top1=0.772 top3=0.948 mrr=0.861 avg_rank=0.530 miss=104
miss_parse=74 miss_dict=30 miss_truncated=0
miss_parse_decodable=2
raw=97 hit=97
other=8 hit=3
retype=189 retract=17
```

### 2.4 full

```bash
./build/huixin-replay --log ~/.local/share/qingjian/records/input-log.jsonl --mode full --weights-dir build/m9-weights
```

```
session_signals retype=167 retract=13 split=0 evidence_peak=21
bigram_hits=2048 bigram_target_hits=2014 bigram_rows=4241
commits=2811 top1=0.967 top3=0.995 mrr=0.982 avg_rank=0.053 miss=20
miss_parse=11 miss_dict=9 miss_truncated=0
raw=97 hit=97
other=8 hit=3
retype=189 retract=17
```

### 2.5 holdout 0.2

```bash
./build/huixin-replay --log ~/.local/share/qingjian/records/input-log.jsonl --mode full --weights-dir build/m9-weights --holdout 0.2
```

```
holdout_from=2026-12-07T02:06:03+08:00 learning_commits=2349 holdout_commits=587 learning_events=2917 holdout_events=746
rebuilt_weights=1048
session_signals retype=171 retract=11 split=0 evidence_peak=21
commits=545 top1=0.881 top3=0.963 mrr=0.924 avg_rank=0.325 miss=15
miss_parse=13 miss_dict=2 miss_truncated=0
raw=27 hit=27
retype=36 retract=3
```

### 2.6 holdout + exclude-known

```bash
./build/huixin-replay --log ~/.local/share/qingjian/records/input-log.jsonl --mode full --weights-dir build/m9-weights --holdout 0.2 --exclude-known
```

```
holdout_from=2026-12-07T02:06:03+08:00 learning_commits=2349 holdout_commits=587 learning_events=2917 holdout_events=746
rebuilt_weights=1048
session_signals retype=171 retract=11 split=0 evidence_peak=21
skipped_known=388 skipped_known_ratio=0.661 evaluated=199
commits=171 top1=0.719 top3=0.895 mrr=0.816 avg_rank=0.830 miss=15
miss_parse=13 miss_dict=2 miss_truncated=0
raw=13 hit=13
retype=36 retract=3
```

### 2.7 miss 三桶

```bash
HUIXIN_DEBUG_MISS=1 ./build/huixin-replay --log ~/.local/share/qingjian/records/input-log.jsonl \
    --mode full --weights-dir build/m9-weights 2> build/m9d-miss.tsv
```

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

stderr（`build/m9d-miss.tsv`，20 行，逐条明细另见 `docs/verification/m9d-miss.md`）：

```
miss_parse	lje	了巨额
miss_dict	weilianjie	为连接
miss_dict	dinshi	但是
miss_parse	sigjiao	四个角
miss_dict	zhutiyem	主题也没
miss_parse	smde	说明的
miss_parse	doujais	都就爱上
miss_parse	tiaoydian	挑一点
miss_parse	duoguimk	多轨模块
miss_parse	gogntogn	个哦概念图哦功能
miss_dict	soudao	都到
miss_dict	jiuma	就吗
miss_dict	nio	你噢
miss_dict	zuiyoujiu	最悠久
miss_dict	xuanbudao	选不到
miss_parse	jaingquang	景区昂
miss_parse	fangjlai	放假来
miss_dict	quge	去个
miss_parse	dygwei	第一个为
miss_parse	fabyu	发布于
```

### 2.8 会话探针

```bash
./build/huixin-session-probe --cases tests/session/cases.tsv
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
total=15 pass=15 fail=0
```

### 2.9 性能探针

```bash
./build/huixin-perf-probe --log tests/replay/sample.jsonl --repeat 3
```

```
round=1/3 p50=0.29ms p95=1.52ms p99=2.01ms first_p50=1 first_p95=1 none=0
round=2/3 p50=0.30ms p95=1.57ms p99=1.99ms first_p50=1 first_p95=1 none=0
round=3/3 p50=0.30ms p95=1.57ms p99=1.99ms first_p50=1 first_p95=1 none=0
keys=342 samples=342 p50=0.30ms p95=1.57ms p99=1.99ms first_p50=1 first_p95=1 none=0 commits=54
```

### 2.10 打包与校验

```bash
rm -f build/huixin-ime_*.deb
./scripts/build.sh --deb
./scripts/check-deb.sh build/huixin-ime_*.deb
```

构建尾部：

```
[ 86%] Built target huixin-perf-probe
[100%] Built target huixin
CPack: Create package using DEB
CPack: Install projects
CPack: - Run preinstall target for: huixin
CPack: - Install project: huixin []
CPack: Create package
CPack: - package: /home/zwy/dev/huixin-ime/build/huixin-ime_0.1.17_amd64.deb generated.
build/huixin-ime_0.1.17_amd64.deb
```

`check-deb.sh`：

```
PASS Package=huixin-ime
PASS Version=0.1.17
PASS Architecture=amd64
PASS 包含 usr/lib/<multiarch>/fcitx5/libhuixin.so
PASS 包含 usr/share/fcitx5/addon/huixin.conf
PASS 包含 usr/share/fcitx5/inputmethod/huixin.conf
PASS 包含 usr/share/huixin/typos.tsv
PASS 包含 usr/bin/huixin-replay
PASS 包含 usr/bin/huixin-probe
PASS 包含 usr/bin/huixin-session-probe
PASS 包含 usr/bin/huixin-learn-probe
PASS 包含 usr/bin/huixin-config-probe
PASS 图标 16x16
PASS 图标 22x22
PASS 图标 24x24
PASS 图标 48x48
PASS 图标 128x128
PASS 图标 256x256
PASS addon Library=libhuixin
PASS addon conf Configurable=True
PASS inputmethod conf Icon=huixin
PASS Depends 含 fcitx5
PASS Depends 含 libfcitx5config6
PASS Recommends 含 fcitx5-config-qt
PASS 存在 usr/share/doc/huixin-ime/copyright
total=25 pass=25 fail=0
```

## 3. 口径

### 3.1 上屏通道

- **`raw`**：回车原样上屏，引擎直接 `commitString(keys)`。进 `raw/raw_hit`，
  不进 `commits`，不计 miss。实测日志 `source=raw` 97 行，`text==keys` 97/97，
  回放 `raw=97 hit=97`。
- **`english` / `emoji`**：另一套候选通道，单列 `other=N hit=N`，
  不进 `commits`，不计 miss。实测 `other=8 hit=3`（english 7 + emoji 1）。
- **`word`**：词候选上屏，**走正常拼音候选列表，仍进 `commits` / miss**。
  `tools/replay.cpp::isOtherSource` 只认 `english` / `emoji`，就是这个理由。
  `.cc/task-m9d-r2.md` 把 `word` 与 english/emoji 并列写成 other 是笔误：
  日志 `source=word` 有 2766 行，按 other 处理会把分母抽空。
- **`sentence` 与没有 `source` 的老行**：保持原样进 `commits` / miss。

### 3.2 miss 分桶

- `miss_parse`：`Corrector::isValidPinyin(keys)` 为 false，严格切分不通过。
  其中 `miss_parse_decodable` 是「切分不过但 libime 仍能解」的缩写串，
  base 口径有 2 条，full 口径 0 条。
- `miss_truncated`：切分通过、宽口径解码也有目标串，只是候选名额截断。
  本次 full 为 0。
- `miss_dict`：切分通过、宽口径也解不出目标，词库缺口。

三桶加总等于 miss：full `11 + 9 + 0 = 20`；base `74 + 30 + 0 = 104`；
holdout `13 + 2 + 0 = 15`；exclude-known `13 + 2 + 0 = 15`。

### 3.3 新旧两套分母

旧口径（PR #83 那一版，commit `844cb54`）用独立工作区编出旧版 `huixin-replay`，
喂同一份语料与同一份权重重跑：

```bash
git worktree add /tmp/m9d-old 844cb54     # 已存在则跳过，用 git worktree list 核对
(cd /tmp/m9d-old && ./scripts/build.sh)
/tmp/m9d-old/build/huixin-replay --log ~/.local/share/qingjian/records/input-log.jsonl \
    --mode full --weights-dir /home/zwy/dev/huixin-ime/build/m9-weights
```

```
session_signals retype=167 retract=13 split=0 evidence_peak=21
bigram_hits=2048 bigram_target_hits=2014 bigram_rows=4241
commits=2881 top1=0.944 top3=0.972 mrr=0.963 avg_rank=0.239 miss=55
miss_parse=19 miss_dict=36 miss_truncated=0
retype=189 retract=17
```

base：

```bash
/tmp/m9d-old/build/huixin-replay --log ~/.local/share/qingjian/records/input-log.jsonl --mode base
```

```
commits=2797 top1=0.754 top3=0.925 mrr=0.842 avg_rank=0.965 miss=139
miss_parse=82 miss_dict=57 miss_truncated=0
miss_parse_decodable=2
retype=189 retract=17
```

两套分母对比：

| 口径 | commits | miss | 分母（commits+miss） |
|---|---:|---:|---:|
| 旧（全部进候选通道） | 2881 | 55 | 2936 |
| 新（去掉 raw/other） | 2811 | 20 | 2831 |

base 同理：旧 `2797 + 139 = 2936`，新 `2727 + 104 = 2831`。

差值 105 行正好是 `raw=97` + `other=8`。旧口径把这 105 行走候选通道，
按旧口径总账反推：`2881 - 2811 = 70` 行被记进 `commits`，`55 - 20 = 35`
行被记成 miss，`70 + 35 = 105` 对得上。miss 的 35 行里 30 行是 `raw`
（与 M9-d 二轮单记的「55 行 miss 里 30 行 source=raw」一致）、5 行是 other。
新口径两段都单列，不进任何一边。
所以**新旧数字不能只贴比例**：分母本身差 105，`miss` 的差也不能直接当成排序变好。

## 4. 与 #53 硬指标对照

| #53 指标 | 要求 | 实测 | 结论 |
|---|---|---|---|
| full top1 | ≥ 0.85 | 0.967 | 过 |
| full top3 | ≥ 0.95 | 0.995 | 过 |
| full avg_rank | ≤ 0.35 | 0.053 | 过 |
| full miss | ≤ 54 | 20 | 过 |
| holdout top1 | ≥ 0.80 | 0.881 | 过 |
| exclude-known top1 | ≥ 0.676（M9-d 二轮单追加） | 0.719 | 过 |
| session-probe | 13/13 | 15/15 | 过 |
| p99 | ≤ 8 ms | 1.99 ms | 过 |
| 冷启动导入 | ≤ 3 s | 12 ms | 过 |
| deb 校验 | 全过 | `total=25 pass=25 fail=0` | 过 |

## 5. 对账

审查在 `530a817` 上的实测与本轮重跑逐项一致：

- base `commits=2727 top1=0.772 top3=0.948 mrr=0.861 avg_rank=0.530 miss=104`，
  三桶 `74/30/0`，`raw=97 hit=97`、`other=8 hit=3`；
- full `commits=2811 top1=0.967 top3=0.995 mrr=0.982 avg_rank=0.053 miss=20`，
  三桶 `11/9/0`；
- holdout `commits=545 top1=0.881 top3=0.963 mrr=0.924 avg_rank=0.325 miss=15`；
- exclude-known `skipped_known=388 ratio=0.661 evaluated=199`，
  `commits=171 top1=0.719 top3=0.895 mrr=0.816 avg_rank=0.830 miss=15`；
- session-probe `total=15 pass=15 fail=0`；
- perf-probe `p99=1.99ms`（审查记 1.9ms，同一量级，单次抖动的最后一位）；
- deb `huixin-ime_0.1.17_amd64.deb`，`check-deb total=25 pass=25 fail=0`。

除上面已说明的 p99 末位抖动外，无差异需要解释。

## 6. PR 正文摘要

```
Refs #53

docs(verification): M9-d 验收记录与 miss 三桶明细

full      commits=2811 top1=0.967 top3=0.995 mrr=0.982 avg_rank=0.053 miss=20
          miss_parse=11 miss_dict=9 miss_truncated=0
holdout   commits=545  top1=0.881 top3=0.963 mrr=0.924 avg_rank=0.325 miss=15
          miss_parse=13 miss_dict=2  miss_truncated=0
excl-known skipped_known=388 ratio=0.661 evaluated=199
          commits=171  top1=0.719 top3=0.895 miss=15
base      commits=2727 top1=0.772 top3=0.948 avg_rank=0.530 miss=104
raw=97 hit=97   other=8 hit=3
session-probe total=15 pass=15 fail=0
perf p99=1.99ms
deb huixin-ime_0.1.17_amd64.deb
check-deb total=25 pass=25 fail=0
```

