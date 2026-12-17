# 任务：huixin-sync pack --json——单行 JSON 输出配对码、摘要与条数（task-b208，Closes #998）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

## 背景

`status`、`backups`、`prune`、`restore`、`diff`、`pull`、`unbundle`、`bundle` 都已补 `--json` 单行输出，`pack` 仍只打一行
`code=… sha256=… bytes=… entries=…`。本单给 `pack` 补 `--json`；不带开关时输出逐字节不变。

## 已核实事实

均在 `origin/main 160cde0`（`VERSION=0.3.73`，`tools/sync.cpp` 共 3592 行）上确认：

- `usage()` 的 pack 两行在 `:54`、`:55`：
  `  pack <导出文件> [--data-dir <根>]\n` 与 `                             从数据根导出权重并给出配对码与摘要\n`。
  （对照：`bundle` 的两行 `:56`、`:57` 已写成 `[--json]` 形式并在描述行尾补 `；--json 输出单行 JSON`。）
- `runPack` 在 `:559-:596`：
  `int runPack(const std::string &file, const std::string &dataDir, bool hasDataDir, std::ostream &out, std::ostream &err)`（`:559-`:560`）。
  - `resolveRoot` 空 → 退 `kExitFail`；`learner.enabled()` 假 → `err << "学习数据打不开: " << root` 退 `kExitFail`；
    `writeFileAtomic(file, content, err)` 失败 → 退 `kExitFail`；写后 `loadExport` 的 `IoError` → `kExitFail`、`BadHeader` → `kExitUsage`。
  - 成功输出在 `:592-:594`：
    `out << "code=" << digest.code << " sha256=" << digest.sha256 << " bytes=" << raw.size() << " entries=" << countDataLines(readBody) << '\n';`
  - 摘要来自 `digestOf(raw)`（`:591`），条数来自 `countDataLines(readBody)`（`:594`）。
- `runPack` 现有调用点 **3 处**，都在 `selftest()`：
  - `:1650-1651`：`const int packRc = runPack(packedFile, dataRoot, true, packOut, packErr);`（断言 6）；
  - `:1693`：`const int rc = runPack(dirTarget, dataRoot, true, out, err);`（断言 7）；
  - `:1833-1834`：`const int packRc = runPack(diffPackFile, dataRoot, true, packOut, packErr);`（断言 12）。
- `main()` 的 `pack` 分派在 `:3251-:3284`：只认 `--data-dir`/`--data-dir=`；其他以 `-` 开头或空参走 `usage(std::cerr)` 退 `kExitUsage`（`:3268-:3270`）；缺文件 `usage` 退 `kExitUsage`（`:3279-:3282`）；调用在 `:3283`：
  `return runPack(file, dataDir, haveDataDir, std::cout, std::cerr);`。
- `selftest()` 现有 **52** 条断言（`harness.check(` 共 52 处），末行 `total=52 pass=52 fail=0`；最后一块断言 52（`bundle json 目录目标零字节`）结束于 `:3162`，`:3164` 是 `std::filesystem::remove_all(work, ec);`。新断言追加在 `:3162` 之后、`:3164` 之前。
- 夹具：`fixtureBody` 含 2 条有效权重行；但到断言 53 时 `dataRoot` 已被断言 18（`pull --backup` 的 `pullBackupFile`，含 `ceshi` 行）合并进第 3 条有效行，`dataRoot` 权重表实际为 3 条。**断言 53 不能复用 `dataRoot` 期望 `entries:2`，必须在 `work` 下新建根现场写 2 条权重（仿断言 51 的 `bundle-json-root`）**（已实测：用 `dataRoot` 时 selftest 输出 `"entries":3`，末行 `total=54 pass=53 fail=1`）。`bundleFile = work + "/bundle.txt"`、`packedFile = work + "/packed.txt"` 均已存在；断言 6 已锁定非 JSON 输出为 `code=… sha256=… bytes=… entries=2\n`（`:1661-1662`）。
- `docs/verification/b207.md` 记录：`./build/huixin-sync --selftest` 末行 `total=52 pass=52 fail=0`；`scripts/check-cli-selftest.sh` 整份 `total=36 pass=36 fail=0`；`scripts/check-deb.sh` 末行 `total=39 pass=39 fail=0`。
- 新增断言后 sync 自检总数应为 52 → 54，`check-cli-selftest.sh` 的整份计数仍是 36，`check-deb.sh` 仍是 39。
- 仓库惯例每个进 main 的 PR 第三位 +1（开工时 `cat VERSION` 现读，本轮为 `0.3.73` → `0.3.74`）。

## 要做

1. `usage()`：把 `:54` 改成 `  pack <导出文件> [--json] [--data-dir <根>]\n`，`:55` 描述行末尾补 `；--json 输出单行 JSON`，其余行与退出码行原样不动。
2. `runPack` 加 `bool json` 形参，放在 `hasDataDir` 之后、`out` 之前：
   `int runPack(const std::string &file, const std::string &dataDir, bool hasDataDir, bool json, std::ostream &out, std::ostream &err)`。
   - `json == false`：输出与退出码与现在逐字节相同。
   - `json == true`：成功时只打一行 JSON 加 `\n`，不打旧摘要行：
     `{"code":"<digest.code>","sha256":"<digest.sha256>","bytes":<raw.size()>,"entries":<countDataLines(readBody)>}\n`
     字段顺序固定照此，无空格；`code` 与 `sha256` 是带双引号的字符串，其余两项是数字。
   - 所有失败分支（`resolveRoot` 空、学习数据打不开、`writeFileAtomic` 失败、写后 `loadExport` 失败）保持原样：
     错误写 `err`、stdout 零字节（失败前不输出半截 JSON）、退出码不变。
3. `main()` 的 `pack` 分派（`:3251-:3284`）：加 `bool json = false;`，在 `--data-dir=` 分支之后、`arg.empty() || arg[0] == '-'` 落空分支之前加
   `else if (arg == "--json") { json = true; }`（任意位置、重复出现照常接受）；其他任何参数（含 `--json=1`）仍走原有 `usage(std::cerr)` 退 `kExitUsage`、stdout 零字节；其余解析与校验照旧。
   最后调用 `runPack(file, dataDir, haveDataDir, json, std::cout, std::cerr)`。别的子命令分派一律不动。
4. `selftest()`：
   - 现有 3 个 `runPack` 调用点（`:1651`、`:1693`、`:1834`）在 `hasDataDir` 实参（都是 `true`）之后补一个 `false`，断言名与期望文本一字不改。
   - 在 `:3162`（断言 52 的块结束）之后、`:3164` `std::filesystem::remove_all(work, ec);` 之前追加 2 条断言（总数 52 → 54，末行应为 `total=54 pass=54 fail=0`）：
     - 第 53 条 `pack json 列出四项摘要`：在 `work` 下新建 `packJsonRoot = work + "/pack-json-root"`，写 `packJsonRoot + "/learning/weights.tsv"` 为 `std::string(kWeightsHeader) + "\n" + fixtureBody`（两条有效行）并检查写入成功；新文件 `packJsonFile = work + "/pack-json.txt"`；调 `runPack(packJsonFile, packJsonRoot, true, true, out, err)`；读 `raw = readAll(packJsonFile)`，算 `const PackageDigest d = digestOf(raw);`，期望
       `"{\"code\":\"" + d.code + "\",\"sha256\":\"" + d.sha256 + "\",\"bytes\":" + std::to_string(raw.size()) + ",\"entries\":2}\n"`；
       断言 `rc == kExitOk`、`err` 为空、`out.str() == expected`、`out.str()` 恰有 1 个换行且在末尾、`raw.rfind(std::string(kWeightsHeader) + "\n", 0) == 0`。detail 贴 rc/out/err/raw.size()。
     - 第 54 条 `pack json 目录目标零字节`：复用已有 `dirTarget`（`work + "/is-dir"`，已存在目录）；调 `runPack(dirTarget, dataRoot, true, true, out, err)`；
       断言 `rc == kExitFail`、`out` 为空、`err` 非空。detail 贴 rc/out/err。整个块只建自己的文件，不改已有断言的期望文本，不改 `Harness`。
5. `VERSION`：开工时 `cat VERSION` 现读，第三位 +1（本轮为 `0.3.74`）。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不改 `tools/sync.cpp`、`VERSION`、`docs/verification/b208.md` 以外的文件（夹具一律在 `work` 临时目录里现场写）。
- 不改不带 `--json` 时 `pack` 的任何输出字节与退出码；不改其他子命令（`code` / `bundle` / `pull` / `unbundle` / `diff` / `backups` / `restore` / `prune` / `status`）的输出格式、参数与退出码；不加网络调用；不加时间戳/随机数。
- 文档、注释、提交信息里不出现代理/IDE 工具名；docs 里不出现家目录点目录绝对路径。

## 交付物

1. `tools/sync.cpp`：`usage()` 两行、`runPack` 的 `json` 分支、`main()` 的 `pack` 分派（加 `--json`）、3 个既有调用点补参、2 条新断言。
2. `VERSION` 第三位 +1（`0.3.74`）。
3. 新建 `docs/verification/b208.md`，五节：`## 1. 改动范围`、`## 2. 检查项与口径`、`## 3. 原始输出`、`## 4. 结论`、`## 5. 未覆盖项`。
   `## 3. 原始输出` 必须贴真实命令与原始输出：
   - `git diff origin/main --stat`（只应含 `tools/sync.cpp`、`VERSION`、`docs/verification/b208.md`）；
   - `./scripts/build.sh` 末尾 8 行（退出码 0）；
   - `./build/huixin-sync --selftest` 完整输出（逐条 PASS 行原样，末行 `total=54 pass=54 fail=0`）；
   - `./build/huixin-sync --help` 完整输出（含新的 `pack <导出文件> [--json] [--data-dir <根>]` 两行）；
   - 真 CLI 演示（`mktemp -d` 造数据根：写 `learning/weights.tsv` 两行有效权重）：
     - `pack <文件 A> --data-dir <根>` 贴旧摘要行（`code=… sha256=… bytes=… entries=2`）与退出码 0；
     - `pack <文件 B> --json --data-dir <根>` 贴单行 JSON 与退出码 0；
     - `huixin-sync code <文件 B>` 的输出，证明 JSON 里的 `code`、`sha256`、`bytes` 与文件实算一致；
     - `pack <文件 C> --json --json --data-dir <根>`（重复开关）贴退出码 0 与同一行 JSON；
     - `pack <文件 D> --json=1 --data-dir <根>` 贴退出码 2、stdout 0 字节；
     - `pack --json`（缺文件）贴退出码 2、stdout 0 字节；
     - `pack /nonexistent-dir-xyz/out.txt --json --data-dir <根>` 贴退出码 1、stdout 0 字节、stderr 非空；
   - `./scripts/build.sh --deb` 出 `build/huixin-ime_0.3.74_amd64.deb`，`bash scripts/check-deb.sh build/huixin-ime_0.3.74_amd64.deb` 末行 `total=39 pass=39 fail=0`；
   - `bash scripts/check-cli-selftest.sh` 末行（sync 一行为 `PASS huixin-sync --selftest (total=54 pass=54 fail=0)`，整份 `total=36 pass=36 fail=0`）；
   - `git diff --check` 无输出。
4. 收尾：`./build/huixin-sync --version` 输出 `huixin-sync 0.3.74`。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 18 轮，构建最多 3 次。第 3 次 Bash 之前先写出 `docs/verification/b208.md` 骨架；第 8 轮之前必须已改过 `tools/sync.cpp` 的 `runPack`。到预算没做完就停，把现状写进文档，不硬撑。