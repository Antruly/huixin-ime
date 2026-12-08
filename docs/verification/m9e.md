# v0.1.40 M9-e 验收记录

- 时间：2026-12-09
- 版本：`VERSION=0.1.40`（从 main 的 `0.1.39` 第三位 +1）
- 权重根目录：`build/m9-weights`（实验目录，不碰真实数据目录）
- 日志：`~/.local/share/qingjian/records/input-log.jsonl`

本文件只贴原始输出与计数。真机打字验收由人工做。

## 1. 构建

```
$ ./scripts/build.sh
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
[  3%] Built target huixin-paging-probe
[  7%] Built target huixin-import-core
[ 13%] Built target huixin-import
[ 35%] Built target huixin-core
[ 35%] Linking CXX executable huixin-learn-probe
[ 37%] Linking CXX executable huixin-probe
[ 39%] Linking CXX executable huixin-fuzzy-probe
[ 41%] Linking CXX executable huixin-session-probe
[ 43%] Linking CXX executable huixin-replay
[ 47%] Building CXX object CMakeFiles/huixin-assoc-probe.dir/tools/assoc_probe.cpp.o
[ 45%] Linking CXX executable huixin-perf-probe
[ 49%] Building CXX object CMakeFiles/huixin-config-probe.dir/tools/config_probe.cpp.o
[ 52%] Building CXX object CMakeFiles/huixin-config-probe.dir/tools/config_keys.cpp.o
[ 54%] Linking CXX executable huixin-shuangpin-probe
[ 54%] Building CXX object CMakeFiles/huixin.dir/src/huixin.cpp.o
[ 56%] Linking CXX executable huixin-emoji-probe
[ 58%] Building CXX object CMakeFiles/huixin.dir/src/log.cpp.o
[ 60%] Building CXX object CMakeFiles/huixin-settings.dir/tools/config_keys.cpp.o
[ 62%] Building CXX object CMakeFiles/huixin-settings.dir/tools/settings.cpp.o
[ 64%] Linking CXX executable huixin-phrase-probe
[ 66%] Linking CXX executable huixin-actions-probe
[ 68%] Building CXX object CMakeFiles/huixin-punct-probe.dir/tools/punct_probe.cpp.o
[ 70%] Built target huixin-probe
[ 72%] Built target huixin-learn-probe
[ 74%] Built target huixin-fuzzy-probe
[ 76%] Built target huixin-replay
[ 78%] Built target huixin-shuangpin-probe
[ 80%] Built target huixin-emoji-probe
[ 82%] Built target huixin-session-probe
[ 84%] Built target huixin-perf-probe
[ 86%] Built target huixin-actions-probe
[ 88%] Built target huixin-phrase-probe
[ 90%] Linking CXX executable huixin-import
[ 90%] Built target huixin-import
[ 92%] Linking CXX executable huixin-punct-probe
[ 92%] Built target huixin-punct-probe
[ 94%] Linking CXX executable huixin-assoc-probe
[ 94%] Built target huixin-assoc-probe
[ 96%] Linking CXX executable huixin-config-probe
[ 98%] Linking CXX executable huixin-settings
[ 98%] Built target huixin-config-probe
[ 98%] Built target huixin-settings
[100%] Linking CXX shared module libhuixin.so
[100%] Built target huixin
exit=0
```

## 2. 设置自检与键表

```
$ ./build/huixin-settings --selftest
PASS	读写回环
PASS	PageSize 越界不写盘
PASS	布尔坏值
PASS	Shuangpin 非法值
PASS	list 含 13 项
PASS	get 未知键报错
PASS	短语 add/list/del
PASS	短语文件注释保留
PASS	文件缺失时用默认值
PASS	reload 命令拼装 dry-run
PASS	写盘后 loadConfig 读回一致
PASS	写盘不动其它文件
PASS	迁移开关默认关
PASS	migrate 干跑不写盘
PASS	migrate 未开开关拒绝
PASS	migrate 开开关后写盘
total=16 pass=16 fail=0
exit=0
```

```
$ ./build/huixin-settings list
名称	当前值	默认值	说明
PageSize	5	5	每页候选数，取值 3–9，默认 5。
DualTrack	true	false	双轨展示，取值 true/false；打开后候选窗排出学习排序与原始顺序两条轨，默认 false。
Learning	true	false	全局学习，取值 true/false；打开后按你的退格、重选与撤回调整候选顺序，默认 false。
EventLog	true	false	事件日志，取值 true/false；打开后把按键与选择写成 JSONL 便于回放，默认 false。
ClearLearning	false	false	清空学习数据，取值 true/false；置 true 后下次退出时清空并写回 false，默认 false。
Shuangpin	none	none	双拼方案，取值 none / flypy / ms / abc，默认 none（全拼）。
ShowFullPinyin	false	false	双拼时 preedit 同时显示还原后的全拼音节，默认关，只显示敲的原始键。
Punctuation	true	true	打开后中文状态下打 , . ? ! ; : ( ) [ ] 输出全角标点；Shift + 同键仍输出半角。默认开。
Assoc	false	false	上屏后按上文列出几条下一词，带「联想」标记；按字母、退格、Esc、空格、回车或失焦即收起。词对来自学习数据，默认关。
FuzzyZhiChiShi	true	false	打开后 zh、ch、sh 与 z、c、s 互通，模糊出来的候选排在精确候选之后。默认关。
FuzzyNL	true	false	打开后音节开头的 n 与 l 互通，模糊出来的候选排在精确候选之后。默认关。
FuzzyNasal	true	false	打开后 en/eng、in/ing、an/ang 互通，模糊出来的候选排在精确候选之后。默认关。
Migration	false	false	从现用输入法迁移，取值 true/false；打开后 huixin-settings migrate --apply 才会写入学习数据，默认 false。
exit=0
```

