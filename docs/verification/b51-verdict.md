# b51 判死记录：`learn undo` 不能按原任务单实现（Refs #384）

- 日期：2026-12-11
- 原分支：`task/task-b51-1211091650`（PR #389，已关闭，未合并）
- 结论：原任务单禁止改 `src/global_learner.*`，而撤销栈只在实例内存里，CLI 新进程必然空栈。
  按原样接命令只会得到一条永远返回退出码 4 的 `learn undo`。

## 1. 根因（代码事实）

| 事实 | 位置 |
|---|---|
| `history_` 注释「只放内存」 | `src/global_learner.h:262-264` |
| 构造即 `reload()`，`reload()` 末尾 `history_.clear()` | `src/global_learner.cpp:1121` |
| 只有四个引擎入口压栈：`unlearn` / `noteSelection` / `noteAssembly` / `endSession` | `src/global_learner.cpp:543`、`:598`、`:650`、`:704` |
| CLI 的 `learn drop` 调 `undo()`，`doctor --fix` 调 `dropEntry()`，都不压栈 | `tools/settings.cpp:932`、`:1182` |
| 落盘正文只有正向表与抑制表 | `src/global_learner.cpp:1194` `snapshotLocked()` |

## 2. 复现（审查侧独立跑，`origin/main` 的 `build/libhuixin-core.a`）

一次性程序只链 `libhuixin-core.a`，数据根写 `/tmp`，不碰真实数据：

```
seed: entries=1 weights_exists=1
fresh instance: entries=1
undo(fresh process) found=0 pattern=<> target=<> removed=0 w=0.0000
after flush: entries=1
third instance: entries=1
undo(same instance) found=1 pattern=<guo> target=<国> removed=1 w=0.0000
```

盘上条目确实在：

```
pian	篇	0.0040	1	1	2026-12-11T09:55:12	2026-12-11T09:55:12	select	1
```

新实例 `entries=1` 却 `found=0`；同一实例里 `found=1 removed=1`。栈是会话级的，
`huixin-settings` 每执行一次都是新进程，所以命令行拿不到别人的栈。

## 3. 处理

功能不取消，重排为两单：

- `.cc/task-b51a.md`：把撤销快照持久化到 `learning/undo.tsv`，`reload()` 载回，
  `dropEntry()` 也压栈，探针加跨实例用例（`Refs #384`）；
- `.cc/task-b51b.md`：接 `learn undo` 与自检，`Closes #384`。

原任务单 `.cc/task-b51.md` 保留为说明，不再入队。
