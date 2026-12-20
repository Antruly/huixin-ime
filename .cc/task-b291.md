# 任务：b291——huixin-probe --prof 未知字符不再静默忽略（task-b291，Closes #1266）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

## 背景

`huixin-probe --prof <cml>` 只认 `c`（编程）、`m`（医学）、`l`（法律），但 `runKeys()` 对 `prof` 里不认识的字符直接静默跳过：`--prof z`、`--prof C`、`--prof "c m"` 都 `rc=0` 按「三包全关」跑，命令行拼错毫无提示。本单在命令行解析阶段做严格校验，口径与 b290 的 `--segments` 切法数、b287 的 `--keys` ASCII 校验一致：非法输入退 2、stderr 一行说明、stdout 为空、不构造核心。

## 已核实事实

- `origin/main` = `830dcfb`（b290 已合），`cat VERSION` = `0.4.19`；开工先现读，第三位 +1（`0.4.19` → `0.4.20`）。
- 本机实测（b290 交付的 `./build/huixin-probe`，与 `origin/main` 同源）：
  - `./build/huixin-probe --prof z --keys nihao` → `rc=0`，首行 `0\t你好\tcorrection=false\trule=-\tsource=nihao…`；
  - `./build/huixin-probe --prof C --keys nihao` → `rc=0`（大写被忽略）；
  - `./build/huixin-probe --prof "c m" --keys nihao` → `rc=0`（空格被忽略）；
  - `./build/huixin-probe --prof c` / `--prof cm` / `--prof ""` 配 `--keys nihao` → 均 `rc=0`；
  - `./build/huixin-probe --prof z --segments ab` → stderr `--prof 只对 --keys 生效`，`rc=2`；
  - `./build/huixin-probe --selftest` → 末行 `total=24 pass=24 fail=0`，`rc=0`。
- `tools/probe.cpp`（`origin/main`）：
  - 第 119-131 行 `runKeys()`：`huixin::ProfMask mask;` 后 `for (const char ch : prof)` 只判 `c`/`m`/`l` 三个分支，其它字符无 `else`、无报错；
  - 第 453-454 行 `printUsage()`：`--prof <cml> 挂专业词库包：c 编程、m 医学、l 法律，可组合（只对 --keys 生效）`；
  - 第 531-535 行 `runCli()` 解析 `--prof <值>` 与 `--prof=<值>` 进 `opts.prof`（`opts.prof` 默认空串）；
  - 第 584-598 行：`mode != "--keys"` 时 `!opts.prof.empty()` 打 `--prof 只对 --keys 生效` 返回 `kExitUsage`；第 599 行 `opts.mode = mode;`，第 600-602 行设 `opts.arg` / `opts.run = true` / `return kExitOk;`；
  - 第 441 行 `int selftest(std::ostream &out);`，实现第 619 行起，现有 24 条 `harness.check`，最后一条在 946-951 行（`--segments 接受切法数前导零 007`），汇总行在 959-960 行；
  - 第 656-664 行的 `run` lambda 只调 `runCli()` 不构造 `PinyinCore`，所以 `--prof` 校验必须放在 `runCli()` 里，selftest 的 `run(...)` 才覆盖得到。
- 参考同类：`tools/probe.cpp` 第 562-570 行 `--segments` 的 `parseSegmentLimit()` 校验与 `runCli()` 里的 `切法数不是数字:` 错误行。

## 要做

