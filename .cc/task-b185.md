# 任务：用户态 CLI 退出码契约统一（task-b185，Closes #927）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

closes: yes

## 背景

b173–b184 把八个用户态 CLI 的 `--version` / `--selftest` / `--help` 输出流补齐了，退出码还差三处：
`huixin-probe` 的用法错误退 1（其它七个退 2）；四个工具的 `--help` 没写退出码；冒烟脚本
`scripts/check-cli-selftest.sh` 没验过「未知参数退 2」。本单只收口这三处，不动探测语义。

## 已核实事实

以下均在 `origin/main 67e2474`（`VERSION=0.3.50`，本机 `./scripts/build.sh` 通过）上实测，
隔离环境 `XDG_DATA_HOME` / `XDG_CONFIG_HOME` 指向 `mktemp -d`：

- 八工具跑 `--no-such-flag`（rc / stdout 字节 / stderr 字节）：
  - `huixin-settings` 2 / 0 / 3991；`huixin-theme` 2 / 0 / 717；`huixin-dict` 2 / 0 / 816；
    `huixin-import` 2 / 0 / 321；`huixin-learn-report` 2 / 0 / 1156；`huixin-doctor` 2 / 0 / 668；
    `huixin-replay` 2 / 0 / 652；
  - `huixin-probe` **1** / 0 / 686（无参数同样 1 / 0 / 686）。
- `tools/probe.cpp`（759 行）：
  - `:32-33` `constexpr int kExitOk = 0; constexpr int kExitFail = 1;`，`:34` `kExitUnavailable = 3`；没有 `2`。
  - `runCli()` 里 8 处用法错误返回 `kExitFail`：`:471`（`--selftest` 与别的参数同用）、
    `:492`（`--data-dir` 缺值）、`:501`（`--data-dir=` 空）、`:513`（参数个数不是 2）、
    `:519`（未知模式）、`:534`（`--prof` 只对 `--keys`）、`:538`（`--weights-table` 只对 `--keys`）、
    `:542`（`--global-lookup` 只对 `--keys`）。
  - 非用法错误保持原码：`:528` `--data-dir` 不存在退 1；`:203` 切法数不是数字退 1；
    `:186` 无法输入退 1；`:285` `--cases` 有 FAIL 退 1；`:140/:148/:153/:219/:744` 退 3；
    `:464` `--help`/`-h` 退 0；`:449` `--version` 优先退 0。
  - 自检里 7 条锁退出码的断言：`:655` 无参数退 1、`:664` 未知模式退 1、`:673` `--selftest` 互斥退 1、
    `:683` `--data-dir 不存在退 1`、`:693` `--prof 仅对 --keys 生效退 1`、
    `:702` `--weights-table 仅对 --keys 生效退 1`、`:712` `--global-lookup 仅对 --keys 生效退 1`。
    除 `:683` 外 6 条要改断言；`--help` 那条 `:635-649` 可加「含退出码」。
  - 实测 `./build/huixin-probe --selftest` 末行 `total=11 pass=11 fail=0`。
- `--help` 里 `退出码` 字样（`./build/<工具> --help | grep -c '退出码'`）：
  `huixin-settings` 4（只在 `learn drop/undo/explain` 行里零散提，无汇总行）、`huixin-theme` 0、
  `huixin-dict` 1、`huixin-import` 0、`huixin-learn-report` 1、`huixin-doctor` 1、
  `huixin-replay` 0、`huixin-probe` 0。
- 各工具实现里的真实退出码集合：
  - `tools/settings.cpp` `:4` 注释与 `:39-42` 常量：`0 成功，1 读写失败，2 用法错误，4 找不到条目`；
    `usage()` 在 `:4471`，末尾一行 `:4536` 是 `学习数据根认 XDG_DATA_HOME …`。
  - `tools/huixin-theme`（bash 脚本）：`:73` `usage()` heredoc；`0` 成功、`1` 读写或版本失败、
    `2` 未知参数/未知主题（`:730` `exit 2`，`:377` `return 2`）、`3` 没有主题或主题文件缺失（`:280`、`:360`、`:373`）、
    `4` 没有备份或备份为空（`:417`、`:423`）。
  - `tools/import.cpp`：`main` 只可能退 `0` 或 `2`（`kExitUsage`，含源目录不可读，实测
    `huixin-import --from <不存在>` 退 2）；`kExitFail=1` 只出现在自检内部（`:236`、`:243`）。
    `printUsage()` 在 `:38`。
  - `tools/replay.cpp`：`printUsage()` 在 `:530`；实测缺 `--log` 退 2、`--log` 打不开退 2（`:3750`）、
    未知参数退 2（`:3495-3600`）；`1` 是审计/自检失败（`:3655`、`:3802`、`:3807`）；`0` 正常。
  - `tools/probe.cpp`：改后为 `0 成功，1 参数值不合法或探测失败，2 用法错误，3 词库或语言模型不可用`。
