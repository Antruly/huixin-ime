# 任务：b210 第二轮——接回 backup 实现并补齐 VERSION 递增（task-b210-r2，Closes #1005）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

## 背景

第一轮 PR #1007（`83f6af3`，分支 `origin/task/task-b210-1217174559` 保留）功能面审查已实测通过：
`./scripts/build.sh` rc=0、`huixin-sync --selftest` `total=59 pass=59 fail=0`、`check-cli-selftest.sh`
`total=36 pass=36 fail=0`、`check-deb.sh` `total=39 pass=39 fail=0`、三份表原始字节复算配对码
`330939` 与 CLI 一致、空根 rc=1 stdout 0 字节、参数错误 rc=2、`backups`/`restore --dry-run`/`prune`
都能识别快照。判退只因为一条：

- **`VERSION` 未递增**。#1005 验收第 5 条要求「改 `tools/sync.cpp` 时 `VERSION` 第三位递增」，
  任务单交付物 2 也要求第三位 +1；第一轮开工时 `origin/main`（`1ef5eed`）的 `VERSION` 已是
  `0.3.75`（b209 先占），分支上仍是 `0.3.75`，等于没递增。兄弟单 b200–b209 每个 sync PR 都带
  `VERSION` 第三位 +1。CI `version-bump` 只查 `src data assets/icons/png CMakeLists.txt`，
  不查 `tools/sync.cpp`，所以 CI 没拦住，靠审查拦。

根因是任务单示例值过期（写「本轮为 0.3.75」），代理照抄示例没再 +1。本单口径改为：**现读 `cat VERSION`，
在其基础上第三位 +1，本轮应为 `0.3.76`**。

## 已核实事实

- `origin/main` = `1ef5eed`，`VERSION` = `0.3.75`。
- 保留分支 `origin/task/task-b210-1217174559` 头提交 `83f6af3`，相对 `origin/main` 只改
  `tools/sync.cpp`（+155 行：`usage()` 两行、`runBackup`、`main()` 的 `backup` 分派、
  `selftest()` 3 条断言）与新增 `docs/verification/b210.md`（276 行），单 commit，无夹带。
- 审查侧在 worktree @ `83f6af3` 实测记录（可直接引用，但本单仍要自己重跑并贴原始输出）：
  - `./build/huixin-sync --selftest` 末行 `total=59 pass=59 fail=0`；
  - `bash scripts/check-cli-selftest.sh` 末行 `total=36 pass=36 fail=0`；
  - `bash scripts/check-deb.sh` 末行 `total=39 pass=39 fail=0`；
  - `./build/huixin-sync backup --data-dir <根>` 输出 `code=330939 files=3 bytes=68`，
    JSON 输出 `{"code":"330939","files":3,"bytes":68,"path":"learning/backups/330939"}`。
- `docs/verification/b210.md` 是第一轮验收记录（含 `0.3.75` 的原始输出），本单**不改它**；
  第二轮证据写进新的 `docs/verification/b210-r2.md`。
- 仓库约定 `docs/DEVELOPMENT-PROCESS.md` 8.4：`.cc/task-b210-r2.md` → `docs/verification/b210-r2.md`。

## 要做

1. 接回第一轮实现：在分支上 `git cherry-pick 83f6af3`；本机缺该对象时先
   `git fetch origin task/task-b210-1217174559` 再 cherry-pick（也可 `git checkout 83f6af3 -- tools/sync.cpp docs/verification/b210.md`）。
   不要重写 `tools/sync.cpp`，不要动 `docs/verification/b210.md`。
