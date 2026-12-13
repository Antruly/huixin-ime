# 任务：金额大写通道补齐——标点口径裁决，`huixin-key-probe` 回到 22/22（b92-r2，Closes #573）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

## 背景

上一轮 `c151288`（PR #580，已关闭，分支 `task/task-b92-1213101003` 保留）把金额通道做完了：
`huixin-money-probe` 21/21、`huixin-money-key-probe` 18/18、replay session/full 与 `b709566` 逐字节相同、
构建与打包全过。判废只有一条：**`huixin-key-probe` 从 `b709566` 的 22/22 掉到 11/22**。

原因是数字进了金额缓冲之后，`. ` 归小数不归标点，`3.` 不再出「。」，数字也不再即时上屏；
11 条「数字后标点」断言全部落空。上一轮把这层冲突写进「遗留与风险」而没有解决，
等于把仓库基线从 22/22 打成 11/22。本单只补这一件：把冲突按新口径了结，探针回到 22/22。

## 已核实事实

- 上一轮的实现完整可用，直接取回当起点，不重做：

  ```bash
  git checkout c151288 -- CMakeLists.txt VERSION docs/verification/b92.md \
      src/core/money.h src/core/money.cpp src/fcitx5/huixin.cpp src/fcitx5/huixin.h \
      tools/money_probe.cpp tools/money_key_probe.cpp
  ```

  `c151288` 的 `VERSION` 已经是 `0.3.3`；本轮若 `origin/main` 又前进，按 `docs/VERSIONING.md`
  只改第三位（开工现读）。

- 现状实测（本轮两份 worktree，均 `./scripts/build.sh` 成功）：

  ```
  b709566 : huixin-key-probe total=22 pass=22 fail=0
  c151288 : huixin-key-probe total=22 pass=11 fail=11
  ```

  11 条失败与实测输出：

  ```
  FAIL punct first dot halfwidth            filtered=1 out=
  FAIL punct backspace passed to app        filtered=1 out=
  FAIL punct after delete fullwidth once    out=
  FAIL punct next dot back to halfwidth     out=
  FAIL punct second delete upgrades to session  once= onceAgain= session=3
  FAIL punct session level keeps fullwidth  out=3.
  FAIL punct seq decimal      cumulative=壹元整。 tail=壹元整。 per-key=1->|1->壹元整|.->壹元整。|…
  FAIL punct seq decimal after once  cumulative=叁元整
  FAIL punct seq cjk-digit    word=价格 prev=价格 out=
  FAIL punct once             first= restored= next= keep=
  FAIL punct sticky scope     digit= letter=; cjk=；
  ```

- 断言长什么样（`tools/key_probe.cpp:375` 起）：

  ```cpp
  check("punct seq decimal", decimal == "11.2424",
        "cumulative=" + decimal + " tail=" + state->contextTail + " per-key=" + trace);
  check("punct seq decimal after once", afterOnce == "11.2424", "cumulative=" + afterOnce);
  ```

  它们只比对「累计上屏文本」，不看 `contextTail`，也不看候选窗——数字进缓冲以后累计自然是空。

- 行为口径（本轮定死，写进 `docs/verification/b92.md` §5）：

  - 缓冲为空时数字与 `.` 进金额缓冲，**不再即时上屏**；
  - 数字后的 `.` 归小数，**不再触发半角/全角句号**（`3.` 不再出「。」）；
  - 数字后 `,` `:` `;` 的现状以 `huixin-key-probe` 实测为准，改动后仍要有断言覆盖；
  - 其它任意可见键（字母、标点、Esc、回车）先把缓冲原样 flush 给应用，再照旧处理该键；
  - 退格退缓冲；按 1 上屏大写；只允许一条金额候选。
  - 真机打字验收未做（仓库约定：本机不起 fcitx5）。

## 要做

