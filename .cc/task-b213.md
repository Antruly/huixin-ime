# 任务：b213——huixin-sync verify：只读校验快照内容与配对码一致（task-b213，Closes #1016）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

## 背景

`huixin-sync` 的快照目录名就是三份学习表原始字节拼接后的配对码，但 `backups` / `restore` 只看目录名：快照被手工改过、拷坏、或从别的机器搬过来时，`restore` 照样照单全收。本单加只读子命令 `verify`：按与 `backup` 相同的固定顺序重读快照里的三份表，重算配对码并与目录名比对，不一致退 3。

## 已核实事实

- `origin/main` = `c49af9b`（b212 已合），`VERSION` = `0.3.78`，`tools/sync.cpp` 共 4229 行。
- `tools/sync.cpp`（`origin/main`）：
  - `usage()` 第 64–75 行；第 68–69 行是 `restore` 两行：
    `  restore [<配对码> | --latest] [--json] [--dry-run] [--data-dir <根>]`
    `                             把该快照里的学习表原样复制回数据根；--latest 不带码时取修改时间最新一份；--dry-run 只预览不写盘；--json 输出单行 JSON`
    第 75 行是退出码说明 `退出码: 0 成功，1 读写失败，2 用法错误或头行不对，3 配对码不匹配`。
  - 退出码常量第 36–39 行：`kExitOk = 0`、`kExitFail = 1`、`kExitUsage = 2`、`kExitMismatch = 3`。
  - `digestOf` 第 272 行，返回 `{sha256, code}`；`isSixDigits` 在 289 行；`resolveRoot` 在 330 行；
    `readAll` 前向声明在 1190 行、定义在 1554 行；`snapshotRoot` 在 1580 行。
  - `runBackup` 第 1193–1236 行：读 `learning/weights.tsv`、`userdict.txt`、`learning/typos.tsv` 三份原始字节按此顺序拼
    `material`，`code = digestOf(material).code`，`files` 为存在的表数，`bytes = material.size()`。
  - `collectSnapshots` 第 1249 行：扫 `learning/backups/` 下 6 位数字目录，按修改时间降序、同时间码字典序升序，返回
    `std::vector<SnapshotEntry>{code, time}`。
  - `runRestore` 第 1330 行、`runRestoreLatest` 第 1394 行、`runPrune` 第 1413 行、`runStatus` 第 1502 行。
    `runRestore` 对不存在的快照报 `err << "备份不存在: learning/backups/" << code << '\n'` 退 `kExitFail`。
  - `main()` 的 `restore` 分派在 4087–4135 行（参数循环与 `if (latest)` 分支可直接照抄成 `verify`），
    第 4136 行起是 `if (command == "prune") {`。
- `selftest()` 现有 **68** 条断言（`grep -c 'harness.check(' tools/sync.cpp` = 68），末行 `total=68 pass=68 fail=0`；
  最后一条断言（68）在 3693–3741 行，3742 行是 `std::filesystem::remove_all(work, ec);`，3743–3744 行打印 `total=…`。
  新断言追加在 3741 行之后、3742 行之前。新断言后 sync 自检总数应为 68 → 72。
- `docs/verification/b212.md` 记录：`./build/huixin-sync --selftest` 末行 `total=68 pass=68 fail=0`；
  `scripts/check-cli-selftest.sh` 整份 `total=36 pass=36 fail=0`；`scripts/check-deb.sh` 末行 `total=39 pass=39 fail=0`。
- 仓库惯例每个进 main 的 PR 第三位 +1（开工时 `cat VERSION` 现读，本轮为 `0.3.78` → `0.3.79`）。

## 要做

1. `usage()` 在 `restore` 两行（第 69 行）之后、`prune` 之前插入 `verify` 两行：
   `  verify [<配对码> | --latest] [--json] [--data-dir <根>]`
   `                             只读校验快照内容与配对码是否一致（按备份内三份表重算码）；--latest 取最新一份；--json 输出单行 JSON`
   其余行原样不动（退出码说明保持不变）。
