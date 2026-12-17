# 任务：huixin-sync diff --json——单行 JSON 输出六项计数（task-b204，Closes #986）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

## 背景

`status`、`backups`、`prune`、`restore` 都已补 `--json` 单行输出，`diff` 仍只打一行 `weights_added=… weights_changed=… weights_same=… weights_bad=… userdict_added=… typos_added=…`。脚本拿六项计数只能切字符串。本单给 `diff` 补 `--json`；不带开关时输出逐字节不变。

## 已核实事实

均在 `origin/main b09d74e`（`VERSION=0.3.69`，`tools/sync.cpp` 共 3334 行）上确认：

- `usage()` 的 diff 两行在 `:62-:63`：`  diff <导出文件> --code <6位> [--data-dir <根>] [--list]\n` 与 `                             验配对码后预览会新增/变化多少条，只读不写盘；--list 逐条列出明细\n`。
- `runDiff(const std::string &file, const std::string &code, const std::string &dataDir, bool hasDataDir, bool list, std::ostream &out, std::ostream &err)` 在 `:1006-:1008`，函数体到 `:1131`。
  - 非 6 位码 → `usage(err)` 退 `kExitUsage`；`loadExport` 的 IoError → 退 `kExitFail`，BadHeader → 退 `kExitUsage`；`digest.code != code` → `err << "配对码不匹配"` 退 `kExitMismatch`；`resolveRoot` 空 → 退 `kExitFail`。
  - 六项计数是 `weightsAdded`、`weightsChanged`、`weightsSame`、`weightsBad`、`userdictAdded`、`typosAdded`；bundle 时 `countSegmentAdded` 出错退 `kExitFail`。
  - 末段 `:1116-:1120`：`out << "weights_added=" << weightsAdded << " weights_changed=" << weightsChanged << " weights_same=" << weightsSame << " weights_bad=" << weightsBad << " userdict_added=" << userdictAdded << " typos_added=" << typosAdded << '\n';`；随后 `:1121-:1130` 是 `if (list)` 的逐条明细，`:1131` `return kExitOk;`。
- `main()` 的 `diff` 分派在 `:3125-:3173`：`--list` 分支在 `:3155`（`list = true;`），`:3172-:3173` 是 `return runDiff(file, code, dataDir, haveDataDir, list, std::cout, std::cerr);`。
- 现有 `runDiff` 调用点 9 处（全在 `selftest()`）：`:1813`、`:1846`、`:1860`、`:1869`、`:1908`、`:1910`、`:1958`、`:1975`、`:2001`。
- `selftest()` 现有 **44** 条断言（`harness.check(` 共 44 处），末行 `total=44 pass=44 fail=0`；断言 44 块在 `:2921` 收 `}`，之后 `:2923` 是 `std::filesystem::remove_all(work, ec);`。新断言追加在 `:2923` 之前。
- 夹具：`selftest()` 开头已写 `exportFile = work + "/weights-export.txt"`，正文为 `std::string(kWeightsHeader) + "\n" + fixtureBody`；`fixtureBody` 是两条合法权重行（`nihao\t你好…`、`shijie\t世界…`）加一行 `broken-line`。`runCode(file, out, err)` 成功首行前缀 `code=`，6 位码取 `codeLine.substr(5, 6)`（断言 13 就是这么取的）。
- `docs/verification/b203.md` 记录：`./build/huixin-sync --selftest` 末行 `total=44 pass=44 fail=0`；`scripts/check-cli-selftest.sh` 整份 `total=36 pass=36 fail=0`；`scripts/check-deb.sh` 末行 `total=39 pass=39 fail=0`。
- 新增断言后 sync 自检总数应为 44 → 46，`check-cli-selftest.sh` 的整份计数仍是 36，`check-deb.sh` 仍是 39。
- 仓库惯例每个进 main 的 PR 第三位 +1（开工时 `cat VERSION` 现读，本轮为 `0.3.69` → `0.3.70`）。

## 要做