1. `tools/probe.cpp` 的 `runCli()`：在 `mode != "--keys"` 的既有检查之后、`opts.mode = mode;` 之前，对 `mode == "--keys"` 的情况逐字符校验 `opts.prof`：只允许 `c`、`m`、`l`（顺序任意、可重复、空串合法），出现其它任意字符时向 `err` 写一行 `--prof 只接受 c/m/l 组合: <opts.prof 原样>`、`out` 不写任何内容、返回 `kExitUsage`（2），**在构造 `PinyinCore` 之前返回**。`mode != "--keys"` 且 `opts.prof` 非空时仍先报既有 `--prof 只对 --keys 生效` 退 2（`--prof z --segments ab` 的 stderr 保持这句）。
2. `runKeys()` 里 `mask` 的 `for` 循环保持只认 `c/m/l`（校验已前移，不必再加第二套报错）；合法组合的候选输出逐字节不变，`--prof` 缺值 / `--prof=` 仍走原有 `rc=2` 用法路径。
3. `tools/probe.cpp` 的 `selftest()`：补至少 4 条断言（`total` 从 24 变 ≥28），都用现成的 `run(...)` lambda 走 `runCli()`：
   - `run({"--prof", "z", "--keys", "nihao"}, …)` → `code == kExitUsage`、`outText.empty()`、`errText` 含 `--prof 只接受 c/m/l 组合: z`；
   - `run({"--prof", "C", "--keys", "nihao"}, …)` → `code == kExitUsage`、`outText.empty()`、`errText` 含 `--prof 只接受 c/m/l`；
   - `run({"--prof", "c m", "--keys", "nihao"}, …)` → `code == kExitUsage`、`outText.empty()`、`errText` 含 `--prof 只接受 c/m/l`；
   - 合法对照：`run({"--prof", "cm", "--keys", "nihao"}, …)` 与 `run({"--prof", "", "--keys", "nihao"}, …)` 均 `code == kExitOk`（`runCli` 成功设 `opts.run` 即可）；
   - 顺序对照：`run({"--prof", "z", "--segments", "ab"}, …)` → `code == kExitUsage`、`errText` 含 `--prof 只对 --keys 生效`。
4. `VERSION` 第三位 +1（现读后 +1，本轮预期 `0.4.19` → `0.4.20`）。
5. 建 `docs/verification/b291.md`，按交付物给原始输出。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 只改 `tools/probe.cpp`、`VERSION`、`docs/verification/b291.md`；不改 `src/`、`data/`、`CMakeLists.txt`、其它工具与脚本。
- 不启动 `fcitx5`，不碰 `dpkg`、`apt`、`systemctl`，不改 `~/.config/fcitx5/`。
- 不新增外部依赖；不静默忽略非法字符、也不吞掉异常当成功（非法输入必须 `rc=2`）；不改 `--prof` 的合法语义与帮助文案。
- 文档、注释、提交信息里不出现代理/IDE 工具名；`docs/verification/b291.md` 里不写家目录点目录绝对路径（CI lint 会查），临时目录路径脱敏成 `<tmp>`。

## 交付物

- `--prof` 只接受 `c/m/l` 组合（其它字符 stderr 报错退 2）、selftest ≥28 条全过、`VERSION` 第三位 +1。
- `docs/verification/b291.md`，必须有 `## 3. 原始输出`（PR 正文自动摘这一节）：
  - `git diff origin/main --stat`（只应含 `VERSION`、`docs/verification/b291.md`、`tools/probe.cpp`）；
  - `cat VERSION`；
  - 逐条命令的 `rc=` 与 stdout/stderr 原样输出：`--prof z --keys nihao`、`--prof C --keys nihao`、`--prof "c m" --keys nihao`、`--prof x1 --keys nihao`（以上必须 `rc=2`、stdout 空、stderr 含 `--prof 只接受 c/m/l 组合:`）；
  - 合法对照的 `rc=` 与 stdout 前两行：`--prof c --keys nihao`、`--prof cm --keys nihao`、`--prof cml --keys nihao`、`--prof "" --keys nihao`（均 `rc=0`）；
  - 顺序对照：`--prof z --segments ab` 的 `rc=2` 与 stderr `--prof 只对 --keys 生效`；`--prof` 缺值、`--prof= --keys nihao` 的 `rc=2`；
  - `./build/huixin-probe --help | grep -- --prof` 的原始输出（文案未变）；
  - `./build/huixin-probe --selftest` 末行 `total=<N> pass=<N> fail=0`（N ≥ 28）与新增 PASS 行；
  - `./scripts/build.sh` 末尾 8 行（退出码 0）；
  - `git diff --check` 无输出。
- `## 4. 结论` 一节逐条核对上面 1–4。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 10 轮，构建最多 2 次。**第 10 分钟前先建 `docs/verification/b291.md` 骨架**（节标题 + 口径写满），再改代码。交付自检只认 `docs/verification/` 本轮有改动：文档缺失时整轮判废，代码连同分支一起丢。数字边跑边填，收尾必须给真实输出，不许只写「自动项全过」。
