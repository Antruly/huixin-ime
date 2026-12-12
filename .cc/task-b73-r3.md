# 任务：b73-r3 只补证据——代码照用第 2 轮那份，文档五节填满（task-b73-r3，closes: no）

Refs #183 / #467。第 2 轮（PR #484，已打回关闭）**实现是通的**，审查在本地逐条跑过，数字见下；
打回原因只有一条：验收文档没交——§3 只有基线，§4/§5 还是「（构建后回填）」，PR 正文「验证」节空白。
本轮**不重写实现**，把代码带过来、把证据补齐。谁再改一版实现、或只交半份文档，都判否。

## 背景

PR #484 的代码经审查实测可用（`wrzs` / `wurzs` 第 1 条都是「无人值守」，full 无位移，holdout 净 +3），
但交付物缺项：任务单要求「五节填满、判据逐条贴原始行」，文档里 §4/§5 是占位符，§3 没有改后输出。
PR 正文验证节为空的原因是标题写成 `## §3 原始输出`，而摘录规则匹配 `^## 3[. ]`（`scripts/supervisor.sh:201`），
`§` 卡住了匹配。本轮标题必须一字不差。

## 已核实事实

- 第 2 轮分支 `task/task-b73-r2-1212091459`，commit `843be5e`（基于 `origin/main = 0daec39`）。
  改动 4 个文件：`VERSION`（0.2.49 → 0.2.50）、`src/pinyin_core.cpp`（+536−14）、
  `src/pinyin_core.h`（+35）、`docs/verification/b73-r2.md`（+136，内容是残缺的那份，本轮丢弃）。
- 审查在 detach `843be5e` 的 worktree 里实跑（本机 2026-12-12 09:5x）：

  ```text
  $ ./scripts/build.sh                       # 通过
  $ ./scripts/build.sh --deb                 # build/huixin-ime_0.2.50_amd64.deb
  $ ./scripts/check-deb.sh build/huixin-ime_0.2.50_amd64.deb
  total=36 pass=36 fail=0
  $ ./scripts/check-delivery.sh origin/main ; echo $?
  0
  $ ./build/huixin-probe --keys wrzs | head -3
  0	无人值守	correction=false	rule=-	source=wrzs
  1	污染指数	correction=true	rule=-	source=wrzs
  2	我日杂	correction=true	rule=segment	source=wrzs
  $ ./build/huixin-probe --keys wurzs | head -2
  0	无人值守	correction=false	rule=-	source=wurzs
  1	污染指数	correction=true	rule=-	source=wurzs
  ```

- full（`--weights-dir build/m9-weights`）：`rows=2941 rank0=2782 <=2=2830 <0=33`、`avg_rank_located=0.132`，
  与 main 逐项相同。
- holdout：`rows=588 rank0=506 <=2=540 <0=4`、`avg_rank_located=0.701`（main 503 / 535 / 8、0.877）。
- `--report-diff`：full `moved_out_of_top3=0 moved=0`；holdout `moved_out_of_top3=0 moved=7`，
  其中 4 条是改善（`wrzs`/`wurzs` 无人值守 −1→0、`bw` 帮我 98→0、`dyg` 第一个 miss→0），
  唯一倒退是 `my` / 木有 0→1。
- `my` 键的代价已定位：默认数据根下 `密钥`（学习词，`miyao` → `my`）被前置到第 1，main 上第 1 是 `没有`。
  属任务单允许的「每键前置 1 条」规则的代价，不是判据 4 违规（仍在 ≤2 内）。
- 性能：审查时 `uptime` load average 5.61（驱动在跑），`huixin-perf-probe --repeat 3` 最差
  `p99=9.21ms`（本分支）/ `10.17ms`（main），忙机数字不采信，必须空载重测。
- 21 条常用串 md5 与基线逐条相同（基线见 `.cc/task-b73-r2.md`「`--keys` 常用串基线」一节）。

## 要做

1. 把代码带过来，不重写：`git fetch origin task/task-b73-r2-1212091459`，
   `git cherry-pick -n 843be5e`（或 `git checkout FETCH_HEAD -- src/pinyin_core.cpp src/pinyin_core.h VERSION`）。
   `VERSION` 以 `0.2.50` 为准；若与当时 `main` 撞号（main 已是 0.2.50），改成 main 第三位 +1。
