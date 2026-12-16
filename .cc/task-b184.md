# 任务：用户态 CLI `--help` 统一走 stdout + 冒烟脚本扩到 24 项（task-b184，Closes #924）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

closes: yes

## 背景

b173–b183 把八个用户态 CLI 的 `--version` / `--selftest` 与冒烟脚本补齐了，但 `--help` / `-h`
的输出流还有两个掉队的：`huixin-import` 与 `huixin-replay` 把用法打到 stderr（stdout 0 字节），
其余六个都在 stdout。b183 的 `scripts/check-cli-selftest.sh` 也只验了两项，没覆盖 `--help`。
本单只改这两个工具的 `--help` 流与相应自检断言，并把冒烟脚本从 16 项扩到 24 项。

## 已核实事实

以下均在 `origin/main 422f181`（`VERSION=0.3.49`，本机 `./scripts/build.sh` 已通过）上实测，
隔离环境 `XDG_DATA_HOME` / `XDG_CONFIG_HOME` 指向 `mktemp -d`：

- 八个工具 `--help` 当前实测（rc=0，stdout / stderr 字节数）：
  - `huixin-settings`：out=3991 err=0（已有，不动）
  - `huixin-theme`：out=683 err=0（不动）
  - `huixin-dict`：out=816 err=0（不动）
  - `huixin-import`：**out=0 err=292**
  - `huixin-learn-report`：out=1100 err=0（不动）
  - `huixin-doctor`：out=618 err=0（不动）
  - `huixin-replay`：**out=0 err=623**
  - `huixin-probe`：out=686 err=0（不动）
  - `-h` 与 `--help` 在上表八个工具上走同一分支，字节数相同。
- `tools/import.cpp`（509 行）：
  - `:38` `void printUsage(std::ostream &out)`，文案首行 `用法: huixin-import --from <dir> [--to <root>] [--data-dir <dir>] [--replace] [--json]`，含 `--version` / `--selftest` 两行；
  - `:86-88` `} else if (arg == "--help" || arg == "-h") { printUsage(err); return kExitOk; }`；
  - 错误路径仍在 `err`：`:59` `:66` `:73` `:79` `:91` `:96`（退出码 `kExitUsage=2`，末段缺 `--from` 退 2）；
  - 自检 `:252` `Harness harness;`，第一个用例 `:264-272` 是「缺 --from 退 2」（`out.empty() && contains(err, "用法: huixin-import")`），目前**没有** `--help` 用例；实测 `--selftest` 末行 `total=7 pass=7 fail=0`。
- `tools/replay.cpp`（3823 行）：
  - `:530` `void printUsage(std::ostream &out = std::cerr)`，文案首行 `用法: huixin-replay --log <path> …`，含 `--version` / `--selftest` 两行；
  - `:3466-3468` `} else if (arg == "--help" || arg == "-h") { printUsage(err); return kExitOk; }`；
  - 自检 `:3692-3696`：`invoke({"--help"})` 现在断言 `r.status == 0 && r.out.empty() && r.err.find("--version") != npos && r.err.find("--selftest") != npos`；实测 `--selftest` 末行 `total=20 pass=20 fail=0`。
- `grep -rn "用法" tests/` 无输出：没有别的测试锁 `--help` 在 stderr。
- `scripts/check-cli-selftest.sh`（128 行）：
  - 注释 `:2` 与 `usage()` `:8` 写的是「`--version` 与 `--selftest`」；
  - `:73-121` 每个工具两项（`--version` `:88-100`、`--selftest` `:103-120`）；
  - 缺二进制 `:76-80` 与不可执行 `:81-85` 各只记 2 条 FAIL；
  - 实测 `./scripts/check-cli-selftest.sh` 输出 17 行，末行 `total=16 pass=16 fail=0`，rc=0。
- 200 轮/45 分钟窗口的节奏见 `.cc/TEMPLATE.md`；`docs/verification/` 已有 198 份，`docs` 路径脱敏检查会拦 `/home/<用户>/.xxx` 绝对路径。

## 要做

1. `tools/import.cpp`：把 `--help` / `-h` 分支（`:86-88`）改成 `printUsage(out); return kExitOk;`。
   错误分支（`:59` `:66` `:73` `:79` `:91` `:96`）保持 `printUsage(err)` 与退出码不变；用法文案一字不改。
2. `tools/import.cpp` 自检：新增一条 `--help 走 stdout 退 0` 用例（放在 `:264` 缺 `--from` 用例之前或之后皆可）：
   `runArgs({"huixin-import", "--help"}, out, err)` 要求 `code == kExitOk`、
   `out.str().find("用法: huixin-import") != std::string::npos`、`err.str().empty()`。
   自检总数随之 `7 → 8`，末行应为 `total=8 pass=8 fail=0`。
3. `tools/replay.cpp`：把 `--help` / `-h` 分支（`:3466-3468`）改成 `printUsage(std::cout); return kExitOk;`。
   所有错误路径仍写 `err`（可保留 `:530` 的默认参数，也可显式给 `err`），用法文案一字不改。
4. `tools/replay.cpp` 自检（`:3692-3696`）：断言改成
   `r.status == 0 && !r.out.empty() && r.out.find("--version") != npos && r.out.find("--selftest") != npos && r.err.empty()`；
   用例名 `--help 退 0` 不变，总数仍为 20。
