# 任务：上文感知排序收口——只修文档、版本号与 PR 证据（task-b17，Closes #207）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本轮是第 5 轮，第 4 轮 PR #246（提交 `b708ef7`）审查打回。
**代码已经审过、可跑，不要重写**；这一轮只把文档、版本号和 PR 正文对齐到代码实际跑出来的数。

## 起点

不是从 main 重写。第 4 轮的代码在 `origin/task/task-b17-1210041522` 的 `b708ef7`（基于 `910b2b0`）。
先 `git fetch origin task/task-b17-1210041522`，把该提交的改动落到工作区，再 rebase 到 `origin/main`。
只改下面「要做」里的五件事，`src/` 与 `tools/` 不动。

## 背景

第 4 轮打回的四条，全部是「证据与代码对不上」，实现本身审查复跑通过：

1. `docs/verification/b17.md` 与第 3 轮 `f8ee8b9` 逐字节相同（`git diff f8ee8b9 HEAD -- docs/verification/b17.md` 为空）：
   §2.4 仍写 `dale` 的错序「不是本轮引入的回归」并贴着 `rank=0 打`，实际代码已是 `rank=0 打了`；
   §4 仍是 `total=3`、没有 `then-dale` 行。
2. PR 正文贴的是上一轮的输出（`total=3`、deb `0.2.1`、full `top1=0.973`），与分支实际不符。
3. `VERSION` 从 `0.2.2` 跳到 `0.2.4`（第三位 +2），文档又写 `0.2.1`，三处版本号互不一致。
4. `docs/PLAN.md` 的 `B_ctx` 0.35→1.70 是范围外改动，PR 正文没说明。

## 已核实事实

- 审查在 worktree `/tmp/hx-rev-246`（`b708ef7`）里本机复跑，以下全部可复现：
  - `./scripts/build.sh` 通过；
  - `./build/huixin-context-probe`：`total=4 pass=4 fail=0`（含 `then-dale ok=1`）；
  - `./build/huixin-context-probe --ngram ~/.local/share/qingjian/learning/user-ngram.tsv`：`total=4 pass=4 fail=0`；
  - `--dump=dale`（真实 ngram）：
    `rank=0 text=打了 base=1.0000 source=0.0000 session=0.0000 global=0.0000 context=0.8700 score=2.4790 baseIdx=0`、
    `rank=4 text=打 base=0.7895 source=1.0000 session=0.0000 global=0.0000 context=0.0000 score=0.9895 baseIdx=4`；
  - 夹具 `ctx=然后 keys=dal` 上下文值 `0.8100`（不是文档的 `0.8588`），真实 ngram `0.8700`（不是 `0.8802`）；
    `dal` 的 `rank=0 打了 base=0.7500 context=0.8100/0.8700 score=2.1270/2.2290`；
  - session 30/30、scenario 3/3、assoc 14/14、learn 13/13、config **15/15**、correction 11/11；
  - replay：base `top1=0.772 top3=0.948`、session `top1=0.796 top3=0.950`、
    full `bigram_hits=2077 bigram_target_hits=2008 bigram_rows=4241 commits=2813 top1=0.974 top3=0.996 mrr=0.986 miss=18`、
    holdout `commits=545 top1=0.881 top3=0.963 mrr=0.924 miss=15`；
  - deb `huixin-ime_0.2.4_amd64.deb`、`check-deb total=29 pass=29 fail=0`；
  - perf `keys=10993 p50=0.80ms p95=2.16ms p99=2.79ms`。
- 复跑 full 回放前要先 `./build/huixin-import --from ~/.local/share/qingjian/learning --to build/m9-weights --replace`，
  否则权重目录是空的，`--mode full` 会退成 session 的数（`commits=2727 top1=0.796`）。
- `origin/main` 上 `kContextWeight = 0.50`；本分支 `1.70`，不动。
- 审查结论原文贴在 PR #246 的 review 里，四条缺项与上面一一对应。

