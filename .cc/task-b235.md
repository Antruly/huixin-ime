# 任务：b235——verify --all --quiet 只输出汇总（task-b235，Closes #1082）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

## 背景

`huixin-sync verify --all` 逐份打印每个快照的校验行再打印汇总，脚本里只想看「一共几份、坏了几份」时还得 `tail -1`，JSON 模式也总带一长串 `results` 数组。本单给 `verify --all` 补 `--quiet`：文本只打汇总行 `snapshots=<N> ok=<K> bad=<B>`，`--json --quiet` 只输出 `{"snapshots":N,"ok":K,"bad":B}`；退出码与错误路径完全不变。不带 `--quiet` 输出逐字节不变。

## 已核实事实

- `origin/main` = `805c017`（b234 已合，`VERSION=0.3.100`，`./build/huixin-sync --selftest` 为 `total=156 pass=156 fail=0`）。开工先 `cat VERSION` 现读，在其基础上第三位 +1（现为 `0.3.101`）；先跑 `./build/huixin-sync --selftest | tail -1` 现读 total，本单新增 4 条后总数 = 现读值 + 4（现为 160）。
- `tools/sync.cpp`（`origin/main` 行号；动手前按函数名/文案 grep 复核，合入后行号整体有位移）：
  - `usage()` 第 50 行起，`verify` 两行在第 71–72 行：第 71 行 `"  verify [<配对码> | --latest | --all] [--json] [--data-dir <根>]\n"`，第 72 行说明。其它子命令行一律不动。
  - `runVerifyAll` 定义在第 2969 行：`int runVerifyAll(const std::string &dataDir, bool hasDataDir, bool json, std::ostream &out, std::ostream &err)`；函数内先 `resolveRoot`，再 `collectSnapshots`，空快照写 stderr `没有可检验的快照: learning/backups` 退 1；逐份算 `VerifyAllResult{backup,code,files,bytes,match}` 并计 `ok`/`bad`；文本输出逐份 `backup=… code=… files=… bytes=… match=0|1\n` 再末行 `snapshots=<N> ok=<K> bad=<B>\n`；JSON 输出 `{"snapshots":N,"ok":K,"bad":B,"results":[{"backup":…,"code":…,"files":…,"bytes":…,"match":true|false},…]}\n`；返回 `bad == 0 ? kExitOk : kExitMismatch`。
  - `dispatchVerify` 定义在第 3059 行，参数循环在第 3068–3100 行左右（现有 `--json`/`--latest`/`--all`/`--data-dir <根>`/`--data-dir=<根>`/位置码），模式互斥校验在第 3101–3104 行，`all` 分派在第 3105–3107 行调用 `runVerifyAll(dataDir, haveDataDir, json, out, err)`。
  - `selftest()` 从第 3300 行开始；最后一条断言（编号 156，`backups 参数面 --detail=1 退 2 且重复 --detail 幂等`）在第 11240–11325 行附近，末尾 `std::filesystem::remove_all(work, ec);` 在第 11329 行。新断言追加在它之前（即 156 条之后、`remove_all` 之前）。现有 verify --all 断言在第 5691–5977 行，可参考夹具写法（`digestOf`、`writeAll`、`splitLines`、`dispatchVerify` 调用方式）。
- 现有 `./build/huixin-sync verify --all` 文本末行是 `snapshots=<N> ok=<K> bad=<B>`；`verify --all --json` 键序为 `snapshots`、`ok`、`bad`、`results`。无快照目录时退 1、stdout 零字节、stderr `没有可检验的快照: learning/backups`。

## 要做

1. `usage()` 第 71–72 行：用法行改为 `  verify [<配对码> | --latest | --all] [--json] [--quiet] [--data-dir <根>]\n`，说明行在「--all …」之后补「--quiet 仅与 --all 同用：只输出汇总（文本一行 snapshots=… ok=… bad=…，JSON 省略 results 数组）」；其它子命令用法与说明不动。
2. `runVerifyAll` 签名在 `err` 之后加 `bool quiet = false`（既有调用点保持默认行为）。`quiet` 只影响正常汇总输出，不影响 `resolveRoot` 失败、空快照报错、逐份读文件失败等路径（退出码与 stderr 均不变）：
   - 文本 + `quiet`：只输出一行 `snapshots=<N> ok=<K> bad=<B>\n`，不做任何逐份 `backup=…` 行；
   - JSON + `quiet`：只输出一行 `{"snapshots":N,"ok":K,"bad":B}\n`，键序固定，不出现 `results`、`backup`、`code`、`files`、`bytes`、`match`；
   - 退出码与不 quiet 相同：`bad == 0` 退 0，否则退 3。
