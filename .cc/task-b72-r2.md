# 任务：B72-r2 填完三条判因表 + 一处落位（task-b72-r2，closes: no）

Refs #462 / #183。上一轮 PR #470 只交了基线与探针输出，`§2 判因表`、`§4 效果`、`§5` 全空，
`src/` 零改动，已打回。本单只做「填表 → 判因放下后再改一处」。

## 从哪开始（不要重跑基线）

分支 `task/task-b72-1212045311` 上已有 87 行 `docs/verification/b72.md`（§1 基线 + §3.0 三条探针原始输出，
数字有效）。第 1 次写文件就是把它取回来：

```bash
git fetch origin task/task-b72-1212045311
git show origin/task/task-b72-1212045311:docs/verification/b72.md > docs/verification/b72.md
```

这条必须在第 5 次 Bash 之前完成；然后 `Edit` 逐格填，不许等最后一次性写。

## 已核实的原始输出（上一轮实测，别推翻）

```text
$ ./build/huixin-probe --keys dinshi   # 21 条，目标「但是」不在表内；0 定时 correction=true
$ ./build/huixin-probe --keys soudao   # 20 条，目标「都到」不在表内
$ ./build/huixin-probe --keys zuiyo    # 20 条，目标「最优」不在表内
$ ./build/huixin-probe --keys danshi   -> 0 但是
$ ./build/huixin-probe --keys dou'dao  -> 0 都到
$ ./build/huixin-probe --keys zui'you  -> 0 最有 / 1 最优
```

`--miss-audit` 三条都是 `cat=rank dict=hit nbest=-1`（词条在库，候选表里没有）。
基线：full `commits=2832 top1=0.977 … miss=4`，holdout `commits=554 top1=0.883 … miss=7`，
`--report` 绝对条数 full 2941 / 2780 / 2828 / 33，holdout 588 / 490 / 522 / 8。

## 要做的（顺序固定，不许跳）

1. 读 `src/correction.cpp` 的 `variants()`（约 286 行）与 `segments()`（约 372 行），判清这两路对
   `dinshi` / `soudao` / `zuiyo` 各返回了什么；验证只用仓库里已有的探针或最小改动后跑 `huixin-probe`，
   **不许写仓库外一次性脚本**、不许 grep 词典原文当分析。
2. 填 §2 三行：`key` / 目标 / 读音错在哪一位 / 卡在哪一步（`严格切分 | 纠错变体 | 落位过滤 | 词库外`）/ 一行判语。
   每行都要贴支撑它的原始输出或代码行号。判清一条就 `Edit` 填一行。
3. 表填完再动代码：**只改一处**，改完 `./scripts/build.sh`，重跑三条 `--keys`、两份 `--report`
   （`--report` 生成的两份 tsv 逐行比第 7 列，数 `rank==0` / `<=2` / `<0` 与逐行 worse），
   把整行输出贴进 §4；`huixin-perf-probe --repeat 3` 贴三次整行、取最差一轮。
4. §5 写清没做到的：哪条判不清、缺什么证据。

## 判据（绝对条数，不看比率）

1. 三条里 **≥2 条离开 `-1`** 且 **≥1 条进前 5**；判成「不可救」的那条要给代码位置 + 探针原始输出。
2. full `--report`：`full_rank==0` ≥ 2780、`<=2` ≥ 2828、`<0` ≤ 33。
3. holdout `--report`：`full_rank==0` ≥ 490、`<=2` ≥ 522。
4. `avg_rank` 不高于 0.136（full）/ 0.890（holdout）；逐行 worse = 0。
5. `huixin-perf-probe --repeat 3` 最差一轮 p99 ≤ 8.00 ms（测前确认无并行构建/回放）。
6. 改 `src/` 时 `VERSION` 由 `0.2.47` 增到 `0.2.48`；只交文档则不碰 VERSION。

## 不许

- 不改评测口径、门槛数字、`--holdout` 比例，不把这三条从分母里剔掉。
- 不动排序权重（b70 已合）、不碰 `segments()` 之外的解析路径顺便重写、一次只动一处逻辑。
- 不跑 `fcitx5`、`fcitx5-remote`、`dpkg`、`apt`、`systemctl`；不动 `~/.config/fcitx5/`。
- 不改 `~/.local/share/qingjian/records/input-log.jsonl`（真实语料，只读）。
- 文档、注释、提交信息里不出现任何代理 / IDE 工具名。
- 不执行 `git push`、`gh pr create`、`gh pr merge`（驱动负责）。

## 交付物

- `docs/verification/b72.md`：§2 三行填满、§4 改动前后原始输出、§5 没做到的事。
- 最多一处代码改动（三条都不可救时，只交文档 + 代码位置的证据也算合格结论）。
- `./scripts/build.sh` 与 `./scripts/build.sh --deb` 的末 8 行。

## 交付状态

closes: no
