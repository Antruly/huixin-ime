# 任务单约定与模板（#175）

- 时间：2026-12-09
- 范围：`docs/DEVELOPMENT-PROCESS.md`（新增第 8 节）、`.cc/TEMPLATE.md`（新增）
- 未动 `src/`、`data/`、`assets/`、`scripts/`、`VERSION`，未改任何既有 `.cc/task-*.md` 与 `.cc/queue.txt`

## 1. 改动

### 1.1 DEVELOPMENT-PROCESS.md

`## 7. 当前队列` 之后新增 `## 8. 任务单约定`，四条：

- 代理只改工作区，不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`；
  点了提交会让工作区变干净，调度器据此判「未产出改动」。
- 分支名、提交信息、PR 正文由 `scripts/supervisor.sh` 生成；PR 正文自动搬验收文档的
  `## 3. 原始输出`。
- 任务单必须给轮次预算与构建次数上限。
- 验收文档路径 = 任务文件名去掉 `task-` 前缀，落到 `docs/verification/<名>.md`。

### 1.2 .cc/TEMPLATE.md

按现存任务单结构给骨架：标题、`## 背景`、`## 已核实事实`、`## 要做`、`## 不许`、
`## 交付物`、`## 预算`。`## 交付物` 末尾写明「不要提交、不要推送、不要开 PR；
改完保持工作区有改动即可」。

## 2. 校验口径

- 两处文件都能用 `git grep '不执行'` 命中 `git commit … gh pr merge … git switch main` 那条。
  注意 `.cc/TEMPLATE.md` 是新文件、尚未入库，`git grep` 默认不扫未跟踪文件，
  因此并列给出加 `--untracked` 的同一条命令。
- 构建：`./scripts/build.sh` 退出码 0。
- 改动面：`git diff --stat origin/main` 只含已跟踪文件；新文件在 `git status` 里单列。

## 3. 原始输出

### 3.1 任务单规定的 grep

```bash
$ git grep -n '不执行' -- docs/DEVELOPMENT-PROCESS.md .cc/TEMPLATE.md
docs/DEVELOPMENT-PROCESS.md:113:- **代理只改工作区文件，不执行** `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
```

模板文件是新建、尚未入库，`git grep` 默认只扫索引与已跟踪文件，故上面只命中一处。

### 3.2 加上未跟踪文件后的同一条 grep

```bash
$ git grep --untracked -n '不执行' -- docs/DEVELOPMENT-PROCESS.md .cc/TEMPLATE.md
.cc/TEMPLATE.md:21:- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
docs/DEVELOPMENT-PROCESS.md:113:- **代理只改工作区文件，不执行** `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
```

两处都在，退出码 0。

### 3.3 构建末尾 8 行

```bash
$ ./scripts/build.sh
[ 67%] Built target huixin-config-probe
[ 70%] Built target huixin-emoji-probe
[ 74%] Built target huixin-actions-probe
[ 77%] Built target huixin-perf-probe
[ 81%] Built target huixin-assoc-probe
[ 84%] Built target huixin-shuangpin-probe
[ 91%] Built target huixin
[100%] Built target huixin-panel
```

退出码 0。

### 3.4 改动面

```bash
$ git diff --stat origin/main
 docs/DEVELOPMENT-PROCESS.md | 17 +++++++++++++++++
 1 file changed, 17 insertions(+)

$ git status --porcelain
 M docs/DEVELOPMENT-PROCESS.md
?? .cc/TEMPLATE.md
?? .cc/queue.lock
```

`git diff --stat` 不含未跟踪文件，所以 `TEMPLATE.md` 只出现在 `git status` 里；
`.cc/queue.lock` 是调度器的运行态锁文件，未触碰。

## 4. 结论

逐条核对：

- 第 8 节位置：在 `## 7. 当前队列` 之后，标题为 `## 8. 任务单约定`，文件末尾只有这一节；
- 四条内容齐：不执行的五条命令、分支/提交/PR 正文归 supervisor、PR 摘 `## 3. 原始输出`、
  轮次与构建次数预算、验收文档路径对应规则，均逐条落字；
- `.cc/TEMPLATE.md` 七个段落齐（标题、背景、已核实事实、要做、不许、交付物、预算），
  `## 交付物` 含「不要提交、不要推送、不要开 PR；改完保持工作区有改动即可」；
- 未改任何既有 `.cc/task-*.md`、`.cc/queue.txt`、`scripts/`、`src/`、`data/`、`assets/`、`VERSION`；
- `git grep --untracked '不执行'` 两处均命中；`./scripts/build.sh` 通过，末尾
  `[100%] Built target huixin-panel`；
- 文档与注释无代理/IDE 工具名。
