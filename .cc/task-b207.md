# 任务：huixin-sync bundle --json——单行 JSON 输出配对码、摘要与三段计数（task-b207，Closes #995）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

## 背景

`status`、`backups`、`prune`、`restore`、`diff`、`pull`、`unbundle` 都已补 `--json` 单行输出，`bundle` 仍只打一行
`code=… sha256=… bytes=… entries=… weights=… userdict=… typos=…`。本单给 `bundle` 补 `--json`；不带开关时输出逐字节不变。

## 已核实事实

均在 `origin/main c8eef72`（`VERSION=0.3.72`，`tools/sync.cpp` 共 3526 行）上确认：

- `usage()` 的 bundle 两行在 `:56`、`:57`：
  `  bundle <导出文件> [--data-dir <根>]\n` 与 `                             从数据根导出权重、用户词库与敲错表\n`。
  （对照：`pull` 的两行 `:58`、`:59` 已写成 `[--json]` 形式并在描述行尾补 `；--json 输出单行 JSON`。）
- `runBundle` 在 `:598-:667`：
  `int runBundle(const std::string &file, const std::string &dataDir, bool hasDataDir, std::ostream &out, std::ostream &err)`（`:598-:599`）。
  - `resolveRoot` 空 → 退 `kExitFail`；`learner.enabled()` 假 → `err << "学习数据打不开: " << root` 退 `kExitFail`；
    `readOptionalFile` 读 `userdict.txt` 或 `learning/typos.tsv` 失败 → 退 `kExitFail`；
    `writeFileAtomic(file, content, err)` 失败 → 退 `kExitFail`；写后 `loadExport` 的 `IoError` → `kExitFail`、`BadHeader` → `kExitUsage`。
  - 成功输出在 `:661-:665`：
    `out << "code=" << digest.code << " sha256=" << digest.sha256 << " bytes=" << raw.size() << " entries=" << (weightsCount + userdictCount + typosCount) << " weights=" << weightsCount << " userdict=" << userdictCount << " typos=" << typosCount << '\n';`
  - 计数来源：`weightsCount`（`:627` 附近 `countDataLines(weightsBody)`）、`userdictCount`、`typosCount`（`:628-:632`）。
- `runBundle` 现有调用点 **1 处**（`selftest()` 的 `:1707`）：`runBundle(bundleFile, dataRoot, true, out, err)`。
- `main()` 的 `bundle` 分派在 `:3223-:3256`：只认 `--data-dir`/`--data-dir=`；其他以 `-` 开头或空参走 `usage(std::cerr)` 退 `kExitUsage`（`:3240-:3242`）；缺文件 `usage` 退 `kExitUsage`（`:3251-:3254`）；调用在 `:3255`：
  `return runBundle(file, dataDir, haveDataDir, std::cout, std::cerr);`。
- `selftest()` 现有 **50** 条断言（`harness.check(` 共 50 处），末行 `total=50 pass=50 fail=0`；最后一块断言 50（`unbundle json 备份列出快照码`）结束于 `:3100`，`:3102` 是 `std::filesystem::remove_all(work, ec);`。新断言追加在 `:3100` 之后、`:3102` 之前。
- 夹具：`bundleFile = work + "/bundle.txt"`（`:1703` 附近），`dataRoot` 上已写入 `userdict.txt`（`会心\thuixin`）与 `learning/typos.tsv`（`huixn\t会心`），`dataRoot` 的权重表有 2 条有效行；断言 8 已锁定非 JSON 输出含 ` entries=4 weights=2 userdict=1 typos=1\n`。
- `docs/verification/b206.md` 记录：`./build/huixin-sync --selftest` 末行 `total=50 pass=50 fail=0`；`scripts/check-cli-selftest.sh` 整份 `total=36 pass=36 fail=0`；`scripts/check-deb.sh` 末行 `total=39 pass=39 fail=0`。
- 新增断言后 sync 自检总数应为 50 → 52，`check-cli-selftest.sh` 的整份计数仍是 36，`check-deb.sh` 仍是 39。
- 仓库惯例每个进 main 的 PR 第三位 +1（开工时 `cat VERSION` 现读，本轮为 `0.3.72` → `0.3.73`）。

## 要做

1. `usage()`：把 `:56` 改成 `  bundle <导出文件> [--json] [--data-dir <根>]\n`，`:57` 描述行末尾补 `；--json 输出单行 JSON`，其余行与退出码行原样不动。
2. `runBundle` 加 `bool json` 形参，放在 `hasDataDir` 之后、`out` 之前：
   `int runBundle(const std::string &file, const std::string &dataDir, bool hasDataDir, bool json, std::ostream &out, std::ostream &err)`。
   - `json == false`：输出与退出码与现在逐字节相同。
   - `json == true`：成功时只打一行 JSON 加 `\n`，不打旧摘要行：
     `{"code":"<digest.code>","sha256":"<digest.sha256>","bytes":<raw.size()>,"entries":<weightsCount+userdictCount+typosCount>,"weights":<weightsCount>,"userdict":<userdictCount>,"typos":<typosCount>}\n`
     字段顺序固定照此，无空格；`code` 与 `sha256` 是带双引号的字符串，其余五项是数字。
   - 所有失败分支（`resolveRoot` 空、学习数据打不开、`readOptionalFile` 失败、`writeFileAtomic` 失败、写后 `loadExport` 失败）保持原样：错误写 `err`、stdout 零字节（失败前不输出半截 JSON）、退出码不变。
