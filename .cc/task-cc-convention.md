# 任务：任务单约定与模板（cc-convention，Closes #175）

## 背景

上一轮 `task-doc-hygiene` 被记为「代理未产出改动」而失败：代理自己 commit/push/开了 PR #174，supervisor 看到工作区干净就判失败、把任务出队；交付本身后来照样合了，但白跑一轮，失败记录也误导。

结论：任务单没写清「谁提交」。supervisor 的流程固定是：代理只改工作区 → supervisor 跑构建门禁 → supervisor 提交、推分支、开 PR。任务单只写要改什么、要贴什么证据。

## 要做的三件事

1. `docs/DEVELOPMENT-PROCESS.md` 新增一节「8. 任务单约定」（放在 `## 7. 当前队列` 之后），逐条写：
   - 代理只改工作区文件，**不执行** `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`；
   - 分支名、提交信息、PR 正文由 supervisor 生成，PR 正文自动摘验收文档的 `## 3. 原始输出`；
   - 任务单必须给轮次预算和构建次数上限；
   - 验收文档路径按「任务文件名去掉 `task-` 前缀」对应到 `docs/verification/`。
2. 新增 `.cc/TEMPLATE.md`，按现存任务单的结构给骨架：标题（`# 任务：…`）、`## 背景`、`## 已核实事实`、`## 要做`、`## 不许`、`## 交付物`、`## 预算`。`## 交付物` 里明确一句：不要提交、不要推送、不要开 PR，改完保持工作区有改动即可。
3. 不改任何已有 `.cc/task-*.md`、`.cc/queue.txt`；不改 `scripts/`、`src/`、`data/`、`assets/`、`VERSION`。

## 不许

- 不要提交、不要推送、不要开 PR。
- 不改历史验收文档与既有任务单。
- 文档、注释里不出现代理/IDE 工具名。

## 交付物

- 上述两处改动（一节 + 一个模板文件）。
- `docs/verification/cc-convention.md`，含 `## 3. 原始输出`：
  - `git grep -n '不执行' -- docs/DEVELOPMENT-PROCESS.md .cc/TEMPLATE.md` 的原始输出；
  - `./scripts/build.sh` 末尾 8 行；
  - `git diff --stat origin/main`。
- `## 4. 结论` 一节逐条核对验收点。

## 审查意见（2026-12-09，PR #177 打回）

上一轮的 `.cc/TEMPLATE.md` 没进 PR：代理建了文件，但调度器提交时把 `.cc/` 整棵排除。调度器已按 `task-supervisor-cc-stage.md` 修好（暂存只剔运行态）。本轮必须自证模板真的入库，不能只是「工作区里有」。

- 收尾前自己查：`git ls-tree -r --name-only HEAD -- .cc/ | grep TEMPLATE` 在**提交之后**应命中。代理不能提交，所以改为在验收文档里写清楚：`git status --porcelain -- .cc` 必须列出 `?? .cc/TEMPLATE.md`（说明它是待提交的新文件，而不是被忽略）。
- 任务单规定的 grep 若还只命中一处，就在 `## 3. 原始输出` 里照贴，并在 `## 4. 结论` 写明原因；不许把 `--untracked` 的版本当成交付证据顶替。

## 审查意见（2026-12-09，PR #181 打回）

PR #181 只提交了 `docs/DEVELOPMENT-PROCESS.md` 与 `docs/verification/cc-convention.md`，`.cc/TEMPLATE.md` 不在提交里：`git ls-tree -r --name-only HEAD -- .cc/ | grep TEMPLATE` 无输出，PR files 只有两个路径。任务第 2 条（新增模板）未完成，验收文档 `## 4. 结论` 第 4 条「模板真的能入库」与事实不符。调度器已在 #180 改为暂存时只剔运行态，本轮仍未带上，下一轮必须把「文件真的进了提交」当成交付的一部分。

- 收尾时执行 `git add -N .cc/TEMPLATE.md`：只登记意图、不提交，作用是让新文件进入索引与 `git diff --stat`，调度器随后的 `git add -A` 不会漏掉它。
- 验收文档 `## 3. 原始输出` 必须同时贴 `git status --porcelain -- .cc` 和 `git diff --stat origin/main`，两条都要出现 `.cc/TEMPLATE.md`。
- `## 4. 结论` 只写已经发生的事实，不写「会随 PR 提交」这类推断；模板是否入库由审查在 PR 文件列表与 head commit 上复核。
- 其余要求不变：第 8 节四小节、模板七节、预算与证据路径。

## 预算

最多 40 轮，构建最多 1 次。
