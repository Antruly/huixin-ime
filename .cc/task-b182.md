# 任务：huixin-probe 加 `--version` 与 `--selftest`（task-b182，Closes #918）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

closes: yes

## 背景

`huixin-settings`、`huixin-theme`、`huixin-dict`、`huixin-import`、`huixin-learn-report`、
`huixin-doctor`、`huixin-replay` 七个用户态 CLI 已有 `--version` 与 `--selftest`；同装进
`bindir` 的 `huixin-probe` 还没有，`--help` / `-h` 也把用法打到 stderr 且 rc=1（与其它工具
「stdout、rc=0」不一致）。本单只补 `--version`、`--selftest` 并统一 `--help`/`-h`，不改四个模式
的候选、切分、用例语义。只改 `tools/probe.cpp`、`CMakeLists.txt`、`VERSION`，新建
`docs/verification/b182.md`。

## 已核实事实

以下均在 `origin/main 6bf590c`（`VERSION=0.3.47`）上实测（stdout 字节数 / stderr 字节数 / rc）：

- `--version` → `0 / 597 / 1`，stderr 首行 `用法: huixin-probe --keys <串> | ...`；
- `--selftest` → `0 / 597 / 1`；
- `--help` → `0 / 597 / 1`；`-h` → `0 / 597 / 1`；
- 无参数 → `0 / 597 / 1`；`--bogus x` → `0 / 597 / 1`；`--version --bogus` → `0 / 597 / 1`；
- `--data-dir=/nonexist --keys a` → `0 / 33 / 1`，stderr `数据目录不存在: /nonexist`；
- `--data-dir= --keys a` → `0 / 597 / 1`（空值走用法）；
- `--prof c --segments ab` → `0 / 28 / 1`，stderr 首行 `--prof 只对 --keys 生效`；
- `--weights-table=/tmp/x --segments ab` → `0 / 37 / 1`，stderr 首行 `--weights-table 只对 --keys 生效`；
- `--global-lookup --segments ab` → `0 / 37 / 1`，stderr 首行 `--global-lookup 只对 --keys 生效`；
- `env -u XDG_DATA_HOME ./build/huixin-probe --keys shi` → rc=0，前 4 行：
  `0\t是\tcorrection=false\trule=-\tsource=shi`、`1\t时\tsource=shi`、`2\t使\tsource=shi`、`3\t事\tsource=shi`。
- `tools/probe.cpp`（475 行）：
  - `:27-29` 退出码 `kExitOk=0` / `kExitFail=1` / `kExitUnavailable=3`；
  - `:365-374` `usage()` 写死 `std::cerr`，没有 `--version` / `--selftest` 行；
  - `:379` `main()`：`:381` `fcitx::Log::setLogRule("default=3")`，`:387-422` 扫
    `--global-lookup` / `--weights-table` / `--data-dir` / `--prof`，`:423-432` 校验
    `args.size()==2` 与四个模式名，`:434-442` 数据目录存在性检查，`:445-450` 构造
    `PinyinCore` 并判 `available()`、`setupCorrection()`，`:453-455` `--keys` 分支，
    `:456-467` 三条「只对 --keys 生效」校验，`:468-474` 分发其余三个模式。
- `CMakeLists.txt:159-167`：`huixin-probe` 的 `target_compile_definitions`（`:163-165`）只有
  `HUIXIN_TYPO_DIR` 与 `HUIXIN_SOURCE_DIR`，没有 `HUIXIN_VERSION`（`huixin-replay` 在
  `:135-138` 已有）。
- 同口径参考：`tools/doctor.cpp:9-16`（`--version` 任意位置精确匹配、打
  `<工具名> <HUIXIN_VERSION>` 退 0、优先于其它参数）；`tools/doctor.cpp:389-426`（`Harness`：
  `PASS\t名字` / `FAIL\t名字\t细节`，末行 `total=<n> pass=<n> fail=<n>`，临时目录 + 环境变量隔离）；
  `docs/verification/b180.md` §3。

## 要做

