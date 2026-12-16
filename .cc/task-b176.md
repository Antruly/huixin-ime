# 任务：huixin-dict 加 `--selftest`（task-b176，Closes #897）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

closes: yes

## 背景

`huixin-settings` 与 `huixin-theme` 都有 `--selftest`，`huixin-dict` 还没有：
`./build/huixin-dict --selftest` 落到未知子命令分支，打用法到 stderr 退 2（issue #897）。
本单只补 `--selftest`，不改现有子命令行为。只改 `tools/dict.cpp`、`VERSION`，新建
`docs/verification/b176.md`。

## 已核实事实

以下均在 `origin/main bbe8b4c`（`VERSION=0.3.41`）上核对。

- 现状实测（仓库根）：
  - `./build/huixin-dict --selftest` → 用法打到 stderr，`rc=2`。
  - `./build/huixin-dict --version` → `huixin-dict 0.3.41`，`rc=0`。
  - `./build/huixin-theme --selftest | tail -1` → `total=26 pass=26 fail=0`。
- `tools/dict.cpp` 结构：
  - `:28-40` `usage()`，已有 `--version` 行，没有 `--selftest` 行。
  - `:465-471` `main()` 先扫 `argv` 任意位置的 `--version`；`:472-480` `argc<2` 与 `--help/-h`；
    `:481-513` 摘 `--path`/`--data-dir`/`--json`；`:536-576` 子命令分发，其余落 `:575`
    `usage(std::cerr)` 退 2（`--selftest` 现在走这里）。
  - 退出码常量 `:20-23`（0 成功 / 1 IO / 2 用法 / 4 找不到条目）；导出头行常量 `:26`。
- 现有子命令口径（自检要照着断言；以下均有实测）：
  - `add`（`:126-164`）：先 `huixin::parseUserDictLine` 校验（`:132`），坏拼音（如 `ni'hao`）
    打 `词或拼音不合法: ...` 到 stderr 退 1 且不建文件；去空格拼音由 `parseUserDictLine` 做
    （`src/core/user_dict.h:17-19`、`src/core/user_dict.cpp:80-104`）；重复条目 `added=0`
    文件不动（`:144-155`）；写入后 `added=1`（`:162`），行格式 `词<TAB>去空格拼音`
    （`add 你好 "ni hao"` → 文件行 `你好<TAB>nihao`）。
  - `list`（`:166-192` 文本 `total=<n> bad=<m>`；`:212-247` JSON
    `{"entries":[{"word":...,"pinyin":...}],"total":<n>,"bad":<m>}`）。
  - `remove`（`:249-294`）：文件不存在或未命中退 4（`:258-261`、`:279-282`），命中打
    `removed=<n>`（`:291`）。
  - `export`/`import`（`:296-359` / `:361-461`）：导出 stdout `entries=<n> file=<路径>`，
    文件头行 `# huixin-userdict v1`（`:327`）；回导头行不对退 2（`:385-388`，**不是 1**），
    正常打 `added=<n> skipped=<n> bad=<n>`（`:457`）。
  - `--path` 优先于 `--data-dir`：`:514-530`（`path` 非空就不看 `dataDir`）。
- 数据根：`src/core/platform.h:10-12` `platform::dataDir()` 取 `$XDG_DATA_HOME/huixin`，
  缺省 `~/.local/share/huixin`；`src/core/user_dict.cpp:72-78` `defaultUserDictPath()` 拼
  `<数据根>/userdict.txt`。自检必须自己把 `HOME`、`XDG_DATA_HOME` 指到 `mkdtemp` 临时目录，
  不碰真实用户词库与真实 HOME。
- 同口径参考：`tools/settings.cpp:2101-2120` `Harness`（`PASS\t名字` / `FAIL\t名字`，
  末行 `total=<n> pass=<n> fail=<n>`）、`:2215-2245` `mkdtemp` 临时 HOME + `setenv`、
  `:4464-4470` `remove_all` 清理与汇总行、`:4685-4687` `main()` 里 `--help` 之后紧跟
  `command == "--selftest"` 分发。

## 要做

