# 任务：b229——status 增 --strict，最新快照校验不过退 3（task-b229，Closes #1064）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

## 背景

`huixin-sync status` 的 `latest_ok` 只是输出字段，命令恒退 0，脚本/定时任务无法直接据退出码判断最新快照是否可用。本单只加 `--strict` 开关：`latest_ok` 为假时退 3（现有 `kExitMismatch`），输出文本与 JSON 逐字节不变；不带开关行为不变。

## 已核实事实

- `origin/main` = `6db2d40`（b228 已合，`VERSION=0.3.94`，`./build/huixin-sync --selftest` 为 `total=132 pass=132 fail=0`）。开工先 `cat VERSION` 现读，在其基础上第三位 +1（应为 `0.3.95`）；先跑 `./build/huixin-sync --selftest | tail -1` 现读 total，本单新增 4 条后总数 = 现读值 + 4（现为 136）。
- `tools/sync.cpp`（`origin/main` 行号；动手前按函数名/文案 grep 复核）：
  - 第 36–39 行退出码常量：`kExitOk=0`、`kExitFail=1`、`kExitUsage=2`、`kExitMismatch=3`。
  - `usage()` 第 74–75 行是 `status` 两行说明，现为 `status [--json] [--data-dir <根>]` 与「只读汇总权重、抑制、用户词库、敲错表条数与快照数，并校验最新快照配对码（latest_ok）；--json 输出单行 JSON」。
  - `runStatus` 声明在第 2886 行：`int runStatus(const std::string &dataDir, bool hasDataDir, bool json, std::ostream &out, std::ostream &err)`；函数末尾（约第 2960 行）`return kExitOk;`。函数内 `latestOk` 已按最新快照三份表重算配对码得出（`snapshots.empty()` 或一份表都没有时为 `false`）。
  - 现有 `runStatus` 调用点共 15 处：4037、4091、4109、4124、4158、5023、9110、9130、9156、9162、9175、9181、9214、9221 行（`--selftest` 内）与 9538 行（`main` 的 `status` 分派）。改签名后这些调用点要同步传 `false`。
  - `main` 里 `status` 分派在 9515–9539 行：解析 `--json`、`--data-dir <根>` / `--data-dir=<根>`，其余参数一律 `usage(std::cerr); return kExitUsage;`（stdout 不写），然后 `return runStatus(dataDir, haveDataDir, json, std::cout, std::cerr);`。
  - `--selftest` 现有 status 断言 9 条：第 4032–4172 行 5 条（空根文本、权重与快照文本、根为空退 1、`--json` 空根、`--json` 权重与快照）与第 9105–9240 行 4 条（129 文本新字段、130 `--json` 新字段、131 篡改与无表快照、132 缺表计零），其中 4037/4091/4124/4158/9110/9130/9162/9214 等行的 `latest_ok` 期望值为假（0/false），篡改夹具可以直接复用 131 的写法。

## 要做

1. `usage()` 第 74–75 行：用法行改为 `status [--json] [--strict] [--data-dir <根>]`，说明补「--strict 在 latest_ok 为假时退 3（输出照常不变）」。其它子命令用法不动。
2. `runStatus` 加参数 `bool strict`（建议放在 `json` 之后、`out` 之前，全文件统一）：输出文本/JSON 逻辑完全不动，只在函数末尾返回处改为——`if (strict && !latestOk) return kExitMismatch; return kExitOk;`。读写失败路径（`root.empty()`、`readOptionalFile` 失败）仍先返回 `kExitFail`，不受 `strict` 影响。
3. `main` 的 `status` 分派：解析 `--strict`（精确匹配，重复出现也只置 `true`），`--strict=1` 等带值写法不识别，按现有 else 分支退 2 且 stdout 零字节；调用 `runStatus(dataDir, haveDataDir, json, strict, std::cout, std::cerr)`。其余子命令不改。所有既有 `runStatus` 调用点补 `false`（保持原行为）。
4. `--selftest` 在现读基数上 +4 条（现为 132 → 136），夹具放 `work` 下独立子目录：
   ① 有效最新快照（三份表齐全、目录名 = 三表原始字节拼接的 `digestOf(...).code`）：`runStatus(root, true, false, true, ...)` 退 0，输出与同根 `strict=false` 逐字节相同（七行含 `latest_ok=1`），前后 `snapshotRoot(root)` 相等；
   ② 篡改最新快照一字节后：`strict=true` 退 3、stderr 空、文本仍为原七行 `latest_ok=0`；同根 `strict=true, json=true` 退 3 且单行 JSON 与 `strict=false` 相同（`latest_ok:false`），只读不变；
   ③ 无快照根（只造 `learning/weights.tsv`）：`strict=true` 退 3、`latest=-`、`latest_ok=0`；同根 `strict=false` 退 0 且输出相同，不建 `learning/backups`；
   ④ `main` 分派参数面：真 CLI `./build/huixin-sync status --strict=1 --data-dir <根>` 退 2、stdout 零字节（也可在 selftest 里以独立进程调用或只做参数分派的等价断言；交付文档 §3 必须贴真 CLI 输出）。selftest 断言以 `runStatus` 或子进程实跑为准，须真的增加 4 条 PASS。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不改 `tools/sync.cpp`、`VERSION`、`docs/verification/b229.md` 之外的文件；不改 `status` 以外子命令行为；不改 `status` 输出字段、顺序、只读语义；不改 `--data-dir` 解析与错误文案。
