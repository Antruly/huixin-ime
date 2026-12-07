# v0.1.16 M9-c 收口 avg_rank 验收记录

- 时间：2026-12-07
- 版本：`VERSION=0.1.16`（从 main 的 `0.1.15` 第三位 +1）
- 日志：`~/.local/share/qingjian/records/input-log.jsonl`（3663 行，md5 `a7bdb9aa06c2365fe7f8630c4e2e80e1`）
- 权重根目录：`build/m9-weights`（实验目录，不碰真实数据目录）

本文件只贴原始输出与计数。真机打字验收由人工做。

## 0. 改动

- `tools/replay.cpp`：加 `HUIXIN_DEBUG_RANK=1`，把 full 口径里名次 ≥5 的
  行按 `tail_rank	名次	keys	text` 写到 stderr。只读输出，不改名次。
- `src/pinyin_core.cpp`：`rerank()` 里，整串切不成音节、且该串没有任何
  全局中文选择记录（所有候选 `global == 0`）时，把裸串候选从末尾提到
  第 4 位；前三名不动。头部顺序与 top1/top3 不受影响。

回放前后差异用同一条命令：

```bash
./build/huixin-replay --log ~/.local/share/qingjian/records/input-log.jsonl \
    --mode full --weights-dir build/m9-weights
```

## 1. 尾部导出：改动前

```bash
HUIXIN_DEBUG_RANK=1 ./build/huixin-replay \
    --log ~/.local/share/qingjian/records/input-log.jsonl \
    --mode full --weights-dir build/m9-weights 2> /tmp/m9c-tail-before.tsv
```

原始输出：

```
tail_rank	20	bug	bug
tail_rank	20	bug	bug
tail_rank	20	bug	bug
tail_rank	20	pr	pr
tail_rank	20	cc	cc
tail_rank	20	bug	bug
tail_rank	20	duos	duos
tail_rank	20	bug	bug
tail_rank	20	github	github
tail_rank	20	cp	cp
tail_rank	20	wle	wle
tail_rank	20	rgx	rgx
tail_rank	20	qq	qq
tail_rank	5	jie	姐
tail_rank	20	github	github
tail_rank	5	xian	仙
tail_rank	20	xxx	xxx
tail_rank	20	xxx	xxx
tail_rank	20	xxx	xxx
tail_rank	20	xx	xx
tail_rank	20	d	d
tail_rank	20	zip	zip
tail_rank	20	github	github
tail_rank	20	cla	cla
tail_rank	20	skill	skill
tail_rank	20	github	github
tail_rank	20	skill	skill
tail_rank	20	zip	zip
tail_rank	20	admin	admin
tail_rank	6	shiu	谁
tail_rank	20	pr	pr
tail_rank	20	zip	zip
tail_rank	10	ilu	ilu
tail_rank	20	blu	blu
tail_rank	20	b	b
tail_rank	20	billd	billd
tail_rank	6	ok	ok
tail_rank	5	xian	仙
tail_rank	13	apk	apk
tail_rank	13	apk	apk
tail_rank	20	g	g
tail_rank	20	pp	pp
tail_rank	5	xian	仙
tail_rank	7	nizlai	你再
tail_rank	20	fx	fx
tail_rank	10	iance	iance
tail_rank	20	wj	wj
tail_rank	20	wj	wj
tail_rank	20	wj	wj
tail_rank	20	wj	wj
tail_rank	20	bus	bus
tail_rank	20	bus	bus
tail_rank	20	bus	bus
tail_rank	20	bus	bus
tail_rank	20	bus	bus
tail_rank	20	md	md
tail_rank	20	md	md
tail_rank	20	md	md
tail_rank	20	md	md
tail_rank	20	md	md
tail_rank	20	github	github
tail_rank	20	antruly	antruly
tail_rank	20	x	x
tail_rank	20	x	x
tail_rank	20	pr	pr
tail_rank	10	ubuntu	ubuntu
tail_rank	20	cc	cc
tail_rank	5	issue	issue
tail_rank	20	pr	pr
tail_rank	20	pr	pr
tail_rank	5	issue	issue
tail_rank	20	cc	cc
tail_rank	20	cc	cc
tail_rank	5	xian	仙
```