1. `CMakeLists.txt`：`:163-165` 的 `huixin-probe` `target_compile_definitions` 追加
   `HUIXIN_VERSION="${PROJECT_VERSION}"`，不覆盖已有两个宏。
2. `tools/probe.cpp`：
   - `usage()` 改成 `void printUsage(std::ostream &out)`，文案末尾补两行（与其它工具同列宽）：
     `  --version          打版本号\n`
     `  --selftest         在临时目录里跑内置自检\n`
   - 把「扫参数 + CLI 级分支」抽成 `int runCli(int argc, char **argv, std::ostream &out, std::ostream &err, Options &opts)`：
     - 先扫 `argv[1..]` 里精确等于 `--version` 的参数，命中即
       `out << "huixin-probe " << HUIXIN_VERSION << '\n'` 返 0；优先于任何其它参数
       （含非法参数，`--bogus --version` 也返 0），不读环境变量/配置/数据根、不写盘；
     - 扫 `--help` / `-h`（任意位置，`--version` 优先）：`printUsage(out)` 返 0，err 空；
     - 扫到 `--selftest`：仅当它是唯一参数时跑自检（见下）；否则
       `err << "--selftest 不能和别的参数一起用\n"` 返 1；
     - 其余参数解析保持现状：`--global-lookup`、`--weights-table <dir>` /
       `--weights-table=<dir>`、`--data-dir <dir>` / `--data-dir=<dir>`（空值走用法）、
       `--prof <cml>`；最后必须正好两个位置参数（模式 + 值），模式
       ∈ {`--keys`, `--segments`, `--cases`, `--dict-lookup`}，否则 `printUsage(err)` 返 1；
     - 把 `--data-dir` 存在性检查（`:434-442`）和三条「只对 --keys 生效」校验（`:456-467`）
       搬进 `runCli`（在返回「要真跑」之前）；错误文案不变，仍写 `err`、rc=1。真机默认根行为
       不变；无词库环境下这三条错误从 rc=3 变 rc=1，属更早报错；
     - 需要真数据的分支把解析结果交回 `main()`；`PinyinCore core(dataDir);`、
       `core.available()`、`core.setupCorrection()` 与 `runKeys/runSegments/runCases/runDictLookup`
       一字不动。
   - 自检 `int selftest(std::ostream &out)`：
     - 输出口径同 `huixin-doctor`：逐项 `PASS\t名字` / `FAIL\t名字[\t细节]`，末行
       `total=<n> pass=<n> fail=<n>`；全过 0，有失败 1。
     - 用 `mkdtemp` 在 `TMPDIR` 下建临时根（`temp_directory_path()` /
       `huixin-probe-selftest-XXXXXX`），`HOME` / `XDG_DATA_HOME` / `XDG_CONFIG_HOME` 指到临时
       子目录，跑完还原环境并 `remove_all`；不读真实数据根，不建 `~/.local/share/huixin` 或
       `~/.config/fcitx5`。
     - 用 `runCli` + `std::ostringstream` 断言以下 11 项，名字逐字一致（数据根夹具用
       `tempRoot + "/missing-root"`）：
       1. `--version 输出`：stdout 恰为 `huixin-probe <VERSION>\n`，stderr 空，rc=0；
       2. `--version 优先于非法参数`：`--bogus --version` rc=0，stdout 同上；
       3. `--help 退 0`：rc=0，err 空，out 同时含 `--version` 与 `--selftest`；
       4. `-h 退 0`：rc=0，err 空，out 与 `--help` 相同；
       5. `无参数退 1`：无参数 rc=1，out 空，err 含 `用法: huixin-probe`；
       6. `未知模式退 1`：`--bogus x` rc=1，out 空，err 含 `用法: huixin-probe`；
       7. `--selftest 与别的参数互斥退 1`：`--selftest --keys a` rc=1，err 含
          `--selftest 不能和别的参数一起用`；
       8. `--data-dir 不存在退 1`：`--data-dir <missingRoot> --keys a` rc=1，err 含
          `数据目录不存在: <missingRoot>`；
       9. `--prof 仅对 --keys 生效退 1`：`--prof c --segments ab` rc=1，err 含
          `--prof 只对 --keys 生效`；
       10. `--weights-table 仅对 --keys 生效退 1`：`--weights-table=<临时目录>/w --segments ab`
           rc=1，err 含 `--weights-table 只对 --keys 生效`；
       11. `--global-lookup 仅对 --keys 生效退 1`：`--global-lookup --segments ab` rc=1，err 含
           `--global-lookup 只对 --keys 生效`。
     - 合计 `total=11 pass=11 fail=0`（可追加更多用例，但上面 11 个名字必须在、全过、总数自洽）。
