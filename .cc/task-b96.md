# 任务：换位末尾补全要脱开「没挂全局权重」这道门——挂上钩子后 tognc 首条也得是通常（b96，Refs #467）

closes: no

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节与 `.cc/TEMPLATE.md`。

## 背景

上一轮 b94（分支 `task/task-b94-1213171803`、commit `3ec8275`）把「相邻换位后只差末尾半个音节」的读法做出来了：
冷启动下 `--keys tognc` 首条是 `通常 rule=swap`。但那段代码在
`if (!ranker_.hasGlobalLookup() && …)` 里面，而插件每次按键都无条件挂全局权重钩子
（`src/fcitx5/huixin.cpp:1208`，钩子内部对 learning 关闭只返回 0，钩子本身始终非空），
所以真机上 `hasGlobalLookup()` 恒为 true，整段换位补读不执行；holdout 回放同样在
`tools/replay.cpp:2336` 挂了钩子，也进不到这段。本单只修这道门，让换位末尾补全在
「钩子挂着但没数据」的会话里也能生效，并把证据口径改成能真正覆盖改动的写法。

## 已核实事实

以下都在本轮审查的 worktree（`--detach 3ec8275` 与 `--detach origin/main`，28 核本机）上实测。

- `origin/main` = `0b5f934`，`VERSION` = `0.3.7`；b94 分支 = 2c1ef21 + 1 个提交，`VERSION` 0.3.8。
- 换位块的门：`src/core/pinyin_core.cpp:2072`
  ```cpp
  if (!ranker_.hasGlobalLookup() && !results.empty() &&
      decodeKeys.size() >= kMinSegmentKeys && …)
  ```
  `hasGlobalLookup()` 的语义是「钩子接上了没有」（`src/core/session_rank.h:356`），不是「有没有权重数据」。
- 插件挂钩子的位置 `src/fcitx5/huixin.cpp:1208`，在 `keyEvent` 里无条件调用：
  ```cpp
  session->setGlobalLookup([this](std::string_view pattern, std::string_view target) {
      if (!learner_ || !learner_->enabled()) { return 0.0; }
      …
  ```
  所以真机里 `hasGlobalLookup()` 永远为 true。
- 用分支自己的 `libhuixin_core.a` 编的核对程序（`PinyinCore` + `setupCorrection()` + `type("tognc")`，
  唯一差别是挂不挂 `setGlobalLookup([]{return 0.0;})`）输出：
  ```text
  --- keys=tognc globalLookup=0
  0	通常	rule=swap	corr=1
  1	它哦概念车	rule=	corr=1
  2	童年次	rule=segment	corr=1

  --- keys=tognc globalLookup=1
  0	tognc	rule=mixed	corr=0
  1	它哦概念车	rule=	corr=1
  2	童年次	rule=segment	corr=1
  ```
  挂了钩子的候选表与 `origin/main` 逐条相同——改动在插件条件下没有任何效果。
- holdout 报表因此逐字节相同（`--mode full --holdout 0.2`，不带 `--weights-dir`，同一份
  `~/.local/share/qingjian/records/input-log.jsonl`）：588 行、`rank0=515`、`<=2=547`、`full_rank<0=3`，
  第 348 行仍是 `tognc	tong'c	通常				-1	1	0	0	0.000`。
- 判因（b94 已做完，可直接引用）：`tognc` 的第 (2,3) 位对换 = `tongc`；`Corrector::isValidPinyin("tongc")`
  为 false（末尾 `c` 不是音节），旧代码在这一步就 `continue`，`swapReadings` 为空。新加的
  `Corrector::completesTruncatedSyllable()`（`src/core/correction.cpp:545` 起）让 `tong` + `c` 通过，
  再用 `decodeInto()` 的整词分与 `kSwapCompleteAdmit = 4.0` 裁决。
- b94 代码在冷启动下已实测可用，探针全绿、0 条 FAIL：mixed 14/14、key 22/22、split 13/13、
  session 38/38、xrep 7/7、punct 75/75、shuangpin 92/92、actions 31/31、undo 16/16、unlearn 12/12、
  fuzzy 17/17、money 21/21、money-key 18/18；`./scripts/build.sh` exit=0。
