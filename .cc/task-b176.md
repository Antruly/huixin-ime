# 任务：huixin-dict 加 `--selftest`（task-b176，Closes #897）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

closes: yes

## 背景

`huixin-settings` 与 `huixin-theme` 都有 `--selftest`，`huixin-dict` 还没有：现在
`./build/huixin-dict --selftest` 落到未知子命令分支，打用法到 stderr 并退 2。
本单只补 `--selftest`，不改现有子命令行为与口径。

## 已核实事实

以下均在 `origin/main bbe8b4c`（`VERSION=0.3.41`）的 `build/huixin-dict` 上实测：

- `./build/huixin-dict --selftest` → 用法打 stderr，`rc=2`；`--version` 为
  `huixin-dict 0.3.41`；`--help` 末行是 `退出码: 0 成功，1 IO 失败，2 用法错误，4 找不到条目`。
- `tools/dict.cpp:461-467` 先扫 `--version`；`:471` 起 `argv[1]` 作 `command`：`--help|-h`
  打用法退 0，其余交给子命令分支；未知子命令打用法退 2。
- 现有子命令实测（临时目录 `--path "$t/u.txt"`，拼音用空格分隔，写盘时去空格）：
  - `add 你好 "ni hao"` → stdout `added=1`，`rc=0`，文件行 `你好\tnihao`；
  - 重复 `add 你好 "ni hao"` → `added=0`；加 `--json` → `{"added":0}`；
  - `list` → `你好\tnihao` 后接 `total=1 bad=0`；`list --json` →
    `{"entries":[{"word":"你好","pinyin":"nihao"}],"total":1,"bad":0}`；
  - `export "$t/e.txt"` → stdout `entries=1 file=<路径>`，文件首行 `# huixin-userdict v1`；
  - `import "$t/e.txt" --json` → `{"added":0,"skipped":1,"bad":0}`；
  - `remove 你好` → `removed=1`，`rc=0`；再删一次 → stderr `没有匹配的词: 你好`，`rc=4`；
  - `add 你好 "ni'hao"` → stderr `词或拼音不合法: 你好\tni'hao`，`rc=1`，不建文件；
  - `--path` 与 `--data-dir` 同时给时 `--path` 优先（写 p.txt，目录里没生成 userdict.txt）；
  - import 文件缺版本头行 → stderr `头行不是 # huixin-userdict v1: <路径>`，`rc=1`。
- 解析口径：`src/core/user_dict.cpp:80` `parseUserDictLine()`，拼音只认 `a-z` 与空格，
  写回时去掉空格；坏行/注释/空行语义见 `src/core/user_dict.h:13-20`。
- `--selftest` 先例：`tools/settings.cpp:2101-2121` `Harness`（`PASS\t名` / `FAIL\t名`），
  `tools/settings.cpp:4685-4686` 入口判定，`:4495` usage 行，末尾打
  `total=<n> pass=<n> fail=<n>` 并按 `fail==0` 决定退出码；脚本侧先例 `tools/huixin-theme:406-640`。
- 构建：`CMakeLists.txt:281-287` `huixin-dict` 只链 `huixin_core`，本单不需要新增源文件，
  也不需要改 `CMakeLists.txt`。
- `VERSION` 现为 `0.3.41`，动了 `tools/dict.cpp` 需升到 `0.3.42`。

## 要做

