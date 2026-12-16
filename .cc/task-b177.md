# 任务：huixin-import 加 `--selftest`（task-b177，Closes #901）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

closes: yes

## 背景

`huixin-settings`、`huixin-theme`（b174）与 `huixin-dict`（b176）都有 `--selftest`，
`huixin-import` 还没有：`./build/huixin-import --selftest` 落到未知参数分支，
打 `未知参数: --selftest` 加用法到 stderr，退 2（issue #901）。
本单只补 `--selftest`，不改现有导入行为。只改 `tools/import.cpp`、`VERSION`，新建
`docs/verification/b177.md`。

## 已核实事实

以下均在 `origin/main 03c2174`（`VERSION=0.3.42`）上核对。

- 现状实测（仓库根）：
  - `./build/huixin-import --selftest` → stderr `未知参数: --selftest` 加用法，`rc=2`。
  - `./build/huixin-import --version` → `huixin-import 0.3.42`，`rc=0`。
  - `./build/huixin-import --help` → 用法打到 stderr，`rc=0`。
- `tools/import.cpp`（134 行）结构：
  - `:24-29` `printUsage()`，已列 `--version` / `--data-dir` / `--json`，没有 `--selftest` 行。
  - `:33-39` `main()` 开头先扫 `argv` 任意位置的 `--version`；`:41-87` 参数解析，
    `--from`/`--to`/`--data-dir` 缺值退 2，未知参数打 `未知参数: ...` 退 2；
    `:79-81` `--help/-h` 退 0；`:88-91` 缺 `--from` 退 2；`:92-97` `--to` 优先于
    `--data-dir`，都没有就取 `huixin::importer::defaultDataHome()`；`:98-101` 拿不到数据目录退 2；
    `:109-112` `runImport` 失败把 `error` 打到 stderr 退 2。
  - `:114-134` 汇总：`weights = wroteWeights ? words : 0`，`weightsSkipped = wroteWeights ? 0 : words`，
    `ngram = wroteNgram ? ngram : 0`；文本行
    `weights=<n> weights_skipped=<n> bad_lines=<n> ngram=<n> ngram_bad_lines=<n>`；
    `--json` 单行为 `{"weights":..,"weights_skipped":..,"bad_lines":..,"ngram":..,"ngram_bad_lines":..}`；
    未写且 `words>0` 时 stderr 打 `已有产物未覆盖；加 --replace 重写`；返回 0。
- `tools/import_core.cpp`（237 行）口径：
  - `:77-91` `runImport`：`from` 不是目录 → `源目录不存在: <from>`；打不开
    `<from>/user-choices.tsv` → `读不到 user-choices.tsv`。
  - `:92-129` choices 解析：跳过空行与 `#` 开头行；列数 `<3` 或 pattern/target 为空或
    第 3 列不是正数（`parseCount`，`<=0` 或非数字都算坏）→ `++badLines`；
    pattern 开头的 `^` 剥掉（简拼前缀）；同 `(pattern,target)` 合并计数。
  - `:130-163` ngram 解析：读 `<from>/user-ngram.tsv`（不存在不算错），空行与 `#` 跳过；
    只有 3 列或 4 列合法，4 列时第 2 列不能为空，末列必须正数，否则 `++ngramBadLines`；
    合法行原样保留。
  - `:165-168` `result.words = rows.size()`；`dryRun` 到此返回（CLI 没有该开关，自检可直接调 `runImport` 覆盖）。
  - `:170-231` 写盘：建 `<to>/learning`；只有 `rows` 非空且（`replace` 或 `weights.tsv` 不存在）才写；
    权重行 8 列：`pattern\ttarget\t<weight %.4f>\t<count>\t<count>\t<now>\t<now>\timport`，
    `weight = count / 同 pattern 最大 count`；`ngram>0` 才写 `<to>/learning/ngram.tsv`；
    `wroteWeights` / `wroteNgram` 置真。
- 夹具实测（临时目录，`./build/huixin-import --from <src> --to <dst>`）：
  - `src/user-choices.tsv` 四行：`nihao<TAB>你好<TAB>9`、`nihao<TAB>尼好<TAB>3`、
    `^zg<TAB>这个<TAB>5`、`bad<TAB>row`；`src/user-ngram.tsv` 两行：`我<TAB>你<TAB>8`、`前<TAB>后<TAB>x`。
  - 首次跑：`weights=3 weights_skipped=0 bad_lines=1 ngram=1 ngram_bad_lines=1`，`rc=0`；
    `dst/learning/weights.tsv` 三行（`nihao\t你好\t1.0000\t9\t9\t<时间>\t<时间>\timport`、
    `nihao\t尼好\t0.3333\t3\t3\t…\timport`、`zg\t这个\t1.0000\t5\t5\t…\timport`）；
    `dst/learning/ngram.tsv` 只有 `我\t你\t8`。
  - 再跑一次（不带 `--replace`）：`weights=0 weights_skipped=3 bad_lines=1 ngram=0 ngram_bad_lines=1`，
    stderr 有 `已有产物未覆盖；加 --replace 重写`，`weights.tsv` 字节不变，`rc=0`。
  - 加 `--json` 再跑：`{"weights":0,"weights_skipped":3,"bad_lines":1,"ngram":0,"ngram_bad_lines":1}`。
  - `--from <不存在的目录>`：stderr `源目录不存在: <路径>`，`rc=2`。
