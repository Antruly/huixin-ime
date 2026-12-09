# 任务：调度器暂存规则放行 .cc 交付物（supervisor-cc-stage，Closes #178）

## 背景

PR #177（closes #175）被审查打回：交付物 `.cc/TEMPLATE.md` 不在提交里。代理其实做了——主工作区里文件存在（未跟踪）——但 `scripts/supervisor.sh` 提交时用 `git add -A -- . ':(exclude).cc'` 把整棵 `.cc/` 排除在暂存之外，`.cc` 下的任何交付物都进不了 commit。此后任何要求改 `.cc/task-*.md` 或 `.cc/TEMPLATE.md` 的任务都会以同样方式缺件。

## 已核实事实

- `scripts/supervisor.sh:134`：`git add -A -- . ':(exclude).cc'`（正常提交路径）。
- `scripts/supervisor.sh:108`：同样的写法，用于构建失败时把半成品提交到任务分支。
- `scripts/supervisor.sh:52`：开工前「工作区有未提交改动」预检，同样排除 `.cc`。这一处**保持不动**——`.cc` 里的运行态残留不该让整条队列卡死。
- `.gitignore` 已忽略运行态：`.cc/queue.txt`、`.cc/state.json`、`.cc/logs/`、`.cc/blocked/`、`.cc/failed.txt`；`.cc/queue.lock` 与 `.cc/merged/` 也是本机运行态。
- `.cc/TEMPLATE.md` 与 `.cc/task-*.md` 不是运行态，是仓库内容，必须能随 PR 入库。

## 要做

1. `scripts/supervisor.sh:134` 改成「先全加，再把运行态剔出索引」：

   ```bash
   git add -A
   # .cc/ 里只有运行态不进库；TEMPLATE 与任务单是仓库内容，必须随 PR 提交。
   git reset -q -- .cc/queue.txt .cc/queue.lock .cc/state.json \
     .cc/failed.txt .cc/logs .cc/blocked .cc/merged
   ```

   紧跟其后的 `git diff --cached --quiet` 判空逻辑保留不动。
2. `scripts/supervisor.sh:108` 用同一套写法（先 `git add -A`，再 `git reset -q --` 上面那串运行态），保证失败时的 wip 分支也不漏 `.cc` 交付物。
3. 第 52 行预检不要改。
4. 注释用中文短句，代码风格照仓库（4 空格、无制表符、行尾无空白）。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不改 `src/`、`data/`、`assets/`、`CMakeLists.txt`、`VERSION`（只动 `scripts/supervisor.sh` 与验收文档）。
- 不动 `.cc/task-*.md`、`.cc/queue.txt`。
- 文档、注释、提交信息里不出现代理/IDE 工具名。

## 交付物

- `scripts/supervisor.sh` 上述两处改动。
- `docs/verification/supervisor-cc-stage.md`，含 `## 3. 原始输出`：
  - `grep -n "git add -A" scripts/supervisor.sh` 的原始输出（两处都不再带 `:(exclude).cc`）；
  - `bash -n scripts/supervisor.sh`（无输出、退出码 0）；
  - 演练：在临时目录复制仓库（`git clone . /tmp/stage-drill && cd /tmp/stage-drill`），
    造未跟踪 `.cc/TEMPLATE.md`（内容随意一行）与脏运行态 `.cc/queue.txt`、`.cc/state.json`，
    跑与本任务相同的四行暂存命令后贴 `git diff --cached --name-only`——应**只**出现
    `.cc/TEMPLATE.md`，不得出现 `queue.txt`、`state.json`；
  - `./scripts/build.sh` 末尾 8 行（脚本改动不参与编译，但按流程跑一次）。
- `## 4. 结论` 一节逐条核对验收点。
- **不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 20 轮，构建最多 1 次。第 10 轮前演练命令必须跑通并落到验收文档。
