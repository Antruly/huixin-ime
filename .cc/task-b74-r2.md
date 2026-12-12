# 任务：b74 第 2 轮——接住已有的排序机制，把 perf 关说清（task-b74-r2，closes: no）

Refs #183。第 1 轮（`.cc/task-b74.md`）的机制已经成立，只剩 perf 一项没过、并且交付没进 PR。
本单不重做机制，只把它接过来、补齐 perf 对照与验收文档。

## 为什么有第 2 轮

第 1 轮被记成「代理未产出改动」出队，**是误判**：它在自己的分支上 commit 了（工作区因此干净，
执行器只看 `git status`），机制与数字都是好的。审查已把那份改动原样留在
`origin/seed/b74-r2`（commit `aaa32b7`），并把验收文档一并带过去。

## 已核实（审查在本机复跑，2026-12-12 08:2x，`origin/main = a17b99c`、`VERSION=0.2.48`）

```text
$ ./build/huixin-replay --log ~/.local/share/qingjian/records/input-log.jsonl --mode full \
    --weights-dir <仓库>/build/m9-weights --report /tmp/f.tsv --report-detail
main   commits=2832 top1=0.977 top3=0.994 mrr=0.986 avg_rank=0.136 miss=4 miss_parse=1
seed   commits=2832 top1=0.978 top3=0.995 mrr=0.987 avg_rank=0.132 miss=4 miss_parse=1
rank 分布（events==1）：main r0=2768 r1=40 r2=8 r3p=16 neg=4 → top3=2816
                        seed r0=2770 r1=43 r2=5 r3p=14 neg=4 → top3=2818（2818/2832=0.99506）

$ ... --holdout 0.2
main   commits=554 top1=0.883 top3=0.939 avg_rank=0.890 miss=7
seed   commits=554 top1=0.884 top3=0.940 avg_rank=0.877 miss=7

worse（main 上 rank<=2 的同一 keys+text 逐个比，1158 组）：0 组变差，2 组变好
探针：session 35/35、correction 34/34、jianpin 11/11、unlearn 12/12、undo 16/16、
      retop 7/7、paging 8/8、selection 17/17；tests/replay/sample top3=1.000
perf（同一轮开机内）：main 9.37/9.53/9.23ms worst 9.53；seed 8.88/9.04/9.16ms worst 9.16
```

即：**除 perf 外的判据第 1 轮就全过了，且改动没有引入回归**。perf 之所以判不过，是因为本机
`main` 自身 p99 已是 9.4–9.5ms（门槛 8.00），机器上有 Windows 虚拟机占满一个核、load 3–4。
这条要在自己的会话里重新量，不许照抄上面的数。

## 接哪里

改动在 `origin/seed/b74-r2`（`src/session_rank.cpp` 16 行 + `VERSION` 0.2.49 + 第 1 轮验收文档）。
取值方式（**不要 `git switch` 到那个分支**，当前工作区归执行器管）：

```bash
git fetch -q origin
git show origin/seed/b74-r2:src/session_rank.cpp > src/session_rank.cpp
git show origin/seed/b74-r2:docs/verification/b74.md > docs/verification/b74-r2.md   # 当底稿
```

## 要做

1. 先把上面那条 `git show` 落进工作区，`VERSION` 从当前 `origin/main` 的基数 +1（现在是 `0.2.48` → `0.2.49`）。
2. 自己重跑两份 `--report`（`full` 与 `--holdout 0.2`），按 `events==1` 现算 rank 分布；
   `worse` 用 `huixin-replay --report-diff` 或逐行对比，不许 `paste` 人工数。
3. perf 必须成对量：同一轮开机内先跑 `main` 二进制 3 轮、再跑改动后 3 轮，贴 load average 与
   最占 CPU 的进程。判据：
   - 改动后最差轮 p99 ≤ 8.00 ms → 过；
   - 若 `main` 自身最差轮也 > 8.00 ms，则记「机器不可测」，在文档 §5 写清 main 与改动的成对数字、
     差值，并直接停手 —— **不许为此改代码、不许改门槛数字、不许改探针**；
   - 只有当 `main` ≤ 8.00 而改动后 > 8.00 时，才优化（例如把 `learnedBase` 提到循环外、少调 `min`），
     优化后重跑全部判据。
4. 数字必须不低于第 1 轮：`full top3 条数 ≥ 2818`、`top1 条数 ≥ 2768`、`avg_rank ≤ 0.132`、
   `miss ≤ 4`/`miss_parse ≤ 1`、holdout `top1 ≥ 0.884`/`top3 ≥ 0.940`/`avg_rank ≤ 0.877`、`worse = 0`。
5. 交付 `docs/verification/b74-r2.md` 五节齐全（`## 1. 口径`、`## 2. 现状明细`、`## 3. 原始输出`、
   `## 4. 改动与效果`、`## 5. 没做到的事`）。第 1 轮的文档可当底稿，但数字必须自己复跑后重写。
6. `./scripts/build.sh` 与 `./scripts/build.sh --deb` 都要跑，deb 版本随 `VERSION`。

## 硬节奏（违反即停）

1. 第 1 次写文件必须发生在第 10 次 Bash 之前：先 `Write` 建 `docs/verification/b74-r2.md` 骨架，
   把 `main` 的 baseline summary 行贴进 §3。
2. **不要 `git add`、不要 `git commit`**：本机执行器靠 `git status` 判改动，一 commit 工作区就干净，
   会被记成「代理未产出改动」并出队 —— 第 1 轮就是这么丢的。改动留在工作区即可。
3. 每改一处立刻重建并复跑判据，原始行随手贴进 §3，不许攒到最后一次性写。

## 不许

- 不许重写机制（第 1 轮那 16 行已实测过，照搬即可）；不许写死键串或目标词分支。
- 不许动召回线（切分、宽解、词库内容）、不许动 UI、不许改门槛数字或 `--holdout` 比例。
- 不许把 `events==1` 过滤去掉来凑分母，不许剔除 miss，不许改 `tests/` 既有行的期望值。
- 不执行 `git push`、`gh pr create`、`gh pr merge`、`git switch main`；不许跑 `fcitx5`、`fcitx5-remote`、
  `dpkg`、`apt`、`systemctl`；不许动 `~/.config/fcitx5/` 与真实语料日志（只读）。
- 文档、注释、提交信息里不出现任何代理/IDE 工具名。

## 预算

最多 3 轮，构建最多 3 次。第 1 轮接机制 + 落骨架 + baseline；第 2 轮出两份 report 与 worse 对比；
第 3 轮 perf 成对量 + 收尾。

## 交付状态

closes: no