- 数据根：`tools/import_core.cpp:66-75` `defaultDataHome()` 取 `$XDG_DATA_HOME/huixin`，
  缺省 `$HOME/.local/share/huixin`。自检必须自己把 `HOME`、`XDG_DATA_HOME` 指到 `mkdtemp` 临时目录，
  不碰真实学习数据与真实 HOME。
- 同口径参考：`tools/settings.cpp:2101-2120` `Harness`（`PASS\t名字` / `FAIL\t名字\t详情`，
  末行 `total=<n> pass=<n> fail=<n>`）、`tools/settings.cpp:2215-2245` `mkdtemp` 临时 HOME + `setenv`、
  `tools/settings.cpp:4685-4687` `main()` 里 `--help` 之后紧跟 `--selftest` 分发。
  `./build/huixin-dict --selftest` 末行是 `total=8 pass=8 fail=0`。

## 要做

1. `tools/import.cpp` 的 `main()` 里，在 `--version` 扫描之后、参数解析之前，加
   `argc >= 2 && std::string(argv[1]) == "--selftest"` 的分支调用 `selftest()`；
   `printUsage()` 增一行 `--selftest      在临时目录里跑内置自检`。
2. 实现 `selftest()`：在 `mkdtemp` 临时目录里跑（`HOME`、`XDG_DATA_HOME`、`XDG_CONFIG_HOME`
   都指到临时目录内），结束时 `remove_all` 清理；输出口径同 `huixin-settings --selftest`：
   逐项 `PASS\t名字` / `FAIL\t名字`，末行 `total=<n> pass=<n> fail=<n>`，全过退 0，有失败退 1。
3. 自检至少覆盖以下各项（每项一个具名用例；CLI 输出与退出码走 `main()` 可测的部分，
   或直接调 `huixin::importer::runImport` 并断言 `ImportResult` 字段）：
   - 缺 `--from` 退 2；`--from` 指向不存在目录时 stderr 含 `源目录不存在` 且退 2；
   - 首次导入：`weights` / `bad_lines` / `ngram` / `ngram_bad_lines` 与夹具一致；
   - `--json` 单行五字段与文本口径一致；
   - `weights.tsv` 行 8 列、`^` 前缀被剥、权重按同串最大次数归一（1.0000 / 0.3333）、末列 `import`；
     `ngram.tsv` 只留合法行；
   - 已有 `weights.tsv` 时不带 `--replace` 跳过（`weights=0`、`weights_skipped=N`、文件字节不变），
     带 `--replace` 才重写；
   - `--to` 优先于 `--data-dir`；`--data-dir` 单独给时产物落 `<data-dir>/learning/weights.tsv`；
   - 坏行（列数不够 / 计数非正 / ngram 4 列第 2 列为空）计入 `bad_lines` / `ngram_bad_lines` 且不落盘。
4. 不带 `--selftest` 时所有参数、文本输出、JSON、退出码逐字节不变。
5. 只改 `tools/import.cpp`、`VERSION`（第三位 +1：`0.3.42` → `0.3.43`），新建
   `docs/verification/b177.md`。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不改 `src/`、`data/`、`assets/`、`tools/import_core.cpp`、`tools/import_core.h`、其它 `tools/` 文件、
  `CMakeLists.txt`、`scripts/`、`.github/`、其它 `docs/`。
- 不改现有参数解析、导入行为、JSON 口径与退出码；`--selftest` 不得写默认数据根或真实 HOME。
- 不执行 `fcitx5`、`fcitx5-remote`、`dpkg`、`apt`、`systemctl`；不碰 `~/.config/fcitx5/`。
- 文档、注释、提交信息里不出现代理/IDE 工具名。
- 文档里不写 `/home/<用户>/` 绝对路径：夹具放 `mktemp -d`，贴输出时把 `$HOME`/`$XDG_DATA_HOME`
  开头的路径改写成 `~` 或 `<临时目录>` 并注明已脱敏。

## 交付物

- `tools/import.cpp` 改动、`VERSION` 升到 `0.3.43`。
- `docs/verification/b177.md`，必须有 `## 3. 原始输出`（PR 正文会自动摘这一节）：
  - `./scripts/build.sh` 末尾 8 行；
  - `./build/huixin-import --selftest` 全文（含末行 `total=<n> pass=<n> fail=0`）与 `rc=`；
  - 不碰真实数据证明：
    `tmp=$(mktemp -d); XDG_DATA_HOME=$tmp/data HOME=$tmp/home ./build/huixin-import --selftest >/dev/null; ls -A "$tmp"` 无残留；
  - 回归：不带 `--selftest` 的首次导入 / 跳过 / `--json` / `--replace` / `--to` 与 `--data-dir` /
    源目录不存在 / 缺 `--from` 各一条原始输出与退出码，证明与改前一致；
  - `./scripts/build.sh --deb` 汇总行与
    `./scripts/check-deb.sh build/huixin-ime_0.3.43_amd64.deb` 末尾汇总行（36/36）。
- `## 4. 结论` 一节逐条核对验收点。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 20 轮，构建最多 3 次。第 3 次 Bash 之前写出 `docs/verification/b177.md` 骨架，
第 10 次之前改过 `tools/import.cpp` 与 `VERSION`。
禁止仓库外一次性脚本（夹具用 `mktemp -d` 与普通命令）。

**第 10 分钟前先建 `docs/verification/b177.md` 骨架**（节标题 + 口径写满），再动代码。交付自检只认
`docs/verification/` 本轮有改动：文档缺失时整轮判废，代码连同分支一起丢。数字边跑边填，收尾必须给真实输出，
不许只写「自动项全过」。
