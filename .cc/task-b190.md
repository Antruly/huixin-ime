# 任务：huixin-doctor 崩溃自助诊断（task-b190，Closes #944）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

closes: yes

## 背景

`docs/ROADMAP.md` M14 第二条是「b99 `huixin-doctor` 崩溃自助诊断」。现有 `huixin-doctor`（b125）只查数据根、学习表、词典、引擎、配置，不看崩溃证据；fcitx5 崩溃后用户只能自己翻 `journalctl --user -b` 猜原因。

本单给 `huixin-doctor` 加 `--crash <日志文件>`：读用户自己导出的日志**文件**（例如 `journalctl --user -b --no-pager > /tmp/fcitx5.log`），认崩溃信号行与堆栈帧，在报告里追加「崩溃」一节并给出处置建议。工具自身不起子进程、不读系统日志、不建 socket、不改任何文件。

## 已核实事实

均在 `origin/main 4b2bd53`（`VERSION=0.3.55`，`./build/huixin-doctor --version` 输出 `huixin-doctor 0.3.55`）上确认：

- `tools/doctor.h` 756 行、`tools/doctor.cpp` 707 行、`tools/doctor_probe.cpp` 1357 行；头文件即实现，探针直接调 `huixin::doctor::run()` / `parseArgs()`。
- `tools/doctor.h:54` `struct Options { std::string dir; bool tsv; bool json; }`；`:65` `helpText()`，`:76` 退出码行现为 `退出码: 0 全 ok，2 用法错误，3 有 warn，4 有 fail`；`:80` `parseArgs()`（认 `--dir` / `--data-dir` 的空格与等号两种写法、`--tsv` / `--json` 互斥）；`:228` `writeJson()`（顶层 `status/ok/warn/fail/rows`，rows 每项 `section/item/status/value`）；`:479` `writeRows()`；`:525` `adviceFor()`；`:671` `buildAdvice()`（每条 warn/fail 事实行出一条建议，末条兜底句「按上面这一项的提示处理后再跑一次本工具」）；`:689` `run()`。
- `tools/doctor.h:689` 的 `run()` 顺序：`parseArgs` → `checkRoot` → `checkLearning` → `checkDictionaries` → `checkEngine` → `checkConfig` → 数 `ok/warn/fail` → `buildAdvice` 追加建议节 → 追加结论行 `结论/总览 ok=N warn=N fail=N` → 按 `failCount>0 ? 4 : warnCount>0 ? 3 : 0` 返回。
- `tools/doctor.cpp:389` `selftest()` 现为 11 条断言，末行 `total=11 pass=11 fail=0`；夹具在 `mkdtemp` 临时目录里，`HOME`/`XDG_DATA_HOME`/`XDG_CONFIG_HOME` 全指到临时目录。
- `./build/huixin-doctor-probe` 末行 `total=107 pass=107 fail=0`；探针只用 `RunResult runDoctor(args)` 拿 `exitCode/out/err`，`findRow(out, needle)` 找含 needle 的行。
- `scripts/check-cli-selftest.sh` 的 `tools=(` 9 个工具含 `huixin-doctor`，末行 `total=36 pass=36 fail=0`，只校验 `--version` 形状、`--selftest` 末行 `^total=([0-9]+) pass=([0-9]+) fail=0$`、`--help` 首行 `用法: `，本单项数不变。
- `scripts/check-deb.sh` 末行现为 `total=39 pass=39 fail=0`；`CMakeLists.txt:317-328` 已有 `huixin-doctor` / `huixin-doctor-probe` 两个 target，本单不新增文件、不改 CMake。
- CI `lint` 的 docs 路径脱敏只放行 `~/.local/opt/huixin-deps/`、`~/.local/share/qingjian/`，验收文档里临时路径写 `/tmp/...` 或脱敏成 `~/...`。
- 本仓库惯例：每个进 main 的 PR 把 `VERSION` 第三位 +1（现 `0.3.55` → `0.3.56`）。

## 要做

