# 任务：b45 验收文档收口——沿用 #359 已核代码，按骨架重跑原始输出（Closes #354）

上一轮（PR #359，分支 `task/task-b45-1211055834`，commit `2d11cbf`）代码、自检、探针都过了，
只有 `docs/verification/b45.md` 不合规范被打回。本单**不重写实现**，只把已核代码搬回来、
把验收文档按骨架重做。代码取用：

```bash
git show origin/task/task-b45-1211055834:src/global_learner.cpp > src/global_learner.cpp
git show origin/task/task-b45-1211055834:src/global_learner.h  > src/global_learner.h
git show origin/task/task-b45-1211055834:tools/settings.cpp    > tools/settings.cpp
```

这 3 个文件与 `origin/main` 的差异只有 b45 那一套，取过来等于把基础打进本轮分支。
`VERSION` **不要**照抄分支里的 0.2.27，按开工时 `origin/main` 的实际值第三位 +1。

## 背景

审查在 `/tmp` 的 detached worktree 里独立复跑过 #359：构建、`--selftest` 29/29、deb 35/35、
roundtrip 逐字节相同、坏头行 exit 2 且 sha256 不变，全部通过。打回只打交付文档：

1. `docs/verification/b45.md` 没有 `## 3. 原始输出` 与 `## 4. 结论`。`docs/DEVELOPMENT-PROCESS.md`
   §8.2/§8.4 要求按「1 改动说明 / 2 命令 / 3 原始输出 / 4 结论」写，调度器只摘 `## 3.` 到 `## 4.`，
   结果 PR 正文只进了「3. `learn import`」一段。参照 `docs/verification/b44.md` 的骨架。
2. 文档 §7：同一 `$D` 上前一条 `learn list` 是 `total=1`，紧接着 `reset --yes` 打 `removed=3`，
   自相矛盾，是跨会话拼接。必须同一个临时数据根重跑。
3. issue #354 写「坏文件（列数不对、w 非数、无头行）退出码 2 且不写盘」，实现是「只对头行
   严格，单行坏则跳过并计入 `bad`、exit 0 并写回其余行」。任务单的逐行跳过口径更细，代码不改，
   但结论必须写清哪些情况 exit 2、哪些计入 `bad`、为什么这样取舍。
4. PR 正文「最后一条见第 7 节」引错，实际在自检第 8 节。

## 已核实事实

- `./build/huixin-settings --selftest` 在 #359 上是 `total=29 pass=29 fail=0`；`origin/main`
  上是 `total=19 pass=18 fail=1`（`list 含 14 项` 早已过期，`configKeys()` 现为 15 项、`list` 输出 16 行）。
  #359 把它改成按 `configKeys().size()` 断言，这是修既有红灯，不是放宽门禁。
- `./scripts/check-deb.sh build/huixin-ime_0.2.27_amd64.deb` → `total=35 pass=35 fail=0`。
- 独立临时数据根、3 正向 + 1 抑制行：export → reset --yes → import → export 两次 `diff` 无差异，
  sha256 同为 `08263e9b093e1f782f08ef1d78cd439a47d3e393e7b9776cb3ef025aefbe6dc8`；
  `reset` 不带 `--yes` exit 2 且条数不变；坏头行 import exit 2 且 `weights.tsv` sha256 不变。
- 回归：correction 20/20、session 35/35、learn-probe 4/4、unlearn-probe 12/12。
- `docs/verification/b44.md` 的分节就是标准骨架（1 改动说明 / 2 命令 / 3 原始输出 / 4 结论）。

## 要做

1. 取码（上面三条 `git show`），`VERSION` 按开工 `origin/main` 第三位 +1；只提交本单允许的文件。
2. 重写 `docs/verification/b45.md`，**只保留四节**：
   - `## 1. 改动说明`：一句范围 + 文件清单 + 口径取舍（坏行跳过 vs issue 措辞）。
   - `## 2. 命令`：跑过的命令清单，可直接复制。
   - `## 3. 原始输出`：命令与 stdout/stderr 原样粘贴，不改写不总结。必须含：
     build 末尾、`--selftest` 末行 `total=29 pass=29 fail=0`、export/import/reset 三种正常路径、
     export→reset→import→export 的两次 `diff` 与 sha256、抑制行往返、坏头行 exit 2 + sha256 前后、
     `w=abc` 单行坏 `bad=1`、reset 不带 `--yes` exit 2 且 `total` 不变、`--help` 新增三行、
     `scripts/build.sh --deb` 产物行、`scripts/check-deb.sh` 的 `total=` 行、`VERSION` 前后两行。
   - `## 4. 结论`：逐条对 issue #354 的三条验收方向 + 本单验收 7 条打勾/说明；坏行口径单独一段。
3. 每段原始输出必须在**同一个临时数据根**里连续跑出来（`$D` 不换），不许跨会话拼接；
   同一段里前后数字要自洽（`learn list` 的 `total` 与随后 `reset --yes` 的 `removed` 对得上）。
4. 自检保持 29 条，不许删、不许弱化已有断言；新用例仍只在 `mkdtemp` 出来的目录里跑。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不改 `src/`、`tools/` 的逻辑（只允许逐字节取回上面 3 个文件）；不改 `VERSION` 前两位；不打 tag。
- 只许改：`src/global_learner.{h,cpp}`、`tools/settings.cpp`、`docs/verification/b45.md`、`VERSION`。
- 仓库外一次性脚本、`/tmp/*.py` 分析一律不算交付；不跑 fcitx5 / fcitx5-remote / dpkg / apt / systemctl。
- 代码、注释、提交信息、文档里不出现任何 AI / 代理 / IDE 助手名字。

## 交付物

- `./scripts/build.sh` 通过；`./scripts/build.sh --deb` 出 `huixin-ime_0.2.27_amd64.deb`。
- `./build/huixin-settings --selftest` → `total=29 pass=29 fail=0`。
- `./scripts/check-deb.sh <deb>` → `total=35 pass=35 fail=0`。
- `docs/verification/b45.md` 只有上述四节，`## 3. 原始输出` 自洽、可独立看懂。
- `git diff --stat` 只有 5 个文件，3 个代码文件与 `origin/task/task-b45-1211055834` 逐字节相同。

## 预算

最多 80 轮，构建最多 3 次。第 15 轮前必须完成取码与文档骨架；第 30 轮前 `--selftest` 出
`total=29 pass=29 fail=0`；余下轮次只补原始输出，不扩功能。