2. 删掉带过来的 `docs/verification/b73-r2.md`，新建 `docs/verification/b73-r3.md`，五节齐全：
   `## 1. 口径`、`## 2. 机理`、`## 3. 原始输出`、`## 4. 结论`、`## 5. 没做到的事`。
   **`## 3.` 与 `## 4.` 的标题一字不差**（不要写 `§`、不要写成 `###`），否则 PR 正文摘不到。
3. `## 3. 原始输出` 按判据顺序贴，命令原文 + 原始行，不许用省略号截断目标附近：
   判据 1 的 `--keys`（各贴目标行前后 3 行）、判据 2/3 的 replay 汇总行与 awk 计数行、
   判据 4 的两份 `--report-diff`、判据 5 的 21 条 md5（分支与 main 两份对照）、
   判据 6 的 `uptime` 与 perf 原始行（分支与 main 成对）、判据 7 的四个脚本退出码。
   另贴**至少一行以 `commits=` 开头的原始行**（replay 或 perf 汇总里原样，供 PR 正文用）。
4. `## 4. 结论` 逐条核对下方判据 1–8，写「过/否 + 数字」。
   `my` 键 `密钥` 前置、holdout `my` / 木有 0→1 必须写进来：这是前置规则的代价，
   full 无位移、holdout 净 +3 是接受它的理由；2 键键位要不要禁前置留到 §5 说，本轮不改。
5. `## 5. 没做到的事`：至少写清空载 p99 是否仍超 8.00ms（超了就是 main 既有问题，不许写成已达标）。

## 判据（缺一条就判否）

1. `wrzs`、`wurzs` 两串里「无人值守」都在前 5，≥ 1 条第 1；贴目标行前后各 3 行原文。
2. holdout `--report`：`rank0 ≥ 490`、`<=2 ≥ 522`、`<0 ≤ 8`、`avg_rank ≤ 0.890`。
3. full `--report`：`rank0 ≥ 2780`、`<=2 ≥ 2828`、`<0 ≤ 33`、`avg_rank_located ≤ 0.136`。
4. 两份 `--report-diff` 的 `moved_out_of_top3=0`；`moved` 行逐条列出并判因（改善/倒退分开写）。
5. 21 条常用串 `--keys | md5sum | cut -c1-12` 与基线逐条相同，分支与 main 两份对照都贴。
6. 性能：先 `uptime`，`load average` < 1 才测；分支最差 `p99 ≤ main 最差 p99 + 0.5ms`，
   两侧原始行都贴。load ≥ 1 就 `sleep 60` 后重测一次；仍高就把 load 值与数字一起写进 §3 并标注不采信，
   不许把忙机数字写成达标。空载仍 > 8.00ms 写进 §5。
7. `./scripts/build.sh`、`./scripts/build.sh --deb`、`./scripts/check-deb.sh build/huixin-ime_*.deb`、
   `./scripts/check-delivery.sh origin/main` 全过，贴退出码。
8. 文档 `## 3. 原始输出` / `## 4. 结论` 标题一字不差；PR 正文能摘到证据（本轮 PR 正文由调度器摘录）。

## 不许

- 不重写实现：`src/` 只允许带过来的那份，除判据 2/3 真不达标外不许改；改了必须在 §5 写明原因与数字。
- 不动 `VERSION` 第二位，不打 tag，不发 release。
- 不调排序权重、不改词库文本、不碰 `variants()`、不改 `--holdout` 比例与门槛、不剔除事件。
- 不执行 `git commit` / `git push` / `gh pr create` / `gh pr merge` / `git switch main`。
- 不跑 `fcitx5`、`fcitx5-remote`、`dpkg`、`apt`、`systemctl`；不动 `~/.config/fcitx5/`。
- 不改 `~/.local/share/qingjian/records/input-log.jsonl`（只读）。
- 文档、注释、提交信息里不出现任何代理 / IDE 工具名。

## 交付物

- `src/pinyin_core.cpp`、`src/pinyin_core.h`（带过来的改动，无新实现）+ `VERSION` 第三位 +1。
- `docs/verification/b73-r3.md`，标题 `## 3. 原始输出` / `## 4. 结论` 一字不差，五节填满，
  含一行 `commits=` 原始行与两侧 perf 对照。

## 预算

最多 60 轮，构建最多 3 次。第 20 轮前代码已在工作区（cherry-pick 完成、`git diff` 有改动），
第 40 轮前判据 1–3 的原始行已落进 §3。到预算还没填满就停，把缺哪条写进 §5。