2. 新增 `int runVerify(const std::string &code, bool latest, const std::string &dataDir, bool hasDataDir, bool json, std::ostream &out, std::ostream &err)`（放在 `runRestoreLatest` 之后、`runPrune` 之前）：
   - `resolveRoot` 拿数据根，空即退 `kExitFail`；`backupsDir = <root>/learning/backups`。
   - `latest` 为真：`collectSnapshots(backupsDir)`，空则 `err << "没有可检验的快照: learning/backups\n"` 退 `kExitFail`（stdout 零字节）；否则取 `front().code` 作为目录码。
   - 非 `latest`：`!isSixDigits(code)` 调 `usage(err)` 退 `kExitUsage`；`<backupsDir>/<code>` 不是目录则
     `err << "备份不存在: learning/backups/" << code << '\n'` 退 `kExitFail`（stdout 零字节）。
   - 依次读 `<backupsDir>/<目录码>/` 下的 `weights.tsv`、`userdict.txt`、`typos.tsv`：存在就把 `readAll` 的原始字节追加进 `material` 并 `++files`；`files == 0` 则
     `err << "备份里没有学习表: learning/backups/" << 目录码 << '\n'` 退 `kExitFail`（stdout 零字节）。
   - `const std::string recomputed = digestOf(material).code;`，`match = (recomputed == 目录码)`，`bytes = material.size()`。
   - 两种模式都照常打印（匹配与否都打）：
     - 文本一行：`backup=<目录码> code=<recomputed> files=<files> bytes=<bytes> match=<1 或 0>` 加换行；
     - `--json` 一行：`{"backup":"<目录码>","code":"<recomputed>","files":<files>,"bytes":<bytes>,"match":true|false}` 加换行。
   - 返回 `match ? kExitOk : kExitMismatch`；整条命令只读，不建目录、不写盘、不删任何快照。
3. `main()` 在 `restore` 分派之后、`if (command == "prune") {` 之前加 `verify` 分派：
   认 `--latest`、`--json`、`--data-dir <根>`、`--data-dir=<根>`、位置参数 `<配对码>`；其余未知 `-` 参数或多余位置参数
   `usage(std::cerr)` 退 `kExitUsage`；`(latest && haveCode) || (!latest && !haveCode) || (!latest && !isSixDigits(code))`
   时 `usage(std::cerr)` 退 `kExitUsage`（stdout 零字节）。`latest` 传 `runVerify(std::string(), true, …)` 之类的空码，
   非 `latest` 传 `code` 与 `false`（`runVerify` 内部判断顺序：先 `latest` 再 `isSixDigits`）。
4. `--selftest`：从 `total=68` 增至 72 且全绿。新增四条断言（夹具用 `work` 下独立子目录，写完记得在断言里核只读）：
   ① 正常快照：`backup` 后 `verify <码>` rc=0、stderr 空、stdout 恰为 `backup=<码> code=<码> files=3 bytes=<M> match=1\n`（`<M>` 为三份夹具原始字节之和），且前后 `snapshotRoot(root)` 相同；
   ② `--json` 与篡改：`verify <码> --json` 恰单行且 `"match":true`、`"code":"<码>"`；把快照 `weights.tsv` 改一处后 `verify <码>` rc=3、输出 `match=0` 且 `code=` 不等于目录码、`files=3`；再写完原内容复验 rc=0；
   ③ `--latest` 与错误分支：两个快照时 `verify --latest` 选修改时间最新那份且 rc=0；无参数、`<码> --latest`、`abc` 三者 rc=2 且 stdout 零字节；不存在码 rc=1、stderr 含 `备份不存在: learning/backups/`、stdout 零字节；空根 `verify --latest` rc=1、stderr 含 `没有可检验的快照`、stdout 零字节；
   ④ 空快照目录：手动建 `learning/backups/123456/` 空目录，`verify 123456` rc=1、stderr 含 `备份里没有学习表: learning/backups/123456`、stdout 零字节，且 `snapshotRoot(root)` 前后一致。
