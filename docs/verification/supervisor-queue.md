# 调度器出队与提交范围（scripts/supervisor.sh）

## 1. 改了什么

| 位置 | 旧行为 | 新行为 |
|---|---|---|
| `fail()` 出队 | `sed -i '1d'`，删队头 | `drop_queue_line "$task"`，按首字段删本单 |
| issue 已关跳过 | 同上 | 同上 |
| PR 开出后出队 | 同上 | 同上 |
| 空跑判定 | `git status --porcelain` 全工作区 | 排除 `.cc`，只看代码与文档交付 |
| 提交范围 | `git add -A` + reset 运行态文件 | `git add -A` → `reset -- .cc` → 只加本单任务单 |

根因：队列随时可能被补单/重排，正在跑的 A 不是队头时，按行号删会删掉别人。
`b35` 失败那一轮把队头的 `b34` 删掉了，b34 从队列里消失且没有任何 failed 记录。

## 2. 原始输出

### 出队按单号匹配（`drop_queue_line`，取自改后的脚本本体）

```
[task-b36.md|311|b36 task-b34.md|305|b34 task-b35.md|307|b35] -> [task-b34.md|305|b34,task-b35.md|307|b35,]
[task-b36.md|311|b36 task-b34.md|305|b34] -> [task-b34.md|305|b34,]
[task-b36.md|311|b36] -> []
[task-b34.md|305|b34 task-b36.md|311|b36] -> [task-b34.md|305|b34,]
```

第四行是关键：本单已不在队列里（比如被审查侧重排过），旧代码会删队头的 `b34`，新代码一行不动。

### 提交范围（临时仓库复现）

```
--- staged/status ---
 M .cc/queue.txt
A  .cc/task-b35.md
M  src/a.cpp
?? .cc/task-b36.md
```

本单 `task-b35.md` 进 stage，另一单 `task-b36.md` 保持未跟踪，队列文件不提交。

### 空跑判定（同一临时仓库）

```
only .cc changed:
EMPTY(good)
plus src change:
NOT-EMPTY(good)
```

只有 `.cc` 变化时判为空跑；`src/` 有变化才继续。

## 3. 结论

- 出队按任务单名匹配，重排队列不会连带删掉别的单。
- 提交只带本单任务单，PR 不会再出现「只有别人的任务单」这种空包（PR #309）。
- 空跑判定要求 `.cc` 之外有改动，纯任务单改动不算交付。
- 未改动 `src/`、`data/`、`VERSION`；`bash -n` 通过。
