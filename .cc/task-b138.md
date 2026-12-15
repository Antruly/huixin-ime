# 任务：把 PR 正文生成抽成 scripts/pr-body.sh，续轮单按上一轮同名文档取验收记录（b138，Closes #775）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

## 背景

`scripts/supervisor.sh` 开 PR 时按任务文件名推验收文档名（`supervisor.sh:178-180`：`task-b136-r2.md` → `docs/verification/b136-r2.md`）。
续轮单的交付物是上一轮同名文档（`.cc/task-b136-r2.md` 的交付物一节写的是 `docs/verification/b136.md`），
于是正文固定出现「缺 `docs/verification/b136-r2.md`：没有验收记录」——PR #774 就是这样，审查侧每轮手工澄清一次。

同一处第二个缺口：正文「验证」只有构建日志末 8 行（`supervisor.sh:191-195`），没有 `commits=` / `total=` 这类汇总行。
合并门禁第 1 条要求正文有探针/回放原始输出，生成器自己不带，只能靠审查侧补评论（本轮 #774 补的就是这一段）。

本单只修这两点，不动调度流程、不改队列与提交逻辑。

## 已核实事实

- `scripts/supervisor.sh:176-218` 是正文生成：`vdoc_name` 去掉 `task-` 前缀（`178-179`），
  `vdoc="docs/verification/${vdoc_name%.md}.md"`（`180`）；`196-207` 把该文档 `## 3` 到 `## 4` 之间整段降一级塞进正文，
  `208-211` 是 `if [ -f "$vdoc" ]` 的 else 分支，打印「缺 …：没有验收记录，交付不完整。」。
- `220-221` 用 `gh pr create --title "$subject" --body-file "$body"`；`223` 在开 PR 后 `drop_queue_line "$task"`。
- 本轮实例（已合）：PR #774 正文含「缺 `docs/verification/b136-r2.md`：没有验收记录，交付不完整。」，
  而 `docs/verification/b136.md` 存在、§3 有 full `commits=2834 top1=0.978` / `total=38 pass=38` / `total=36 pass=36` /
  `keys_total=24 block_md5=a1bce8a8ad3f2b9777ed4c910983dbfb` / `same=1`。
- 门禁 1 的判据（`docs/DEVELOPMENT-PROCESS.md` §4）：正文有探针/回放的原始输出（含 `total=` 或 `commits=` 行）。
- `scripts/` 下改动不需要 `VERSION` 递增（`docs/VERSIONING.md`：只 `src/`、`data/`、`assets/icons/png/`、`CMakeLists.txt`）。
  当前 `VERSION` = 0.3.37。

## 要做

1. 新增 `scripts/pr-body.sh`，签名 `scripts/pr-body.sh <任务单路径> <构建日志路径> <issue号> [Closes|Refs]`，
   把正文打到 stdout，首行 `<词> #<号>`（第四参数缺省 `Closes`，非 0/1 值直接退出 2 并在 stderr 说明用法）。
   段落顺序与现在一致：首行 → 空行 → `## 改了什么` → subject（任务单第 1 行去掉 `# 任务：` 前缀与括号里的任务名；
   取不到就用任务文件名）→ `## 验证` → `### 构建日志末尾` → 验收文档 §3 → `## 调度信息`。
2. 文档名解析改成两段：先 `docs/verification/<去掉 task- 前缀的文件名>.md`；不存在则去掉末尾 `-rN`
   （正则 `-r[0-9][0-9]*$`）再试同名文档；只有两次都不存在才打印「缺 `<最终解析到的路径>`：没有验收记录，交付不完整。」。
   解析到的路径要出现在正文小节标题里（`### \`docs/verification/b136.md\` 的原始输出`），便于审查侧一眼确认取的是哪份。
3. 正文必须带上 §3 的汇总行：抽出来的正文里要有 `commits=` / `total=` / `check-deb` 的 `total=… pass=…` 之一，
   不能只留构建尾巴。实现上沿用现有 awk（`## 3` → `## 4`，标题降一级），不许改写文档内容。
4. `scripts/supervisor.sh` 改为调用 `scripts/pr-body.sh`（保留 `gh pr create --body-file` 与 `drop_queue_line` 原样），
   删掉内联的旧生成块，避免两份逻辑并存。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不改 `src/`、`data/`、`CMakeLists.txt`、`VERSION`、`.cc/queue.txt`，不改驱动取单与提交逻辑，
  不动 `scripts/measure.sh`、`scripts/merge-pr.sh`。
- 不跑 `fcitx5`、`fcitx5-remote`、`dpkg -i`、`apt`、`systemctl`，不碰 `~/.config/fcitx5/`。
- 文档、注释、提交信息里不出现代理/IDE 工具名。

## 交付物

- `scripts/pr-body.sh`（`bash` + `set -uo pipefail`，可执行位 775）+ `scripts/supervisor.sh` 改为调用它。
- `docs/verification/b138.md`，必须有 `## 3. 原始输出`（PR 正文会自动摘这一节）：
  - `bash -n scripts/pr-body.sh scripts/supervisor.sh` 的输出（无输出即通过，贴 `echo exit=$?`）；
  - `./scripts/pr-body.sh .cc/task-b136-r2.md <构建日志> 775 Refs | head -40`：必须出现
    `### \`docs/verification/b136.md\` 的原始输出`、`commits=2834`（或该文档 §3 里实际存在的汇总行），且不出现「缺 `docs/verification/b136-r2.md`」；
  - 缺文档夹具：`build/` 下造一份 `task-b999.md` 与空构建日志，跑同一命令，正文必须出现「缺 `docs/verification/b999.md`」，
    跑完删除夹具（`git status --short` 不许多出文件）；
  - `grep -c '缺 ' <(./scripts/pr-body.sh .cc/task-b136-r2.md <构建日志> 775 Refs)` 必须是 `0`；
  - `./scripts/build.sh` 末尾 8 行（本单不改 `src/`，构建仍须通过）。
- `## 4. 结论` 一节逐条核对验收点：①续轮单取到上一轮文档；②正文含 `commits=` 或 `total=` 汇总行；
  ③真缺文档时仍打印「缺 …」；④`supervisor.sh` 只剩调用、无内联旧块（贴 `grep -n pr-body scripts/supervisor.sh`）。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 2 轮，构建最多 2 次。第 2 次 Bash 之前必须写出 `docs/verification/b138.md` 骨架（节标题 + 口径写满），
第 6 次之前必须改过 `scripts/`。

**第 10 分钟前先建 `docs/verification/b138.md` 骨架**（节标题 + 口径写满），再动 `scripts/`。
交付自检只认 `docs/verification/` 本轮有改动：文档缺失时整轮判废，代码连同分支一起丢。
数字边跑边填，收尾必须给真实输出，不许只写「自动项全过」。