5. 新建 `docs/verification/b213.md`，五节：`## 1. 改动范围`、`## 2. 检查项与口径`、`## 3. 原始输出`、`## 4. 结论`、`## 5. 未覆盖项`。`## 3. 原始输出` 贴本分支上真实命令与原始输出：
   - `git diff origin/main --stat`（只应含 `VERSION`、`tools/sync.cpp`、`docs/verification/b213.md`）；
   - `cat VERSION` → `0.3.79`（开工先 `cat VERSION` 现读，在 `0.3.78` 基础上第三位 +1）；
   - `./scripts/build.sh` 末尾 8 行（退出码 0）；
   - `./build/huixin-sync --selftest` 完整逐条 PASS 行，末行 `total=72 pass=72 fail=0`；
   - `./build/huixin-sync --help` 里 `verify` 两行（含 `--latest`、`--json`、`--data-dir` 与「只读校验」）；
   - 真 CLI 演示（`mktemp -d` 造数据根，写三份学习表）：`backup` 后 `verify <码>` 文本行（match=1）；`verify <码> --json`；
     改快照 `weights.tsv` 一字节后 `verify <码>` 输出与退出码 3、`verify <码> --json`（`"match":false`）；恢复后复验 rc=0；
     `verify --latest`；`verify`（无参数）/`verify <码> --latest`/`verify abc` 退 2、stdout 0 字节；
     `verify 999999 --data-dir <根>` 退 1、stderr `备份不存在`、stdout 0 字节；空根 `verify --latest` 退 1、stderr `没有可检验的快照`；
     空目录 `learning/backups/123456` 下 `verify 123456` 退 1、stderr `备份里没有学习表`；前后 `find <根>` / `sha256sum` 证明 verify 不改盘；
   - `./scripts/build.sh --deb` 出 `build/huixin-ime_0.3.79_amd64.deb`，
     `bash scripts/check-deb.sh build/huixin-ime_0.3.79_amd64.deb` 末行 `total=39 pass=39 fail=0`；
   - `bash scripts/check-cli-selftest.sh` 末行 `total=36 pass=36 fail=0`，sync 行为
     `PASS huixin-sync --selftest (total=72 pass=72 fail=0)`，
     `PASS huixin-sync --version (huixin-sync 0.3.79)`；
   - `./build/huixin-sync --version` → `huixin-sync 0.3.79`；`git diff --check` 无输出。
6. `## 4. 结论` 逐条核对上面 1–5 与 #1016 的验收条目，写清每条对应 §3 哪段输出。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不改 `src/`、`data/`、`assets/`、`CMakeLists.txt`、`scripts/`，不改 `docs/verification/b2*.md` 与其它验收文档（`b213.md` 除外）。
- 不改其他子命令（`code` / `pack` / `bundle` / `pull` / `unbundle` / `diff` / `backup` / `backups` / `restore` / `prune` / `status`）的输出与退出码。
- 不加网络调用、随机数或新的时间戳输出；不引入第三方库。
- 文档、注释、提交信息里不出现代理/IDE 工具名；`docs/` 里不出现家目录点目录绝对路径。
- 不跑 `fcitx5`、`fcitx5 -rd`、`fcitx5-remote`、`dpkg -i`、`apt`、`systemctl`，不碰 `~/.config/fcitx5/`。

## 交付物

1. `tools/sync.cpp`：`verify` 子命令、`usage()` 与 `--selftest` 同步更新（总数 72）。
2. `VERSION` 由 `0.3.78` 改成 `0.3.79`。
3. 新建 `docs/verification/b213.md`，五节齐全，`## 3. 原始输出` 独立可看懂。
4. `./scripts/build.sh`、`./scripts/build.sh --deb`、`bash scripts/check-cli-selftest.sh`、
   `bash scripts/check-deb.sh build/huixin-ime_0.3.79_amd64.deb` 全部通过。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 8 轮，构建最多 3 次。

- 第 2 次 Bash 之前：`docs/verification/b213.md` 骨架已写出（五节标题齐全）。
- 第 5 次 Bash 之前：`tools/sync.cpp` 的 `runVerify`、分派、usage 与四条新断言已落地，`cat VERSION` 已改成 `0.3.79`。
- 第 7 次 Bash 之前：`./scripts/build.sh` 与 `./build/huixin-sync --selftest` 已通过，输出已贴进 `## 3. 原始输出`。
- 第 8 次 Bash 之前：`--deb` 与两份检查脚本的输出已贴进文档。
- 到预算还没做完就停，把现状写进 `docs/verification/b213.md` `## 4. 结论`，不硬撑。
