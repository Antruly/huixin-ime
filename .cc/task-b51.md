# 任务：学习回滚入口——`settings learn undo`（task-b51，已重排）

这一单已判定原样不可行：撤销栈只在实例内存里，`huixin-settings` 每跑一次都是新进程，
`undoLast()` 必然空栈。复现与代码事实见 `docs/verification/b51-verdict.md`。

不要再把本文件放进 `.cc/queue.txt`。工作已拆成：

- `.cc/task-b51a.md`：撤销栈持久化到 `learning/undo.tsv`（`Refs #384`）；
- `.cc/task-b51b.md`：接 `learn undo` 与自检（`Closes #384`）。
