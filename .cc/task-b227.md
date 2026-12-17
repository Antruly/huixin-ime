# 任务：b227——diff --list --json 单行 JSON 附带逐条明细（task-b227，Refs #1058）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

## 背景

`huixin-sync diff` 的 `--list` 目前只能配文本输出：`runDiffCommand` 第 2156 行 `if (json && list)` 直接 `usage(err)` 退 2。其余子命令的 JSON 都已是单行机读格式。本单把 `--list` 与 `--json` 打通：JSON 前六个计数键不动，末尾追加 `items` 数组逐条给出与文本 `--list` 同序的明细；文件模式与 `--from-backup` 模式同口径；不带 `--list` 时 JSON 与文本输出逐字节不变。

## 已核实事实

- `origin/main` = `a86619f`（b226 已合），`VERSION` = `0.3.92`（开工先 `cat VERSION` 现读，在此基础上第三位 +1，应为 `0.3.93`），`tools/sync.cpp` 共 8988 行，`grep -c 'harness.check(' tools/sync.cpp` = 124。
- `tools/sync.cpp`（`origin/main`）：
  - `usage()` 第 62–63 行是 `diff` 的用法与说明（当前无 `--list` 与 `--json` 可同用的说明）。
  - `runDiffContent` 第 1866 行：签名 `int runDiffContent(const std::string &root, bool bundle, const BundleSections &sections, const std::string &weightsBody, bool list, bool json, std::ostream &out, std::ostream &err)`。weight 明细在 `weightLines` 里生成（第 1913–1919 行 add、第 1926–1932 行 changed，文本形如 `"+weight nihao -> 你好 w=0.3000 select"`、`"~weight ..."`），userdict/typos 明细来自 `countSegmentAdded(..., list ? &userdictLines : nullptr)` / `typosLines`（第 1894–1905 行区间）。
  - `runDiffContent` 的 JSON 输出在第 1941–1948 行：单行 `{"weights_added":N,"weights_changed":N,"weights_same":N,"weights_bad":N,"userdict_added":N,"typos_added":N}\n`；文本输出与 `if (list)` 明细循环在第 1949–1963 行（先 `weightLines`，再 `+userdict ` 前缀的 `userdictLines`，再 `+typos ` 前缀的 `typosLines`）。
  - `runDiffCommand` 第 2094 行：第 2156–2159 行 `if (json && list) { usage(err); return kExitUsage; }` 是唯一拒绝点；`runDiff`（第 1969 行）与 `runDiffFromBackup`（第 2013 行）都把 `list`、`json` 原样传给 `runDiffContent`，两种模式都可复用同一处实现。
  - `diff` 现有参数解析支持 `--list`、`--json`、`--verify`、`--code`、`--from-backup`、`--data-dir` 及其 `=` 形式；第 2170 行起有 `--from-backup` 与 `--code`/位置的互斥和码格式校验，不要动。
- `--selftest` 现有 124 条断言。与本题相关的既有断言：第 15 条 `diff --list 明细与计数一致`（第 3332 行起）、第 17 条 `diff --list bundle 两段明细`（第 3408 行起）、第 100 条 `diff --from-backup --list ...`（第 7019 行起）；末条 124 号结束于第 8685 行附近，`std::filesystem::remove_all(work, ec)` 在第 8687 行，末行 `total=` 打印在第 8688 行。
- `docs/verification/b226.md` 记录：`./build/huixin-sync --selftest` 末行 `total=124 pass=124 fail=0`；`scripts/check-cli-selftest.sh` 末行 `total=36 pass=36 fail=0`；`scripts/check-deb.sh` 末行 `total=39 pass=39 fail=0`；`build/huixin-ime_0.3.92_amd64.deb`。

## 要做

1. `usage()` 第 62–63 行 `diff` 说明补一句：`--list` 与 `--json` 可同用，JSON 在六个计数键后追加 `items` 数组（逐条明细，顺序与文本 `--list` 一致）；其余文字与其它子命令用法不动。
2. 删掉 `runDiffCommand` 第 2156–2159 行的 `if (json && list)` 拒绝分支，使文件模式与 `--from-backup <码>|latest` 模式都接受 `--list --json`。原有互斥与错误分支（同时给文件和 `--from-backup`、同时给 `--code` 与 `--from-backup`、非法码、缺值、未知 `-` 参数等）保持原样。
3. `runDiffContent` 的 JSON 分支：
   - `json && !list`：输出与改造前逐字节相同（第 1941–1948 行的六个键与顺序、`\n` 结尾一律不动）；
   - `json && list`：同一行 JSON 在 `"typos_added":N` 后追加 `,"items":[...]` 再收尾 `}\n`，键顺序固定为 `weights_added`、`weights_changed`、`weights_same`、`weights_bad`、`userdict_added`、`typos_added`、`items`；
   - `items` 顺序与文本 `--list` 完全一致：先按 `weightLines` 生成顺序（add / changed，same 不进），再 `userdictLines`，再 `typosLines`。
