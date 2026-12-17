# 任务：b214——huixin-sync verify --all：一次只读校验全部快照并汇总（task-b214，Closes #1019）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

## 背景

`verify` 目前只能查一份快照（指定 6 位码或 `--latest`）。快照多了逐份跑很啰嗦，也无法一眼看出哪份坏了。本单加 `verify --all`：只读遍历 `learning/backups/` 下全部快照，逐份重算配对码并比对目录名，最后输出汇总；任一不匹配退 3。

## 已核实事实

- `origin/main` = `2441257`（b213 已合），`VERSION` = `0.3.79`（本轮开工先 `cat VERSION` 现读，在此基础上第三位 +1，应为 `0.3.80`），`tools/sync.cpp` 共 4599 行。
- `tools/sync.cpp`（`origin/main`）：
  - 退出码常量第 36–40 行：`kExitOk = 0`、`kExitFail = 1`、`kExitUsage = 2`、`kExitMismatch = 3`。
  - `usage()` 第 70–71 行是 `verify` 两行：
    `  verify [<配对码> | --latest] [--json] [--data-dir <根>]`
    `                             只读校验快照内容与配对码是否一致（按备份内三份表重算码）；--latest 取最新一份；--json 输出单行 JSON`
    第 77 行是退出码说明 `退出码: 0 成功，1 读写失败，2 用法错误或头行不对，3 配对码不匹配`。
  - `collectSnapshots` 第 1251 行：扫 `learning/backups/` 下 6 位数字目录，按修改时间降序、同时间码字典序升序，返回 `std::vector<SnapshotEntry>{code, time}`。
  - `runVerify` 第 1415 行：`int runVerify(const std::string &code, bool latest, const std::string &dataDir, bool hasDataDir, bool json, std::ostream &out, std::ostream &err)`。逐份读三份表顺序固定 `weights.tsv`、`userdict.txt`、`typos.tsv`；无表报 `备份里没有学习表: learning/backups/<码>` 退 1；重算 `digestOf(material).code`；文本行 `backup=<码> code=<重算码> files=<n> bytes=<b> match=<1|0>`，JSON `{"backup":"…","code":"…","files":n,"bytes":b,"match":true|false}`；返回 `match ? kExitOk : kExitMismatch`。
  - `dispatchVerify` 第 1486 行：认 `--json`、`--latest`、`--data-dir <根>`、`--data-dir=<根>`、位置参数 `<配对码>`；目前互斥判断是 `(latest && haveCode) || (!latest && !haveCode) || (!latest && !isSixDigits(code))` → `usage(err)` 退 `kExitUsage`。`main()` 分派在 4503–4505 行。
  - `snapshotRoot` 第 1701 行：返回数据根内全部文件的 `map<相对路径, 内容>`，用于核只读（前后两份相等即未改盘）。
- `--selftest` 现有 **72** 条断言（`grep -c 'harness.check(' tools/sync.cpp` = 72），末行 `total=72 pass=72 fail=0`；最后一条断言（72）结束于 4106 行，4109 行是 `std::filesystem::remove_all(work, ec);`，4110–4112 行打印 `total=…`。新断言追加在 4107 行之后、4109 行之前，总数为 72 → 76。
- `docs/verification/b213.md` 记录：`./build/huixin-sync --selftest` 末行 `total=72 pass=72 fail=0`；`scripts/check-cli-selftest.sh` 整份 `total=36 pass=36 fail=0`；`scripts/check-deb.sh` 末行 `total=39 pass=39 fail=0`。
- 仓库惯例每个进 main 的 PR 第三位 +1（开工时 `cat VERSION` 现读，本轮为 `0.3.79` → `0.3.80`）。

## 要做

1. `usage()` 把 `verify` 用法行（第 70 行）改成：
   `  verify [<配对码> | --latest | --all] [--json] [--data-dir <根>]`
   说明行（第 71 行）补一句 `--all 逐份校验全部快照并汇总（任一不匹配退 3）`，其余行与退出码说明保持不动。
2. 新增 `int runVerifyAll(const std::string &dataDir, bool hasDataDir, bool json, std::ostream &out, std::ostream &err)`，放在 `runVerify` 之后、`dispatchVerify` 之前：
   - `resolveRoot` 拿根，空退 `kExitFail`；`backupsDir = <root>/learning/backups`。
   - `collectSnapshots(backupsDir)`；空则 `err << "没有可检验的快照: learning/backups\n"`，退 `kExitFail`（stdout 零字节）。
   - 按 `collectSnapshots` 返回顺序逐份校验：读 `<backupsDir>/<码>/` 下 `weights.tsv`、`userdict.txt`、`typos.tsv`（固定顺序，`files` 计存在份数，`material` 拼原始字节）。`files == 0` 时该份记 `code = "-"`、`bytes = 0`、`match = false`；否则 `code = digestOf(material).code`、`match = (code == 码)`。
   - 文本模式：每份一行 `backup=<码> code=<重算码或-> files=<n> bytes=<b> match=<1|0>`，全部打完后追加汇总行 `snapshots=<N> ok=<M> bad=<B>\n`。
   - `--json`：整条命令只打一行 JSON（无逐份文本行），形状：
     `{"snapshots":N,"ok":M,"bad":B,"results":[{"backup":"…","code":"…","files":n,"bytes":b,"match":true|false},…]}`
     其中 `results` 顺序与 `collectSnapshots` 一致，空快照份的 `code` 为 `"-"`、`match` 为 `false`。
   - 返回 `bad == 0 ? kExitOk : kExitMismatch`。
   - 整条命令只读，不建目录、不写盘、不删任何快照。