1. `Options` 加 `std::string crashLog;`（空 = 未给 `--crash`）。`parseArgs` 认 `--crash <文件>` 与 `--crash=<文件>`：
   - 缺值报 `--crash 缺值`，空串报 `--crash 不能为空`，都返回 `ParseStatus::Error`（退 2）；
   - 可与 `--dir` / `--data-dir` / `--tsv` / `--json` 任意组合；重复给时取最后一个。
2. `helpText()` 加一行 `  --crash <文件>    读一份日志找崩溃证据（segfault / SIGSEGV / terminate / 断言），不改文件`，
   退出码行改成 `退出码: 0 全 ok，1 崩溃日志读不了，2 用法错误，3 有 warn，4 有 fail`。
3. 崩溃判定（写成 `detail::` 下的纯函数，便于探针直接调）：
   - 按行扫全文，一行命中下列任一即算 1 条崩溃行（同一行命中多个模式只算 1）：
     `Segmentation fault`、`段错误`、`Aborted`、`core dumped`、`SIGSEGV`、`SIGABRT`、`SIGBUS`、
     `SIGFPE`、`SIGILL`、`terminate called after throwing`、`Assertion .* failed`（`Assertion` 与 ` failed` 之间至少 1 个字符）；
   - 信号：从崩溃行里按出现顺序抽 `SIG` 后跟 1 个及以上大写字母的串，去重保序，`,` 连接；没有则 `无`；
   - 首次/末次时间：崩溃行开头形如 `YYYY-MM-DDTHH:MM:SS`（第 10 位是 `T`，后 8 位是 `HH:MM:SS` 且都是数字）就取这 19 个字符；没有则 `无`；
   - 命中帧：全文里去掉行首空白后以 `#0 `、`#1 ` … 开头（`#` + 连续数字 + 空格）且含 `huixin`、`fcitx5` 或 `libime` 的行，取最先出现的 3 行，行首空白去掉、`; ` 连接；没有则 `无`。
4. `run()` 里在 `checkConfig(rows)` 之后、数 `ok/warn/fail` 之前，`options.crashLog` 非空时追加「崩溃」节（节名 `崩溃`，顺序在 `配置` 后、`建议` 前）：
   - 先 `std::filesystem::status` 判存在与是否普通文件，再 `std::ifstream` 只读打开；不存在 / 不是普通文件 / 打不开 →
     `err << "huixin-doctor: 崩溃日志读不了: " << options.crashLog << '\n'` 之类原因，stdout 为空，`run()` 直接返回 1；
     这里不要先输出任何行；
   - 行：
     - `{崩溃, Ok, 日志, <路径> 存在 <bytes> 字节}`（字节数取实际读到的整份内容长度）；
     - `{崩溃, 崩溃行数==0?Ok:Fail, 崩溃行数, <n>}`；
     - `{崩溃, 崩溃行数==0?Ok:Fail, 信号, <列表或 无>}`；
     - `{崩溃, 崩溃行数==0?Ok:Fail, 首次时间, <时间或 无>}`；
     - `{崩溃, 崩溃行数==0?Ok:Fail, 末次时间, <时间或 无>}`；
     - `{崩溃, 命中帧非空?Fail:(崩溃行数==0?Ok:Warn), 命中帧, <符号或 无>}`。
   - `adviceFor()` 加 `section == "崩溃"` 分支：给可执行做法（看命中帧里涉及的库/符号；把日志连同 `huixin-doctor --version` 与 `fcitx5 --version` 输出贴到 issue；怀疑数据损坏先跑 `huixin-doctor --dir <根>`；仍崩就把 `<根>/learning` 改名后重试看是否与学习数据有关），不许落到末尾通用兜底句。
   - 不给 `--crash` 时输出与改动前**逐字节相同**（不新增任何行、不改任何计数）。