计数：

```
rows=74 rank_sum=1290 literal_rows=67 literal_sum=1252
other_rows=7 other_sum=38

名次	条数
5	7
6	2
7	1
10	3
13	2
20	59

串长(字节)	条数	名次和
1	5	100
2	24	466
3	24	441
4	6	46
5	7	100
6	7	117
7	1	20
```

## 2. 尾部导出：改动后

```bash
HUIXIN_DEBUG_RANK=1 ./build/huixin-replay \
    --log ~/.local/share/qingjian/records/input-log.jsonl \
    --mode full --weights-dir build/m9-weights 2> /tmp/m9c-tail-after.tsv
```

原始输出：

```
tail_rank	20	cc	cc
tail_rank	20	duos	duos
tail_rank	5	jie	姐
tail_rank	5	xian	仙
tail_rank	20	xx	xx
tail_rank	6	shiu	谁
tail_rank	5	xian	仙
tail_rank	20	g	g
tail_rank	20	pp	pp
tail_rank	5	xian	仙
tail_rank	8	nizlai	你再
tail_rank	20	fx	fx
tail_rank	20	wj	wj
tail_rank	20	wj	wj
tail_rank	20	wj	wj
tail_rank	20	wj	wj
tail_rank	20	md	md
tail_rank	20	md	md
tail_rank	20	md	md
tail_rank	20	md	md
tail_rank	20	md	md
tail_rank	20	x	x
tail_rank	20	x	x
tail_rank	20	cc	cc
tail_rank	20	cc	cc
tail_rank	20	cc	cc
tail_rank	5	xian	仙
```

计数：

```
rows=27 rank_sum=439 literal_rows=20 literal_sum=400
other_rows=7 other_sum=39

名次	条数
5	5
6	1
8	1
20	20

串长(字节)	条数	名次和
1	3	60
2	16	320
3	1	5
4	6	46
6	1	8
```

剩下的 20 条 rank=20 都是裸串，且这些输入串有全局中文选择记录
（例如 `md→目的`、`cc→此次`、`wj→文件`、`x→下`），因此没有提升；
这些行的前三名保持原样。

## 3. full 口径前后对比

改动前：

```
session_signals retype=159 retract=13 split=0 evidence_peak=19
bigram_hits=1936 bigram_target_hits=1896 bigram_rows=4241
commits=2797 top1=0.949 top3=0.971 mrr=0.962 avg_rank=0.494 miss=139
miss_parse=82 miss_dict=57 miss_truncated=0
miss_parse_decodable=2
retype=189 retract=17
```

改动后：

```
session_signals retype=159 retract=13 split=0 evidence_peak=19
bigram_hits=1936 bigram_target_hits=1896 bigram_rows=4241
commits=2797 top1=0.949 top3=0.971 mrr=0.965 avg_rank=0.240 miss=139
miss_parse=82 miss_dict=57 miss_truncated=0
miss_parse_decodable=2
retype=189 retract=17
```

`--report` 逐行统计（只算能定位到名次的行，与 replay 的 commits 同口径）：

```
before commits=2797 top1=2653 top3=2717 rank_sum=1382 avg_rank=0.494
after  commits=2797 top1=2653 top3=2717 rank_sum=672  avg_rank=0.240
```

## 4. base 对照

```
$ ./build/huixin-replay --log ~/.local/share/qingjian/records/input-log.jsonl --mode base
commits=2797 top1=0.754 top3=0.925 mrr=0.842 avg_rank=0.965 miss=139
miss_parse=82 miss_dict=57 miss_truncated=0
miss_parse_decodable=2
retype=189 retract=17
```

## 5. 留出段

