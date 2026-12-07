你在仓库 ~/dev/huixin-ime 里工作。先读：AGENTS.md、.github/issues/M8.md（本单做 §3「性能与统计」）、docs/PLAN.md §6.3。对应 issue：https://github.com/Antruly/huixin-ime/issues/45

# 任务：M8-c 性能探针与试用统计

PLAN 里「重排 p99 ≤ 8ms、首次出候选 ≤ 25ms」和「退格率 ≤ 5%、撤回率 ≤ 0.3%」现在都没有测量工具：`composeStart` 只填一条整串 `ms`。本单把这两个口子补上，让人在真机上三天试用时**有东西可填**。

## 允许改动的文件

- `tools/perf_probe.cpp`（新增，可执行 `huixin-perf-probe`）
- `tools/replay.cpp`（新增 `--stats`）
- `CMakeLists.txt`（加 `huixin-perf-probe` 目标 + install）
- `VERSION`（改成 `0.1.11`）

**不要**动 `src/`、`data/`、`tests/`、`docs/`、`scripts/`、`.github/`、`.cc/`。

## 执行预算（硬性）

100 轮。顺序固定：

1. 读 `tools/session_probe.cpp` 里建 `PinyinCore`/`PinyinSession` 的写法，照抄。
2. 先写 `huixin-perf-probe` 主体（解析+逐键测量+分位数），构建绿，对 `tests/replay/sample.jsonl` 跑通。
3. 再加 `--repeat`、`--limit`。
4. 最后给 `replay` 加 `--stats`，构建绿，跑真实日志核对 `top1` 与 `--mode logged` 一致。

- 禁止在 `/tmp` 写原型；临时文件一律 `build/` 下。
- 每 20 轮 `git status --porcelain` 自查，新 `.cpp` 没进 `CMakeLists.txt` 立刻补。
- 连续两轮无改动就停，写卡点。

## 已核实的事实（本机实测，直接用）

- 真实日志 `~/.local/share/qingjian/records/input-log.jsonl`：3641 行、`commit` 2916 条；会心自己的日志（`src/log.h` 的 `LogEvent`）字段是同一套加 `before/after/of/chosen/key`，`HUIXIN_LOG=1` 才写。
- `./build/huixin-replay --log <真实日志> --mode logged` 现在给 `commits=2867 top1=0.896 top3=0.983 mrr=0.940 avg_rank=0.181`，第二行 `retype=189 retract=16`，`skipped=49`。
- `--mode base|session|full` 由 M8-a/M8-b 提供，`--stats` 只按 `--mode logged` 的口径统计（日志里的 `index`），不改那些模式。
- `PinyinSession` 公开：`available()`、`type(string_view)`、`candidates()`（`std::vector<Candidate>`，`Candidate.text`）、`clear()`、`ranker()`、`rankScores()`。`PinyinCore` 在词库/语言模型缺失时 `available()` 为 false。
- `tools/probe.cpp` 的 `makeSession(core, true)` 与 `tools/session_probe.cpp` 建会话写法可直接照抄；`huixin-probe` 的 CMake 写法（`target_link_libraries(... huixin-core LibIME::Pinyin)` + `HUIXIN_TYPO_DIR`/`HUIXIN_SOURCE_DIR` 两个 define）在 `CMakeLists.txt:79-85`。
- `install(TARGETS ... RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})` 是现有探针的安装写法，照抄一行。
- `scripts/check-deb.sh` 里断言 `/usr/bin` 下五个探针；**新增的第六个不要求**（脚本不用改，装不装都不影响现有断言）。但既然装了，就要在 PR 里贴 `dpkg-deb -c` 里能看到它的那一行。

## `huixin-perf-probe` 规格

```
huixin-perf-probe --log <path> [--repeat N] [--limit N]
```

- 逐条 `commit` 行（有 `keys` 且非空）：新建会话，按字符逐键 `type(ch)` + `candidates()`，每键记一个耗时样本（`std::chrono::steady_clock`）。
- 同时统计「首候选出现时已输入几个键」：从第 1 个键开始，`candidates()` 第一次非空时的键序号；全程为空计为 `none`。
- 输出（一行）：

```
keys=12480 samples=12480 p50=0.42ms p95=1.37ms p99=2.61ms first_p50=1 first_p95=3 none=12 commits=2867
```