4. `items` 元素形状（键顺序固定）：
   - weight：`{"kind":"weight","op":"add","pattern":"<pattern>","target":"<target>","w":"0.3000","source":"<source>"}` 或 `"op":"changed"`；`w` 用与文本相同的 `%.4f` 格式化字符串；
   - userdict：`{"kind":"userdict","op":"add","line":"<原始行>"}`；
   - typos：`{"kind":"typos","op":"add","line":"<原始行>"}`。
   - 字符串转义：`\` → `\\`、`"` → `\"`、`\n`/`\r`/`\t` → `\n`/`\r`/`\t`（两字符转义序列），其余 `<0x20` 控制字符 → `\u00XX`；可加一个只在本文件内使用的 `jsonEscape` 辅助函数。
   - `--list --json` 全程只读：不建目录、不写盘，数据根与快照树前后逐字节不变。
5. 文本模式（`!json`）：`--list` 与否的输出逐字节不变（第 1949–1963 行原样）。
6. `--selftest` 124 → 128 条（夹具放 `work` 下独立子目录），新增 4 条断言：
   ① **文件模式 `--list --json`**：造含 weight 新增、weight 变化、weight 相同、userdict 新增（含 `"` 与制表符的行）、typos 新增的导出文件与数据根；断言 rc=0、stderr 空、输出恰为预期的单行 JSON（六计数 + `items` 逐项精确比对，含转义后的 `line` 与 `w` 四位小数字符串）、计数与同夹具文本 `--list` 的计数行一致、`items` 顺序为 weight→userdict→typos；
   ② **`--from-backup --list --json`**：在等价快照（三份表文件）上跑 `runDiffCommand({"--from-backup", code, "--list", "--json", "--data-dir", root}, ...)`，输出与等价包文件模式 `--list --json` 逐字节相同；快照目录与数据根的文件清单 + 逐文件 sha256/字节前后一致（只读）；
   ③ **空差异与错误分支**：空差异数据根上 `--list --json` 输出 `..."items":[]`、计数全 0；错码 `--code 999999 --list --json` rc=3、stdout 零字节、stderr `配对码不匹配\n`；`--from-backup` 与文件同给、`--list --json --verify`（文件模式）仍 rc=2、stdout 零字节；
   ④ **旧口径逐字节不变**：同夹具上 `--json` 不带 `--list` 输出恰为旧六键行、`--list` 不带 `--json` 输出恰为旧文本行（与改造前字面量比对）。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不改 `tools/sync.cpp` 与 `VERSION`、`docs/verification/b227.md` 之外的文件；不改 `diff` 以外的子命令行为；不改不带 `--list` 时的 JSON/文本输出；不改 `diff` 的 `--verify`、`--from-backup`、`--code` 语义与错误码。
- 不新增外部依赖（只用标准库与现有辅助函数）。
- 文档、注释、提交信息里不出现代理/IDE 工具名；文档里不写家目录点目录的绝对路径。

## 交付物

- `tools/sync.cpp` 的 `usage()` `diff` 说明、删 `if (json && list)` 拒绝、`runDiffContent` 的 `items` JSON 输出与转义辅助、4 条新 `--selftest` 断言（总数 124 → 128）。
- `VERSION` 第三位 +1（`0.3.92` → `0.3.93`，开工现读）。
- `docs/verification/b227.md`，必须有 `## 3. 原始输出`（PR 正文会自动摘这一节）：
  - `git diff origin/main --stat`（只应含 `VERSION`、`tools/sync.cpp`、`docs/verification/b227.md`）；
  - `cat VERSION` → `0.3.93`；
  - `./scripts/build.sh` 末尾 8 行（退出码 0）；
  - `./build/huixin-sync --selftest` 末四条 PASS 行与末行 `total=128 pass=128 fail=0`；
  - `./build/huixin-sync --help` 里 `diff` 两行（含 `--list` 与 `--json` 同用说明）；
  - 真 CLI 演示（`mktemp -d` 造数据根、快照与含引号/制表符的包）：`diff <包> --code <码> --list --json` 的单行 JSON、`diff --from-backup <码> --list --json` 与前者逐字节一致、空差异 `"items":[]`、错码 rc=3 且 stdout 零字节、不带 `--list` 的 `--json` 与旧六键一致、`sha256sum` 清单证明只读；
  - `./scripts/build.sh --deb` 出 `build/huixin-ime_0.3.93_amd64.deb`，`bash scripts/check-deb.sh build/huixin-ime_0.3.93_amd64.deb` 末行 `total=39 pass=39 fail=0`；
  - `bash scripts/check-cli-selftest.sh` 末行 `total=36 pass=36 fail=0`，sync 行为 `PASS huixin-sync --selftest (total=128 pass=128 fail=0)`、`PASS huixin-sync --version (huixin-sync 0.3.93)`；
  - `./build/huixin-sync --version` → `huixin-sync 0.3.93`；`git diff --check` 无输出。
- `## 4. 结论` 一节逐条核对上面 1–6 与 #1058 验收条目，写清每条对应 §3 哪段输出。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 25 轮，构建最多 4 次。**第 3 次 Bash 之前先建 `docs/verification/b227.md` 骨架**（节标题 + 口径写满），第 8 次之前必须改过 `tools/sync.cpp`。交付自检只认 `docs/verification/` 本轮有改动：文档缺失时整轮判废，代码连同分支一起丢。数字边跑边填，收尾必须给真实输出，不许只写「自动项全过」。