2. `VERSION`：现读 `cat VERSION`（`0.3.75`），第三位 +1 写成 `0.3.76`。
3. 新建 `docs/verification/b210-r2.md`，五节：`## 1. 改动范围`、`## 2. 检查项与口径`、
   `## 3. 原始输出`、`## 4. 结论`、`## 5. 未覆盖项`。
   `## 3. 原始输出` 必须贴本分支上真实命令与原始输出：
   - `git diff origin/main --stat`（应含 `VERSION`、`tools/sync.cpp`、`docs/verification/b210.md`、`docs/verification/b210-r2.md`）；
   - `git show --stat HEAD` 之外再贴 `cat VERSION` → `0.3.76`；
   - `./scripts/build.sh` 末尾 8 行（退出码 0）；
   - `./build/huixin-sync --selftest` 完整逐条 PASS 行，末行 `total=59 pass=59 fail=0`；
   - `./build/huixin-sync --help` 含 `backup [--json] [--data-dir <根>]` 两行；
   - 真 CLI 演示（`mktemp -d` 造数据根写三份表）：`backup` 文本与 `--json` 单行、同根再跑同码、
     `backups` 列表出现该码、`restore <码> --dry-run` 输出 `restored=learning/backups/<码> files=3`、
     `prune --keep 1` 后 `backups` 仍列出该码、空根 rc=1 stdout 0 字节且空根下 0 条目、
     `backup --data-dir`（缺值）/`backup extra`/`backup --json=1` 均 rc=2 stdout 0 字节；
   - `./scripts/build.sh --deb` 出 `build/huixin-ime_0.3.76_amd64.deb`，
     `bash scripts/check-deb.sh build/huixin-ime_0.3.76_amd64.deb` 末行 `total=39 pass=39 fail=0`；
   - `bash scripts/check-cli-selftest.sh` 末行 `total=36 pass=36 fail=0`，sync 行 `PASS huixin-sync --selftest (total=59 pass=59 fail=0)`，
     `PASS huixin-sync --version (huixin-sync 0.3.76)`；
   - `./build/huixin-sync --version` → `huixin-sync 0.3.76`；
   - `git diff --check` 无输出。
4. `## 4. 结论` 逐条核对 #1005 五条验收：快照码算法与幂等、三表全缺退 1 零字节、文本/JSON 输出格式、
   参数错误退 2 且不影响其他子命令、自检 56→59 且三份脚本不掉条数 + `VERSION` 第三位递增到 `0.3.76`。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不改 `tools/sync.cpp`（除接回 `83f6af3`）、`docs/verification/b210.md`、`src/`、`data/`、`assets/`、`CMakeLists.txt`、`scripts/`。
- 不改 `VERSION` 第一、二位；不写 `0.3.75` 冒充递增。
- 文档、注释、提交信息里不出现代理/IDE 工具名；`docs/` 里不出现家目录点目录绝对路径。
- 不跑 `fcitx5`、`fcitx5 -rd`、`fcitx5-remote`、`dpkg -i`、`apt`、`systemctl`，不碰 `~/.config/fcitx5/`。

## 交付物

1. `tools/sync.cpp` 接回 `83f6af3` 的改动（内容不变）。
2. `VERSION` 由 `0.3.75` 改成 `0.3.76`。
3. 新建 `docs/verification/b210-r2.md`，五节齐全，`## 3. 原始输出` 独立可看懂。
4. `./scripts/build.sh`、`./scripts/build.sh --deb`、`bash scripts/check-cli-selftest.sh`、
   `bash scripts/check-deb.sh build/huixin-ime_0.3.76_amd64.deb` 全部通过。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 8 轮，构建最多 3 次。

- 第 2 次 Bash 之前：`git cherry-pick 83f6af3` 已落地，`cat VERSION` 已改成 `0.3.76`。
- 第 4 次 Bash 之前：`docs/verification/b210-r2.md` 骨架写出且 `./scripts/build.sh` 已通过。
- 第 6 次 Bash 之前：`--deb` 与四份脚本检查输出已贴进 `## 3. 原始输出`。
- 到预算还没做完就停，把现状写进 `docs/verification/b210-r2.md` `## 4. 结论`，不硬撑。