5. `tools/doctor.cpp` 的 `selftest()` 由 11 条加到 16 条（末行 `total=16 pass=16 fail=0`）：
   - ① `--help` 含 `--crash`；② `--crash` 缺值退 2、`--crash=` 空串退 2；
   - ③ 临时日志夹具（含时间戳行 + `Segmentation fault` + `SIGSEGV` + `#0 ... huixin ...` 两行）：
     `--dir <emptyRoot> --tsv --crash <log>` 退 4，输出含 `fail\t崩溃/崩溃行数\t`、`SIGSEGV`、`huixin`；
     `建议/崩溃/崩溃行数` 行存在且不含兜底句；
   - ④ 干净日志：`--dir <emptyRoot> --tsv --crash <clean>` 与不带 `--crash` 的退出码相同，且输出含 `崩溃/崩溃行数\t0`、不含 `fail\t崩溃/`；
   - ⑤ 不存在的日志路径退 1，stdout 为空、stderr 非空。
6. `tools/doctor_probe.cpp` 追加断言（原 107 条一条不能少、不能改期望）：
   - `parseArgs`：`--crash` 空格/等号写法、缺值、空串、与 `--tsv`/`--json` 组合；
   - 判定：同一行同时含 `SIGSEGV` 与 `core dumped` 只算 1 条崩溃行；信号去重保序；无时间戳时首次/末次为 `无`；
   - 命中帧最多 3 行、跳过不含 `huixin`/`fcitx5`/`libime` 的 `#N` 行；
   - 日志不存在退 1 且 stdout 空；夹具目录读前读后 SHA-256 快照一致（沿用现有辅助函数）；
   - 有崩溃时 `--json` 仍是单行、`fail` 计数含崩溃 fail、退出码 4；不带 `--crash` 的 `--tsv` 输出与旧快照一致（可在测试里先用不带 `--crash` 跑两遍比对，至少断言输出中无 `崩溃/` 字样）。
7. 验收文档 `docs/verification/b190.md`，五节：`## 1. 改动范围`、`## 2. 检查项与口径`、`## 3. 原始输出`、`## 4. 结论`、`## 5. 未覆盖项`；
   `## 3. 原始输出` 贴真实命令与原始输出（构建、selftest、probe、check-cli、check-deb、真跑 `--crash` 的 tsv/json），文件里不出现家目录绝对路径、不写工具名。

## 不许

- 不碰 `src/`、`CMakeLists.txt`、`scripts/`、其它工具。
- 不改 `--dir` / `--data-dir` / `--tsv` / `--json` 已有语义与输出；不给 `--crash` 时输出必须逐字节不变。
- 不起子进程、不读 `journalctl` / `/var/log` / 系统日志、不建 socket、不写任何文件（工具本身只读）。
- 不改 `VERSION` 第二位、不打 tag、不发 release；不写任何 AI/代理/IDE 工具名；不出现 `/home/<用户>/...` 绝对路径。
- 不跑 `fcitx5` / `dpkg -i` / `apt` / `systemctl`，不改 `~/.config/fcitx5/`。

## 交付物

- `tools/doctor.h`、`tools/doctor.cpp`、`tools/doctor_probe.cpp` 的改动（新逻辑都在 `doctor.h` 的 `huixin::doctor` 命名空间里，不新建源文件）。
- `VERSION` 第三位 +1：`0.3.55` → `0.3.56`。
- `docs/verification/b190.md`，含以下原始输出：
  - `./scripts/build.sh` 退出码 0；
  - `./build/huixin-doctor --selftest` 末行 `total=16 pass=16 fail=0`；
  - `./build/huixin-doctor-probe` 末行 `total=<新数> pass=<新数> fail=0`；
  - `bash scripts/check-cli-selftest.sh` 末行 `total=36 pass=36 fail=0`；
  - `./scripts/build.sh --deb` 出 `build/huixin-ime_0.3.56_amd64.deb`，`bash scripts/check-deb.sh build/huixin-ime_0.3.56_amd64.deb` 末行 `total=39 pass=39 fail=0`；
  - 真跑：一份崩溃夹具日志 + 一份干净日志，各贴 `huixin-doctor --dir <临时空根> --tsv --crash <日志>` 与加 `--json` 的完整原始输出与退出码（崩溃夹具必须退 4）；
  - `git diff --stat origin/main` 与 `git diff --check` 输出。

## 预算

最多 60 轮，构建最多 6 次。第 30 轮之前 `--crash` 判定与报告行必须落地并能跑通 selftest 夹具；第 45 轮之前 probe 与验收文档初稿落地。