- `--repeat N`（默认 1）整轮重复 N 次，输出各次 p50/p95/p99 的中位数，并把每轮数字打到 stderr。
- `--limit N` 只取前 N 条 commit（默认全部）。
- 退出码：`0` 正常；`2` 参数错或文件不可读；`3` 词库/语言模型不可用。
- 只读文件，不写任何磁盘路径；临时产物不要在探针里写。

## `huixin-replay --stats` 规格

```
huixin-replay --log <path> --stats <tsv>
```

- 输出两行：表头 + 一行数值。列：`date \t commits \t top1 \t top3 \t retype \t retract \t keys_per_100_chars`。
- `date` 默认当天（本地时间 `YYYY-MM-DD`），可用 `--date` 覆盖。
- `top1`/`top3` 保留三位小数，与同次 `--mode logged` 的数字一致（同一份统计，不许另算一套）。
- `keys_per_100_chars` = 所有 commit 的 `keys` 长度之和 ÷（`text` 的 UTF-8 字符数之和 / 100），保留两位小数；`text` 为空的行不计入字符数。
- 目标文件已存在时**追加**一行，不覆盖（三天试用每天跑一次，一天一行）。
- `--stats` 与 `--mode` 同时给时以 `--stats` 为准（`logged` 口径）；与 `--sample` 同时给时报错退出 `2`。

## 交付检查表（缺一条就算没做完）

```bash
./scripts/build.sh
./build/huixin-perf-probe --log tests/replay/sample.jsonl; echo "exit=$?"
./build/huixin-perf-probe --log tests/replay/sample.jsonl --repeat 3; echo "exit=$?"
./build/huixin-perf-probe --log ~/.local/share/qingjian/records/input-log.jsonl --limit 500; echo "exit=$?"
./build/huixin-perf-probe --log ~/.local/share/qingjian/records/input-log.jsonl --repeat 3; echo "exit=$?"
./build/huixin-perf-probe --log build/不存在的.jsonl; echo "exit=$?"            # 期望 2
./build/huixin-replay --log ~/.local/share/qingjian/records/input-log.jsonl --mode logged
./build/huixin-replay --log ~/.local/share/qingjian/records/input-log.jsonl --stats build/stats.tsv; cat build/stats.tsv
./build/huixin-replay --log ~/.local/share/qingjian/records/input-log.jsonl --stats build/stats.tsv; wc -l build/stats.tsv   # 两行
./scripts/build.sh --deb
scripts/check-deb.sh build/huixin-ime_0.1.11_amd64.deb; echo "exit=$?"
dpkg-deb -c build/huixin-ime_0.1.11_amd64.deb | grep huixin-perf-probe
```

- 探针三次运行的数字一致（同一台机器、同一份日志，p99 波动不超过 20%）；
- `--stats` 的 `top1` 与 `--mode logged` 完全相同；跑两次后 `stats.tsv` 有表头 + 2 行；
- `check-deb.sh` 全 PASS、退出码 `0`，且清单里能看到 `usr/bin/huixin-perf-probe`；
- 输出里给一句「p99 与 PLAN 的 8ms 目标差多少」，不管过没过都要写。

## 明确禁止

- 不执行 `fcitx5`、`fcitx5 -rd`、`fcitx5-remote`、`dpkg -i`、`apt`、`sudo`、`systemctl`、`fcitx5-configtool`。
- 不写 `~/.config/fcitx5/`、不写 `~/.local/share/huixin/`；输出一律 `build/` 下。
- 不改 `src/`、不改 `data/`、不改 `tests/`、不改 `docs/`、不改 `scripts/`、不改 `.github/`。
- 不 `git commit`、不 `git push`、不开 PR、不关 issue、不建/切分支：改动只留在工作区交给 supervisor。
- 代码、注释、提交信息、脚本输出里不出现任何 AI/工具的名字。

## 结束时输出

1. 改动文件清单（路径 + 一句作用）
2. `./scripts/build.sh` 最后 5 行
3. 交付检查表每条命令的原始输出与 `echo $?`
4. 真实日志全量跑一次的四分位表（p50/p95/p99、首候选 p50/p95、`none` 条数），并对比 PLAN 的 8ms / 25ms 目标
5. 取舍说明（10 行以内）：为什么按单键测量而不是整串、为什么不设 CI 阈值、`keys_per_100_chars` 的分母怎么定