说明：上表的「当前值」读自本机已有配置，所以双轨 / 学习 / 日志等为 `true`；
`Migration` 是新键，文件里没有，走默认 `false`。

## 3. 配置探针

`huixin-config-probe` 不带参数时只打印用法（退出码 1），用例模式如下：

```
$ ./build/huixin-config-probe
用法: huixin-config-probe --conf <路径> [--set k=v] [--get k]
      huixin-config-probe --cases <tsv> [--conf <build 下路径>]
                            [--learn-dir <build 下目录>]
配置与数据一律写在 build/ 下，用户配置目录会被拒绝。
exit=1
```

```
$ ./build/huixin-config-probe --cases tests/config/cases.tsv
PASS	默认值
PASS	中文标点开关
PASS	联想开关
PASS	模糊音开关
PASS	页大小夹取
PASS	学习开关
PASS	清空学习
PASS	坏行与未知键
PASS	学习数据保留
PASS	学习关着也能清
PASS	双拼方案
PASS	显示全拼
PASS	迁移开关
total=13 pass=13 fail=0
exit=0
```

## 4. migrate：干跑、开关拦截、写盘

夹具用 `tests/import/tiny/`，数据根用临时 `HOME`。

```
$ tmp=$(mktemp -d)

$ HOME=$tmp ./build/huixin-settings migrate --from tests/import/tiny
choices=3 ngram=2 words=3
exit=0
# $tmp 下此时没有文件，干跑不写盘

$ HOME=$tmp ./build/huixin-settings migrate --from tests/import/tiny --apply; echo exit=$?
迁移开关未开；先运行 huixin-settings set Migration true
exit=1

$ HOME=$tmp ./build/huixin-settings set Migration true
exit=0

$ HOME=$tmp ./build/huixin-settings migrate --from tests/import/tiny --apply; echo exit=$?
choices=3 ngram=2 words=3
exit=0

$ sha256sum $tmp/.local/share/huixin/learning/weights.tsv
cb42a65ba9e1909e73c27fc46d9f62f081f0fb19114949b960dcfd0f5ce0b888  $tmp/.local/share/huixin/learning/weights.tsv

$ wc -l $tmp/.local/share/huixin/learning/*.tsv
  2 $tmp/.local/share/huixin/learning/ngram.tsv
  3 $tmp/.local/share/huixin/learning/weights.tsv
  5 total

$ HOME=$tmp ./build/huixin-settings migrate
从现用输入法迁移学习数据。
来源目录只读；默认只做演练，只打印计数，不打印内容。
写盘前先在设置面板打开 Migration，或运行 huixin-settings set Migration true。
用法: huixin-settings migrate --from <目录> [--to <数据根>] [--apply]
  --from <目录>  现用输入法的 learning 目录
  --to <数据根>  缺省 ~/.local/share/huixin
  --apply        真正写入 <数据根>/learning/
exit=2
```

来源目录缺文件、目录不存在时与 `huixin-import` 一样报错并退出 2：

```
$ HOME=$tmp ./build/huixin-settings migrate --from /nonexistent
源目录不存在: /nonexistent
exit=2

$ mkdir $tmp/empty
$ HOME=$tmp ./build/huixin-settings migrate --from $tmp/empty
读不到 user-choices.tsv
exit=2
```

## 5. huixin-import 回归

```
$ ./build/huixin-import --from tests/import/tiny --to $tmp/data
weights=3 weights_skipped=0 bad_lines=0 ngram=2 ngram_bad_lines=0
exit=0

$ ./build/huixin-import --from tests/import/tiny --to $tmp/data
weights=0 weights_skipped=3 bad_lines=0 ngram=0 ngram_bad_lines=0
已有产物未覆盖；加 --replace 重写
rerun_exit=0

$ ./build/huixin-import --from /nonexistent --to $tmp/x
源目录不存在: /nonexistent
missing_exit=2
```

## 6. 回放与会话探针

```
$ ./build/huixin-replay --log ~/.local/share/qingjian/records/input-log.jsonl --mode full --weights-dir build/m9-weights
session_signals retype=167 retract=13 split=0 evidence_peak=21
bigram_hits=2048 bigram_target_hits=2014 bigram_rows=4241
commits=2811 top1=0.967 top3=0.995 mrr=0.982 avg_rank=0.052 miss=20
miss_parse=11 miss_dict=9 miss_truncated=0
raw=97 hit=97
other=8 hit=3
retype=189 retract=17
exit=0
```

与 m9d 的 `full` 对照（`docs/verification/m9d.md`）：
`commits=2811 top1=0.967 top3=0.995 avg_rank=0.053 miss=20`，
本次 `avg_rank=0.052` 略好，其余一致。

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
exit=0
```

## 7. 打包

```
$ ./scripts/build.sh --deb
CPack: Create package using DEB
CPack: Install projects
CPack: - Run preinstall target for: huixin
CPack: - Install project: huixin []
CPack: Create package
CPack: - package: /home/zwy/dev/huixin-ime/build/huixin-ime_0.1.40_amd64.deb generated.
exit=0

$ ./scripts/check-deb.sh build/huixin-ime_0.1.40_amd64.deb
PASS Package=huixin-ime
PASS Version=0.1.40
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
PASS 包含 usr/bin/huixin-settings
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
total=26 pass=26 fail=0
exit=0
```

## 8. 夹具

`tests/import/tiny/user-choices.tsv`：

```
# 自造夹具：输入串	选中词	次数
nihao	你好	12
shijie	世界	7
waijian	外检	4
```

`tests/import/tiny/user-ngram.tsv`：

```
# 自造夹具：前词	后词	次数
你好	世界	9
世界	和平	5
```