- `scripts/check-cli-selftest.sh`（144 行）：`tools=(...)` `:62-71`；缺二进制分支 `:76-81`（每工具 3 条 FAIL）、
  不可执行分支 `:82-87`（3 条）；`--help` 判定 `:124-136`；实测 `total=24 pass=24 fail=0`，
  空构建目录 `rc=1`、`total=24 pass=0 fail=24`、`FAIL` 24 行。
- CI 只有 `.github/workflows/ci.yml:36` 调 `scripts/check-cli-selftest.sh`；仓库里没有别处把
  `huixin-probe` 的用法错误锁在 1（`grep -rn "huixin-probe" scripts/` 只有 `check-deb.sh:110` 存在性检查、
  `measure.sh:207/:214` 调 `--keys`）。
- 200 轮/45 分钟窗口的节奏见 `.cc/TEMPLATE.md`；`docs/verification/` 已有 199 份，`docs` 路径脱敏检查
  会拦 `/home/<用户>/.xxx` 绝对路径。

## 要做

1. `tools/probe.cpp`：新增 `constexpr int kExitUsage = 2;`（放 `:34` 后），把 `runCli()` 里 8 处用法错误
   （`:471` `:492` `:501` `:513` `:519` `:534` `:538` `:542`）改成返回 `kExitUsage`。
   `:528`（数据目录不存在）、`:203`（切法数不是数字）、`:186`（无法输入）、`:285`（用例 FAIL）仍退 1，
   `kExitUnavailable=3` 不动，`--help` / `-h` / `--version` 的优先级与退 0 不动。
2. `tools/probe.cpp` `printUsage()`（`:430` 起）：在 `--selftest` 那行后追加一行
   `  退出码: 0 成功，1 参数值不合法或探测失败，2 用法错误，3 词库或语言模型不可用\n`，
   首行 `用法: huixin-probe …` 与其余行一字不改。
3. `tools/probe.cpp` 自检：
   - `:655` 无参数、`:664` 未知模式、`:673` `--selftest` 互斥、`:693` `--prof` 作用域、
     `:702` `--weights-table` 作用域、`:712` `--global-lookup` 作用域这 6 条改成断言 `code == kExitUsage`
     （用例名里的「退 1」改「退 2」）；
   - `:683` `--data-dir 不存在退 1` 保持不动；
   - `--help` 那条（`:635-649`）补断言 `contains(outText, "退出码: ")`；
   - 新增一条用法错误断言（对应验收第 1 条点名的 `--data-dir` 缺值 / 空）：`run({"--data-dir"}, …)` 与
     `run({"--data-dir=", "--keys", "a"}, …)` 都退 `kExitUsage`，且 stderr 含 `用法: huixin-probe`；
     用例名如「`--data-dir` 缺值或空退 2」；
   - 自检总数 11 → 12，末行 `total=12 pass=12 fail=0`。
4. 给另外四个工具的 `--help`（stdout）各加一行 `退出码: …`（独占一行，行首统一 `退出码: `，
   theme 在 heredoc 里可缩进两个空格）：
   - `tools/settings.cpp` `usage()`（`:4471` 起，在 `:4536` 那行之后）：`退出码: 0 成功，1 读写失败，2 用法错误，4 找不到条目\n`；
     其余文案一字不改（`:3472/:3480` 只比首行前缀，不受影响）。
   - `tools/huixin-theme` `usage()` heredoc（`:73-86`）：在 `--selftest` 行后加
     `  退出码: 0 成功，1 读写失败，2 用法错误或名字不认识，3 主题文件缺失，4 没有备份可恢复`。
   - `tools/import.cpp` `printUsage()`（`:38`）：`退出码: 0 成功，2 用法错误或源目录不可读\n`。
   - `tools/replay.cpp` `printUsage()`（`:530`）：`退出码: 0 正常，1 审计或自检失败，2 用法错误或打不开日志/报表文件\n`。
   行首格式统一：`退出码: `（全角逗号分条，不以空格开头；theme 在 heredoc 里可缩进两个空格，
   但必须独占一行且 `grep -q '退出码: '` 能命中）。
5. `scripts/check-cli-selftest.sh`：
   - 注释 `:2` 与 `usage()` `:8` 的清单改成「`--version` / `--selftest` / `--help` / 未知参数」；
   - 缺二进制分支 `:76-81` 与不可执行分支 `:82-87` 各加一条
     `record_fail "$tool 未知参数" "缺少二进制"` / `"不可执行"`；
   - `--help` 判定 `:124-136` 加一档：`elif ! grep -q '退出码: ' "$out_file"; then record_fail "$tool --help" "帮助无退出码行"`；
   - 循环末尾（`done` 之前）加第四项「未知参数」：
     `"$bin" --no-such-flag > "$out_file" 2> "$err_file"`，要求 `rc == 2`、`[ ! -s "$out_file" ]`、
     `[ -s "$err_file" ]`；通过打 `PASS <工具名> 未知参数 (rc=2)`，失败打
     `FAIL <工具名> 未知参数 (<原因>)`（原因写 `rc=` / `stdout 非空` / `stderr 空`）；
   - 末行汇总与退出码逻辑不变（自动变 `total=32`）。