5. `scripts/check-cli-selftest.sh`：
   - 注释 `:2` 与 `usage()` `:8` 改成「`--version` / `--selftest` / `--help`」；
   - 缺二进制（`:76-80`）与不可执行（`:81-85`）两处各补一条 `record_fail "$tool --help" "缺少二进制"` / `"不可执行"`；
   - 工具循环里加第三项 `--help`：`"$bin" --help > "$out_file" 2> "$err_file"` 后要求
     `rc == 0`、`grep -q '^用法: ' "$out_file"`、`[ ! -s "$err_file" ]`；通过打
     `PASS <工具名> --help (<stdout 首行>)`，失败打 `FAIL <工具名> --help (<原因>)`（原因写 `rc=` / `stdout 无用法` / `stderr 非空`）；
   - 末行汇总不变（自动变 `total=24`），失败退出码逻辑不变。
6. `VERSION`：开工时 `cat VERSION` 现读，第三位 +1（当前 `0.3.49 → 0.3.50`）。
7. 不改这六个工具（`settings/theme/dict/learn-report/doctor/probe`）的源码、不改 `.github/workflows/`、
   不改其它 `scripts/`、`docs/`、`src/`、`data/`、`CMakeLists.txt`。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不改任何工具的用法文案内容、`--version` / `--selftest` 输出与行为；不新增/删除工具。
- 不把错误路径的用法改成 stdout（错误仍走 stderr、rc=2）。
- 不执行 `fcitx5`、`fcitx5-remote`、`dpkg`、`apt`、`systemctl`；不碰 `~/.config/fcitx5/`。
- 文档、注释、提交信息里不出现代理/IDE 工具名。
- 文档里不写 `/home/<用户>/` 绝对路径：临时目录用 `$(mktemp -d)`，贴输出时把 `$HOME` 开头的路径
  改写成 `~` 或 `<临时目录>` 并注明已脱敏。

## 交付物

- `tools/import.cpp`、`tools/replay.cpp`、`scripts/check-cli-selftest.sh`、`VERSION` 四处改动。
- `docs/verification/b184.md`，必须有 `## 3. 原始输出`（PR 正文会自动摘这一节）：
  - `./scripts/build.sh` 末尾 8 行与 `rc=`；
  - 改后 `--help` 流实测：对八个工具逐个 `o=$(mktemp); e=$(mktemp); ./build/<工具> --help >$o 2>$e; echo rc=$? out=$(wc -c <$o) err=$(wc -c <$e); head -1 $o`
    的原始行（期望 import 与 replay 也是 `out>0 err=0`、首行 `用法: huixin-…`）；
  - `-h` 在 import / replay 上的 rc、`out=`、`err=` 与首行；
  - 错误路径仍在 stderr：`./build/huixin-import >/tmp/o 2>/tmp/e; echo rc=$? out=$(wc -c </tmp/o) err=$(wc -c </tmp/e)`（期望 rc=2、out=0）；
    `./build/huixin-replay --bogus >/tmp/o 2>/tmp/e; echo rc=$? out=$(wc -c </tmp/o); grep -c '未知参数' /tmp/e`（期望 rc=2、out=0、stderr 有「未知参数」）；
  - `huixin-import --selftest` 末行（`total=8 pass=8 fail=0`）与 `huixin-replay --selftest` 末行（`total=20 pass=20 fail=0`）；
  - `./scripts/check-cli-selftest.sh` 完整 25 行输出与 `rc=`（8 项 `--version`、8 项 `--selftest`、8 项 `--help`，
    末行 `total=24 pass=24 fail=0`）；
  - 失败路径：`d=$(mktemp -d); ./scripts/check-cli-selftest.sh "$d" >/tmp/b184-fail.txt 2>&1; echo rc=$?; tail -1 /tmp/b184-fail.txt; grep -c '^FAIL' /tmp/b184-fail.txt`
    （期望 `rc=1`、末行 `total=24 pass=0 fail=24`、`FAIL` 24 行；跑完删掉 `$d`）；
  - 用法路径：`./scripts/check-cli-selftest.sh --help` 首行与 rc；`./scripts/check-cli-selftest.sh a b` 的 rc 与 stderr 首行（期望 rc=2）；
  - 不碰真实数据：`tmp=$(mktemp -d); XDG_DATA_HOME=$tmp/d HOME=$tmp/h ./scripts/check-cli-selftest.sh >/dev/null; echo rc=$?; echo "residual=[$(ls -A "$tmp")]"`（期望 `rc=0`、`residual=[]`）；
  - `./scripts/build.sh --deb` 汇总行与 `./scripts/check-deb.sh build/huixin-ime_<VERSION>_amd64.deb` 末尾汇总行（36/36）；
  - `git diff origin/main --stat`（只应出现四处改动 + 文档）。
- `## 4. 结论` 一节逐条核对验收点。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 14 轮，构建最多 3 次。第 3 次 Bash 之前写出 `docs/verification/b184.md` 骨架，
第 8 次之前改过 `tools/import.cpp`、`tools/replay.cpp`、`scripts/check-cli-selftest.sh` 与 `VERSION`。
禁止仓库外一次性脚本（夹具用 `mktemp -d` 与普通命令）。

**第 10 分钟前先建 `docs/verification/b184.md` 骨架**（节标题 + 口径写满），再动代码。交付自检只认
`docs/verification/` 本轮有改动：文档缺失时整轮判废，代码连同分支一起丢。数字边跑边填，收尾必须给真实输出，
不许只写「自动项全过」。
