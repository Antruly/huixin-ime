# 任务：b288——huixin-session-probe 数字参数严格校验，`backspace -1` 不再死循环（task-b288，Closes #1257）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

## 背景

`huixin-session-probe --cases` 的 `parseNumber()` 用 `std::stoul` 但不检查整串，负号会绕成巨大的 `size_t`：`backspace -1` 计数变成 `SIZE_MAX`，进程死循环不退出；`select 0abc` 把 `0abc` 当 `0` 悄悄通过。用例文件写错一个字符就挂死一轮 CI。

## 已核实事实

- `origin/main` = `b8006a8`，`cat VERSION` = `0.4.16`；开工现读，第三位 +1（`0.4.16` → `0.4.17`）。
- `tools/session_probe.cpp` 第 178-185 行 `parseNumber()`：只 `try { value = static_cast<std::size_t>(std::stoul(text)); return true; } catch (...) { return false; }`，不查整串、不拒负号、不查溢出。
- `parseNumber()` 的调用点（第 231/248/300/404/439/469/489/579/593/619 行）覆盖指令：`backspace`、`select`、`delete`、`dual`、`expect-label`、`expect-clean`、`expect-pending`，以及 `applyScenarioStep()` 里的 `backspace`/`select`/`delete`。
- 本机实测（`./build/huixin-session-probe`，当前 main 构建）：
  - `printf 'case\tneg\nbackspace\t-1\n' > /tmp/neg.tsv; timeout 3 ./build/huixin-session-probe --cases /tmp/neg.tsv` → 超时，`rc=124`（没有输出）。
  - `printf 'case\tjunk\ntype\tab\nselect\t0abc\n' > /tmp/junk.tsv; ./build/huixin-session-probe --cases /tmp/junk.tsv` → `PASS	junk` / `total=1 pass=1 fail=0`，`rc=0`（尾随垃圾被忽略）。
  - `./build/huixin-session-probe --cases tests/session/cases.tsv` → 末行 `total=38 pass=38 fail=0`，`rc=0`。
- `tests/session/cases.tsv` 里所有数字参数都是纯数字（`0`/`1`/`2`/`3`/`4`/`6`/`7`/`12`/`13`/`13`/`200`/`400`/`500`/`600`/`6000`/`60000`/`89900`/`240000`），没有负数或尾随字符。
- 该工具没有 `--selftest`（`tools/session_probe.cpp` 无 `selftest` 字样），验收靠 `--cases` 临时 TSV 与现有 38 条用例。

## 要做

1. `tools/session_probe.cpp` 第 178-185 行 `parseNumber()`：改成逐字符严格解析，只接受非空、全部为 ASCII 数字 `'0'..'9'` 的串；空串、`+`/`-` 号、空格、尾随非数字字符、`size_t` 溢出都返回 `false`，成功时才写 `value`。`"007"` 这类前导零仍按 `7` 接受（全是数字即可）。不改调用点、不改任何指令语义、不改 `idle` 的 `stoll` 分支。
2. `tests/session/`：不改现有用例（38 条一条不动）；不新增期望失败的用例。
3. `VERSION` 第三位 +1（现读后 +1，本轮预期 `0.4.16` → `0.4.17`）。
4. 建 `docs/verification/b288.md`，按交付物给原始输出。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 只改 `tools/session_probe.cpp`、`VERSION`、`docs/verification/b288.md`；不改 `src/`、`data/`、`CMakeLists.txt`、其它工具、脚本与 `tests/`。
- 不启动 `fcitx5`，不碰 `dpkg`、`apt`、`systemctl`，不改 `~/.config/fcitx5/`。
- 不新增外部依赖；不把 `parseNumber` 改成宽进（负数/尾随字符必须拒绝），不改 `idle` 以外的数值解析。
- 文档、注释、提交信息里不出现代理/IDE 工具名；`docs/verification/b288.md` 里不写家目录点目录绝对路径（CI lint 会查），临时目录路径脱敏成 `<tmp>`。

## 交付物

- `parseNumber()` 严格化、`VERSION` 第三位 +1。
- `docs/verification/b288.md`，必须有 `## 3. 原始输出`（PR 正文自动摘这一节）：
  - `git diff origin/main --stat`（只应含 `VERSION`、`docs/verification/b288.md`、`tools/session_probe.cpp`）；
  - `cat VERSION`；
  - 临时 TSV `<tmp>/neg.tsv`（内容 `case<TAB>neg` / `backspace<TAB>-1`）跑 `timeout 3 ./build/huixin-session-probe --cases <tmp>/neg.tsv` 的完整输出与 `rc=`（必须 `FAIL neg backspace 参数不是数字: -1`、末行 `total=1 pass=0 fail=1`、`rc=1`，不能是 124）；
  - 临时 TSV `<tmp>/junk.tsv`（`case<TAB>junk` / `type<TAB>ab` / `select<TAB>0abc`）的完整输出与 `rc=`（必须 `FAIL ... select 参数不是数字: 0abc`、`rc=1`）；
  - 临时 TSV `<tmp>/overflow.tsv`（`case<TAB>ovf` / `type<TAB>ab` / `delete<TAB>99999999999999999999`）的完整输出与 `rc=`（必须 `FAIL ... 参数不是数字`、`rc=1`）；
  - `./build/huixin-session-probe --cases tests/session/cases.tsv | tail -3` 与 `rc=`（末行 `total=38 pass=38 fail=0`、`rc=0`）；
  - `./build/huixin-session-probe --scenario all | tail -5` 与 `rc=`（与改动前一致，全 PASS）；
  - `./scripts/build.sh` 末尾 8 行（退出码 0）；
  - `git diff --check` 无输出。
- `## 4. 结论` 一节逐条核对上面 1–3。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 10 轮，构建最多 2 次。**第 10 分钟前先建 `docs/verification/b288.md` 骨架**（节标题 + 口径写满），再改代码。交付自检只认 `docs/verification/` 本轮有改动：文档缺失时整轮判废，代码连同分支一起丢。数字边跑边填，收尾必须给真实输出，不许只写「自动项全过」。