3. `dispatchVerify` 增加 `--all` 开关：
   - 三选一互斥：`--all` 与位置码、`--all` 与 `--latest` 同时出现 → `usage(err)` 退 `kExitUsage`（stdout 零字节）；`--all` 时不要求位置码，也忽略 `isSixDigits` 检查。
   - 原有 `--latest` / `<码>` / 参数错分支行为不变。
   - 互斥判断改成覆盖 `--all` 三种组合（如 `(int(all) + int(latest) + int(haveCode)) != 1` 之类），不要放松对 `abc` 这类非 6 位码的检查。
4. `--selftest`：从 `total=72` 增至 76 且全绿。新增四条断言（夹具用 `work` 下独立子目录；只读断言用前后 `snapshotRoot(root)` 相等）：
   ① 两份正常快照：`verify --all` rc=0、stderr 空，stdout 恰为两行逐份行（`snapshots=2 ok=2 bad=0` 收尾，逐份 `files=3 match=1`），且前后 `snapshotRoot` 相同；
   ② 篡改其中一份 `weights.tsv`：`verify --all` rc=3，被改那份 `match=0` 且 `code=` ≠ 目录码、另一份 `match=1`，末行 `snapshots=2 ok=1 bad=1`；写回原内容后复跑 rc=0；
   ③ `--all --json`：单行 JSON，含 `"snapshots":2,"ok":2,"bad":0` 与两个 `results` 对象且按 `collectSnapshots` 顺序；夹具含一个空快照目录 `123456` 时 `verify --all --json` 中该项 `"code":"-","files":0,"bytes":0,"match":false` 且 rc=3（文本模式下该行同为 `code=- files=0 bytes=0 match=0`）；
   ④ 参数与空根：`verify --all 123456`、`verify --all --latest` 均 rc=2 且 stdout 零字节；空根/无 `learning/backups` 的 `verify --all` rc=1、stderr 含 `没有可检验的快照: learning/backups`、stdout 零字节。
5. 新建 `docs/verification/b214.md`，五节：`## 1. 改动范围`、`## 2. 检查项与口径`、`## 3. 原始输出`、`## 4. 结论`、`## 5. 未覆盖项`。`## 3. 原始输出` 贴本分支上真实命令与原始输出：
   - `git diff origin/main --stat`（只应含 `VERSION`、`tools/sync.cpp`、`docs/verification/b214.md`）；
   - `cat VERSION` → `0.3.80`（开工先 `cat VERSION` 现读，在 `0.3.79` 基础上第三位 +1）；
   - `./scripts/build.sh` 末尾 8 行（退出码 0）；
   - `./build/huixin-sync --selftest` 完整逐条 PASS 行，末行 `total=76 pass=76 fail=0`；
   - `./build/huixin-sync --help` 里 `verify` 两行（含 `--all` 与「全部快照」/汇总说明）；
   - 真 CLI 演示（`mktemp -d` 造数据根，写三份学习表）：连打两份 `backup` 后 `verify --all` 文本完整输出（末行 `snapshots=2 ok=2 bad=0`，rc=0）；`verify --all --json` 单行；改其中一份快照 `weights.tsv` 一字节后 `verify --all`（rc=3、`ok=1 bad=1`）与 `verify --all --json`（对应 `"match":false`）；写回后复验 rc=0；手工建 `learning/backups/123456` 空目录后 `verify --all`（rc=3，该行 `code=- files=0 bytes=0 match=0`）与 `--json`；`verify --all 123456`、`verify --all --latest` 退 2、stdout 0 字节；空根 `verify --all` 退 1、stderr `没有可检验的快照`、stdout 0 字节；前后 `find <根>` 与 `sha256sum` 证明只读不改盘；
   - `./scripts/build.sh --deb` 出 `build/huixin-ime_0.3.80_amd64.deb`，`bash scripts/check-deb.sh build/huixin-ime_0.3.80_amd64.deb` 末行 `total=39 pass=39 fail=0`；
   - `bash scripts/check-cli-selftest.sh` 末行 `total=36 pass=36 fail=0`，sync 行为 `PASS huixin-sync --selftest (total=76 pass=76 fail=0)`、`PASS huixin-sync --version (huixin-sync 0.3.80)`；
   - `./build/huixin-sync --version` → `huixin-sync 0.3.80`；`git diff --check` 无输出。
6. `## 4. 结论` 逐条核对上面 1–5 与 #1019 的验收条目，写清每条对应 §3 哪段输出。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不改 `tools/sync.cpp` 与 `VERSION`、`docs/verification/b214.md` 之外的文件；不改 `runVerify` 原有单份校验行为。
- 文档、注释、提交信息里不出现代理/IDE 工具名；文档里不写家目录点目录的绝对路径。

## 交付物

- `tools/sync.cpp` 的 `usage()`、`runVerifyAll`、`dispatchVerify`、4 条新 `--selftest` 断言。
- `VERSION` 第三位 +1（`0.3.79` → `0.3.80`，开工现读）。
- `docs/verification/b214.md`，必须有 `## 3. 原始输出`（PR 正文会自动摘这一节）：
  - `verify --all` 文本与 `--json` 的原始输出（含篡改与空目录分支）；
  - `huixin-sync --selftest` 末行 `total=76 pass=76 fail=0`；
  - `./scripts/build.sh` 末尾 8 行。
- `## 4. 结论` 一节逐条核对验收点。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 25 轮，构建最多 4 次。**第 3 次 Bash 之前先建 `docs/verification/b214.md` 骨架**（节标题 + 口径写满），第 8 次之前必须改过 `tools/sync.cpp`。交付自检只认 `docs/verification/` 本轮有改动：文档缺失时整轮判废，代码连同分支一起丢。数字边跑边填，收尾必须给真实输出，不许只写「自动项全过」。
