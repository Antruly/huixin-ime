你在仓库 ~/dev/huixin-ime 里工作。先读：AGENTS.md、.github/issues/M8.md（本单做 §1「回放口径」）、docs/PLAN.md §6。对应 issue：https://github.com/Antruly/huixin-ime/issues/45

# 任务：M8-a 回放口径与回归集抽样

`huixin-replay` 现在只统计日志里 Q 自己的 `index`，说明不了会心的排序。本单把「重解码 → 会话重排 → 统计」这条链路做出来，并给出基线对比的第一份数字。**不接全局权重**（那是 M8-b），不改引擎行为。

## 允许改动的文件

- `tools/replay.cpp`
- `CMakeLists.txt`（只给 `huixin-replay` 加 `LibIME::Pinyin` 链接与需要的 define）
- `VERSION`（改成 `0.1.9`）

**不要**动 `src/`、`data/`、`tests/`、`docs/`、`scripts/`、`.github/`、`assets/`、`.cc/`。

## 执行预算（硬性）

120 轮。顺序固定：

1. 只读 `src/pinyin_core.h`（`PinyinCore` / `PinyinSession` 的公开方法）与 `tools/session_probe.cpp` 里建会话、注入虚拟时钟的部分；不要通读 libime 头文件。
2. 先加 `--mode` 参数与 `logged` 分支，构建绿，`--log tests/replay/sample.jsonl` 输出与改动前逐字节一致。
3. 再加 `base`：用 `PinyinCore` 解码 `keys`，找目标 `text` 的名次。
4. 再加 `session`：虚拟时钟按日志 `t` 推进，把 commit / retype / retract 依次喂给会话。
5. 最后加 `--report`、`--by-keys`、`--sample/--seed/--out`。

- 禁止在 `/tmp` 写原型；临时输出一律 `build/` 下。
- 每 20 轮 `git status --porcelain` 自查。
- 连续两轮无改动就停，写卡点。

## 已核实的事实（本机实测，直接用）

- 真实日志：`~/.local/share/qingjian/records/input-log.jsonl`，3641 行；`commit` 2916 条、其中带可用 `index` 的 2867 条，`retype` 189、`retract` 16、`passthrough` 503、`break` 13。
- 现有输出（改动前基线，必须保持）：`commits=2867 top1=0.896 top3=0.983 mrr=0.940 avg_rank=0.181`，第二行 `retype=189 retract=16`，`skipped=49`。
- `tools/replay.cpp` 是一个够用的 JSON 子集解析器（`Parser`/`Value`）+ `Stats` 累加；`main` 目前只认 `--log`、`--log=`、`--help`，未知参数打印用法并返回 2。用法行在 `printUsage()`。
- `CMakeLists.txt:73` 是 `add_executable(huixin-replay tools/replay.cpp)`，没有 `target_link_libraries`；`huixin-probe` 的写法可照抄：`target_link_libraries(huixin-probe PRIVATE huixin-core LibIME::Pinyin)`，并带 `HUIXIN_TYPO_DIR` / `HUIXIN_SOURCE_DIR` 两个 define（`huixin-probe` 在 `CMakeLists.txt:79-85`）。
- `PinyinSession` 公开方法：`available()`、`type(string_view)`、`backspace()`、`clear()`、`candidates()`（`std::vector<Candidate>`，`Candidate` 有 `text`）、`select(idx, text)`、`ranker()`、`tracker()`、`rankScores()`、`expireSession()`、`resetSession()`、`noteApp()`、`cancelCompose()`、`setLearningEnabled()`；构造函数可注入 `SessionClock`。
- `PinyinCore` 默认读系统词库；缺词库或语言模型时 `available()` 为 false。`tools/probe.cpp` 的 `makeSession(core, true)` 是现成的建会话写法。
- 日志字段：`t`（ISO8601 带 +08:00）、`event`、`keys`、`pinyin`、`text`、`index`、`top`、`source`、`corrected`、`app`、`ms`。
- `tests/replay/sample.jsonl` 是 3 行合成样本（`nihao`/`tubiao`/`shijie`），内容不进真实语料。

## 参数规格

```
huixin-replay --log <path> [--mode logged|base|session] [--report <tsv>]
              [--by-keys] [--sample N --seed S --out <path>]
```

