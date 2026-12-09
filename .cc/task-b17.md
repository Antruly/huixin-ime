# 任务：上文感知排序，真实 user-ngram 下修「然后 + dal / dl」（task-b17，Closes #207）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本轮是第 3 轮，上一轮 PR #219（提交 `954695f`）打回。

## 背景

上一轮交付了 `huixin-context-probe --ngram`、上文补词与链路打分，构建、回放、打包都过，
但**两条核心验收全不过**，自造夹具也没过：真实 ngram 下 `then-dal` 第一条是「带来」，
`then-dl` 第一条是「带了」；自造夹具下两条都是「打蜡」。上下文分算出来了，但翻不过来。
本轮只做「让分真的能翻盘」和「补齐验收文档」两件事。

## 已核实事实

- 真实 user-ngram：`~/.local/share/qingjian/learning/user-ngram.tsv`，4241 行；
  导入命令 `./build/huixin-import --from ~/.local/share/qingjian/learning --to <根> --replace`。
- 上一轮实测（worktree `954695f`，`./scripts/build.sh` 通过）：
  - 自造夹具：`total=3 pass=1 fail=2`，`then-dal first=打蜡`、`then-dl first=打蜡`、`no-ctx ok=1`；
  - 真实 ngram：`total=3 pass=1 fail=2`，`then-dal first=带来`、`then-dl first=带了`、`no-ctx ok=1`。
- `then-dal` 真实数据算例：`打了 base=0.6522 source=0 context=0.8802 score=1.1084 baseIdx=8`，
  排第 4；首条 `带来 base=1.0000 source=1.0000 score=1.2000`。
- 自造夹具算例：`打了 base=0.6522 context=0.8588 score=1.0828`，排第 4；
  `打蜡 base=1.0000 source=1.0000 score=1.2000`（「打蜡」不在夹具 ngram 里，来自词库基础序）。
- 当前打分：`score = base + kSourceWeight*source + ... + kContextWeight*max(0, context-0.5)`，
  `kContextWeight=1.20`，因此上下文最多只能加 `0.60`；要翻盘需补
  `1.2000-0.6522=0.5478` 且必须严格大于，0.8802 的上下文只贡献 0.456。
- 回归基线（上一轮实测）：`session top1=0.796 top3=0.950`；
  `full top1=0.973 top3=0.996 avg_rank=0.043 miss=18`；`holdout top1=0.881`；
  `session-probe 24/24`；`deb 0.1.46`、`check-deb 28/28`。这些不许回退。
- main 当前 `VERSION=0.1.44`。上一轮写成了 0.1.46（加了 2），本轮基线是 0.1.44。

## 要做

1. **先让自造夹具过**：`./build/huixin-context-probe` 必须 `total=3 pass=3`，
   `then-dal`/`then-dl` 的 `first=打了`。夹具里没有「打蜡」，不许用改夹具、删对手的方式变绿；
   要改的是打分机制本身。
2. **让真实数据过**：`./build/huixin-context-probe --ngram ~/.local/share/qingjian/learning/user-ngram.tsv`
   也必须 `total=3 pass=3`，`then-dal`、`then-dl` 的 `first=打了`。
3. **重做上下文与基础序的换算**（三选一，先在文档写清推导再改代码）：
   - 提高 `kContextWeight` 到能覆盖 `base+source` 最大差并留余量（按上面算例至少 >1.65）；
   - 或改归一化：本候选列表里最高搭配次数映射到 1.0，且让同一条搭配在
     `base+source` 落后的候选上获得足够增量；
   - 或收紧 `source` 只对真实来源统计生效，不让首位候选白拿 0.2。
   任选一种都要在 `docs/verification/b17.md` 给出「改前/改后」同一算例的四个分项与名次。
4. **简拼同一路径**：`dl` 与 `dal`、`dale` 必须走同一套 `rerank()`，不许为 `dl` 写特判；
   补词仍先按声母/字数过滤再截断，`打` 在真实前文里排第 25 也要能取到。
5. **不做跨句**：上下文仍只读 `lastCommittedText`；失焦、切应用、换输入框清空。
6. **VERSION**：从 main 的 `0.1.44` 改成 `0.1.45`，只加第三位 1 次；`git show origin/main:VERSION` 先核对。
7. **文档**：新建 `docs/verification/b17.md`，必须有：
   - `## 3. 原始输出`：自造夹具全文、真实 ngram 全文、`huixin-probe --keys dal/dl/dale` 前 6 行、
     replay base/session/full/holdout 的 stats 行、`build.sh` 末尾 8 行、`--deb` 与 `check-deb` 的 `total=` 行、
     `huixin-perf-probe` 输出；
   - `## 2. 算例`：`然后+dal` 的 base / source / context / 最终分与名次（改前改后各一份）；
   - `## 4. 结论`：逐条核对 issue #207 的验收与下面的数字门槛；
   - `## 5. 留给人工`：真机打字验收项。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不许只拿自造夹具结案；真实 ngram 的两条 case 必须有原始行。
- 不许用特判、写死「打了」、删词库候选、改夹具计数来让用例变绿。
- 不许把 `~/.local/share/qingjian/` 下的原始数据或日志提交进仓库；文档只写相对路径或 `~`。
- `keyEvent` 里不许文件 IO、不许建表；声母表与词表仍在 `PinyinCore` 构造时建。
- 文档、注释、提交信息里不出现代理/IDE 工具名。
- 不许改 `VERSION` 第二位，不许打 tag。

## 交付物

- 代码（含 `tools/context_probe.cpp` 的 `--ngram` 与打分改动）。
- `docs/verification/b17.md`（上一轮完全缺失，本轮必须先建文件再写内容）。
- PR 正文必须直接贴：两条 `huixin-context-probe` 的 `total=` 行、`check-deb` 的 `total=` 行、
  replay full 与 holdout 的 stats 行；只贴 `Built target` 视为未交付。
- 数字门槛：真实 ngram 两条 case 全过；full `top1 ≥ 0.967`、`top3 ≥ 0.995`；holdout `≥ 0.881`；
  `check-deb 28/28`；`p99 ≤ 8ms`；`session-probe 24/24`；assoc 14/14、learn 13/13、config 13/13 不回退。

## 预算

最多 120 轮，构建最多 6 次。第 30 轮前自造夹具与真实 ngram 两组都要 `pass=3`；
第 80 轮前 `docs/verification/b17.md` 的 §2、§3 写完；第 100 轮前 §4 写完。
到预算没做完就停，把当前分数与缺口写进文档，不要只交代码。
