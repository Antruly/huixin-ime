# 任务：huixin-replay 加 `--version` 与 `--selftest`（task-b181，Closes #915）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

closes: yes

## 背景

`huixin-settings`、`huixin-theme`、`huixin-dict`、`huixin-import`、`huixin-learn-report`、
`huixin-doctor` 六个用户态 CLI 已有 `--version` 与 `--selftest`；`huixin-replay` 只有
`--report-diff-selftest`，`--version` / `--selftest` 落到未知参数分支（issue #915）。
本单只补 `--version` 与 `--selftest`，不改回放/审计/报表语义，不改 `--report-diff-selftest`
既有 13 项输出。只改 `tools/replay.cpp`、`CMakeLists.txt`、`VERSION`，新建
`docs/verification/b181.md`。

## 已核实事实

以下均在 `origin/main f587072`（`VERSION=0.3.46`）上实测：

- 现状（stdout 字节数 / stderr 字节数 / rc）：
  - `--version` → `0 / 558 / 2`，stderr 首行 `未知参数: --version`；
  - `--selftest` → `0 / 559 / 2`，stderr 首行 `未知参数: --selftest`；
  - `--bogus` → `0 / 556 / 2`，stderr 首行 `未知参数: --bogus` 接 `用法: huixin-replay ...`；
  - `--help` → `0 / 534 / 0`，用法全部打到 **stderr**（`printUsage()` 写 `std::cerr`）；
  - `--report-diff-selftest` → 13 行 `PASS\t...`，末行 `total=13 pass=13 fail=0`，rc=0；
    输出 393 字节，`sha256=fe394cab83b7e5380e908d6b74388eeb53325088737f723aeac38c6b8368a644`；
  - `--report-diff-selftest --log x` → rc=2，stderr 首行 `--report-diff-selftest 不能和别的参数一起用`；
  - `--col full_rank` → rc=2，stderr 首行 `--col 只能和 --report-diff 一起用`；
  - `--holdout 1.5 --log x --mode full` → rc=2，stderr 首行 `--holdout 取值须在 (0,1)`；
  - `--log ~/.local/share/qingjian/records/input-log.jsonl --mode logged` → rc=0，
    stdout 三行 `commits=2892 top1=0.896 top3=0.983 mrr=0.939 avg_rank=0.181`、
    `events=2892 top1_all=0.896 top3_all=0.983 mrr_all=0.939`、`avg_rank_located=0.181`，
    stderr 一行 `skipped=49`。
- `tools/replay.cpp`（3600+ 行）：
  - `:506-514` `Options` 里 `reportDiff` / `reportDiffA` / `reportDiffB` / `reportDiffCol` /
    `hasCol` / `reportDiffSelftest`；没有 `version` / `selftest` 字段。
  - `:530-545` `printUsage()` 写死 `std::cerr`，没有 `--version` / `--selftest` 行。
  - `:3001` `int reportDiffSelftest()`：自己 `mkdtemp`（`temp_directory_path()` 下
    `huixin-replay-selftest-XXXXXX`）、自己往 `std::cout`/`std::cerr` 打 13 项与
    `total=` 行、收尾 `remove_all`；返回 0/1。
  - `:3251` `int parseArgs(int argc, char **argv, Options &options)`：未知参数在 `:3449-3451`
    打 `未知参数: <arg>` 加 `printUsage()` 退 2；`--help` 在 `:3443-3447` 打用法置
    `options.help` 退 0；`:3454-3461` 校验 `--report-diff-selftest` 互斥；`:3477-3484` 校验 `--col`。
  - `:3584` `int main(int argc, char **argv)`：先 `fcitx::Log::setLogRule("default=3")`，
    `parseArgs` → `options.help` 返 0 → `reportDiffSelftest` → `reportDiff` → 读日志回放。
- `CMakeLists.txt:134-136`：`huixin-replay` 的 `target_compile_definitions` 只有
  `HUIXIN_TYPO_DIR` 与 `HUIXIN_SOURCE_DIR`，没有 `HUIXIN_VERSION="..."`（其余六个 CLI 都有，
  例 `:152-153`）。加 `--version` 必须先补这个宏。
- 同口径参考：`tools/doctor.cpp:9-16`（`--version` 在任意位置精确匹配、打
  `<工具名> <HUIXIN_VERSION>` 退 0、优先于其它参数）、`docs/verification/b180.md`
  （`PASS\t名字` / `FAIL\t名字`，末行 `total=<n> pass=<n> fail=<n>`，临时目录 + 环境变量隔离）。

## 要做

1. `CMakeLists.txt`：`huixin-replay` 的 `target_compile_definitions`（`:134-136`）追加
   `HUIXIN_VERSION="${PROJECT_VERSION}"`，不覆盖已有两个宏。