- 不新增外部依赖（只用标准库与现有辅助函数）。
- 文档、注释、提交信息里不出现代理/IDE 工具名；文档里不写家目录点目录的绝对路径。

## 交付物

- `tools/sync.cpp` 的 `usage()`、`runStatus` 签名与返回码、`main` 分派 `--strict`、4 条新 `--selftest` 断言与既有调用点补参（总数 = 开工现读 total + 4）。
- `VERSION` 第三位 +1（开工 `cat VERSION` 现读后 +1；现为 `0.3.94` → `0.3.95`）。
- `docs/verification/b229.md`，必须有 `## 3. 原始输出`（PR 正文会自动摘这一节）：
  - `git diff origin/main --stat`（只应含 `VERSION`、`tools/sync.cpp`、`docs/verification/b229.md`）；
  - `cat VERSION` 与 `./build/huixin-sync --version`（两处一致）；
  - `./scripts/build.sh` 末尾 8 行（退出码 0）；
  - `./build/huixin-sync --selftest` 末五条 PASS 行与末行 `total=<基数+4> pass=<基数+4> fail=0`；
  - `./build/huixin-sync --help` 里 `status` 两行（含 `--strict` 说明）；
  - 真 CLI 演示（`mktemp -d` 造数据根、三份表、有效最新快照与其篡改）：`status --strict --data-dir <根>` 退 0 的七行原文；篡改一字节后 `status --strict --data-dir <根>` 退 3（贴 `echo $?`）与同样七行、同根不带 `--strict` 退 0；`status --strict --json` 篡改后退 3 与单行 JSON；无快照根 `--strict` 退 3、`latest=-`；`status --strict=1` 退 2 且 stdout 零字节；空根 `status --strict` 七行且 `find <根>` 零条；`sha256sum`/`find` 清单证明只读；
  - `./scripts/build.sh --deb` 出 `build/huixin-ime_<新版本>_amd64.deb`，`bash scripts/check-deb.sh build/huixin-ime_<新版本>_amd64.deb` 末行 `total=39 pass=39 fail=0`；
  - `bash scripts/check-cli-selftest.sh` 末行 `total=36 pass=36 fail=0`，sync 行为 `PASS huixin-sync --selftest (total=<基数+4> pass=<基数+4> fail=0)`、`PASS huixin-sync --version (huixin-sync <新版本>)`；
  - `git diff --check` 无输出。
- `## 4. 结论` 一节逐条核对上面 1–4 与 #1064 验收条目，写清每条对应 §3 哪段输出。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 25 轮，构建最多 4 次。**第 3 次 Bash 之前先建 `docs/verification/b229.md` 骨架**（节标题 + 口径写满），第 8 次之前必须改过 `tools/sync.cpp`。交付自检只认 `docs/verification/` 本轮有改动：文档缺失时整轮判废，代码连同分支一起丢。数字边跑边填，收尾必须给真实输出，不许只写「自动项全过」。