## 要做

1. `VERSION`：`0.2.2` → `0.2.3`。只动第三位、只 +1；不许写 `0.2.4`，不许动第二位。
2. `docs/verification/b17.md` 头部：改成 `VERSION=0.2.3`、「从 `origin/main` 的 `0.2.2` 第三位 +1」；
   删掉「任务单写 0.1.44 / 0.1.45」那段旧注记，换成一句「第 4 轮起点 `b708ef7`」。
3. 同文件 §2.4 重写：`dale` 这条是**第 3 轮引入、第 4 轮修好**，贴两段 dump：
   - 改前（`f8ee8b9`）：`dump: rank=0 text=打 ... context=1.0000 score=1.8395 baseIdx=4`、
     `rank=1 text=打了 ... context=0.8802 score=1.6463`；
   - 改后（本分支）：`dump: rank=0 text=打了 ... context=0.8700 score=2.4790 baseIdx=0`、
     `rank=4 text=打 ... context=0.0000 score=0.9895`；
   - 一句写清机制：上下文分只给「每个音节至少吃一键、键正好分完」的候选（`textConsumesKeys`），
     「打」只吃 `da`，拿不到上下文分。
4. 同文件 §4：结论表补 `then-dale` 行、夹具改 `total=4 pass=4`、config 改 15/15；
   「已知边界」删掉 `dale` 那条（现在不存在），保留「上下文只做同一输入框末 1–2 词」那条。
5. 同文件 §3 全部**重跑并换成当前数字**：上下文值 0.8100/0.8700、deb `0.2.3`、config 15/15、
   full `0.974 / 0.996 / bigram_hits=2077`。§3 每段都必须来自本分支实际运行，不许沿用上一轮粘贴。
6. `docs/PLAN.md` 的 `B_ctx` 改动二选一：保留，并在 PR 正文加一句「权重表对齐代码，1.70 见 b17 §1.1」；
   或撤回这一行。不许动其它权重行。

## 不许

- 不许重写上下文打分、不许改 `kContextWeight` 取值、不许动 `textConsumesKeys` 的判定口径——
  这部分审查已复跑通过，改了就要重新验。
- 不许改夹具、不许写死「打了」「打」、不许按 `dale` / `dal` / `dl` 分支、不许删候选。
- 不许只贴 `Built target`，不许沿用上一轮输出当证据。
- 不许改 `VERSION` 第二位、不许打 tag、不许动 `~/.local/share/qingjian/` 下的原始数据。
- 不许把用户数据或日志提交进仓库，文档只写 `~` 或相对路径。
- `keyEvent` 里不许文件 IO、不许建表。
- 文档、注释、提交信息里不出现代理/IDE 工具名。

## 交付物

- 上述文档与 `VERSION` 改动（`src/`、`tools/` 沿用第 4 轮，不改）。
- PR 正文直接贴：
  - 两组 `huixin-context-probe` 的 `total=` 行（都必须是 `total=4 pass=4 fail=0`）；
  - `--dump=dale` 的 `rank=0` 与 `rank=4` 两行；
  - `check-deb` 的 `total=` 行（deb 文件名必须是 `0.2.3`）；
  - replay full 与 holdout 的 stats 行、`p99` 行；
  - `session` / `assoc` / `learn` / `config` / `correction` 的 `total=` 行。
- 数字门槛：真实 ngram `total=4 pass=4`；full `top1 ≥ 0.967`、`top3 ≥ 0.995`；holdout `top1 ≥ 0.881`；
  session `top1 ≥ 0.796`；`check-deb` 29/29；`p99 ≤ 8ms`。

## 预算

最多 40 轮，构建最多 3 次。第 15 轮前 §2.4 / §4 / 头部改完；第 30 轮前 §3 全部重跑进文档；
第 35 轮前 PR 正文贴齐。到预算没做完就停，把缺口写进文档，不要只交代码。
