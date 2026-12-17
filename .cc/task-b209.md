# 任务：huixin-sync code --json——单行 JSON 输出配对码、摘要与字节数（task-b209，Closes #1002）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

## 背景

`pack`、`bundle`、`pull`、`unbundle`、`diff`、`backups`、`restore`、`prune`、`status` 都已补 `--json` 单行输出，
`code` 仍只打一行 `code=… sha256=… bytes=…`。本单给 `code` 补 `--json`；不带开关时输出逐字节不变。

## 已核实事实

均在 `origin/main 27cd1df`（`VERSION=0.3.74`，`tools/sync.cpp` 共 3650 行）上确认：

- `usage()` 的 code 行在 `:54`：
  `  code <导出文件>            算整份文件原始字节的配对码与 SHA-256\n`。
  （对照：紧邻的 `pack` 两行 `:55`、`:56` 已写成 `[--json]` 形式并在描述行尾补 `；--json 输出单行 JSON`。）
- `runCode` 在 `:301-:320`：
  `int runCode(const std::string &file, std::ostream &out, std::ostream &err) {`（`:301`）。
  - `loadExport(file, raw, body, reason, {kWeightsHeader, kBundleHeader})`：`IoError` → `err << reason << '\n'` 退 `kExitFail`；
    `BadHeader` → `err << reason << '\n'` 退 `kExitUsage`。
  - 成功输出在 `:317-:318`：
    `out << "code=" << digest.code << " sha256=" << digest.sha256 << " bytes=" << raw.size() << '\n';`
  - `digestOf(raw)` 给出 `code` 与 `sha256`，`raw.size()` 给出字节数。
- `runCode` 现有调用点 **12 处**，都在 `selftest()`：
  - `:1576` `runCode(exportFile, firstOut, firstErr)`（断言 2）
  - `:1577` `runCode(exportFile, secondOut, secondErr)`（断言 2）
  - `:1638` `runCode(badFile, codeOut, codeErr)`（断言 5）
  - `:1661` `runCode(packedFile, codeOut, codeErr)`（断言 6）
  - `:1727` `runCode(bundleFile, codeOut, codeErr)`（断言 7）
  - `:1844` `runCode(diffPackFile, codeOut, codeErr)`（断言 12）
  - `:1885`、`:1948`、`:1998` 各一处 `runCode(diffPackFile, codeOut, codeErr)`
  - `:2088` `? runCode(pullBackupFile, fixtureCodeOut, fixtureCodeErr)`
  - `:2978`、`:3005` 各一处 `runCode(exportFile, codeOut, codeErr)`
- `main()` 的 `code` 分派在 `:3246-:3252`：只认 `argc == 3`，`argv[2][0] == '-'` 或 `'\0'` 走 `usage(std::cerr)` 退 `kExitUsage`；
  调用在 `:3250`：`return runCode(argv[2], std::cout, std::cerr);`。
- `selftest()` 现有 **54** 条断言（`harness.check(` 共 54 处），末行 `total=54 pass=54 fail=0`；
  最后一块断言 54（`pack json 目录目标零字节`）结束于 `:3216`，`:3218` 是 `std::filesystem::remove_all(work, ec);`。
  新断言追加在 `:3216` 之后、`:3218` 之前。
- 夹具：`exportFile = work + "/weights-export.txt"`（`:1535`，权重头行 + `fixtureBody`）、
  `badFile = work + "/weights-bad.txt"`（`:1536`，坏头行）都是 `selftest()` 外层变量，末尾仍可取用。
- `docs/verification/b208.md` 记录：`./build/huixin-sync --selftest` 末行 `total=54 pass=54 fail=0`；
  `scripts/check-cli-selftest.sh` 整份 `total=36 pass=36 fail=0`；`scripts/check-deb.sh` 末行 `total=39 pass=39 fail=0`。
- 新增断言后 sync 自检总数应为 54 → 56，`check-cli-selftest.sh` 的整份计数仍是 36，`check-deb.sh` 仍是 39。
- 仓库惯例每个进 main 的 PR 第三位 +1（开工时 `cat VERSION` 现读，本轮为 `0.3.74` → `0.3.75`）。

## 要做

1. `usage()`：把 `:54` 改成
   `  code <导出文件> [--json]   算整份文件原始字节的配对码与 SHA-256；--json 输出单行 JSON\n`，
   其余行与退出码行原样不动。
2. `runCode` 加 `bool json` 形参，放在 `file` 之后、`out` 之前：
   `int runCode(const std::string &file, bool json, std::ostream &out, std::ostream &err)`。
   - `json == false`：输出与退出码与现在逐字节相同。
   - `json == true`：成功时只打一行 JSON 加 `\n`，不打旧摘要行：
     `{"code":"<digest.code>","sha256":"<digest.sha256>","bytes":<raw.size()>}\n`
     字段顺序固定照此，无空格；`code` 与 `sha256` 是带双引号的字符串，`bytes` 是数字。
   - 所有失败分支（`IoError`、`BadHeader`）保持原样：错误写 `err`、stdout 零字节、退出码不变。