1. `tools/dict.cpp`：
   - `argv[1]` 精确等于 `--selftest`（放在 `--help/-h` 之后、子命令分发之前）时运行内置自检，
     全过退 0、有失败退 1；`usage()` 增一行 `--selftest      在临时目录里跑内置自检`。
   - 自检用 `mkdtemp` 建临时目录（必要时设 `HOME`/`XDG_DATA_HOME` 指向它），全部用临时
     `--path`/`--data-dir` 夹具，绝不读/写默认用户词库；结束后清理临时目录。
   - 逐项断言至少覆盖：add 新增（`added=1`、文件写 `词<TAB>去空格拼音`）、重复 add
     （`added=0` 且文件不变）、add `--json`、list 文本与 `--json` 字段/总数一致、export 头行
     与 `entries=` 行、import 正常/含坏行（`added/skipped/bad`）与缺头行退 1、remove 命中
     `removed=1` 与未命中退 4（stderr 原文）、坏拼音退 1 且不建文件、`--path` 优先于 `--data-dir`。
   - 输出口径同 `huixin-settings --selftest`：逐项 `PASS\t名字` / `FAIL\t名字`，末行
     `total=<n> pass=<n> fail=<n>`；建议抽一个 `Harness` 小结构，避免重复代码。
   - 直接调用现有的 `dictAdd/dictList/...` 函数并捕获 `std::ostringstream`，或在进程内
     复用同一分发路径；不要为了自检在仓库外写一次性脚本，也不要起子进程调 `fcitx5` 等。
2. 不带 `--selftest` 时现有五个子命令、`--json`、`--version`、`--help` 的输出与退出码逐字节不变；
   `--version` 的优先级不动（任意位置命中即退 0）。
3. `VERSION` 第三位 +1：`0.3.41` → `0.3.42`。
4. 新建 `docs/verification/b176.md`，按模板四节写全并贴原始输出。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不改 `src/`、`data/`、`assets/`、`scripts/`、`.github/`、`CMakeLists.txt`（本单不需要新增文件）、
  其它 `tools/*`、其它 `docs/*`；不改 `tools/dict.cpp` 里的解析/存储口径。
- 不执行 `fcitx5`、`fcitx5-remote`、`dpkg`、`apt`、`systemctl`；不碰 `~/.config/fcitx5/`；
  自检不得读写 `~/.local/share/huixin/userdict.txt`。
- 文档、注释、提交信息里不出现代理/IDE 工具名。
- 文档里不写 `/home/<用户>/` 绝对路径：夹具放 `mktemp -d` 临时目录，贴输出时把 `$HOME` 路径改写成 `~` 并注明已脱敏。

## 交付物

- `tools/dict.cpp` 的 `--selftest` 实现与 usage 行、`VERSION` 升到 `0.3.42`。
- `docs/verification/b176.md`，必须有 `## 3. 原始输出`（PR 正文会自动摘这一节）：
  - `./scripts/build.sh` 末尾 8 行；
  - `./build/huixin-dict --selftest` 的完整逐项行与末行 `total=... pass=... fail=...`、`rc=`；
  - 干净性证明：`tmp=$(mktemp -d); XDG_DATA_HOME="$tmp/d" HOME="$tmp/h" ./build/huixin-dict --selftest >/dev/null; echo rc=$?; find "$tmp" -type f` 显示没有默认词库/配置被创建（自检临时目录已清）；
  - 回归：临时 `--path` 下 `add`/`list`/`remove` 与 `--json` 各一条，以及 `--version`、`--help` 首行、未知子命令 `rc=2`；
  - `./scripts/build.sh --deb` 汇总行、`./scripts/check-deb.sh build/huixin-ime_0.3.42_amd64.deb` 末行、`cat VERSION`。
- `## 4. 结论` 一节逐条核对验收点。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 16 轮，构建最多 3 次。第 10 分钟前先建 `docs/verification/b176.md` 骨架，第 8 轮前改过
`tools/dict.cpp` 的 `--selftest` 入口。禁止仓库外一次性脚本（夹具用 `mktemp -d` 与普通命令）。

**第 10 分钟前先建 `docs/verification/b176.md` 骨架**（节标题 + 口径写满），再动 `tools/dict.cpp`。
交付自检只认 `docs/verification/` 本轮有改动：文档缺失时整轮判废，代码连同分支一起丢。
数字边跑边填，收尾必须给真实输出，不许只写「自动项全过」。