- `--mode` 默认 `logged`；取值非法 → 打印用法、退出 `2`。
- `logged`：完全保持现有实现与输出格式（含 `skipped=` 只在 `skipped != 0` 时打）。
- `base`：对每条带 `keys`+`text` 的 commit 新建会话（`setLearningEnabled(false)`），`type(keys)` 后取 `candidates()`，找 `text` 的名次；找不到计入 `miss`。输出 `commits=<定位到目标文本的条数> top1= top3= mrr= avg_rank= miss=<条数>`；`retype`/`retract` 行照旧输出。
- `session`：在 `base` 之上，按日志时间顺序回放事件；`t` 解析不出来就当相邻事件间隔 0；相邻两条间隔 ≥ 5 分钟时调 `expireSession()`；`retype` / `retract` 事件按 `tools/session_probe.cpp` 里已有的喂法交给会话（照抄它构造信号的方式，别自己发明接口）。
- `--report <tsv>`：表头 `keys\tpinyin\ttext\tlogged_rank\tbase_rank\tsession_rank`，`-1` 表示没定位到。只在对应 mode 有值时填，其余留空。
- `--by-keys`：按 `keys.size()` 分三档 `1-2` / `3-4` / `5+` 各打一行 `bucket=<档> commits=<n> top1=<x>`，统计口径跟随当前 mode。
- `--sample N --seed S --out <path>`：从日志里抽 N 条 **commit** 行原样写出（一行一条），可复现（同一个 seed 两次结果完全一致）；N 大于可用条数时报错退出 `2`。只写 `--out` 给的路径，目录不存在就报错，不自动建用户目录。
- 退出码：`0` 成功；`2` 参数错、文件不可读、样本不足；`3` 词库/语言模型不可用（`base`/`session` 模式）。

## 交付检查表（缺一条就算没做完）

```bash
./scripts/build.sh
./build/huixin-replay --log tests/replay/sample.jsonl                              # 与改动前逐字节一致
./build/huixin-replay --log ~/.local/share/qingjian/records/input-log.jsonl --mode logged
./build/huixin-replay --log ~/.local/share/qingjian/records/input-log.jsonl --mode base
./build/huixin-replay --log ~/.local/share/qingjian/records/input-log.jsonl --mode session
./build/huixin-replay --log ~/.local/share/qingjian/records/input-log.jsonl --mode session --by-keys
./build/huixin-replay --log ~/.local/share/qingjian/records/input-log.jsonl --mode base --report build/rank.tsv; wc -l build/rank.tsv
./build/huixin-replay --log ~/.local/share/qingjian/records/input-log.jsonl --mode logged --sample 200 --seed 1 --out build/cases.jsonl; wc -l build/cases.jsonl
./build/huixin-replay --log ~/.local/share/qingjian/records/input-log.jsonl --mode logged --sample 200 --seed 1 --out build/cases2.jsonl; cmp build/cases.jsonl build/cases2.jsonl; echo "cmp=$?"
./build/huixin-replay --log ~/.local/share/qingjian/records/input-log.jsonl --mode base --sample 99999 --out build/x.jsonl; echo "exit=$?"   # 期望 2
./scripts/build.sh --deb
scripts/check-deb.sh build/huixin-ime_0.1.9_amd64.deb; echo "exit=$?"
```

- `logged` 的数字必须仍是 `commits=2867 top1=0.896 top3=0.983 mrr=0.940 avg_rank=0.181`；
- `base` / `session` 的数字贴原始输出，`miss` 单独计数；
- 两次 `--sample` 的 `cmp` 返回 `0`；
- `--by-keys` 三档的 `commits` 之和等于该 mode 定位到的总条数；
- `check-deb.sh` 全 PASS、退出码 `0`。

## 明确禁止

- 不执行 `fcitx5`、`fcitx5 -rd`、`fcitx5-remote`、`dpkg -i`、`apt`、`sudo`、`systemctl`、`fcitx5-configtool`。
- 不写 `~/.config/fcitx5/`、不写 `~/.local/share/huixin/`；探针产物一律 `build/` 下。
- 不改 `src/`、不改 `data/`、不改 `tests/`、不改 `docs/`。
- 不 `git commit`、不 `git push`、不开 PR、不关 issue、不建/切分支：改动只留在工作区交给 supervisor。
- 代码、注释、提交信息、脚本输出里不出现任何 AI/工具的名字。

## 结束时输出

1. 改动文件清单（路径 + 一句作用）
2. `./scripts/build.sh` 最后 5 行
3. 交付检查表每条命令的原始输出与 `echo $?`（`logged` / `base` / `session` / `--by-keys` 四份数字必须齐全）
4. 按 `--by-keys` 与 `--report` 抽查 5 条，说明名次变化是否合理
5. 取舍说明（10 行以内）：为什么虚拟时钟这样推进、`miss` 的判定标准、为什么 `--sample` 不入库