3. `VERSION`：开工时 `cat VERSION` 现读，第三位 +1（当前 0.3.47 → 0.3.48）。
4. 不改 `src/`、`data/`、`assets/`、其它 `tools/`、`scripts/`、`.github/`、其它 `docs/`。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不改 `--keys` / `--segments` / `--cases` / `--dict-lookup` 的候选、切分、用例内容与退出码
  0/1/3 语义；不改默认数据目录与学习表。
- 不改 `tools/probe.cpp` 之外的探针/工具。
- 不执行 `fcitx5`、`fcitx5-remote`、`dpkg`、`apt`、`systemctl`；不碰 `~/.config/fcitx5/`。
- 文档、注释、提交信息里不出现代理/IDE 工具名。
- 文档里不写 `/home/<用户>/` 绝对路径：夹具放 `mktemp -d`，贴输出时把 `$HOME` 开头的路径
  改写成 `~` 或 `<临时目录>` 并注明已脱敏。

## 交付物

- `tools/probe.cpp`、`CMakeLists.txt` 改动、`VERSION` 第三位 +1。
- `docs/verification/b182.md`，必须有 `## 3. 原始输出`（PR 正文会自动摘这一节）：
  - `./scripts/build.sh` 末尾 8 行；
  - `./build/huixin-probe --selftest` 全文（末行 `total=11 pass=11 fail=0`）与 `rc=`；
  - `./build/huixin-probe --version` 输出与 `rc=`，以及 `--bogus --version` 的 `rc=`；
  - `./build/huixin-probe --help` 全文、stdout/stderr 字节数与 `rc=`；`-h` 的 stdout 字节数与 `rc=`；
  - 错误路径各一条 stderr 首行与 `rc=`：`--selftest --keys a`、`--bogus x`、
    `--data-dir=<缺少目录> --keys a`、`--prof c --segments ab`、
    `--weights-table=/tmp/x --segments ab`、`--global-lookup --segments ab`；
  - 回归：`env -u XDG_DATA_HOME ./build/huixin-probe --keys shi` 前 4 行 + `rc=`（应为
    `0 是 / 1 时 / 2 使 / 3 事`，`source=shi`；若学习表被外部改动，先在同树重取基线并在文档里注明）；
  - 不碰真实数据：`tmp=$(mktemp -d); XDG_DATA_HOME=$tmp/d HOME=$tmp/h ./build/huixin-probe --selftest >/dev/null; echo rc=$?; echo "residual=[$(ls -A "$tmp")]"`，
    且 `ls -A "$tmp/h"` 下没有 `huixin` 目录；
  - `./scripts/build.sh --deb` 汇总行与 `./scripts/check-deb.sh build/huixin-ime_<VERSION>_amd64.deb`
    末尾汇总行（36/36）。
- `## 4. 结论` 一节逐条核对验收点。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 16 轮，构建最多 3 次。第 3 次 Bash 之前写出 `docs/verification/b182.md` 骨架，
第 8 次之前改过 `tools/probe.cpp`、`CMakeLists.txt` 与 `VERSION`。
禁止仓库外一次性脚本（夹具用 `mkdtemp` 与普通命令）。

**第 10 分钟前先建 `docs/verification/b182.md` 骨架**（节标题 + 口径写满），再动代码。交付自检只认
`docs/verification/` 本轮有改动：文档缺失时整轮判废，代码连同分支一起丢。数字边跑边填，收尾必须给真实输出，
不许只写「自动项全过」。