6. `VERSION`：开工时 `cat VERSION` 现读，第三位 +1（当前 `0.3.50 → 0.3.51`）。
7. 不改 `huixin-dict` / `huixin-learn-report` / `huixin-doctor` 的源码与帮助（它们已有退出码行），
   不改 `.github/workflows/`、`src/`、`data/`、`tests/`、`CMakeLists.txt`，不改其它 `scripts/` 与 `docs/`
   （除交付物里的 `docs/verification/b185.md`）。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不改任何工具的探测语义：`--keys` / `--segments` / `--cases` / `--dict-lookup` 的输出格式、候选、退出码 0/1/3 不动；
  不把 `--data-dir 不存在` 改成 2。
- 不删改 `--help` 现有文案，只追加 `退出码:` 行。
- 不执行 `fcitx5`、`fcitx5-remote`、`dpkg`、`apt`、`systemctl`；不碰 `~/.config/fcitx5/`。
- 文档、注释、提交信息里不出现代理/IDE 工具名。
- 文档里不写 `/home/<用户>/` 绝对路径：临时目录用 `$(mktemp -d)`，贴输出时把 `$HOME` 开头的路径
  改写成 `~` 或 `<临时目录>` 并注明已脱敏。

## 交付物

- `tools/probe.cpp`、`tools/settings.cpp`、`tools/huixin-theme`、`tools/import.cpp`、`tools/replay.cpp`、
  `scripts/check-cli-selftest.sh`、`VERSION` 改动。
- `docs/verification/b185.md`，必须有 `## 3. 原始输出`（PR 正文会自动摘这一节）：
  - `./scripts/build.sh` 末尾 8 行与 `rc=`；
  - 改后八工具 `--no-such-flag` 原始行：`o=$(mktemp); e=$(mktemp); ./build/<工具> --no-such-flag >$o 2>$e; echo rc=$? out=$(wc -c <$o) err=$(wc -c <$e)`
    （期望八行全 `rc=2 out=0 err>0`）；
  - 改后 `huixin-probe` 的保留路径：无参数（rc=2）、`--selftest --keys a`（rc=2）、
    `--prof c --segments ab`（rc=2）、`--data-dir <不存在> --keys a`（rc=1，stderr 含「数据目录不存在」）、
    `--weights-table <临时目录无表> --keys a`（rc=3）、`--help`（rc=0，stdout 含 `退出码: `）、`-h`（rc=0）、
    `--bogus --version`（rc=0）；
  - 八工具 `--help | grep '^ *退出码: '` 的原始行（八行都在）；
  - `huixin-probe --selftest` 末行（必须 `total=12 pass=12 fail=0`）、八工具 `--selftest` 末行；
  - `./scripts/check-cli-selftest.sh` 完整 33 行输出与 `rc=`（末行 `total=32 pass=32 fail=0`）；
  - 失败路径：`d=$(mktemp -d); ./scripts/check-cli-selftest.sh "$d" >/tmp/b185-fail.txt 2>&1; echo rc=$?; tail -1 /tmp/b185-fail.txt; grep -c '^FAIL' /tmp/b185-fail.txt`
    （期望 `rc=1`、末行 `total=32 pass=0 fail=32`、`FAIL` 32 行；跑完删掉 `$d`）；
  - 不碰真实数据：`tmp=$(mktemp -d); XDG_DATA_HOME=$tmp/d HOME=$tmp/h ./scripts/check-cli-selftest.sh >/dev/null; echo rc=$?; echo "residual=[$(ls -A "$tmp")]"`；
  - `./scripts/build.sh --deb` 汇总行与 `./scripts/check-deb.sh build/huixin-ime_<VERSION>_amd64.deb` 末尾汇总行（36/36）；
  - `git diff origin/main --stat`（只应出现上面几处改动 + 文档）。
- `## 4. 结论` 一节逐条核对验收点。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 14 轮，构建最多 3 次。第 3 次 Bash 之前写出 `docs/verification/b185.md` 骨架，
第 8 次之前改过 `tools/probe.cpp`、四个工具的 `--help` 与 `scripts/check-cli-selftest.sh`、`VERSION`。
禁止仓库外一次性脚本（夹具用 `mktemp -d` 与普通命令）。

**第 10 分钟前先建 `docs/verification/b185.md` 骨架**（节标题 + 口径写满），再动代码。交付自检只认
`docs/verification/` 本轮有改动：文档缺失时整轮判废，代码连同分支一起丢。数字边跑边填，收尾必须给真实输出，
不许只写「自动项全过」。