1. `tools/dict.cpp` 的 `main()` 在 `--help/-h` 之后、参数摘取与子命令分发之前，加
   `argv[1]` 精确等于 `--selftest` 的分支调用 `selftest()`；`usage()` 增一行
   `--selftest      在临时目录里跑内置自检`。
2. 实现 `selftest()`：在 `mkdtemp` 临时目录里跑（`HOME`、`XDG_DATA_HOME`、`XDG_CONFIG_HOME`
   都指到临时目录内），全程不碰默认用户词库与真实 HOME，结束时 `remove_all` 清理；
   输出口径同 `huixin-settings --selftest`：逐项 `PASS\t名字` / `FAIL\t名字`，末行
   `total=<n> pass=<n> fail=<n>`，全过退 0，有失败退 1。
3. 自检至少覆盖以下各项（每项一个具名用例，直接调现有函数或走 `main()` 同一套入口）：
   - `add` 新增打 `added=1`，文件内容为 `词<TAB>去空格拼音`；
   - 重复 `add` 同词同拼音打 `added=0`，文件字节不变；
   - `list` 文本行与 `--json` 的 `entries`/`total`/`bad` 字段及总数一致；
   - `export` 头行为 `# huixin-userdict v1`，回导（`import`）给出
     `added`/`skipped`/`bad` 三个数且数值符合夹具；
   - 坏拼音（如 `ni'hao`）退 1 且目标文件未被建出；
   - `remove` 命中打 `removed=1`，未命中退 4；
   - `--path` 优先于 `--data-dir`。
4. 不带 `--selftest` 时所有子命令输出、JSON、退出码逐字节不变。
5. 只改 `tools/dict.cpp`、`VERSION`（第三位 +1：`0.3.41` → `0.3.42`），新建
   `docs/verification/b176.md`。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不改 `src/`、`data/`、`assets/`、`tools/` 下其它文件、`CMakeLists.txt`、`scripts/`、
  `.github/`、其它 `docs/`。
- 不改任何现有子命令的行为、JSON 口径与退出码；`--selftest` 不得写默认用户词库或真实 HOME。
- 不执行 `fcitx5`、`fcitx5-remote`、`dpkg`、`apt`、`systemctl`；不碰 `~/.config/fcitx5/`。
- 文档、注释、提交信息里不出现代理/IDE 工具名。
- 文档里不写 `/home/<用户>/` 绝对路径：夹具放 `mktemp -d`，贴输出时把 `$HOME` 开头的路径
  改写成 `~` 并注明已脱敏。

## 交付物

- `tools/dict.cpp` 改动、`VERSION` 升到 `0.3.42`。
- `docs/verification/b176.md`，必须有 `## 3. 原始输出`（PR 正文会自动摘这一节）：
  - `./scripts/build.sh` 末尾 8 行；
  - `./build/huixin-dict --selftest` 全文（含末行 `total=<n> pass=<n> fail=0`）与 `rc=`；
  - 不碰真实数据证明：
    `tmp=$(mktemp -d); XDG_DATA_HOME=$tmp/data HOME=$tmp/home ./build/huixin-dict --selftest >/dev/null; ls -A "$tmp"` 无残留；
  - 回归：不带 `--selftest` 的 `add` / `list` / `list --json` / `export` / `import` /
    `remove` / 坏拼音 / `--path` 优先于 `--data-dir` 各一条原始输出与退出码，证明与改前一致；
  - `./scripts/build.sh --deb` 汇总行与
    `./scripts/check-deb.sh build/huixin-ime_0.3.42_amd64.deb` 末尾汇总行（36/36）。
- `## 4. 结论` 一节逐条核对验收点。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 20 轮，构建最多 3 次。第 3 次 Bash 之前写出 `docs/verification/b176.md` 骨架，
第 10 次之前改过 `tools/dict.cpp` 与 `VERSION`。
禁止仓库外一次性脚本（夹具用 `mktemp -d` 与普通命令）。

**第 10 分钟前先建 `docs/verification/b176.md` 骨架**（节标题 + 口径写满），再动代码。交付自检只认
`docs/verification/` 本轮有改动：文档缺失时整轮判废，代码连同分支一起丢。数字边跑边填，收尾必须给真实输出，
不许只写「自动项全过」。
