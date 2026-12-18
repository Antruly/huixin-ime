# 任务：b251——huixin-settings learn doctor --quiet：文本省略四档明细行，保留计数与 fixed=（task-b251，Closes #1137）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

## 背景

`huixin-settings learn doctor` 文本输出先打四档计数（`conflict=`/`truncated=`/`mixed=`/`bad=`），再按档逐条打 `pattern\ttarget\tw\tsource` 明细行，`--fix` 后追加 `fixed=<n>`。脚本只要四档计数时得自己过滤明细行。本单给 `learn doctor` 补 `--quiet`：默认文本省略各档明细行，只保留 `conflict=<n>`、`truncated=<n>`、`mixed=<n>`、`bad=<n>` 四行；带 `--fix` 时按现行行为再追加 `fixed=<n>`；`--json` 加不加 `--quiet` 逐字节相同；`--limit N` 仍接受（quiet 只压明细行，不改计数）；`--quiet` 只认精确字面量、可重复、顺序不限；非 `--fix` 只读不写盘，退出码与错误信息不变。其它子命令不加 `--quiet`。

## 已核实事实

- `origin/main` = `d8f681f`（b250 已合，`VERSION=0.3.116`；`./build/huixin-settings --selftest` 末行为 `total=72 pass=72 fail=0`）。开工先 `cat VERSION` 现读，在其基础上第三位 +1（现为 `0.3.117`）；再跑 `./build/huixin-settings --selftest | tail -1` 现读 total，本单新增 3 条后总数 = 现读值 + 3（现为 75）。
- `tools/settings.cpp`（`origin/main`，动手前按符号名/文案 grep 复核）：
  - `int learnDoctor(const std::string &root, bool fix, long limit, std::ostream &out, std::ostream &err, bool json = false)` 在第 1467–1629 行：`json` 分支从第 1537 行起（第 1537–1587 行），返回前不动；文本分支第 1591–1627 行：`printBucket` lambda 在第 1591–1604 行先打 `name=<count>\n` 再打每行 `pattern\ttarget\t%.4f\tsource\n`（每档最多 `limit` 行），第 1606–1608 行依次调 `printBucket("conflict"/"truncated"/"mixed", …)`，第 1609 行打 `bad=<n>\n`；`--fix` 块第 1611–1626 行，成功时第 1625 行打 `fixed=<n>\n`。
  - `learnDoctor` 现有调用点分布在断言 40（第 3118–3177 行，`learnDoctor(root, false, 10, out, err)` 等）、断言 48（第 3630–3708 行，含 `json=true` 调用）与 `main` 的 `doctor` 解析块第 2098 行；新参数必须有默认值 `false`，既有调用不变。
  - `main()` 的 `doctor` 解析块第 2060–2098 行：默认 `fix=false`、`json=false`、`limit=10`；循环只认 `--fix`、`--json`、`--limit <值>`/`--limit=<值>`，其余走 `未知参数: <arg>\n` + `usage(std::cerr)` 退 2、stdout 零字节；`--limit` 只认正整数（`--limit 只认正整数: <值>\n` 退 2）；`return learnDoctor(root, fix, limit, std::cout, std::cerr, json);` 在第 2098 行。
  - `usage()`：`  learn doctor [--fix] [--limit N] [--json]\n` 在第 5109 行；说明行 `learn doctor --json 输出单行 JSON，含 conflict、truncated、mixed、bad 计数，rows（bucket、pattern、target、w、source）与 fixed；\n` 在第 5129 行。
  - `selftest()` 断言总数现为 72；断言 40「learn doctor 四档与 --fix」在第 3118–3177 行（夹具 `home + "/learn-doctor"`：`pian` 冲突、`chang` 9 条（超过上限 8 条）触发截断、`jian` 混合抑制、`broken\trow` 坏行；非 quiet 文本恰为 `conflict=1\npian\t便\t0.4800\tselect\ntruncated=1\nchang\t肠\t0.1300\tselect\nmixed=1\njian\t件\t0.3000\tsuppress\nbad=1\n`；`--fix` 后 `fixed=3`）；断言 48「learn doctor --json」在第 3630–3708 行；`std::filesystem::remove_all(home, ec);` 在第 5081 行；新断言追加在它之前，作新块 `// 61.` 起；既有 72 条断言不动。
