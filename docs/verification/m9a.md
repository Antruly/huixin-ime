# v0.1.12 M9-a 评测口径验收记录

- 时间：2026-12-07
- 版本：`VERSION=0.1.12`
- 日志：`~/.local/share/qingjian/records/input-log.jsonl`（3650 行）
- 权重根目录：`build/m9-weights`（实验目录，不碰真实数据目录）

本文件只贴原始输出。真机打字验收由人工做。

## 1. 构建

```
$ ./scripts/build.sh
[build] 使用本地前缀 /home/zwy/.local/opt/huixin-deps/usr
-- The CXX compiler identification is GNU 15.3.0
-- Detecting CXX compiler ABI info
-- Detecting CXX compiler ABI info - done
-- Check for working CXX compiler: /usr/bin/c++ - skipped
-- Detecting CXX compile features
-- Detecting CXX compile features - done
-- Installing in the same prefix as Fcitx, adopting their path scheme by default
CMake Warning (dev) at /usr/share/cmake-4.3/Modules/CMakeFindDependencyMacro.cmake:93 (find_package):
  Policy CMP0167 is not set: the FindBoost module is removed.  Run "cmake
  --help-policy CMP0167" for policy details.  Use the cmake_policy command to
  set the policy and suppress this warning.

Call Stack (most recent call first):
  /usr/share/cmake-4.3/Modules/CMakeFindDependencyMacro.cmake:125 (__find_dependency_common)
  /home/zwy/.local/opt/huixin-deps/usr/lib/x86_64-linux-gnu/cmake/LibIMECore/LibIMECoreConfig.cmake:39 (find_dependency)
  CMakeLists.txt:20 (find_package)
This warning is for project developers.  Use -Wno-dev to suppress it.

-- Found Boost: /home/zwy/.local/opt/huixin-deps/usr/include (found suitable version "1.90.0", minimum required is "1.61")
-- Performing Test CMAKE_HAVE_LIBC_PTHREAD
-- Performing Test CMAKE_HAVE_LIBC_PTHREAD - Success
-- Found Threads: TRUE
-- Configuring done (0.2s)
-- Generating done (0.0s)
-- Build files have been written to: /home/zwy/dev/huixin-ime/build
[  4%] Building CXX object CMakeFiles/huixin-core.dir/src/session_rank.cpp.o
[ 13%] Building CXX object CMakeFiles/huixin-import.dir/tools/import.cpp.o
[ 13%] Building CXX object CMakeFiles/huixin-core.dir/src/config.cpp.o
[ 17%] Building CXX object CMakeFiles/huixin-core.dir/src/correction.cpp.o
[ 26%] Building CXX object CMakeFiles/huixin-core.dir/src/global_learner.cpp.o
[ 26%] Building CXX object CMakeFiles/huixin-core.dir/src/pinyin_core.cpp.o
/home/zwy/dev/huixin-ime/src/config.cpp: In function ‘std::string huixin::defaultConfigPath()’:
/home/zwy/dev/huixin-ime/src/config.cpp:128:46: warning: ‘StandardPath’ is deprecated [-Wdeprecated-declarations]
  128 |     const auto &paths = fcitx::StandardPath::global();
      |                                              ^~~~~~
In file included from /home/zwy/dev/huixin-ime/src/config.cpp:6:
/home/zwy/.local/opt/huixin-deps/usr/include/Fcitx5/Utils/fcitx-utils/standardpath.h:180:36: note: declared here
  180 | class FCITXUTILS_DEPRECATED_EXPORT StandardPath {
      |                                    ^~~~~~~~~~~~
/home/zwy/dev/huixin-ime/src/config.cpp:130:56: warning: ‘StandardPath’ is deprecated [-Wdeprecated-declarations]
  130 |         paths.userDirectory(fcitx::StandardPath::Type::Config);
      |                                                        ^~~~~~
/home/zwy/.local/opt/huixin-deps/usr/include/Fcitx5/Utils/fcitx-utils/standardpath.h:180:36: note: declared here
  180 | class FCITXUTILS_DEPRECATED_EXPORT StandardPath {
      |                                    ^~~~~~~~~~~~
[ 30%] Linking CXX executable huixin-import
[ 30%] Built target huixin-import
[ 34%] Linking CXX static library libhuixin-core.a
[ 34%] Built target huixin-core
[ 39%] Building CXX object CMakeFiles/huixin.dir/src/huixin.cpp.o
[ 43%] Building CXX object CMakeFiles/huixin.dir/src/log.cpp.o
[ 47%] Building CXX object CMakeFiles/huixin-probe.dir/tools/probe.cpp.o
[ 52%] Building CXX object CMakeFiles/huixin-perf-probe.dir/tools/perf_probe.cpp.o
[ 56%] Building CXX object CMakeFiles/huixin-learn-probe.dir/tools/learn_probe.cpp.o
[ 60%] Building CXX object CMakeFiles/huixin-session-probe.dir/tools/session_probe.cpp.o
[ 65%] Building CXX object CMakeFiles/huixin-replay.dir/tools/replay.cpp.o
[ 69%] Building CXX object CMakeFiles/huixin-config-probe.dir/tools/config_probe.cpp.o
[ 73%] Linking CXX executable huixin-probe
[ 73%] Built target huixin-probe
[ 78%] Linking CXX executable huixin-perf-probe
[ 78%] Built target huixin-perf-probe
[ 82%] Linking CXX executable huixin-session-probe
[ 82%] Built target huixin-session-probe
[ 86%] Linking CXX executable huixin-learn-probe
[ 86%] Built target huixin-learn-probe
[ 91%] Linking CXX shared module libhuixin.so
[ 95%] Linking CXX executable huixin-config-probe
[ 95%] Built target huixin
[ 95%] Built target huixin-config-probe
[100%] Linking CXX executable huixin-replay
[100%] Built target huixin-replay
```

