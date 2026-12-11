# 任务：解析类召回——九条目标全离开 -1 且不拖慢（第 4 轮，task-b55-r4，Refs #183）

closes: no

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

## 背景

第 3 轮（PR #419，分支 `task/task-b55-r3-1211140613`，commit `908479f`）把切分串与宽解串
插到原串首条之后，full 侧 `miss 18→12`、`miss_parse 9→3` 是真的；但九条目标里仍有三条
`full_rank=-1`，`p99` 从 main 的 2.94ms 涨到 8.17ms 越门槛，留出段与无权重对照同时退化。
审查打回，本轮按缺项逐条补，不重做已通过的部分。

## 已核实事实

- 开工时 `origin/main` = `37df686`（第 3 轮 #419 已并入），`VERSION` = `0.2.38`。本单只动第三位（→ `0.2.39`）。
  合并前主线是 `5754904`（`VERSION` 0.2.37），下文「合并前 main」都指它。
- 第 3 轮代码已进 main；审查用两棵 worktree（`5754904` 与分支 `908479f`）各编一遍跑过（语料
  `~/.local/share/qingjian/records/input-log.jsonl`，权重 `/home/zwy/dev/huixin-ime/build/m9-weights`），实测：

  ```text
  第 3 轮 full:    commits=2824 top1=0.974 top3=0.996 miss=12 miss_parse=3
  第 3 轮 events:  top1_all=0.970 top3_all=0.992
  第 3 轮 holdout: commits=550 top1=0.871 top3=0.940
  第 3 轮 base:    commits=2758 top1=0.768 top3=0.907
  合并前 main full:    commits=2818 top1=0.975 top3=0.996 miss=18 miss_parse=9
  合并前 main holdout: commits=547  top1=0.876 top3=0.962
  合并前 main base:    commits=2744 top1=0.772 top3=0.948
  合并前 main perf:    p99=2.94ms；第 3 轮 perf 六次 round：7.35 / 7.62 / 7.80 / 8.09 / 8.17 / 8.29 ms
```

- 九条目标的 `full_rank`（第 3 轮 `--report` 实测，合并前 main 侧全部 `-1`）：
  `fabyu→发布于 0`、`duoguimk→多轨模块 1`、`fangjlai→放假来 1`、`gogntogn→个哦概念图哦功能 5`、
  `jaingquang→景区昂 29`、`smde→说明的 34`、`smde→什么的 0`、**`sigjiao→四个角 -1`**、
  **`doujais→都就爱上 -1`**、**`dygwei→第一个为 -1`**。
- 第 3 轮改法在 `src/pinyin_core.cpp` 的 `candidates()`：`frontLoad` 为真时先
  `appendSegmentCandidates(decodeKeys, true)`、`appendLooseCandidates(decodeKeys, true)` 收进
  `recall_/recallRoute_`，再把两路各前 3 条插到 `originBegin + 1`；没进头部的接尾部。
  瓶颈在 `appendLooseCandidates()` 对每个无效串都跑一次 `decodeWide()`（`kWideNBest=32`），
  且 `appendSegmentCandidates()` 最多解 8 个切法 × 5 条。
- `docs/verification/b55-r3.md` §2.1 的「main」列（21/33/43/41/44）是 r4 分支的数，不是 main；
  main 侧 `--report-diff` 里这些键 `a=-1`。
- 第 3 轮 `tests/correction/cases.tsv` 只追加了 `smde` 与 7 条通用串，
  `sigjiao`、`doujais`、`dygwei` 三键在文件里一次没出现。

## 要做

1. 把 `sigjiao`、`doujais`、`dygwei` 三条从 `-1` 里救出来，九条目标全部 `full_rank >= 0`。
   三条分别要进前 10（不为难：`sigjiao→四个角`、`doujais→都就爱上`、`dygwei→第一个为`）。
   同时 `smde → 什么的` 必须仍是 0，`smde → 说明的` 名次不得低于 34。
2. 把 `p99` 降回 ≤ 8ms（同机 main 2.94ms，目标 ≤ 6ms）。至少做一条：
   - `decodeWide()` 只在切分组解不出整句（`recall_` 为空或 `frontLoad` 已判死）时跑；
   - 或把宽解 n-best 从 32 降到 16 以内，并只取前 3 条；
   - 或按 `keys_` 做一次会话内缓存（只在 `candidates()` 内，不复用跨键结果）。
   `candidates()` 里的重复解码最费：先测 `huixin-perf-probe` 定位再改，不许无依据调参。
3. 把留出段与无权重对照拉回：
   - holdout `top1` ≥ 0.881、`top3` ≥ 0.962（main 0.876 / 0.962）；
   - base `top3` ≥ 0.948（main 0.948，不得低于）。
   达不到就别动已通过的 full 项；允许缩小前置名额（如两路各 2 条）换回 holdout，写在文档第 1 节。