3. `dispatchVerify` 解析 `--quiet`（只认精确 `--quiet`，`--quiet=1` 仍走未知参数退 2）；`--quiet` 必须与 `--all` 同用：`verify --quiet`、`verify <码> --quiet`、`verify --latest --quiet` 都按用法错误退 2、stdout 零字节、不写盘；`--quiet` 可与 `--json`、`--data-dir <根>`、`--data-dir=<根>` 任意组合，重复 `--quiet` 幂等。
4. 不带 `--quiet` 时 `verify` 三种模式（单码 / `--latest` / `--all`）的文本与 JSON 输出、退出码逐字节不变。
5. `--selftest` 在现读基数上 +4 条（现为 156 → 160），夹具放 `work` 下独立子目录，断言必须真增 4 条 PASS：
   ① 文本 quiet：造两份配对码正确（码 = `digestOf(weights + userdict + typos)` 前 6 位，目录名同码）的快照，调 `runVerifyAll(root, true, false, out, err, true)`：退 0、stderr 空、输出恰为一行 `snapshots=2 ok=2 bad=0\n`（不含 `backup=`/`code=`/`match=`）；
   ② JSON quiet：同夹具 `runVerifyAll(root, true, true, out, err, true)` 输出恰为 `{"snapshots":2,"ok":2,"bad":0}\n` 且不含 `results`；同夹具不 quiet 的 JSON 仍含 `"results":[{` 且以 `{"snapshots":2,"ok":2,"bad":0,"results":[` 开头；
   ③ 篡改 + quiet：同夹具再加一份目录名与内容不符的快照（如 `910000/weights.tsv` 写 `"x\n"`）：文本 quiet 退 3、输出恰为 `snapshots=3 ok=2 bad=1\n`；JSON quiet 退 3、输出恰为 `{"snapshots":3,"ok":2,"bad":1}\n`；
   ④ 参数面（直接调 `dispatchVerify` 或真 CLI）：`verify --quiet`、`verify <有效码> --quiet`、`verify --latest --quiet`、`verify --all --quiet=1` 均退 2、stdout 零字节；`verify --all --quiet --quiet --json --data-dir=<根>` 退 0 且输出单行 `{"snapshots":2,"ok":2,"bad":0}`；`verify --all --quiet --data-dir=<无快照的新根>` 退 1、stdout 零字节、stderr 含 `没有可检验的快照`。既有 156 条断言全部保持 PASS。
6. `VERSION` 第三位 +1（开工 `cat VERSION` 现读后 +1；现为 `0.3.100` → `0.3.101`）。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不改 `tools/sync.cpp`、`VERSION`、`docs/verification/b235.md` 之外的文件；不改 `verify` 单码/`--latest` 模式行为；不带 `--quiet` 时 `verify --all` 的文本与 JSON 输出逐字节不变；不改其它子命令用法与行为。
- 不新增外部依赖（只用标准库与现有辅助函数）。
- 文档、注释、提交信息里不出现代理/IDE 工具名；文档里不写家目录点目录的绝对路径（CI lint 会查）。

## 交付物

- `tools/sync.cpp` 的 `usage()` verify 两行、`runVerifyAll` 的 `quiet` 参数与 quiet 输出、`dispatchVerify` 的 `--quiet` 解析与模式校验、4 条新 `--selftest` 断言（总数 = 开工现读 total + 4）。
- `VERSION` 第三位 +1（现为 `0.3.100` → `0.3.101`）。
- `docs/verification/b235.md`，必须有 `## 3. 原始输出`（PR 正文自动摘这一节）：
  - `git diff origin/main --stat`（只应含 `VERSION`、`tools/sync.cpp`、`docs/verification/b235.md`）；
  - `cat VERSION` 与 `./build/huixin-sync --version` 两处一致；
  - `./scripts/build.sh` 末尾 8 行（退出码 0）；
  - `./build/huixin-sync --selftest` 末五条 PASS 行与末行 `total=<基数+4> pass=<基数+4> fail=0`；
  - `./build/huixin-sync --help` 里 `verify` 两行（含 `--quiet` 说明）；
  - 真 CLI 演示（`mktemp -d` 造数据根，造两份配对码正确快照 + 一份内容被篡改的快照）：`verify --all`、`verify --all --quiet` 的原文与行数、`verify --all --json`（含 `results`）与 `verify --all --json --quiet` 各一行原文；篡改后 `verify --all --quiet` 的退出码与输出；空根 `verify --all --quiet` 的退出码、`wc -c` stdout 零字节与 stderr；`verify --quiet`、`verify <码> --quiet`、`verify --all --quiet=1` 的退出码与 stdout 零字节；
  - `./scripts/build.sh --deb` 出 `build/huixin-ime_<新版本>_amd64.deb`，`bash scripts/check-deb.sh build/huixin-ime_<新版本>_amd64.deb` 末行 `total=39 pass=39 fail=0`；
  - `bash scripts/check-cli-selftest.sh` 末行 `total=36 pass=36 fail=0`，以及其中 sync 的 `PASS huixin-sync --selftest (total=<基数+4> pass=<基数+4> fail=0)` 与 `PASS huixin-sync --version (huixin-sync <新版本>)` 两行；
  - `git diff --check` 无输出。
- `## 4. 结论` 一节逐条核对上面 1–6 与 #1082 验收条目，写清每条对应 §3 哪段输出。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 25 轮，构建最多 4 次。**第 3 次 Bash 之前先建 `docs/verification/b235.md` 骨架**（节标题 + 口径写满），第 8 次之前必须改过 `tools/sync.cpp`。交付自检只认 `docs/verification/` 本轮有改动：文档缺失时整轮判废，代码连同分支一起丢。数字边跑边填，收尾必须给真实输出，不许只写「自动项全过」。