1. `usage()`：把 `:62` 改成 `  diff <导出文件> --code <6位> [--json] [--data-dir <根>] [--list]\n`，`:63` 描述行末尾补 `；--json 输出单行 JSON`，其余行与退出码行原样不动。
2. `runDiff` 加 `bool json` 形参，放在 `list` 之后、`out` 之前：
   `int runDiff(const std::string &file, const std::string &code, const std::string &dataDir, bool hasDataDir, bool list, bool json, std::ostream &out, std::ostream &err)`。
   - `json == false`：输出与退出码与现在逐字节相同（含 `if (list)` 明细），退出码不变。
   - `json == true`：成功时只在最后打一行 `{"weights_added":<weightsAdded>,"weights_changed":<weightsChanged>,"weights_same":<weightsSame>,"weights_bad":<weightsBad>,"userdict_added":<userdictAdded>,"typos_added":<typosAdded>}` 加 `\n`，字段顺序固定照此。此时不进 `list` 明细分支（`json` 与 `list` 互斥由 `main()` 拦，函数内以 `json` 分支优先即可，`json == true` 时不要打明细行）。
   - 所有失败分支（非 6 位码、读写失败、头行不对、配对码不匹配、`resolveRoot` 空、`countSegmentAdded` 失败）保持原样：错误写 `err`、stdout 零字节（失败前不输出半截 JSON）、退出码不变。
3. `main()` 的 `diff` 分派（`:3125-:3173`）：加 `bool json = false;`，循环里认 `arg == "--json"` 置真（任意位置、重复出现照常接受）；解析结束后若 `json && list` → `usage(std::cerr)` 退 `kExitUsage`、stdout 零字节；其余分支与校验照旧，其他任何参数（含 `--json=1`）仍 `usage(std::cerr)` 退 `kExitUsage`。最后调用 `runDiff(file, code, dataDir, haveDataDir, list, json, std::cout, std::cerr)`。别的子命令分派一律不动。
4. `selftest()`：
   - 现有 9 个 `runDiff` 调用点（`:1813`、`:1846`、`:1860`、`:1869`、`:1908`、`:1910`、`:1958`、`:1975`、`:2001`）在 `list` 实参之后各补一个 `false`，断言名与期望文本一字不改。
   - 在断言 44 的块之后、`:2923` `std::filesystem::remove_all(work, ec);` 之前追加 2 条断言（总数 44 → 46，末行应为 `total=46 pass=46 fail=0`）：
     - 第 45 条 `diff json 列出六项计数`：新根 `diffJsonRoot = work + "/diff-json-root"`；用现成 `exportFile` 取码（`runCode(exportFile, codeOut, codeErr)`，6 位码取 `codeLine.substr(5, 6)`；取不到用 `"000000"`）；调 `runDiff(exportFile, diffJsonCode, diffJsonRoot, true, false, true, out, err)`；断言 `rc == kExitOk`、`err` 为空、`out == "{\"weights_added\":2,\"weights_changed\":0,\"weights_same\":0,\"weights_bad\":1,\"userdict_added\":0,\"typos_added\":0}\n"`、且 `diffJsonRoot` 仍不存在（零写入，`std::filesystem::exists(diffJsonRoot, existsEc)` 为假）。detail 贴 rc/out/err/rootExists。
     - 第 46 条 `diff json 错码零字节`：取 `diffJsonCode`，算 `wrongCode = diffJsonCode == "000000" ? "000001" : "000000"`；调 `runDiff(exportFile, wrongCode, diffJsonRoot, true, false, true, badOut, badErr)`；断言 `rc == kExitMismatch`、`badOut` 为空、`badErr` 含 `配对码不匹配`。detail 贴 rc/badOut/badErr。整个块只建自己的根，不改已有断言的期望文本，不改 `Harness`。
