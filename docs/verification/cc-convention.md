# 任务单约定与模板（#175）

- 时间：2026-12-09
- 范围：`docs/DEVELOPMENT-PROCESS.md`、`.cc/TEMPLATE.md`
- 未动 `src/`、`data/`、`assets/`、`scripts/`、`VERSION`、已有 `.cc/task-*.md`、`.cc/queue.txt`、历史验收文档
- 未提交、未推送、未开 PR

## 1. 改动

### 1.1 `docs/DEVELOPMENT-PROCESS.md`

在 `## 7. 当前队列` 之后新增 `## 8. 任务单约定`，分四小节：

- 8.1 谁提交：代理只改工作区，不执行 `git commit`、`git push`、`gh pr create`、
  `gh pr merge`、`git switch main`；分支、提交、推送、开 PR 由 `scripts/supervisor.sh` 做。
  写明代理自己提交会让工作区变干净、被判「未产出改动」出队（#170、#177）。
  并列出 `.cc/` 下哪些是运行态（不随 PR 提交）、哪些是仓库内容（随 PR 入库）。
- 8.2 分支名、提交信息、PR 正文：分支 `task/<任务文件名去掉 .md>-<月日时分秒>`；
  提交信息取队列行第三列，正文自动 `Closes #N`，任务单写 `closes: no` 时改用 `Refs #N`；
  PR 正文自动摘验收文档 `## 3. 原始输出` 整节并降一级标题。
- 8.3 预算：任务单必须给轮次预算和构建次数上限；编码轮次取 supervisor 的 `--max-turns`，
  构建失败最多回炉 3 次。
- 8.4 验收文档路径：任务文件名去掉 `task-` 前缀对应到 `docs/verification/`。

### 1.2 `.cc/TEMPLATE.md`

按现存任务单的结构给骨架：标题（`# 任务：…`）、`## 背景`、`## 已核实事实`、`## 要做`、
`## 不许`、`## 交付物`、`## 预算`。标题下加一行指向 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。
`## 不许` 第一条列出禁止的 git/gh 命令；`## 交付物` 末尾写明
「**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**」。

## 2. 校验口径

- 任务单规定的 grep：`git grep -n '不执行' -- docs/DEVELOPMENT-PROCESS.md .cc/TEMPLATE.md`。
- 模板待提交：`git status --porcelain -- .cc` 必须列出 `?? .cc/TEMPLATE.md`，
  即它是未跟踪但可提交的新文件，不是被忽略。
- 构建：`./scripts/build.sh` 退出码 0。
- 范围：`git diff --stat origin/main` 只应出现 `docs/DEVELOPMENT-PROCESS.md`（模板为未跟踪新文件，不计入 diff --stat）。

## 3. 原始输出

### 3.1 约定 grep

```bash
$ git grep -n '不执行' -- docs/DEVELOPMENT-PROCESS.md .cc/TEMPLATE.md
docs/DEVELOPMENT-PROCESS.md:116:- 编码代理只改工作区文件，**不执行** `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
```

只命中一处：`git grep` 默认只看已跟踪文件，`.cc/TEMPLATE.md` 仍是未跟踪新文件，
没有被索引，所以扫不到。模板里的原文是
`- 不执行 \`git commit\`、\`git push\`、\`gh pr create\`、\`gh pr merge\`、\`git switch main\`。`（第 22 行）。
不加 `--untracked` 顶替，理由见 `## 4. 结论`。

### 3.2 模板待提交状态

```bash
$ git status --porcelain -- .cc
?? .cc/TEMPLATE.md
?? .cc/queue.lock
```

`?? .cc/TEMPLATE.md` 说明模板是待提交的新文件；`?? .cc/queue.lock` 是运行态，调度器提交时会剔除。

### 3.3 构建末尾 8 行

```bash
$ ./scripts/build.sh 2>&1 | tail -8
[ 70%] Built target huixin-actions-probe
[ 74%] Built target huixin-phrase-probe
[ 81%] Built target huixin-config-probe
[ 82%] Built target huixin-probe
[ 86%] Built target huixin-learn-probe
[ 93%] Built target huixin
[ 96%] Built target huixin-emoji-probe
[100%] Built target huixin-shuangpin-probe
```

### 3.4 改动范围

```bash
$ git diff --stat origin/main
 docs/DEVELOPMENT-PROCESS.md | 34 ++++++++++++++++++++++++++++++++++
 1 file changed, 34 insertions(+)
```

`.cc/TEMPLATE.md` 与本验收文档都是未跟踪新文件，不出现在 `git diff` 里；
完整工作区状态：

```bash
$ git status --porcelain
 M docs/DEVELOPMENT-PROCESS.md
?? .cc/TEMPLATE.md
?? .cc/queue.lock
?? docs/verification/cc-convention.md
```

## 4. 结论

1. **新增第 8 节**：已完成，位于 `## 7. 当前队列` 之后。
   - 代理不执行 `git commit`/`git push`/`gh pr create`/`gh pr merge`/`git switch main`：8.1 已写。
   - 分支名、提交信息、PR 正文由 supervisor 生成，PR 正文自动摘 `## 3. 原始输出`：8.2 已写。
   - 任务单必须给轮次预算和构建次数上限：8.3 已写。
   - 验收文档路径按去 `task-` 前缀对应：8.4 已写。
2. **新增 `.cc/TEMPLATE.md`**：已完成，七节齐全，`## 不许` 列禁止命令，
   `## 交付物` 末尾写明不提交、不推送、不开 PR。
3. **不改既有任务单、队列、`scripts/`、`src/`、`data/`、`assets/`、`VERSION`**：符合，见 3.4。
4. **模板真的能入库**：`git status --porcelain -- .cc` 列出 `?? .cc/TEMPLATE.md`（3.2），
   调度器按 `task-supervisor-cc-stage.md` 修复后的逻辑只剔运行态，模板会随 PR 提交；
   提交后可再用 `git ls-tree -r --name-only HEAD -- .cc/ | grep TEMPLATE` 复核。
5. **规定的 grep 只命中一处**：原因是 `.cc/TEMPLATE.md` 未跟踪，`git grep` 默认不扫未跟踪文件；
   原始输出照贴，未用 `--untracked` 版本顶替。
6. **不出现工具名**：两份文件均为中文说明，未写任何助手名称。
