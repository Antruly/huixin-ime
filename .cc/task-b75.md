# 任务：M9-f 验收记录——按 #183 验收表逐项核对（task-b75，closes: no）

Refs #183。本单只交一份文档 `docs/verification/m9f.md`，不改任何源码、词库、测试与门槛。

## 背景

`#183` 从 2026-12-09 起一直挂着「未达标」，中途经过 b71 / b72-r2 / b73 三线推进，现在只剩
full `top3` 一项差 2 条（`miss_parse` 已到 1、`top1` 0.977、holdout `top1` 0.883 都在门槛内）。
b74 第 1 轮已把「同串学过的候选按最近一次选择决胜」的机制做出来，改动留在 `origin/seed/b74-r2`
（只动 `src/session_rank.cpp` 16 行），由 `task-b74-r2` 接回；本单跟在它后面，负责把
**七项验收指标逐条对上一份可复核的记录**。没有这份记录，`#183` 收口只能靠口头判断。

本单不预设结论：运行时 `origin/main` 到哪一档就记哪一档。`task-b74-r2` 已合则 `top3` 应为
0.995（2818/2832）；还没合就是 0.994（2816/2832），差 2 条如实写进 §5。**不许**把 seed 分支的
数字当 main 的结果。

## 已核实事实（2026-12-12 08:3x，干净 worktree，`origin/main = a17b99c`，`VERSION=0.2.48`）

主工作区的 `build/` 里留着 b74 第 1 轮那套二进制，直接跑会量出 0.995 的假数。下面这组是在
`git worktree add --detach <目录> origin/main` 的干净目录里 `./scripts/build.sh` 之后跑的：

```text
$ ./build/huixin-replay --log ~/.local/share/qingjian/records/input-log.jsonl \
    --mode full --weights-dir <主工作区>/build/m9-weights --report /tmp/m9f-full.tsv
commits=2832 top1=0.977 top3=0.994 mrr=0.986 avg_rank=0.136 miss=4
events=2836 top1_all=0.976 top3_all=0.993 mrr_all=0.985
miss_parse=1 miss_dict=3 miss_truncated=0

$ ./build/huixin-replay --log ~/.local/share/qingjian/records/input-log.jsonl \
    --mode full --weights-dir <主工作区>/build/m9-weights --holdout 0.2
rebuilt_weights=1049
commits=554 top1=0.883 top3=0.939 mrr=0.916 avg_rank=0.890 miss=7
events=561 top1_all=0.872 top3_all=0.927 mrr_all=0.904
miss_parse=6 miss_dict=1 miss_truncated=0
```

`--report` 只取 `events==1` 的行，main 这套：

```text
rank0 2768  rank1 40  rank2 8  rank>=3 16  <0 4     合计 2836 = commits 2832 + 4（负名次不进分母）
top3 内 = 2768+40+8 = 2816，2816/2832 = 0.99435 → 差 2 条到 0.995（需 2818）
```

`build/m9-weights/learning/{weights,ngram}.tsv` 的 mtime 是 2026-12-11 09:59，本轮没被重写。
复跑时按自己 build 出的二进制与自己的 `awk` 输出重算，不要抄这里的数。

## 要做

1. **先 `./scripts/build.sh` 再跑任何探针**（主工作区 `build/` 可能残留别的分支产物），build 末 8 行原样进 §3。
2. 建 `docs/verification/m9f.md`，五节固定：`## 1. 口径`、`## 2. 现状数据`、`## 3. 原始输出`、
   `## 4. 验收表逐项核对`、`## 5. 未达标项与残余缺口`。
3. §3 贴下列命令的**完整输出行**，每段带命令本身：
   - `./scripts/build.sh` 末 8 行（含 `warning:` 计数，按干净构建核，别照抄 0）
   - full `--weights-dir <主工作区>/build/m9-weights` 的 `commits=`、`events=`、`miss_parse=` 三行
   - 同上加 `--holdout 0.2` 的 `commits=`、`events=`、`miss_parse=` 三行
   - `--mode base` 的 `commits=` 一行
   - `--report` 的 rank 分布（贴出 `awk` 命令与输出，`events==1` 过滤要看得见）
   - `./build/huixin-probe --cases tests/correction/cases.tsv` 的 `total=/pass=/fail=` 行
   - `./build/huixin-session-probe --cases tests/session/cases.tsv` 的 `total=` 行
   - `./build/huixin-perf-probe --log tests/replay/sample.jsonl --repeat 3` 的**每一轮**整行（`worst_p99`、`gate`），
     命令前先跑 `uptime` 贴 load average 与最占 CPU 的进程
4. §4 表格逐项对 `#183` 验收表（一行一项）：指标 / 要求 / 实测 / 判定。要求原值：
   full `miss` ≤14、full `miss_parse` ≤5、full `top1` ≥0.967、full `top3` ≥0.995、
   holdout `top1` ≥0.881、session-probe 15/15、p99 ≤8 ms。
5. §5 只写**确实没过或没测到**的项：写清是「未达标」还是「本轮没测」，附原始行；不要替未来单下结论。
   若 p99 超线，必须同时贴 `uptime` 与同机 main 对照说明是否为负载所致，不许写「与 main 持平即放过」。

## 硬节奏（违反即停）

1. 第 1 次写文件必须发生在第 5 次 Bash 之前：先 `Write` 建 `docs/verification/m9f.md` 五节骨架。
2. 第 2 轮之前必须已经把 build、两份 `--report`、两条 probe 跑完；跑一条贴一条，不许攒到最后。
3. 全单最多 10 轮、构建最多 2 次。到预算没跑完就如实写「未测」，不要编数字。

## 交付物

- `docs/verification/m9f.md`（五节齐全，§3 每段含命令 + 原始输出行，§4 表格判定与 §3 行一一对应）。
- 不动 `VERSION`（本单不碰 `src/`、`data/`、`assets/`、`CMakeLists.txt`）。

## 不许

- 不许改 `src/`、`data/`、`tests/`、`scripts/`、`CMakeLists.txt`、`VERSION`、`build/m9-weights/` 下任何内容。
- 不许从 `origin/seed/*` 或别的分支 `git show` 取代码，也不许把那些分支的跑数写成本单结果。
- 不许改门槛数字或 `--holdout` 比例，不许去掉 `events==1` 过滤凑分母，不许剔除 miss。
- 不许在仓库外写一次性脚本或用 `/tmp` 下的临时 python 做统计（只允许仓库自带的 `build/*-probe|replay` 与 shell 内 `awk`）。
- 不执行 `git push`、`gh pr create`、`gh pr merge`、`git switch main`；不跑 `fcitx5`、`fcitx5-remote`、
  `dpkg`、`apt`、`systemctl`；不动 `~/.config/fcitx5/` 与真实语料日志（只读）。
- 文档、注释、提交信息里不出现任何代理/IDE 工具名，也不写关闭关键字（issue 由人在收口时处理）。

## 交付状态

closes: no