2. `tools/replay.cpp`：
   - `printUsage()` 改成接受输出流（如 `printUsage(std::ostream &out)`），默认行为仍是写 stderr；
     用法文本末尾补两行（保持与其它工具同列宽）：
     `  --version          打版本号`、
     `  --selftest         在临时目录里跑内置自检`。
   - 把 `main()` 里「扫参数 + CLI 级分支」抽成可直调入口（建议
     `int runCli(int argc, char **argv, std::ostream &out, std::ostream &err)`）：
     - 先扫 `argv[1..]` 里精确等于 `--version` 的参数，命中即
       `out << "huixin-replay " << HUIXIN_VERSION << '\n'` 并返 0；优先于任何其它参数
       （包括非法参数，如 `--bogus --version` 也返 0），不读环境变量/配置/数据根、不写盘；
     - `--help` 退 0，用法写 `err`（与改前一样在 stderr），stdout 空；
     - `--selftest` 走自检（见下）；与任何其它参数同给时：
       stderr `--selftest 不能和别的参数一起用`，rc=2；
     - 其余参数解析与互斥校验保持现状（错误消息仍在 stderr、rc=2）；
     - 需要真正回放的分支把控制交回 `main()`，回放、审计、报表、采样代码一行不动。
   - 自检输出沿用既有口径：逐项 `PASS\t名字` / `FAIL\t名字`（失败可带 `\t细节`），
     末行 `total=<n> pass=<n> fail=<n>`；全过 0，有失败 1。自检内容：
     - 原有 13 项 report-diff 自检全跑（名字与顺序不变；把 `reportDiffSelftest()` 改成接受
       输出流与计数器的形式，`--report-diff-selftest` 的输出必须与改前逐字节相同，仍只有
       13 项、末行 `total=13 pass=13 fail=0`）；
     - 追加以下 7 项具名用例（用 `runCli` + `std::ostringstream` 在进程内断言）：
       1. `--version 输出`：stdout 恰为 `huixin-replay <VERSION>\n`，stderr 空，rc=0；
       2. `--version 优先于非法参数`：`--bogus --version` rc=0，stdout 同上；
       3. `--help 退 0`：rc=0，stdout 空，stderr 同时含 `--version` 与 `--selftest`；
       4. `未知参数退 2`：`--bogus` rc=2，stdout 空，stderr 含 `未知参数: --bogus`；
       5. `--report-diff-selftest 与 --log 互斥退 2`；
       6. `--col 单独退 2`：stderr 含 `--col 只能和 --report-diff 一起用`；
       7. `--holdout 越界退 2`：`--holdout 1.5 --log x --mode full`，stderr 含
          `--holdout 取值须在 (0,1)`。
     - 合计 `total=20 pass=20 fail=0`（追加更多用例可以，但上面 7 个名字必须在、全过、总数自洽）。
   - 自检只在 `mkdtemp` 临时目录（`TMPDIR` 下）里读写，收尾 `remove_all`；不读真实数据根，
     不建 `~/.local/share/huixin` 或 `~/.config/fcitx5`。
3. `VERSION`：开工时 `cat VERSION` 现读，第三位 +1。
4. 不改 `src/`、`data/`、`assets/`、其它 `tools/`、`scripts/`、`.github/`、其它 `docs/`。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不改回放结果、报表列、审计输出、`--report-diff` 统计规则；不改 13 项自检的名字与顺序。
- 不改 `tools/probe.cpp` 或其它探针/工具。
- 不执行 `fcitx5`、`fcitx5-remote`、`dpkg`、`apt`、`systemctl`；不碰 `~/.config/fcitx5/`。
- 文档、注释、提交信息里不出现代理/IDE 工具名。
- 文档里不写 `/home/<用户>/` 绝对路径：夹具放 `mktemp -d`，贴输出时把 `$HOME` 开头的路径
  改写成 `~` 或 `<临时目录>` 并注明已脱敏。

## 交付物

- `tools/replay.cpp`、`CMakeLists.txt` 改动、`VERSION` 第三位 +1。
- `docs/verification/b181.md`，必须有 `## 3. 原始输出`（PR 正文会自动摘这一节）：
  - `./scripts/build.sh` 末尾 8 行；
  - `./build/huixin-replay --selftest` 全文（末行 `total=20 pass=20 fail=0`）与 `rc=`；
  - `./build/huixin-replay --version` 输出与 `rc=`，以及 `--bogus --version` 的 `rc=`；
  - `./build/huixin-replay --report-diff-selftest` 全文、`rc=`、字节数与 `sha256sum`
    （与上面 393 字节 / `fe394cab83b7e5380e908d6b74388eeb53325088737f723aeac38c6b8368a644` 逐字节相同）；
  - `--help` 全文、stdout 字节数、`rc=`；`--selftest --log x`、`--bogus`、`--col full_rank`、
    `--holdout 1.5 --log x --mode full` 各一条 stderr 首行与 `rc=`；
  - 回放回归：`./build/huixin-replay --log ~/.local/share/qingjian/records/input-log.jsonl --mode logged`
    的 stdout 三行 + stderr 一行 + `rc=`（应与上面基线 `commits=2892 top1=0.896 ...` 逐项相同；
    若该日志在本轮被追加过，先在同一棵树的 `origin/main` 二进制上重取基线并在文档里注明）；
  - 不碰真实数据：`tmp=$(mktemp -d); XDG_DATA_HOME=$tmp/d HOME=$tmp/h ./build/huixin-replay --selftest >/dev/null; echo rc=$?; echo "residual=[$(ls -A "$tmp")]"` 无残留；
  - `./scripts/build.sh --deb` 汇总行与 `./scripts/check-deb.sh build/huixin-ime_<VERSION>_amd64.deb`
    末尾汇总行（36/36）。
- `## 4. 结论` 一节逐条核对验收点。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 20 轮，构建最多 3 次。第 3 次 Bash 之前写出 `docs/verification/b181.md` 骨架，
第 10 次之前改过 `tools/replay.cpp`、`CMakeLists.txt` 与 `VERSION`。
禁止仓库外一次性脚本（夹具用 `mkdtemp` 与普通命令）。

**第 10 分钟前先建 `docs/verification/b181.md` 骨架**（节标题 + 口径写满），再动代码。交付自检只认
`docs/verification/` 本轮有改动：文档缺失时整轮判废，代码连同分支一起丢。数字边跑边填，收尾必须给真实输出，
不许只写「自动项全过」。
