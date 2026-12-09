# 任务：每页 7/9 时数字 6–9 能选中（b22，Closes #251）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。

## 背景

`PageSize` 允许 3–9，但数字选择键写死 1–5。PR #245、#249 两次提同一改法都在审查环节被打回：代码方向对（把上界从 `FcitxKey_5` 放宽到 `FcitxKey_9`），但没带 `VERSION`、没有 `Closes`、没有任务单、没有 `docs/verification`，也没有任何探针走过选择键。本轮只把这些补齐，别扩大范围。

## 已核实事实

- `src/huixin.cpp:119` `selectionKeys()`：静态表只有 1–5。
- `src/huixin.cpp:131` `selectionIndex()`：`sym >= FcitxKey_1 && sym <= FcitxKey_5`，其余返回 -1。
- 两者都在 `namespace huixin { namespace { … } }`（`huixin.cpp:32`–`205`）里，探针链接不到，只能从 `Engine::keyEvent` 走。
- 选择分支在 `src/huixin.cpp:1085` 起：`!selectable` → 记 `contextTail` 后 `return`（1091–1098）；`index >= candidateList->size()` → 记 `contextTail` 后 `return`（1099–1106）。
- `src/config.h:40`–`41`：`kPageSizeMin = 3`、`kPageSizeMax = 9`；`src/config.cpp:159` 用 `sanitizeInt` 卡 3–9；默认 `PageSize = 5`（`config.h:48`）。
- 候选表设置键的地方：`src/huixin.cpp:793` `list->setSelectionKey(selectionKeys())`，页大小 `src/huixin.cpp:792`。
- 注释 `src/huixin.cpp:1205`「0 与 6–9 没有候选可选，原样交给应用」改完后只剩 0 成立，要一起改。
- `Engine::keyEvent` 可在探针里驱动：`tools/actions_probe.cpp:37` 有 `FakeInputContext`，`:220` 起已按 keyEvent 口径跑用例。
- 现状数字（main `a602b48`，`VERSION=0.2.3`）：paging 8/8（只覆盖 `PageSize=5` 的翻页）、session 30/30、smartpunct 33/33、punct 75/75、config 15/15、check-deb 29/29。
- 现成改动在已关闭的 PR #249 分支 `fix/sel9-r2`（commit `e532e1a`）：`src/huixin.cpp` 5 增 3 删，可直接抄，别整分支合。

## 要做

1. `src/huixin.cpp` 的 `selectionKeys()` 补 `FcitxKey_6`…`FcitxKey_9`；`selectionIndex()` 上界改 `FcitxKey_9`。
2. `src/huixin.cpp:1205` 注释改成只讲 0 与越界数字。
3. 补探针，走 `Engine::keyEvent`（学 `tools/actions_probe.cpp` 的 `FakeInputContext`；新开 `tools/selection_probe.cpp` 或在 actions 探针里加一组都行），至少四条：
   - `PageSize=9`：打串后分别按 `6`/`7`/`8`/`9`，上屏文本等于当页第 6/7/8/9 条；
   - `PageSize=7`：按 `6`/`7` 选第 6/7 条；
   - `PageSize=5`：按 `6` 不上屏候选，数字原样交给应用，且 `contextTail` 末尾记下了这个数字（下一键判标点要用）；
   - `PageSize=5` 且缓冲非空：`6`–`9` 仍落 `Passthrough` 日志（不要因为新分支提前 `return` 把它吞掉）。
4. 探针逐条打 `PASS`/`FAIL`，末行 `total=<n> pass=<n> fail=<n>`；CMake 里注册目标。
5. `VERSION` 第三位 +1（从 `0.2.3` 起，注意别和 b20 分支抢号：合并前先 `git rebase origin/main` 看当前值再加一）。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不改 `src/punctuation.*`、`src/pinyin_core.*`、学习相关文件（本轮只动选择键与探针）。
- 不改 `PageSize` 的上下限、不改默认值、不碰用户配置目录。
- 文档、注释、提交信息里不出现代理/IDE 工具名。

## 交付物

- `src/huixin.cpp` 两处改动 + 注释。
- 新探针源文件 + `CMakeLists.txt` 目标注册。
- `docs/verification/b22.md`，四节齐全，`## 3. 原始输出` 里至少有：
  - `./scripts/build.sh` 末尾 8 行；
  - 新探针完整输出（含 `PageSize=9` / `7` / `5` 三组）；
  - `./build/huixin-session-probe --cases tests/session/cases.tsv`、`--scenario all`、`smartpunct`、`punct`、`config`、`paging` 的汇总行；
  - `./scripts/build.sh --deb` + `./scripts/check-deb.sh build/huixin-ime_*.deb`（29/29）与 deb 名、sha256；
  - `./build/huixin-replay --log ~/.local/share/qingjian/records/input-log.jsonl --mode base` 的 `commits=… top1=…` 行（确认没被顺带改动影响）。
- `## 4. 结论` 逐条对照本任务「要做」与 issue #251 验收 5 条。
- 真机打字验收（`PageSize=9` 下按 6–9 选词）标「待人工」，别自己下结论。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 2 轮，构建最多 3 次。第 1 轮就要有 `PageSize=9` 下 `6`–`9` 选中的探针输出落地；第 2 轮只补文档与回归数字。