4. `tests/correction/cases.tsv` 只追加：九条目标逐条落 `repair` 行；目标不在候选 0 的用
   `contains` 注释写清 `keys -> 文本 full_rank=N`。`sigjiao`、`doujais`、`dygwei` 必须出现。
   另补 3 条不可能串（不崩）。已有行一行不改。
5. `docs/verification/b55-r4.md`：
   - §2.1 的「合并前 main」列必须在独立 worktree 编 `5754904` 后采 `--report`，不许抄别的轮次；
   - §3.5 的 `awk` 必须覆盖九个键
     （`sigjiao doujais dygwei smde duoguimk gogntogn fangjlai jaingquang fabyu`），
     逐键贴 `keys/text/full_rank`，缺一个都算文档不合格；
   - `huixin-perf-probe` 贴 3 次 round 的完整输出，不许只贴最后汇总行。
6. `VERSION` 第三位 +1；开工时 main 若已更高，以当时实值 +1。
7. 其余验收与第 3 轮相同，不得退：full `miss` ≤ 14、`miss_parse` ≤ 5、
   `top1` ≥ 0.967、`top3` ≥ 0.995（绝对 ≥ 2810）、`top1_all` ≥ 0.969、`top3_all` ≥ 0.990、
   `--report-diff moved_out_of_top3=0`、缩写串候选顺序与 main 逐条相同、
   `huixin-probe fail=0`、session-probe 35/35、`settings --selftest` ≥ 45、`check-deb` 全过。

## 不许

- 不写 `/tmp` 或仓库外的一次性 C++ / Python 原型，不做落位模拟；数字只来自
  `./build/huixin-replay` 与 `./build/huixin-*-probe`。
- 不把采样 tsv、日志、临时文件提交进仓库。
- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 只许改 `src/correction.{h,cpp}`、`src/pinyin_core.{h,cpp}`、`tests/correction/cases.tsv`、
  `VERSION`、`docs/verification/b55-r4.md`。
- 不碰 `src/huixin.cpp`、`tools/`、`data/`、`CMakeLists.txt`、`assets/`；不动 `keyEvent`。
- 不改排序权重、bigram、词库、学习与 undo 语义、双拼、标点、UI。
- 不针对评测集：不把具体键值、具体词写进任何表或 `if (keys == "...")` 分支。
- 文字、注释、提交信息里不出现代理 / IDE 工具名。

## 交付物

- 落位与性能改动（`src/pinyin_core.cpp`；必要的头文件同步）。
- `tests/correction/cases.tsv` 追加行。
- `docs/verification/b55-r4.md`，`## 3. 原始输出` 必须齐全（PR 正文自动摘这一节）：
  - `./scripts/build.sh` 末尾 8 行；
  - `./build/huixin-probe --cases tests/correction/cases.tsv` 末行；
  - `./build/huixin-session-probe --cases tests/session/cases.tsv` 末行；
  - `./build/huixin-replay` 的 full / full `--holdout 0.2` / base 三组 `commits=` 与 `events=`；
  - `--report` 九个键的 `keys/text/full_rank` 行；
  - `--report-diff <main 侧 tsv> <本轮 tsv>` 完整输出；
  - 缩写串（2–6 字母、`abbrevIndex_` 命中）两侧 `full_rank` 对照表；
  - `./build/huixin-perf-probe --log tests/replay/sample.jsonl --repeat 3` 三次 round 全量；
  - `./build/huixin-settings --selftest` 末行；
  - `./scripts/build.sh --deb` 包名一行 + `./scripts/check-deb.sh` 末行。
- `## 4. 结论` 逐条核对下表，实测列必须与 §3 一致。

  | 指标 | 要求 |
  |---|---|
  | 九条目标 | 全部 `full_rank >= 0`，三条新救出的进前 10 |
  | full `miss` | ≤ 14 |
  | full `miss_parse` | ≤ 5 |
  | full `top1` | ≥ 0.967 |
  | full `top3` | ≥ 0.995（绝对 ≥ 2810） |
  | full `top1_all` | ≥ 0.969 |
  | full `top3_all` | ≥ 0.990 |
  | holdout `top1` | ≥ 0.881 |
  | holdout `top3` | ≥ 0.962 |
  | base `top3` | ≥ 0.948 |
  | p99 | ≤ 8 ms（目标 ≤ 6 ms） |
  | `--report-diff` | `moved_out_of_top3=0`；只出现无效串的键 |
  | `huixin-probe --cases` | `fail=0` |
  | session-probe | 35/35 |
  | `settings --selftest` | ≥ 45 |
  | `check-deb.sh` | 全过 |

## 预算

最多 12 轮，构建最多 3 次。第 3 轮前 `p99` 的改法必须进代码；第 6 轮前九条目标全部离开 `-1`；
第 9 轮前跑完三组 replay、九个目标与 perf 三次 round 并贴进文档。到预算没做到就交判死说明与
本轮实测数字（文档必须完整），不硬撑。
