# 任务：b290——huixin-probe --segments 切法数严格校验，`-1` / `2abc` 不再静默接受（task-b290，Closes #1263）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

## 背景

`huixin-probe --segments <串>[:切法数]` 的切法数用 `std::stoul` 解析且不检查整串，与已修的 b288（`huixin-session-probe` 数字参数）同类问题：负号绕成巨大的 `size_t` 被静默接受，`2abc` 这类尾随垃圾也被当成 2。只有纯字母与溢出会走 `catch` 报错。本单把切法数改成逐字符严格校验，口径与 `tools/session_probe.cpp` 的 `parseNumber()` 对齐。

## 已核实事实

- `origin/main` = `a4bcbaf`（b288 已合），`cat VERSION` = `0.4.18`；开工先现读，第三位 +1（`0.4.18` → `0.4.19`）。
- 本机实测（`./build/huixin-probe`，与 `origin/main` 的 `tools/probe.cpp` 同源）：
  - `./build/huixin-probe --segments nihao:abc` → stderr `切法数不是数字: abc`，`rc=1`；
  - `./build/huixin-probe --segments nihao:-1` → `rc=0`，stdout `count=0`（负号被静默接受）；
  - `./build/huixin-probe --segments nihao:2abc` → `rc=0`，stdout `count=0`（尾随垃圾被忽略）；
  - `./build/huixin-probe --segments nihao:99999999999999999999` → stderr `切法数不是数字: 99999999999999999999`，`rc=1`；
  - `./build/huixin-probe --segments nihao:0` → `rc=0`，stdout `count=0`；
  - `./build/huixin-probe --selftest` → 末行 `total=15 pass=15 fail=0`，`rc=0`。
- `tools/probe.cpp`（`origin/main`）：
  - 第 193-214 行 `runSegments()`：第 200-205 行 `try { limit = static_cast<std::size_t>(std::stoul(arg.substr(colon + 1))); } catch (...) { std::cerr << "切法数不是数字: " << arg.substr(colon + 1) << '\n'; return kExitFail; }`；
  - 第 33、35 行 `kExitFail = 1`、`kExitUsage = 2`；
  - 第 431-446 行 `printUsage()`：`--segments <串>[:切法数]` 只有标题行，没有切法数取值说明；
  - 第 446-572 行 `runCli()`：第 525-528 行校验 `args.size() == 2`、第 530-533 行校验 `mode`，第 535-543 行对 `--keys` 做 ASCII 校验，第 568-571 行设 `opts.mode` / `opts.arg`；`runCliArgs()`（第 574-585 行）只是把 vector 转成 argv 再调 `runCli()`；
  - 第 588 行起 `selftest()`，现有 15 条 `harness.check`，最后一条在 839-840 行（`--version --json 输出裸版本号单行 JSON 且不建目录`），汇总行在 849-850 行；
  - 第 625-633 行的 `run` lambda 只调 `runCliArgs()`，不构造 `PinyinCore` —— 所以切法数校验若放在 `runSegments()` 里，selftest 的 `run()` 摸不到，必须把校验前移到 `runCli()` 或抽出纯函数并同时做命令行级断言（见「要做」）。
- 参考同类实现：`tools/session_probe.cpp`（`origin/main`）第 178-195 行 `parseNumber()`：空串返回 false、逐字符只认 `'0'..'9'`、溢出判定 `result > (maxValue - digit) / 10`，成功才写 `value`。

## 要做

1. `tools/probe.cpp`：
   - 新增严格数字解析（函数名自定，例如 `parseSegmentLimit()`）：只认非空 ASCII 十进制数字 `'0'..'9'`，允许前导零与 `0`；`-`、`+`、空格、尾随字符、空串、`size_t` 溢出均返回 false，成功才写 `limit`。删掉 `std::stoul` 那段 `try/catch`。
   - `runCli()` 在 `mode == "--segments"` 分支里解析 `args[1]` 的 `:切法数` 后缀：冒号后的串严格校验失败时，向 `err` 写一行 `切法数不是数字: <原样>`（`<原样>` 就是冒号后的子串，空串时为空），`out` 不写任何内容，返回 `kExitFail`（1），**在构造 `PinyinCore` 之前返回**。写法合法时保持原有解析结果（`keys` + `limit`，无冒号时 `limit = 8`）。
   - `runSegments()` 复用同一份解析结果或同一个解析函数，不再有第二条解析路径；合法输入（`ab`、`ab:0`、`ab:2`、`ab:007`）的输出格式（`0\t…\trule=…`、`count=N`）与 `rc=0` 逐字节不变。
   - `printUsage()` 的 `--segments <串>[:切法数]` 说明补一句：切法数是非负整数（省略时为 8）。
