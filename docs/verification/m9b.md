# v0.1.13 M9-b 补候选与上下文验收记录

- 时间：2026-12-07 21:29 +0800
- 版本：`VERSION=0.1.13`（合并版本 `0.1.14`，本次只改了版本号）
- 日志：`~/.local/share/qingjian/records/input-log.jsonl`（3663 行，md5 `a7bdb9aa06c2365fe7f8630c4e2e80e1`）
- 权重根目录：`build/m9-weights`（实验目录，不碰真实数据目录）

本文件只贴原始输出。真机打字验收由人工做。

## 1. 构建（删掉 build/ 后从零构建）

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
  Policy CMP0167 is not set: The FindBoost module is removed.  Run "cmake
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
[  4%] Building CXX object CMakeFiles/huixin-core.dir/src/correction.cpp.o
[  8%] Building CXX object CMakeFiles/huixin-import.dir/tools/import.cpp.o
[ 13%] Building CXX object CMakeFiles/huixin-core.dir/src/config.cpp.o
[ 17%] Building CXX object CMakeFiles/huixin-core.dir/src/global_learner.cpp.o
[ 21%] Building CXX object CMakeFiles/huixin-core.dir/src/pinyin_core.cpp.o
[ 26%] Building CXX object CMakeFiles/huixin-core.dir/src/session_rank.cpp.o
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
[ 39%] Building CXX object CMakeFiles/huixin-session-probe.dir/tools/session_probe.cpp.o
[ 43%] Building CXX object CMakeFiles/huixin-learn-probe.dir/tools/learn_probe.cpp.o
[ 47%] Building CXX object CMakeFiles/huixin-perf-probe.dir/tools/perf_probe.cpp.o
[ 52%] Building CXX object CMakeFiles/huixin-replay.dir/tools/replay.cpp.o
[ 56%] Building CXX object CMakeFiles/huixin.dir/src/huixin.cpp.o
[ 60%] Building CXX object CMakeFiles/huixin.dir/src/log.cpp.o
[ 65%] Building CXX object CMakeFiles/huixin-probe.dir/tools/probe.cpp.o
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

`./scripts/build.sh --deb` 也能出包：

```
CPack: Create package
CPack: - package: /home/zwy/dev/huixin-ime/build/huixin-ime_0.1.13_amd64.deb generated.
```

## 2. 冷启动迁移（含个人 n-gram）

```
$ ./build/huixin-import --from ~/.local/share/qingjian/learning --to build/m9-weights --replace
weights=2167 weights_skipped=0 bad_lines=0 ngram=4241 ngram_bad_lines=0
```

产物：`build/m9-weights/learning/weights.tsv`、`build/m9-weights/learning/ngram.tsv`（4241 行）。

## 3. 无权重对照

```
$ ./build/huixin-replay --log ~/.local/share/qingjian/records/input-log.jsonl --mode base
commits=2797 top1=0.754 top3=0.925 mrr=0.842 avg_rank=0.965 miss=139
miss_parse=82 miss_dict=57 miss_truncated=0
miss_parse_decodable=2
retype=189 retract=17
```

## 4. 会话模式（与 base 的差异可复现）

```
$ ./build/huixin-replay --log ~/.local/share/qingjian/records/input-log.jsonl --mode session
session_signals retype=158 retract=13 split=0 evidence_peak=19
commits=2797 top1=0.754 top3=0.926 mrr=0.842 avg_rank=0.966 miss=139
miss_parse=82 miss_dict=57 miss_truncated=0
miss_parse_decodable=2
retype=189 retract=17
```

两条命令各带 `--report` 跑一遍后逐行比对名次列：

```
rows_differ=15
```

## 5. 全量权重 + 上下文

```
$ ./build/huixin-replay --log ~/.local/share/qingjian/records/input-log.jsonl --mode full --weights-dir build/m9-weights
session_signals retype=158 retract=13 split=0 evidence_peak=19
bigram_hits=1936 bigram_target_hits=1896 bigram_rows=4241
commits=2797 top1=0.949 top3=0.971 mrr=0.962 avg_rank=0.494 miss=139
miss_parse=82 miss_dict=57 miss_truncated=0
miss_parse_decodable=2
retype=189 retract=17
```

## 6. 留出段：学习侧按时间切

```
$ ./build/huixin-replay --log ~/.local/share/qingjian/records/input-log.jsonl --mode full --weights-dir build/m9-weights --holdout 0.2
holdout_from=2026-12-07T02:06:03+08:00 learning_commits=2349 holdout_commits=587 learning_events=2917 holdout_events=746
rebuilt_weights=1048
session_signals retype=158 retract=10 split=0 evidence_peak=19
commits=557 top1=0.847 top3=0.925 mrr=0.891 avg_rank=0.939 miss=30
miss_parse=23 miss_dict=7 miss_truncated=0
retype=36 retract=3
```

留出段不读磁盘权重，也不读磁盘 ngram：两者都是全量历史产物，规则一致。

## 7. 留出段剔除已见样本

```
$ ./build/huixin-replay --log ~/.local/share/qingjian/records/input-log.jsonl --mode full --weights-dir build/m9-weights --holdout 0.2 --exclude-known
holdout_from=2026-12-07T02:06:03+08:00 learning_commits=2349 holdout_commits=587 learning_events=2917 holdout_events=746
rebuilt_weights=1048
session_signals retype=158 retract=10 split=0 evidence_peak=19
skipped_known=388 skipped_known_ratio=0.661 evaluated=199
commits=182 top1=0.676 top3=0.841 mrr=0.772 avg_rank=1.720 miss=17
miss_parse=14 miss_dict=3 miss_truncated=0
retype=36 retract=3
```

## 8. 会话探针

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

## 9. 性能

```
$ ./build/huixin-perf-probe --log tests/replay/sample.jsonl --repeat 3
round=1/3 p50=0.27ms p95=1.46ms p99=2.11ms first_p50=1 first_p95=1 none=0
round=2/3 p50=0.29ms p95=1.49ms p99=1.92ms first_p50=1 first_p95=1 none=0
round=3/3 p50=0.28ms p95=1.41ms p99=1.80ms first_p50=1 first_p95=1 none=0
keys=342 samples=342 p50=0.28ms p95=1.46ms p99=1.92ms first_p50=1 first_p95=1 none=0 commits=54
```
