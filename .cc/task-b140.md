# 任务：学习表保留一代 `.bak`，主文件整份不可用时回退并明示（task-b140，Refs #784（独立 issue，合并时关闭））

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

## 背景

学习表是用户唯一的自带数据。现在写盘只保一份、读盘只读主文件：文件一旦被外部工具截断或写坏，
内存里就是空表，命令全部「正常」返回，用户几个月的学习静默清零。本单加一代备份与读盘回退，
并把回退状态露出来（CLI 与 doctor 各一处），不改行格式。

## 已核实事实

以下均在本机 `origin/main b454896`（`VERSION=0.3.37`）上复现，路径行号即当前文件。

- 写盘：`GlobalLearner::writeFileAt()` 在 `src/core/global_learner.cpp:1830-1863`，
  `tmp = target + ".tmp"` → `ofstream` 写 → `std::filesystem::rename(tmp, target, ec)`。
  写失败只 `remove(tmp)` 后返回 false，**不保留上一代**。
- 读盘：`GlobalLearner::reload()` 在 `src/core/global_learner.cpp:1286-1371`：
  `std::ifstream input(path_)`，坏行 `++bad; badLines.push_back(line)`；
  `if (!input.eof() && input.bad()) return false;` 之外一律 `return true`，
  也就是**打不开、或全是不合法行时也返回 true，`entries_` 为空**，`badLines_`（:358 声明）记坏行数。
- 调用点：`writeFile()`（:1826）→ `writeFileAt(path_, …)`；日志表 `journalPath_` 也走 `writeFileAt`（:1891），
  本单的 `.bak` 只针对 `path_`（`learning/weights.tsv`），日志表行为不许变。
- CLI：`learn list` 在 `tools/settings.cpp:830-857`，每行
  `pattern \t target \t w(%.4f) \t nEff \t sessions \t source`，末尾 `total=<n>`；`kExitOk` / `kExitFail` 现有码不变。
- doctor：学习表一节 `checkLearning()` 在 `tools/doctor.h:244-319`，事实行经 `Row{Status, name, value}`
  由 `writeRows()`（:378 起）打印；建议行由 `buildAdvice()`（:564 起）生成，`Status::Ok` 不生成建议。
- 现状实测（**未改动代码上就是红的**，照抄可复现；`$T` 为临时数据根，未碰真实 `~/.local/share/huixin`）：

```text
$ printf 'wrzs\t无人值守\t1.0000\t3\t3\t2026-12-07T21:06:42\t2026-12-07T21:06:42\timport\t0\n' \
    > $T/huixin/learning/weights.tsv
$ XDG_DATA_HOME=$T ./build/huixin-settings learn list
wrzs	无人值守	1.0000	3	3	import
total=1

$ printf 'garbage\n!!!!\nnope\n' > $T/huixin/learning/weights.tsv
$ XDG_DATA_HOME=$T ./build/huixin-settings learn list
total=0
$ echo $?
0
$ ls $T/huixin/learning/
weights.tsv          # 没有 .bak，也没有任何提示
```

- 相关探针现状（改前基线，改后必须同数）：`./build/huixin-session-probe --cases tests/session/cases.tsv`
  → `total=38 pass=38`；`huixin-unlearn-probe`、`huixin-retop-probe`、`huixin-learn-report-probe` 全绿。

## 要做

1. **写盘留一代备份**：在 `writeFileAt()` 里，`rename(tmp, target)` **之前**把现有 `target` 复制成
   `target + ".bak"`（`std::filesystem::copy_file` + `overwrite_existing`，用 `error_code` 重载，不抛）。
   `target` 不存在时跳过。`.bak` 复制失败只忽略，**不许因此让本次写盘失败、不许重试、不许阻塞 flush**。
   `journalPath_` 的写盘不建 `.bak`（用参数或另一入口区分，别把日志表也复制一份）。