```
$ ./build/huixin-replay --log ~/.local/share/qingjian/records/input-log.jsonl \
    --mode full --weights-dir build/m9-weights --holdout 0.2
holdout_from=2026-12-07T02:06:03+08:00 learning_commits=2349 holdout_commits=587 learning_events=2917 holdout_events=746
rebuilt_weights=1048
session_signals retype=159 retract=10 split=0 evidence_peak=19
commits=557 top1=0.847 top3=0.925 mrr=0.893 avg_rank=0.752 miss=30
miss_parse=23 miss_dict=7 miss_truncated=0
retype=36 retract=3
```

## 6. 留出段剔除已见样本

```
$ ./build/huixin-replay --log ~/.local/share/qingjian/records/input-log.jsonl \
    --mode full --weights-dir build/m9-weights --holdout 0.2 --exclude-known
holdout_from=2026-12-07T02:06:03+08:00 learning_commits=2349 holdout_commits=587 learning_events=2917 holdout_events=746
rebuilt_weights=1048
session_signals retype=159 retract=10 split=0 evidence_peak=19
skipped_known=388 skipped_known_ratio=0.661 evaluated=199
commits=182 top1=0.676 top3=0.841 mrr=0.780 avg_rank=1.148 miss=17
miss_parse=14 miss_dict=3 miss_truncated=0
retype=36 retract=3
```

## 7. 会话探针

```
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
total=15 pass=15 fail=0
```

## 8. 性能

```
$ ./build/huixin-perf-probe --log tests/replay/sample.jsonl --repeat 3
round=1/3 p50=0.28ms p95=1.48ms p99=2.01ms first_p50=1 first_p95=1 none=0
round=2/3 p50=0.29ms p95=1.58ms p99=1.93ms first_p50=1 first_p95=1 none=0
round=3/3 p50=0.30ms p95=1.55ms p99=2.07ms first_p50=1 first_p95=1 none=0
keys=342 samples=342 p50=0.29ms p95=1.55ms p99=2.01ms first_p50=1 first_p95=1 none=0 commits=54
```

## 9. 构建与打包

```
$ ./scripts/build.sh
[build] 使用本地前缀 /home/zwy/.local/opt/huixin-deps/usr
CMake Warning (dev) at /usr/share/cmake-4.3/Modules/CMakeFindDependencyMacro.cmake:93 (find_package):
  Policy CMP0167 is not set: The FindBoost module is removed.  Run "cmake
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
[ 56%] Built target huixin
[ 56%] Built target huixin-session-probe
[ 65%] Built target huixin-learn-probe
[ 73%] Built target huixin-replay
[ 86%] Built target huixin-probe
[ 91%] Built target huixin-perf-probe
[100%] Built target huixin-config-probe
```

```
$ ./scripts/build.sh --deb
[build] 使用本地前缀 /home/zwy/.local/opt/huixin-deps/usr
CMake Warning (dev) at /usr/share/cmake-4.3/Modules/CMakeFindDependencyMacro.cmake:93 (find_package):
  Policy CMP0167 is not set: The FindBoost module is removed.  Run "cmake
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
[ 56%] Built target huixin-session-probe
[ 60%] Built target huixin-config-probe
[ 60%] Built target huixin-replay
[ 69%] Built target huixin-probe
[ 73%] Building CXX object CMakeFiles/huixin.dir/src/log.cpp.o
[ 82%] Built target huixin-perf-probe
[ 91%] Built target huixin-learn-probe
[ 95%] Building CXX object CMakeFiles/huixin.dir/src/huixin.cpp.o
[100%] Linking CXX shared module libhuixin.so
[100%] Built target huixin
CPack: Create package using DEB
CPack: Install projects
CPack: - Run preinstall target for: huixin
CPack: - Install project: huixin []
CPack: Create package
CPack: - package: /home/zwy/dev/huixin-ime/build/huixin-ime_0.1.16_amd64.deb generated.
```
