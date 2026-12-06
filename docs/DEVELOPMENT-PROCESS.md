# 开发流程：issue → PR → 审查 → 合并 → 阶段发版

所有记录必须能顺着链条查回来：**任务 → issue → 分支 → PR → CI 运行 → 合并 commit → tag → deb**。任何一环缺失都算没做完。

## 1. 一条主链

```
阶段 issue（需求全文）
   └─ .cc/task-*.md（可执行的任务描述，指向 issue）
        └─ 分支 task/<任务>-<时间>
             └─ PR（正文含 Closes #N，CI 四项）
                  └─ 审查：本地构建 + 读 diff + 真机证据
                       └─ Squash 合并（自动关 issue）
                            └─ 阶段全部 issue 关闭 + 真机验收通过
                                 └─ 发阶段版本（VERSION 第二位 +1，tag，CI 出 deb）
```

## 2. 角色

| 角色 | 谁 | 做什么 |
|---|---|---|
| 定阶段 | 人 | 写阶段 issue（需求全文 + 验收清单），决定进下一阶段 |
| 调度 | `scripts/supervisor.sh`（cron，每 20 分钟） | 取队头任务 → 建分支 → 驱动编码代理 → 构建门禁 → 提交 → 开 PR |
| 编码 | 编码代理（一次一个） | 只改任务允许的文件，不提交、不推送、不开 PR |
| 审查 | 审查任务（cron，每 2 小时，状态不变不唤醒） | 拉分支 → 本地构建 → 读 diff → 贴审查结论 → 绿则 squash 合并 |
| 发版 | 人 | 只在阶段验收通过后，按 `docs/RELEASE-CHECKLIST.md` 打 tag |

## 3. 记录在哪

| 记录 | 位置 |
|---|---|
| 需求全文 | GitHub issue（`.github/issues/M*.md` 是源文件，改完再 `gh issue edit --body-file`） |
| 任务拆解 | `.cc/task-*.md`（进仓库，可 review） |
| 队列 | `.cc/queue.txt`，一行一个任务：`任务文件|issue 号|提交标题` |
| 开发过程 | PR 的 commit 与 CI 运行记录 |
| 失败 | `.cc/failed.txt`（任务、原因、日志路径），**不删** |
| 阶段验收 | `docs/verification/vX.Y.Z.md`（真机原始输出） |
| 发版 | GitHub Release（附 deb + SHA256SUMS） |

## 4. 门禁（合并前必须全绿）

| 门禁 | 谁执行 | 不过会怎样 |
|---|---|---|
| `VERSION` 有变更 | CI `version-bump` | PR 不能合并 |
| 22.04 / 24.04 双构建 + deb 校验 | CI `build (...)` | 不能合并 |
| 版本格式 / 空白 / 制表符 | CI `lint` | 不能合并 |
| 本地构建（审查任务在 worktree 里跑） | 审查任务 | 打回，不合并 |
| 需求逐条对照 + 真机证据 | 审查任务 | 打回，PR 留评论 |
| 无工具名 / 署名正确 | 审查任务 | 打回 |

审查结论只有两种：**通过**（贴证据后 squash 合并）或**打回**（列出缺哪条，不合并）。没有「先合了再说」。

## 5. 失败与人工接管

- 调度器任何一步失败 → 任务移入 `.cc/failed.txt`，打印原因，**不重试**（避免每 20 分钟烧一次代理）。
- 修法：本地改 `.cc/task-*.md` 或代码 → 把该行重新放回 `.cc/queue.txt` 队头。
- 想暂停：`cronjob` 里 pause 掉开发任务，或把 `.cc/queue.txt` 清空。
- 想接管：`git switch task/<分支>` 自己改，改完照常开 PR。

## 6. 阶段推进

- 阶段 issue 的全部 PR 合并、issue 关闭、`docs/RELEASE-CHECKLIST.md` 的真机验收逐条打勾
  → 才允许把 `VERSION` 的第二位 +1（第三位归零）并发版。
- 阶段没验收完，**任何人不许**改第二位、不许打 tag。
- 自动任务永远不会动第二位，也不会打 tag。

## 7. 当前队列

| 任务 | issue | 阶段 |
|---|---|---|
| `task-m1.md` | #4 接入 libime | M1（0.1.1） |
| `task-m2.md` | #5 事件日志 + 回放器 | M2（0.1.2） |

M3 之后的 issue 在 M2 验收通过后再写，避免需求提前僵化。
