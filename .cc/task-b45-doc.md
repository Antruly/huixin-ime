# 任务：b45 验收文档收口——按骨架重做 `docs/verification/b45.md`（纯文档，Refs #354）

closes: no

`learn export / import / reset` 的实现已随 PR #359 合入 `main`（`e1cec6e`，`VERSION` 0.2.26 → 0.2.27），
构建、自检、探针、deb 都过了。本单**只改一份文档**，不动任何代码；不要重跑功能开发。

## 背景

审查在 detached worktree 里复跑了 #359：`./scripts/build.sh` 通过、
`--selftest` `total=29 pass=29 fail=0`、`check-deb.sh` `total=35 pass=35 fail=0`、
3 正向 + 1 抑制行 export → reset → import → export 两次 `diff` 无差异。打回意见只针对文档：

1. 缺 `## 3. 原始输出` 与 `## 4. 结论`。`docs/DEVELOPMENT-PROCESS.md` §8.2/§8.4 要求
   「1 改动说明 / 2 命令 / 3 原始输出 / 4 结论」，调度器只摘 `## 3.` 到 `## 4.`；
   现在文档是 0–11 的自定义分节，PR 正文只进了「3. `learn import`」一段。
2. §7 `learn reset`：同一 `$D` 上 `learn list` 是 `total=1`，紧接着 `reset --yes` 打 `removed=3`，
   两个数对不上，是跨会话拼接。
3. issue #354 写「坏文件（列数不对、w 非数、无头行）退出码 2 且不写盘」，实现是「只对头行严格，
   单行坏跳过并计入 `bad`、exit 0 并写回其余行」。任务单口径更细，代码不改，但结论里要写明。

## 已核实事实

- `docs/verification/b44.md` 的四节骨架就是标准样例，照它写。
- `docs/verification/b45.md` 现有内容里，§0–§11 的原始输出大部分可用，但 §7 那段数字不自洽，
  必须重跑；同一条断言的前后数字要能对上（`learn list` 的 `total` 与随后 `reset --yes` 的 `removed`）。
- 数据根：`XDG_DATA_HOME=$D`，权重文件是 `$D/huixin/learning/weights.tsv`；
  `learn list` / `entries` / `removed` 只数正向条目，抑制行（`source=suppress`）不计数。
- 合并提交只改 5 个文件：`VERSION`、`docs/verification/b45.md`、`src/global_learner.{h,cpp}`、
  `tools/settings.cpp`；本单只允许再改 `docs/verification/b45.md`。

## 要做

1. 在 `origin/main` 的当前树上 `./scripts/build.sh`，然后在**一个**临时数据根里把下面这些重新跑一遍，
   原样收进文档（命令 + stdout/stderr，不改写、不总结）：
   - `./build/huixin-settings --selftest`（末行 `total=29 pass=29 fail=0`）；
   - export（含抑制行）→ `learn list` → `reset`（不带 `--yes`）→ `learn list` → `reset --yes`
     → `learn list`，这几个必须同一个 `$D`，数字互相自洽；
   - `learn import` 导回 → 第二次 export → `diff` + `sha256sum`（两次相同）；
   - 无头行 import（exit 2 + `weights.tsv` sha256 前后一致）；单行 `w=abc`（`bad=1`、其余行入表）；
   - `./scripts/build.sh --deb` 产物行、`./scripts/check-deb.sh build/huixin-ime_0.2.27_amd64.deb` 的 `total=` 行；
   - `git show e1cec6e^:VERSION` / `git show e1cec6e:VERSION`（0.2.26 → 0.2.27）与
     `git show --stat --oneline e1cec6e` 的文件清单。
2. 把文档重排成四节：`## 1. 改动说明`、`## 2. 命令`、`## 3. 原始输出`（可按 3.1/3.2 细分）、
   `## 4. 结论`。旧的 0–11 分节全部并入 `## 3. 原始输出`，不留顶层节。
3. `## 4. 结论` 逐条对：
   - 任务单验收 7 条（构建 / selftest 29 且 +10 / 冷启动往返 diff 无差异 / 坏头行 exit 2 不写盘 /
     reset 不带 `--yes` 条数不变 / VERSION 第三位 +1 / 范围只有 5 个文件）；
   - issue #354 三条（导出一致 / 坏文件语义 / reset 必须 `--yes`），并把「单行坏跳过计 `bad`」
     与 issue 字面「坏文件 exit 2」的差异写成一段。
4. 文档里的路径以实际跑出来的临时目录为准；不同小节用不同 `$D` 没关系，但同一小节内必须自洽。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 只许改 `docs/verification/b45.md`；不改 `src/`、`tools/`、`VERSION`、`.cc/` 下任何文件。
- 不跑 fcitx5 / fcitx5-remote / dpkg / apt / systemctl；不读写 `~/.config/fcitx5/`。
- 不用仓库外一次性脚本「生成」输出；文档里的每一段都得是命令真跑出来的。
- 代码、注释、提交信息、文档里不出现任何 AI / 代理 / IDE 助手名字。

## 交付物

- `./scripts/build.sh` 通过；`./scripts/build.sh --deb` 能出包；`check-deb.sh` `total=35 pass=35 fail=0`。
- `docs/verification/b45.md` 只有四节，`## 3. 原始输出` 内每段前后自洽，`## 4. 结论` 逐条打勾/说明。
- `git diff --stat` 只有 `docs/verification/b45.md` 一个文件。

## 预算

最多 40 轮，构建最多 2 次。第 10 轮前文档四节骨架落地；第 20 轮前所有原始输出跑齐；
余下轮次只校对数字与交叉引用。