3. `main()` 的 `code` 分派（`:3246-:3252`）改为按参数逐个解析，支持 `code <文件> [--json]`：
   - 遍历 `argv[2]` 到 `argv[argc-1]`；`--json` 置位（任意位置、重复出现照常接受）；
   - 空串或以 `-` 开头的其他参数（含 `--json=1`）→ `usage(std::cerr)` 退 `kExitUsage`、stdout 零字节；
   - 第二个位置参数（多给了文件）→ `usage(std::cerr)` 退 `kExitUsage`、stdout 零字节；
   - 没有文件（如只给 `code --json`）→ `usage(std::cerr)` 退 `kExitUsage`、stdout 零字节；
   - 最后调用 `runCode(file, json, std::cout, std::cerr)`。别的子命令分派一律不动。
4. `selftest()`：
   - 现有 12 个 `runCode` 调用点在 `file` 实参之后补一个 `false`，断言名与期望文本一字不改。
   - 在 `:3216`（断言 54 的块结束）之后、`:3218` `std::filesystem::remove_all(work, ec);` 之前追加 2 条断言（总数 54 → 56，末行应为 `total=56 pass=56 fail=0`）：
     - 第 55 条 `code json 列出三项摘要`：复用外层 `exportFile`；调 `runCode(exportFile, true, out, err)`；读 `raw = readAll(exportFile)`，算 `const PackageDigest d = digestOf(raw);`，期望
       `"{\"code\":\"" + d.code + "\",\"sha256\":\"" + d.sha256 + "\",\"bytes\":" + std::to_string(raw.size()) + "}\n"`；
       断言 `rc == kExitOk`、`err` 为空、`out.str() == expected`、`out.str()` 恰有 1 个换行且在末尾、`raw.rfind(std::string(kWeightsHeader) + "\n", 0) == 0`。detail 贴 rc/out/err/raw.size()。
     - 第 56 条 `code json 坏头行零字节`：复用外层 `badFile`；调 `runCode(badFile, true, out, err)`；
       断言 `rc == kExitUsage`、`out` 为空、`err` 非空。detail 贴 rc/out/err。整个块只读已有夹具，不改已有断言的期望文本，不改 `Harness`。
5. `VERSION`：开工时 `cat VERSION` 现读，第三位 +1（本轮为 `0.3.75`）。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不改 `tools/sync.cpp`、`VERSION`、`docs/verification/b209.md` 以外的文件（夹具一律在 `work` 临时目录里现场写）。
- 不改不带 `--json` 时 `code` 的任何输出字节与退出码；不改其他子命令（`pack` / `bundle` / `pull` / `unbundle` / `diff` / `backups` / `restore` / `prune` / `status`）的输出格式、参数与退出码；不加网络调用；不加时间戳/随机数。
- 文档、注释、提交信息里不出现代理/IDE 工具名；docs 里不出现家目录点目录绝对路径。

## 交付物

1. `tools/sync.cpp`：`usage()` 的 code 行、`runCode` 的 `json` 分支、`main()` 的 `code` 分派（加 `--json`）、12 个既有调用点补参、2 条新断言。
2. `VERSION` 第三位 +1（`0.3.75`）。
3. 新建 `docs/verification/b209.md`，五节：`## 1. 改动范围`、`## 2. 检查项与口径`、`## 3. 原始输出`、`## 4. 结论`、`## 5. 未覆盖项`。
   `## 3. 原始输出` 必须贴真实命令与原始输出：
   - `git diff origin/main --stat`（只应含 `tools/sync.cpp`、`VERSION`、`docs/verification/b209.md`）；
   - `./scripts/build.sh` 末尾 8 行（退出码 0）；
   - `./build/huixin-sync --selftest` 完整输出（逐条 PASS 行原样，末行 `total=56 pass=56 fail=0`）；
   - `./build/huixin-sync --help` 完整输出（含新的 `code <导出文件> [--json]` 行）；
   - 真 CLI 演示（`mktemp -d` 造数据根：写 `learning/weights.tsv` 两行有效权重）：
     - `code <文件>` 贴旧摘要行（`code=… sha256=… bytes=…`）与退出码 0；
     - `code <文件> --json` 贴单行 JSON 与退出码 0（`code`/`sha256`/`bytes` 与文件实算一致）；
     - `code --json <文件>` 贴同一行 JSON 与退出码 0；
     - `code <文件> --json --json`（重复开关）贴退出码 0 与同一行 JSON；
     - `code <文件> --json=1` 贴退出码 2、stdout 0 字节；
     - `code --json`（缺文件）贴退出码 2、stdout 0 字节；
     - 坏头行文件 `code <坏文件> --json` 贴退出码 2、stdout 0 字节、stderr 非空；
   - `./scripts/build.sh --deb` 出 `build/huixin-ime_0.3.75_amd64.deb`，`bash scripts/check-deb.sh build/huixin-ime_0.3.75_amd64.deb` 末行 `total=39 pass=39 fail=0`；
   - `bash scripts/check-cli-selftest.sh` 末行（sync 一行为 `PASS huixin-sync --selftest (total=56 pass=56 fail=0)`，整份 `total=36 pass=36 fail=0`）；
   - `git diff --check` 无输出。
4. 收尾：`./build/huixin-sync --version` 输出 `huixin-sync 0.3.75`。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 18 轮，构建最多 3 次。第 3 次 Bash 之前先写出 `docs/verification/b209.md` 骨架；第 8 轮之前必须已改过 `tools/sync.cpp` 的 `runCode`。到预算没做完就停，把现状写进文档，不硬撑。
