# 调度器暂存规则放行 .cc 交付物（#178）

- 时间：2026-12-09
- 范围：`scripts/supervisor.sh`、`docs/verification/supervisor-cc-stage.md`
- 未动 `src/`、`data/`、`assets/`、`CMakeLists.txt`、`VERSION`

## 1. 改动

### 1.1 正常提交路径

`scripts/supervisor.sh` 原来的暂存命令整棵排除 `.cc/`，任何 `.cc` 下的交付物都进不了
commit。现改为先全加、再把运行态剔出索引：

```bash
git add -A
# .cc/ 里只有运行态不进库；TEMPLATE 与任务单是仓库内容，必须随 PR 提交。
git reset -q -- .cc/queue.txt .cc/queue.lock .cc/state.json \
  .cc/failed.txt .cc/logs .cc/blocked .cc/merged
```

紧跟其后的 `git diff --cached --quiet` 判空逻辑未动。

### 1.2 构建失败时的 wip 分支

同样的写法，保留原有的容错重定向，保证半成品提交也不漏 `.cc` 交付物：

```bash
git add -A >/dev/null 2>&1 || true
git reset -q -- .cc/queue.txt .cc/queue.lock .cc/state.json \
  .cc/failed.txt .cc/logs .cc/blocked .cc/merged >/dev/null 2>&1 || true
```

### 1.3 开工前预检

第 52 行的「工作区有未提交改动」预检保持 `':(exclude).cc'` 不变。`.cc` 里的运行态残留
不该让整条队列卡死。

## 2. 校验口径

- 两处 `git add -A` 都不再带 `':(exclude).cc'`，且后面紧跟运行态 `git reset -q --`。
- `bash -n scripts/supervisor.sh` 无输出、退出码 0。
- 演练：克隆仓库副本，造未跟踪 `.cc/TEMPLATE.md` 与脏运行态 `.cc/queue.txt`、
  `.cc/state.json`，跑同一套暂存命令后 `git diff --cached --name-only` 只出现
  `.cc/TEMPLATE.md`。
- `./scripts/build.sh` 退出码 0。

## 3. 原始输出

### 3.1 暂存命令

```bash
$ grep -n "git add -A" scripts/supervisor.sh
108:    git add -A >/dev/null 2>&1 || true
137:git add -A
```

```bash
$ grep -n -A3 'git add -A' scripts/supervisor.sh
108:    git add -A >/dev/null 2>&1 || true
109-    # .cc/ 里只有运行态不进库；TEMPLATE 与任务单是仓库内容，失败分支也要留着。
110-    git reset -q -- .cc/queue.txt .cc/queue.lock .cc/state.json \
111-      .cc/failed.txt .cc/logs .cc/blocked .cc/merged >/dev/null 2>&1 || true
--
137:git add -A
138-# .cc/ 里只有运行态不进库；TEMPLATE 与任务单是仓库内容，必须随 PR 提交。
139:git reset -q -- .cc/queue.txt .cc/queue.lock .cc/state.json \
140-  .cc/failed.txt .cc/logs .cc/blocked .cc/merged
```

`':(exclude).cc'` 只剩第 52 行预检一处：

```bash
$ grep -n 'exclude' scripts/supervisor.sh
52:if [ -n "$(git status --porcelain -- . ':(exclude).cc')" ]; then
```

### 3.2 语法检查

```bash
$ bash -n scripts/supervisor.sh
$ echo "exit=$?"
exit=0
```

### 3.3 暂存演练

```bash
$ rm -rf /tmp/stage-drill && git clone -q . /tmp/stage-drill && cd /tmp/stage-drill
$ mkdir -p .cc
$ printf '示例模板一行\n' > .cc/TEMPLATE.md
$ printf 'task-demo.md|1|演示\n' > .cc/queue.txt
$ printf '{"phase":"demo"}\n' > .cc/state.json
$ git add -A
$ git reset -q -- .cc/queue.txt .cc/queue.lock .cc/state.json \
>   .cc/failed.txt .cc/logs .cc/blocked .cc/merged
$ echo "reset exit=$?"
reset exit=0
$ git diff --cached --name-only
.cc/TEMPLATE.md
```

暂存区只有 `.cc/TEMPLATE.md`，`queue.txt`、`state.json` 均未出现。

### 3.4 构建

```bash
$ ./scripts/build.sh
[ 63%] Built target huixin-actions-probe
[ 70%] Built target huixin-perf-probe
[ 72%] Built target huixin-settings
[ 79%] Built target huixin
[ 84%] Built target huixin-config-probe
[ 87%] Built target huixin-punct-probe
[ 91%] Built target huixin-shuangpin-probe
[100%] Built target huixin-panel
```

退出码 0。脚本改动不参与编译，按流程跑一次确认没有连带破坏。

## 4. 结论

逐条核对验收点：

- 正常提交路径（第 137 行）改为 `git add -A` + `git reset -q --` 运行态，`.cc/TEMPLATE.md`
  与 `.cc/task-*.md` 能进 commit；
- 构建失败的 wip 路径（第 108 行）用同一套写法，失败分支同样保留 `.cc` 交付物；
- 第 52 行开工预检未改，`.cc` 运行态残留不会卡住队列；
- `git add -A` 两处均不再带 `':(exclude).cc'`；
- `bash -n` 通过，退出码 0；
- 演练中暂存区只出现 `.cc/TEMPLATE.md`，运行态未入库；
- `./scripts/build.sh` 通过，退出码 0。

提交与 PR 由调度器完成。