5. `VERSION`：开工时 `cat VERSION` 现读，第三位 +1（本轮为 `0.3.70`）。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不改 `tools/sync.cpp`、`VERSION`、`docs/verification/b204.md` 以外的文件（夹具一律在 `work` 临时目录里现场写）。
- 不改不带 `--json` 时 `diff` 的任何输出字节与退出码；不改其他子命令（`pull` / `unbundle` / `pack` / `bundle` / `backups` / `restore` / `prune` / `status` / `code`）的输出格式、参数与退出码；不加网络调用；不加时间戳/随机数。
- 文档、注释、提交信息里不出现代理/IDE 工具名；docs 里不出现家目录点目录绝对路径。

## 交付物

1. `tools/sync.cpp`：`usage()` 两行、`runDiff` 的 `json` 分支、`main()` 的 `diff` 分派（含 `--json` 与 `--list` 互斥）、9 个既有调用点补参、2 条新断言。
2. `VERSION` 第三位 +1（`0.3.70`）。
3. 新建 `docs/verification/b204.md`，五节：`## 1. 改动范围`、`## 2. 检查项与口径`、`## 3. 原始输出`、`## 4. 结论`、`## 5. 未覆盖项`。
   `## 3. 原始输出` 必须贴真实命令与原始输出：
   - `git diff origin/main --stat`（只应含 `tools/sync.cpp`、`VERSION`、`docs/verification/b204.md`）；
   - `./scripts/build.sh` 末尾 8 行（退出码 0）；
   - `./build/huixin-sync --selftest` 完整输出（逐条 PASS 行原样，末行 `total=46 pass=46 fail=0`）；
   - `./build/huixin-sync --help` 完整输出（含新的 `diff <导出文件> --code <6位> [--json]` 两行）；
   - 真 CLI 演示（`mktemp -d` 造导出文件：`# huixin-weights v1` 头 + 两条合法权重行 + 一行 `broken-line`；用 `code` 取 6 位码）：
     - `diff <文件> --code <码> --data-dir <空根>` 贴 `weights_added=2 weights_changed=0 weights_same=0 weights_bad=1 userdict_added=0 typos_added=0` 与退出码 0；
     - `diff <文件> --code <码> --json --data-dir <空根>` 贴 `{"weights_added":2,"weights_changed":0,"weights_same":0,"weights_bad":1,"userdict_added":0,"typos_added":0}` 与退出码 0，并贴该根前后 `find`/`ls` 结果证明零写入；
     - `diff <文件> --code <码> --json --list --data-dir <空根>` 贴退出码 2、stdout 0 字节；
     - `diff <文件> --code <错码> --json --data-dir <空根>` 贴退出码 3、stdout 0 字节、stderr `配对码不匹配`；
     - `diff <文件> --code 12345 --json --data-dir <空根>` 贴退出码 2、stdout 0 字节；
     - `diff <文件> --code <码> --json=1 --data-dir <空根>` 贴退出码 2、stdout 0 字节；
     - `diff <文件> --code <码> --json --json --data-dir <空根>`（重复开关 + 任意位置）贴退出码 0 与同一行 JSON；
     - 对照：`diff <文件> --code <码> --list --data-dir <空根>` 输出与改动前一致的明细行（证明 `--list` 行为未变）；
   - `./scripts/build.sh --deb` 出 `build/huixin-ime_0.3.70_amd64.deb`，`bash scripts/check-deb.sh build/huixin-ime_0.3.70_amd64.deb` 末行 `total=39 pass=39 fail=0`；
   - `bash scripts/check-cli-selftest.sh` 末行（sync 一行为 `PASS huixin-sync --selftest (total=46 pass=46 fail=0)`，整份 `total=36 pass=36 fail=0`）；
   - `git diff --check` 无输出。
4. 收尾：`./build/huixin-sync --version` 输出 `huixin-sync 0.3.70`。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 40 轮，构建最多 3 次。第 20 轮前 `tools/sync.cpp` 的四处改动与 2 条新断言必须全部落地。

**第 10 分钟前先建 `docs/verification/b204.md` 骨架**（节标题 + 口径写满），再动 `tools/sync.cpp`。交付自检只认 `docs/verification/` 本轮有改动：文档缺失时整轮判废，代码连同分支一起丢。数字边跑边填，收尾必须给真实输出，不许只写「自动项全过」。