3. `main()` 的 `bundle` 分派（`:3223-:3256`）：加 `bool json = false;`，在 `--data-dir=` 分支之后、`arg.empty() || arg[0] == '-'` 落空分支之前加 `else if (arg == "--json") { json = true; }`（任意位置、重复出现照常接受）；其他任何参数（含 `--json=1`）仍走原有 `usage(std::cerr)` 退 `kExitUsage`、stdout 零字节；其余解析与校验照旧。最后调用 `runBundle(file, dataDir, haveDataDir, json, std::cout, std::cerr)`。别的子命令分派一律不动。
4. `selftest()`：
   - 现有 1 个 `runBundle` 调用点（`:1707`）在 `hasDataDir` 实参（`true`）之后补一个 `false`，断言名与期望文本一字不改。
   - 在 `:3100`（断言 50 的块结束）之后、`:3102` `std::filesystem::remove_all(work, ec);` 之前追加 2 条断言（总数 50 → 52，末行应为 `total=52 pass=52 fail=0`）：
     - 第 51 条 `bundle json 列出七项摘要`：新文件 `bundleJsonFile = work + "/bundle-json.txt"`；调 `runBundle(bundleJsonFile, dataRoot, true, true, out, err)`；读 `raw = readAll(bundleJsonFile)`，算 `const PackageDigest d = digestOf(raw);`，期望
       `"{\"code\":\"" + d.code + "\",\"sha256\":\"" + d.sha256 + "\",\"bytes\":" + std::to_string(raw.size()) + ",\"entries\":4,\"weights\":2,\"userdict\":1,\"typos\":1}\n"`；
       断言 `rc == kExitOk`、`err` 为空、`out.str() == expected`、`out.str()` 恰有 1 个换行且在末尾、`raw.rfind(std::string(kBundleHeader) + "\n", 0) == 0`。detail 贴 rc/out/err/raw.size()。
     - 第 52 条 `bundle json 目录目标零字节`：复用已有 `dirTarget`（`work + "/is-dir"`，已存在目录）；调 `runBundle(dirTarget, dataRoot, true, true, out, err)`；断言 `rc == kExitFail`、`out` 为空、`err` 非空。detail 贴 rc/out/err。整个块只建自己的文件，不改已有断言的期望文本，不改 `Harness`。
5. `VERSION`：开工时 `cat VERSION` 现读，第三位 +1（本轮为 `0.3.73`）。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不改 `tools/sync.cpp`、`VERSION`、`docs/verification/b207.md` 以外的文件（夹具一律在 `work` 临时目录里现场写）。
- 不改不带 `--json` 时 `bundle` 的任何输出字节与退出码；不改其他子命令（`code` / `pack` / `pull` / `unbundle` / `diff` / `backups` / `restore` / `prune` / `status`）的输出格式、参数与退出码；不加网络调用；不加时间戳/随机数。
- 文档、注释、提交信息里不出现代理/IDE 工具名；docs 里不出现家目录点目录绝对路径。

## 交付物

1. `tools/sync.cpp`：`usage()` 两行、`runBundle` 的 `json` 分支、`main()` 的 `bundle` 分派（加 `--json`）、既有调用点补参、2 条新断言。
2. `VERSION` 第三位 +1（`0.3.73`）。
3. 新建 `docs/verification/b207.md`，五节：`## 1. 改动范围`、`## 2. 检查项与口径`、`## 3. 原始输出`、`## 4. 结论`、`## 5. 未覆盖项`。
   `## 3. 原始输出` 必须贴真实命令与原始输出：
   - `git diff origin/main --stat`（只应含 `tools/sync.cpp`、`VERSION`、`docs/verification/b207.md`）；
   - `./scripts/build.sh` 末尾 8 行（退出码 0）；
   - `./build/huixin-sync --selftest` 完整输出（逐条 PASS 行原样，末行 `total=52 pass=52 fail=0`）；
   - `./build/huixin-sync --help` 完整输出（含新的 `bundle <导出文件> [--json] [--data-dir <根>]` 两行）；
   - 真 CLI 演示（`mktemp -d` 造数据根：写 `learning/weights.tsv` 两行有效权重、`userdict.txt` 一行 `会心\thuixin`、`learning/typos.tsv` 一行 `huixn\t会心`）：
     - `bundle <文件 A> --data-dir <根>` 贴旧摘要行（`code=… sha256=… bytes=… entries=4 weights=2 userdict=1 typos=1`）与退出码 0；
     - `bundle <文件 B> --json --data-dir <根>` 贴单行 JSON 与退出码 0；
     - `huixin-sync code <文件 B>` 的输出，证明 JSON 里的 `code`、`sha256`、`bytes` 与文件实算一致；
     - `bundle <文件 C> --json --json --data-dir <根>`（重复开关）贴退出码 0 与同一行 JSON；
     - `bundle <文件 D> --json=1 --data-dir <根>` 贴退出码 2、stdout 0 字节；
     - `bundle --json`（缺文件）贴退出码 2、stdout 0 字节；
     - `bundle /nonexistent-dir-xyz/out.txt --json --data-dir <根>` 贴退出码 1、stdout 0 字节、stderr 非空；
   - `./scripts/build.sh --deb` 出 `build/huixin-ime_0.3.73_amd64.deb`，`bash scripts/check-deb.sh build/huixin-ime_0.3.73_amd64.deb` 末行 `total=39 pass=39 fail=0`；
   - `bash scripts/check-cli-selftest.sh` 末行（sync 一行为 `PASS huixin-sync --selftest (total=52 pass=52 fail=0)`，整份 `total=36 pass=36 fail=0`）；
   - `git diff --check` 无输出。
4. 收尾：`./build/huixin-sync --version` 输出 `huixin-sync 0.3.73`。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。