2. `tools/probe.cpp` 的 `selftest()`：补至少 6 条断言（`total` 从 15 变 ≥21），都用现成的 `run(...)` lambda 走 `runCliArgs()`。未改动 main 上 `nihao:-1`、`nihao:2abc`、`nihao:+2`、`nihao: 2` 全是 `rc=0`，必须由本单改红；`nihao:` 现状已 `rc=1`，只算回归护栏：
   - `run({"--segments", "nihao:-1"}, …)` → `code == kExitFail`、`outText.empty()`、`errText` 含 `切法数不是数字: -1`；
   - `run({"--segments", "nihao:2abc"}, …)` → `code == kExitFail`、`outText.empty()`、`errText` 含 `切法数不是数字: 2abc`；
   - `run({"--segments", "nihao:+2"}, …)` → `code == kExitFail`、`outText.empty()`、`errText` 含 `切法数不是数字: +2`；
   - `run({"--segments", "nihao: 2"}, …)` → `code == kExitFail`、`outText.empty()`、`errText` 含 `切法数不是数字:`（原样带前导空格）；
   - `run({"--segments", "nihao:"}, …)` → `code == kExitFail`、`outText.empty()`、`errText` 含 `切法数不是数字:`；
   - 合法值对照：`run({"--segments", "nihao:0"}, …)`、`run({"--segments", "nihao:2"}, …)`、`run({"--segments", "nihao:007"}, …)` → 均 `code == kExitOk`（至少各一条，`runCliArgs` 成功设 `opts.run` 即可）。
3. `VERSION` 第三位 +1（现读后 +1，本轮预期 `0.4.18` → `0.4.19`）。
4. 建 `docs/verification/b290.md`，按交付物给原始输出。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 只改 `tools/probe.cpp`、`VERSION`、`docs/verification/b290.md`；不改 `src/`、`data/`、`CMakeLists.txt`、`tools/session_probe.cpp` 与其它工具、脚本。
- 不启动 `fcitx5`，不碰 `dpkg`、`apt`、`systemctl`，不改 `~/.config/fcitx5/`。
- 不新增外部依赖；不把非法切法数吞掉当成功（非法输入必须 `rc=1`）；`0` 与前导零仍按合法值处理，不要顺手改成「必须 ≥1」。
- 文档、注释、提交信息里不出现代理/IDE 工具名；`docs/verification/b290.md` 里不写家目录点目录绝对路径（CI lint 会查），临时目录路径脱敏成 `<tmp>`。

## 交付物

- `--segments` 切法数逐字符严格校验（含 `--help` 说明）、selftest ≥21 条全过、`VERSION` 第三位 +1。
- `docs/verification/b290.md`，必须有 `## 3. 原始输出`（PR 正文自动摘这一节）：
  - `git diff origin/main --stat`（只应含 `VERSION`、`docs/verification/b290.md`、`tools/probe.cpp`）；
  - `cat VERSION`；
  - 逐条命令的 `rc=` 与 stdout/stderr 原样输出：`--segments nihao:-1`、`--segments nihao:2abc`、`--segments nihao:`、`--segments nihao:+2`、`--segments "nihao: 2"`、`--segments nihao:99999999999999999999`（以上必须 `rc=1`、stdout 空、stderr 含 `切法数不是数字:`）；`--segments nihao:abc`（原行为保持 `rc=1`）；
  - 合法对照的 `rc=` 与 stdout：`--segments nihao:0`（`rc=0`）、`--segments nihao:2`（`rc=0`，`count=2` 或实际值）、`--segments nihao:007`（`rc=0`）、`--segments nihao`（无冒号 `rc=0`）；
  - `./build/huixin-probe --help | grep -- --segments` 的原始输出；
  - `./build/huixin-probe --selftest` 末行 `total=<N> pass=<N> fail=0`（N ≥ 21）与新增 PASS 行；
  - `./scripts/build.sh` 末尾 8 行（退出码 0）；
  - `git diff --check` 无输出。
- `## 4. 结论` 一节逐条核对上面 1–3。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 10 轮，构建最多 2 次。**第 10 分钟前先建 `docs/verification/b290.md` 骨架**（节标题 + 口径写满），再改代码。交付自检只认 `docs/verification/` 本轮有改动：文档缺失时整轮判废，代码连同分支一起丢。数字边跑边填，收尾必须给真实输出，不许只写「自动项全过」。