- 现有 `./build/huixin-settings learn doctor --quiet` 把 `--quiet` 当未知参数：退 2、stdout 零字节、stderr 首行 `未知参数: --quiet`。
- `scripts/check-cli-selftest.sh` 当前末行 `total=36 pass=36 fail=0`，`check-deb.sh` 末行 `total=39 pass=39 fail=0`。

## 要做

1. `usage()` 把第 5109 行改成 `  learn doctor [--fix] [--limit N] [--quiet] [--json]\n`，并在第 5129 行之后相邻加一行：`learn doctor --quiet 文本省略四档明细行，只保留 conflict/truncated/mixed/bad 计数；\n`；其它行文案与顺序不动。
2. `learnDoctor()` 签名末尾加 `bool quiet = false`（保留默认值，其它调用不变）。`json` 分支不动。默认文本分支：`quiet` 为真时 `printBucket` 只打 `name=<count>\n`、不打每行 `pattern\ttarget\tw\tsource` 明细行，四档顺序与计数口径不变，第 1609 行 `bad=<n>\n` 照打，`--fix` 时照旧追加 `fixed=<n>\n`；`quiet` 为假时输出与现在逐字节相同；非 `--fix` 只读不写盘。
3. `doctor` 解析块（第 2060 行）加 `bool quiet = false;`，在 `--json` 分支后加 `if (arg == "--quiet") { quiet = true; continue; }`——只有 `--quiet` 精确字面量认；`--quiet=1` 落入 `未知参数: ` 退 2、stdout 零字节；重复幂等；与 `--fix`/`--limit` 顺序不限（`--limit 1 --quiet` 与 `--quiet --limit 1` 等价）；与 `--json` 顺序不限。返回处传 `quiet`：`learnDoctor(root, fix, limit, std::cout, std::cerr, json, quiet)`。
4. `selftest()` 在现读基数上 +3 条（现为 72 → 75），新块 `// 61.` 追加在 `std::filesystem::remove_all(home, ec);`（第 5081 行）之前：
   - 夹具：照断言 40/48 的写法建 `const std::string root = home + "/learn-doctor-quiet";`，写入同样 14 行 `learning/weights.tsv`（`pian` 冲突、`chang` 截断、`jian` 混合抑制、`broken\trow` 坏行）；记下 `weights.tsv` 读前内容。
   - ① `learnDoctor(root, false, 10, out, err, false, true)` 退 0、`err` 为空、输出恰为 `"conflict=1\ntruncated=1\nmixed=1\nbad=1\n"`、不含 `pian\t便` 与 `select`；同参数不带 quiet（`learnDoctor(root, false, 10, textOut, err)`）仍含 `pian\t便\t0.4800\tselect` 明细行；只读，`weights.tsv` 读后与读前相同。
   - ② `learnDoctor(root, true, 10, out2, err, false, true)` 退 0、输出恰为 `"conflict=1\ntruncated=1\nmixed=1\nbad=1\nfixed=3\n"`；复测 `learnDoctor(root, false, 10, out3, err, false, true)` 输出 `"conflict=0\ntruncated=0\nmixed=0\nbad=0\n"`。
   - ③ JSON 与参数面：在另一个干净夹具根 `home + "/learn-doctor-quiet-cli"`（同 14 行内容）上，`learnDoctor(root2, false, 10, jsonQuietOut, err, true, true)` 与 `learnDoctor(root2, false, 10, jsonOut, err, true)` 逐字节相同；写一个 `invoke` lambda（照断言 60 的写法：`argvStorage` 前缀 `{"huixin-settings", "learn"}`，临时替换 `std::cout`/`std::cerr` rdbuf 调 `main()`）——`invoke({"doctor", "--data-dir", root2, "--quiet"})` 退 0、输出 `conflict=1\ntruncated=1\nmixed=1\nbad=1\n`、stderr 空；`invoke({"doctor", "--data-dir", root2, "--limit", "1", "--quiet"})` 与 `invoke({"doctor", "--data-dir", root2, "--quiet", "--limit", "1"})` 相同；`invoke({"doctor", "--data-dir", root2, "--quiet", "--quiet"})` 幂等；`invoke({"doctor", "--data-dir", root2, "--json", "--quiet"})` 与 `invoke({"doctor", "--data-dir", root2, "--json"})` 逐字节相同；`invoke({"doctor", "--data-dir", root2, "--quiet=1"})` 退 2、stdout 零字节、stderr 以 `未知参数: --quiet=1\n` 开头；不带 quiet 的 `invoke({"doctor", "--data-dir", root2, "--limit", "1"})` 仍含明细行；在独立夹具根 `home + "/learn-doctor-quiet-fix"` 上 `invoke({"doctor", "--data-dir", fixRoot, "--fix", "--quiet"})` 退 0 且输出含 `fixed=3\n`。既有 72 条断言全部保持 PASS。
