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
| 调度 | `scripts/driver.sh`（常驻循环，单实例） | 有任务且无在飞 PR 就调用 `supervisor.sh`；队列空则每 2 分钟看一眼 |
| 单任务 | `scripts/supervisor.sh` | 取队头 → 建分支 → 驱动编码代理 → 构建（失败带着报错让它修，≤3 轮）→ 提交 → 开 PR |
| 看门狗 | `scripts/watchdog.sh`（cron，每 15 分钟） | 驱动进程死了就重启，只在真重启时说话 |
| 编码 | 编码代理（一次一个） | 只改任务允许的文件，不提交、不推送、不开 PR |
| 审查 | 审查任务（cron，每 2 小时，状态不变不唤醒） | 拉分支 → 本地构建 → 读 diff → 贴审查结论 → 绿则 squash 合并 |
| 发版 | 人 | 只在阶段验收通过后，按 `docs/RELEASE-CHECKLIST.md` 打 tag |

## 3. 记录在哪

| 记录 | 位置 |
|---|---|
| 需求全文 | GitHub issue（`.github/issues/M*.md` 是源文件，改完再 `gh issue edit --body-file`） |
| 任务拆解 | `.cc/task-*.md`（进仓库，可 review） |
| 队列 | `.cc/queue.txt`，一行一个任务：`任务文件|issue 号|提交标题`。本地运行态，不入库；任务内容以入库的 `.cc/task-*.md` 为准 |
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
| 名次位移清单 | 两侧基线都先用 `./scripts/measure.sh --out <a.md>` / `--out <b.md>` 取数，再 `huixin-replay --report-diff <a.tsv> <b.tsv>` 比（必要时 `--col base_rank\|session_rank`） | 打回；不许用 `paste` 人工数 |
| 无工具名 / 署名正确 | 审查任务 | 打回 |
| 审查放行标签 | 审查任务贴 `review-passed`；`scripts/merge-pr.sh` 缺标签直接跳过 | 不合并 |

审查结论只有两种：**通过**（贴证据、加 `review-passed` 标签后 squash 合并）或**打回**（列出缺哪条，立刻 `gh pr close`，分支保留；不关闭的 PR 会让驱动一直等，队列停在原地）。CI 全绿不算过审。

## 4.1 循环长什么样

```
watchdog（每 15 min）──确保──> driver（常驻）
                                  │
             ┌────────────────────┴─────────────────────┐
             │ 有未合并 PR → 等 60s                     │
             │ 队列空 → 等 120s                         │
             │ 有任务 → supervisor.sh                   │
             │            ├─ 编码代理（≤200 轮）        │
             │            ├─ 构建失败 → 带报错回炉 ×3   │
             │            ├─ 提交 + 推送 + 开 PR        │
             │            └─ 出队                       │
             └────────────────────┬─────────────────────┘
                                  │
审查任务（每 10 min，指纹不变不唤醒）
   ├─ 拉分支到 worktree → 本地构建 → 读 diff → 对照 issue
   ├─ 通过 → 加 review-passed 标签 → squash 合并（自动关 issue）→ 报告
   ├─ 打回 → 贴缺项 + 关 PR（分支保留）→ 队列补单
   └─ 队列空且阶段 issue 全关 → 建下一阶段 issue + 任务 + 入队
```

这条环在无人干预下会一直转到队列空；队列空之后由审查任务决定要不要开下一阶段。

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
| `task-m3.md` | #16 纠错层 | M3（0.1.3） |
| `task-m4.md` | #19 会话学习 | M4（0.1.4） |
| `task-m5.md` | #30 全局学习 | M5（0.1.5） |
| `task-m6a.md` / `task-m6b.md` | #33 双轨展示与设置 | M6（0.1.6、0.1.7） |
| `task-m7.md` | #42 打包与图标 | M7（0.1.8） |
| `task-m8a.md` / `task-m8b.md` / `task-m8c.md` | #45 达标 | M8（0.1.9、0.1.10、0.1.11） |
| `task-m9.md` | #53 排序达标 | M9（0.1.12） |

M10 之后的需求在 M9 验收通过后再写，避免需求提前僵化。

## 8. 任务单约定

任务单 `.cc/task-*.md` 是调度器的输入，只写要改什么、要贴什么证据。骨架见 `.cc/TEMPLATE.md`。
固定七节：标题（`# 任务：…`）、`## 背景`、`## 已核实事实`、`## 要做`、`## 不许`、`## 交付物`、`## 预算`。

### 8.1 谁提交

- 编码代理只改工作区文件，**不执行** `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 分支、提交、推送、开 PR 都由 `scripts/supervisor.sh` 做。代理自己提交会让工作区变干净，
  supervisor 判「未产出改动」把任务出队（#170、#177 都是这样白跑一轮）。
- 改完保持工作区有改动即可。`.cc/` 下只有 `queue.txt`、`queue.lock`、`state.json`、`failed.txt`、
  `logs/`、`blocked/`、`merged/` 是运行态，不随 PR 提交；任务单与 `.cc/TEMPLATE.md` 是仓库内容，随 PR 入库。

### 8.2 分支名、提交信息、PR 正文

- 分支名由 supervisor 生成：`task/<任务文件名去掉 .md>-<月日时分秒>`。
- 提交信息取队列行第三列（`任务文件|issue 号|提交标题`），正文自动写 `Closes #N`；
  任务单里写 `closes: no` 则改用 `Refs #N`，供多个任务共用一个阶段 issue。
  `closes: no` 写在任务单任意位置都算（标题括号里也可以），不要求独占一行。
- PR 正文由 supervisor 生成，自动摘验收文档 `## 3. 原始输出` 整节，标题降一级嵌进「## 验证」。
  所以验收文档必须有这一节，且内容要能独立看懂。

### 8.3 预算

- 任务单必须给轮次预算和构建次数上限，写进 `## 预算`：
  `最多 <N> 轮，构建最多 <M> 次。<哪一轮之前必须有什么落地>。`
- 编码阶段的轮次上限是 supervisor 的 `--max-turns`，构建失败最多回炉 3 次。
- 到预算还没做完就停，把现状写进验收文档，不硬撑。

### 8.4 验收文档路径

- 任务文件名去掉 `task-` 前缀，对应到 `docs/verification/`：
  `.cc/task-cc-convention.md` → `docs/verification/cc-convention.md`。
- `## 3. 原始输出` 放命令的原始输出，`## 4. 结论` 逐条核对验收点。