- 22 条常用串（vim / Vim / npm / hello / nihaovim / vimnihao / jeiduan / zuiyoi / zhidign / issue /
  antruly / wrzs / wurzs / xuxy / bushi / yg / yigu / dyg / fangjlai / smde 等）在 b94 上除 `tognc`
  一段整体后移一位外逐条相同。

## 要做

1. **代码从 b94 分支接回来，不要重写**：`git show 3ec8275:src/core/correction.cpp`、
   `…:correction.h`、`…:pinyin_core.cpp` 三个文件的内容按需取用（不要 rebase 整支、不要带它的
   `docs/verification/b94.md` 与 `VERSION`）。
2. 改门。两种做法择一，按实测选：
   - A：把 b94 新增的「末尾补全」那一段（`completesTruncatedSyllable` 的受理 + 落位 + `yieldFirst`）
     从 `!ranker_.hasGlobalLookup()` 里提出来，让它在挂钩子的会话里也跑；原有 b93 的合法换位补读保持原门不动。
   - B：把门本身换成语义正确的判据（例如该键串在全局表里确实没有目标/权重），并说明对 b93 通道的影响。
   不许认具体键串、不许给 `tognc`/`通常` 加特判。
3. 给探针加一个能复现插件条件的开关（允许改 `tools/`）：`huixin-probe --global-lookup`
   挂一个恒返回 0 的钩子，`--keys tognc | head -3` 在带这个开关时首条必须是 `通常`。
4. 回归面按绝对条数判，不看比率：
   - holdout `--report`：`tognc` 行 `full_rank` 从 `-1` 变 `0`；`full_rank==0` 从 515 变成 ≥516；
     `<=2` 不减少；`full_rank<0` 不增加；`--report-diff` 逐行 `worse=0`。
   - 22 条常用串里除 `tognc` 外逐条与 `origin/main` 相同（`vim`、`Vim`、`npm`、`hello`、`nihaovim`、
     `vimnihao` 首条不动）。
   - 探针：mixed 14/14、key 22/22、split 13/13、session 38/38、xrep 7/7 不减。
5. 写满 `docs/verification/b96.md`：§1 口径、§2 判因（为什么必须脱门，带上面的两段核对输出）、
   §3 原始输出、§4 结论（逐条对上面 4 项）、§5 遗留。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不改 `VERSION` 第二位；不动词库、权重、UI；不改 `tests/` 既有期望；不动 `xuxy`、`bushi`。
- 不跑 `fcitx5`、`fcitx5-remote`、`dpkg`、`apt`、`systemctl`；不动 `~/.config/fcitx5/`。
- 文档、注释、提交信息里不出现代理/IDE 工具名；署名只用 `zhuweiye`。
- 不用 `paste` 人工数位移，一律 `huixin-replay --report-diff`。

## 交付物

- `src/core/pinyin_core.cpp`（必要时 `src/core/correction.{h,cpp}`）一处改动 + `tools/probe.cpp` 的开关；
- `docs/verification/b96.md`，必须有 `## 3. 原始输出`（PR 正文自动摘这一节）：
  `--keys tognc`（不带/带 `--global-lookup`）与 `--keys tongc | head -3`、22 条串的探针对照、
  改动前后两份 holdout `--report` 的 `commits=` 整行与 `--report-diff` 逐行、`./scripts/build.sh` 末尾 8 行、
  `--deb` 产物名、`check-deb` 汇总、`check-core-purity` 行；
- `## 4. 结论` 逐条：带开关首条 `通常`；`tognc` 行 -1→0；`rank0 ≥516`、`<=2` 不减、`worse=0`；
  探针条数；`p99` 三轮最差（同机空闲 + 贴同机 `main` 对照，判定线不放宽，忙机数字另注）。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 90 轮，构建最多 3 次。第 3 次 Bash 之前先建 `docs/verification/b96.md` 骨架（节标题 + 口径写满），
第 8 次 Bash 之前必须有可编译的 `src/` 改动落地；预算用完没做完就停，把现状写进文档，不硬撑。