2. **读盘回退**：`reload()` 里，只有下面两种情形才改读 `path_ + ".bak"`——
   （a）主文件打不开（`!input`）；（b）主文件非空、但一条合法行都没解析出来（`loaded` 与 `loadedSuppress` 皆空且 `bad > 0`）。
   主文件解析出 ≥1 条合法行时**一律用主文件**，哪怕同时有坏行（不许拿旧备份盖掉新数据）。
   回退读成功时用 `.bak` 的内容填 `entries_`/`suppress_`/`syncedDisk_`，`badLines_` 按 `.bak` 的坏行计。
3. **状态可观察**：`GlobalLearner` 加只读访问器 `const char *loadSource() const`
   （返回 `"main"` / `"bak"` / `"none"`；`"none"` = 没读过盘或主/备都不可用）。
   `learn list`（`tools/settings.cpp`）在 `total=` 之前打一行 `source=<值>`；
   `huixin-doctor` 的 `checkLearning()` 在回退时追加一条 `Status::Warn` 事实行
   （名字形如 `学习/weights.tsv 回退`，值里写 `.bak` 与条数），非回退时不加这一行。
4. **用例**：`tools/learn_probe.cpp` 增三条断言（`check()` 风格与现有一致）：
   主文件正常 → `loadSource()=="main"`；主文件全坏 + `.bak` 有一条合法行 → `entries` 非空且 `"bak"`；
   连写两次 `flush()` → `.bak` 存在且 sha256 等于第一次写盘后主文件的 sha256（用 `std::hash` 不行，按字节比）。
   夹具落 `build/` 下、跑完删掉；不新增仓库外一次性脚本。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不改 `learning/weights.tsv` / `.bak` / `undo.tsv` 的行格式，不改 `src/fcitx5/`，不动 `tools/huixin-theme`。
- 不在 `keyEvent` 路径上加 IO（本单的写盘全在 `writeNow()` 线程里）。
- 不为了让用例变绿去改 `tests/` 下既有期望值。
- 文档、注释、提交信息里不出现代理/IDE 工具名。
- 文档里不写家目录绝对路径（CI `lint` 会判红）；命令写 `$HOME/…`，输出里的路径改写成 `~/…`。

## 交付物

- `src/core/global_learner.h`（`loadSource()` 声明 + 成员）、`src/core/global_learner.cpp`（`.bak` 写 + 回退读 + 状态）、
  `tools/settings.cpp`（`learn list` 的 `source=` 行）、`tools/doctor.h`（回退 warn 行）、`tools/learn_probe.cpp`（三条断言）。
- `VERSION` 第三位 +1（**开工时 `cat VERSION` 现读，取当前值 +1**，不要照抄本单里的 0.3.37）。
- `docs/verification/b140.md`，必须有 `## 3. 原始输出`（PR 正文会自动摘这一节）：
  - §2 改前红：上面两段 `learn list` 原始输出 + `ls` 结果（在未改动的 `origin/main` worktree 上跑）；
  - §3 改后：主文件全坏 + `.bak` 有一行 → `total=1` 且 `source=bak`；主文件正常 → 与改前逐字节相同且 `source=main`；
    两次 `flush()` 后 `.bak` 与第一次主文件的 sha256 相同；
  - `huixin-doctor` 回退时那一行 warn 原始输出；
  - `ctest` 汇总行、`huixin-session-probe` 的 `total=/pass=` 行、`./scripts/build.sh` 末尾 8 行、`--deb` 与 `check-deb.sh` 汇总行。
- `## 4. 结论` 一节逐条核对验收点。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 120 轮，构建最多 6 次。

**第 3 次 Bash 之前先建 `docs/verification/b140.md` 骨架**（§2/§3/§4 标题与口径写满），
第 8 次 Bash 之前必须已经改过 `src/core/global_learner.cpp`。交付自检只认 `docs/verification/` 本轮有改动：
文档缺失时整轮判废，代码连同分支一起丢。数字边跑边填，收尾必须给真实输出，不许只写「自动项全过」。