5. `VERSION` 第三位 +1（开工 `cat VERSION` 现读后 +1；现为 `0.3.116` → `0.3.117`）。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不改 `tools/settings.cpp`、`VERSION`、`docs/verification/b251.md` 之外的文件；不改 `--json` 输出字段；不改 `--limit` 只认正整数的校验与错误文案；不改其它子命令的文案与行为；不改 `--help` 其它行文案；不改退出码语义（除 quiet 文本路径）。
- 不新增外部依赖（只用标准库与现有辅助函数）。
- 文档、注释、提交信息里不出现代理/IDE 工具名；`docs/verification/b251.md` 里不写家目录点目录绝对路径（CI lint 会查），原始输出里的临时目录路径脱敏成 `<tmp>` 或 `$XDG_CONFIG_HOME`。
- 交付的 `--selftest` 里不得再出现把新增断言堆进大函数导致 GCC 13 -O3 编译爆炸的写法：新块用独立小 lambda / 局部变量，`g++-13 -O3 -c tools/settings.cpp` 不应比 origin/main 慢一倍以上。

## 交付物

- `tools/settings.cpp` 的 `learnDoctor()` `quiet` 参数、`usage()` 两行、`doctor` 的 `--quiet` 分支与 3 条新 `--selftest` 断言（总数 = 开工现读 total + 3，现为 75）。
- `VERSION` 第三位 +1（现为 `0.3.116` → `0.3.117`）。
- `docs/verification/b251.md`，必须有 `## 3. 原始输出`（PR 正文自动摘这一节）：
  - `git diff origin/main --stat`（只应含 `VERSION`、`tools/settings.cpp`、`docs/verification/b251.md`）；
  - `cat VERSION` 与 `./build/huixin-settings --version` 两处一致；
  - `./scripts/build.sh` 末尾 8 行（退出码 0）；
  - `./build/huixin-settings --selftest` 末四条 PASS 行与末行 `total=<基数+3> pass=<基数+3> fail=0`；
  - `./build/huixin-settings --help` 的完整输出（含改后的 `learn doctor [--fix] [--limit N] [--quiet] [--json]` 行与 `learn doctor --quiet 文本省略四档明细行，只保留 conflict/truncated/mixed/bad 计数；` 行）；
  - 真 CLI 演示：造一份含 `learning/weights.tsv`（同断言 40 的 14 行）的数据根，跑 `doctor`、`doctor --quiet`、`doctor --quiet --quiet`、`doctor --limit 1 --quiet`、`doctor --quiet --limit 1`、`doctor --json` 与 `doctor --json --quiet`、`doctor --quiet=1`、不带 quiet 的 `doctor --limit 1`，各贴原文与退出码；再在另一份同内容根上跑 `doctor --fix --quiet`（贴含 `fixed=3` 的输出），随后 `doctor --quiet` 贴四档归零；标出 `--quiet` 只有四行计数、`--quiet=1` 的 stdout `wc -c` 为 0；
  - `./scripts/build.sh --deb` 出 `build/huixin-ime_<新版本>_amd64.deb`，`bash scripts/check-deb.sh build/huixin-ime_<新版本>_amd64.deb` 末行 `total=39 pass=39 fail=0`；
  - `bash scripts/check-cli-selftest.sh` 末行 `total=36 pass=36 fail=0`，以及其中 `PASS huixin-settings --selftest (total=<基数+3> pass=<基数+3> fail=0)` 与 `PASS huixin-settings --version (huixin-settings <新版本>)` 两行；
  - `git diff --check` 无输出。
- `## 4. 结论` 一节逐条核对上面 1–5 与 #1137 验收条目，写清每条对应 §3 哪段输出。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 25 轮，构建最多 4 次。**第 3 次 Bash 之前先建 `docs/verification/b251.md` 骨架**（节标题 + 口径写满），第 8 次之前必须改过 `tools/settings.cpp`。交付自检只认 `docs/verification/` 本轮有改动：文档缺失时整轮判废，代码连同分支一起丢。数字边跑边填，收尾必须给真实输出，不许只写「自动项全过」。