`--deb` 也能出包：`build/huixin-ime_0.1.12_amd64.deb`。

## 2. 冷启动迁移（全量历史）

```
$ ./build/huixin-import --from ~/.local/share/qingjian/learning --to build/m9-weights
weights=2164 weights_skipped=0 bad_lines=0
```

## 3. 全量权重回放（含评测段自身，仅作对照）

```
$ ./build/huixin-replay --log ~/.local/share/qingjian/records/input-log.jsonl --mode full --weights-dir build/m9-weights
commits=2726 top1=0.745 top3=0.915 mrr=0.841 avg_rank=0.638 miss=199
retype=189 retract=16
```

这一条的权重来自全量 `user-choices.tsv`（截止 2026-12-07 19:30），
包含回放段自己的选择，**不能当作泛化指标**。

## 4. 留出段：学习侧按时间切

`--holdout 0.2` 按 commit 条数切：前 80% 条 commit 学习，后 20% 评测。
评测用权重只从切分点之前的 commit 重算（`(keys,text)` 计数，按同一
keys 下最大次数归一到 1），**不读磁盘上的全量权重**。

```
$ ./build/huixin-replay --log ~/.local/share/qingjian/records/input-log.jsonl --mode full --weights-dir build/m9-weights --holdout 0.2
holdout_from=2026-12-07T02:05:40+08:00 learning_commits=2340 holdout_commits=585 learning_events=2906 holdout_events=744
rebuilt_weights=1046
commits=535 top1=0.647 top3=0.733 mrr=0.725 avg_rank=2.030 miss=50
retype=37 retract=2
```

`base --holdout 0.2` 同一段的无权重对照：

```
$ ./build/huixin-replay --log ~/.local/share/qingjian/records/input-log.jsonl --mode base --holdout 0.2
holdout_from=2026-12-07T02:05:40+08:00 learning_commits=2340 holdout_commits=585 learning_events=2906 holdout_events=744
commits=535 top1=0.510 top3=0.632 mrr=0.607 avg_rank=3.600 miss=50
retype=37 retract=2
```

## 5. 留出段剔除已见样本（M9 后续基准）

跳过学习侧已有的 `(keys,text)`：

```
$ ./build/huixin-replay --log ~/.local/share/qingjian/records/input-log.jsonl --mode full --weights-dir build/m9-weights --holdout 0.2 --exclude-known
holdout_from=2026-12-07T02:05:40+08:00 learning_commits=2340 holdout_commits=585 learning_events=2906 holdout_events=744
rebuilt_weights=1046
skipped_known=381 skipped_known_ratio=0.651 evaluated=204
commits=174 top1=0.489 top3=0.609 mrr=0.582 avg_rank=3.977 miss=30
retype=37 retract=2
```

**剔除已知项后的 top1 = 0.489（174 条已评样本），这是 M9-b/c 要往上拉的基准。**

口径自洽：留出段 585 条 = `commits` 535 + `miss` 50；剔除后 `evaluated` 204
= `commits` 174 + `miss` 30，`skipped_known` 381 = 585 − 204。

关于 `skipped_known_ratio=0.651`：这 381 条是留出段里与学习侧完全相同的
`(keys,text)`，来自切分点之前 2340 条 commit 的真实重复，不是全量权重泄漏
（该模式下磁盘权重一条都没读）。按“去重后的 `(keys,text)`”算，留出段 328
个不同组合里有 162 个在学习侧出现过，占 0.494。用 585 条样本口径算是
0.651，用去重口径算是 0.494；两个数都原样保留，不调切分比例凑线。

`--holdout` 下 `--weights-dir` 不参与：去掉它重跑，输出逐行相同。

## 6. 会话探针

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
total=13 pass=13 fail=0
```

## 7. 用例文件与 main 一致

```
$ git diff origin/main -- tests/session/cases.tsv; echo $?
0
```

输出为空，退出码 0。