1. **取回上一轮实现**（命令见上）并确认 `./scripts/build.sh` 通过；不要重写金额换算。
2. **改 `tools/key_probe.cpp` 的 11 条断言到新口径**，同时保住断言强度：
   - 逐键序列结束后必须检查**可观察结果**：未选择时按 Esc / 字母 flush 后累计上屏等于原样数字串，
     且 `state->contextTail` 含该数字串；选中 1 后累计上屏等于金额大写。两者都要断言，不许只断一条；
   - `punct seq decimal` / `punct seq decimal after once`：改成「flush 后累计 `11.2424`」+「选 1 后
     累计 `壹拾壹元贰角肆分`」两条；
   - `punct first dot halfwidth` / `punct next dot back to halfwidth`：数字后的 `.` 归小数，
     断言改成「缓冲内出现 `.`、未触发句号」；**另补一条**：非数字后的 `.` 仍出半角/全角句号，保证标点
     规则本身没坏；
   - `punct after delete fullwidth once` / `punct second delete upgrades to session` /
     `punct session level keeps fullwidth` / `punct backspace passed to app`：退格现在退缓冲，
     断言改成「退到空后窗口收起、下一次退格交回应用」；
   - `punct seq cjk-digit`（汉字+数字+`.`）与 `punct sticky scope`：按新口径重写为
     「汉字句 + 数字进缓冲 + flush 后上屏」的断言。
   - 目标：`huixin-key-probe` `total=22 pass=22 fail=0`，**例数不许减少**（22 条一条不少）。
3. **`docs/verification/b92.md`**：在 §5 写清上面那份行为口径与理由（数字通道 vs 句号的裁决），
   删掉「需要产品口径拍板」的悬置表述；§4 结论补上 `huixin-key-probe 22/22` 一条。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不改 `src/core/punctuation.*` 的标点规则本身；不改排序、学习权重、其它探针的期望值。
- 不许删断言、不许把断言改成恒真、不许把 `total=22` 改小。
- 不写盘、不联网；不执行 `fcitx5`、`fcitx5-remote`、`dpkg`、`apt`、`systemctl`，不碰 `~/.config/fcitx5/`。
- 文档、注释、提交信息里不出现代理/IDE 工具名。
- 新文件必须注册进 `CMakeLists.txt`；`VERSION` 开工现读后第三位 +1。

## 交付物

- `tools/key_probe.cpp`、`docs/verification/b92.md`、`VERSION`，以及上一轮的 `src/core/money.{h,cpp}`、
  `src/fcitx5/huixin.{h,cpp}`、`tools/money_probe.cpp`、`tools/money_key_probe.cpp`、`CMakeLists.txt`。
- `docs/verification/b92.md` 的 `## 3. 原始输出`（PR 正文会自动摘这一节）：
  - `huixin-key-probe` 全部 22 行（含 `total=`）；
  - `huixin-money-probe`、`huixin-money-key-probe` 末行；
  - `huixin-session-probe`、`huixin-punct-probe`、`huixin-smartpunct-probe`、`huixin-mixed-probe` 末行；
  - replay `--mode session` / `--mode full` 与 `b709566` 的 `diff`（必须为空）；
  - `./scripts/build.sh`、`--deb`、`scripts/check-deb.sh`、`scripts/check-core-purity.sh` 末尾 8 行。
- `## 4. 结论` 逐条核对，含 `huixin-key-probe 22/22`。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 120 轮，Bash 最多 30 次（一次一条命令），构建最多 3 次。

**第 10 分钟前先确认 `docs/verification/b92.md` 已在工作区（`git checkout c151288 --` 那一步会带过来），
再动 `tools/key_probe.cpp`。** 交付自检只认 `docs/verification/b92.md` 本轮有改动。

## 验收门槛（硬）

- `huixin-key-probe` `total=22 pass=22 fail=0`（例数 22 不许减）；
- `huixin-money-probe` ≥21 条全过、`huixin-money-key-probe` 18/18；
- `huixin-session-probe`、`huixin-punct-probe`、`huixin-smartpunct-probe`、`huixin-mixed-probe` 与
  `b709566` 同值；
- replay `--mode session` / `--mode full` 报表与 `b709566` `diff` 为空；
- `./scripts/build.sh`、`--deb` + `check-deb.sh`、`check-core-purity.sh` 全过；
- `VERSION` 只动第三位。
