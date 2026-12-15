# 任务：doctor 学习表条数三行按可读性降级——读不了时不许报 `ok 0`（b137，Closes #772）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

## 背景

`huixin-doctor` 的**事实行**上一轮已经能区分「目录 / 权限 / 坏行」三档（`docs/verification/b131.md`），
但紧随其后的三行统计（`学习/正向条数`、`学习/抑制条数`、`学习/坏行`）没有跟着降级：
`weights.tsv` 存在但读不了时，工具先报「读不了」，紧接着又报「正向条数 0 / 抑制条数 0 / 坏行 0」，
三行全是 `ok`。用户读到的是「学习数据丢了，而且没坏」，实际一条没少，只是读位缺。
b131 的 §5 已把这条列为遗留。本单只修这三行，不改事实行、不改建议措辞、不改退出码语义。

## 已核实事实

- `tools/doctor.h:244-300` 是 `checkLearning()`；三行统计在 `:287-292` 走
  `if (opened)` 分支，`opened` 只由 `learner.enabled()` 置位（`:275-286`）：

  ```cpp
  GlobalLearner learner(config);
  if (learner.enabled()) {
      opened = true;
      entries = learner.listEntries().size();
      suppressions = learner.listSuppressions().size();
      bad = learner.badLineCount();
  }
  ```

  `GlobalLearner::enabled()` 只反映配置开关；`weights.tsv` 打不开时它仍 enabled，
  三个列表都是空表 → 三行拿到真值 0 并被标 `Status::Ok`。
  真正写「0（学习表读不了）」的分支在 `:293-299`，现状永远走不到。
- 实测（`origin/main` `661ecd3`，VERSION 0.3.37，`./build/huixin-doctor --dir <夹具> --tsv`）：
  2074 行真实 `weights.tsv` 复制到夹具 `learning/` 后 `chmod 000`：

  ```text
  warn	学习/weights.tsv	…/learning/weights.tsv 存在 150711 字节，读不了
  ok	学习/正向条数	0
  ok	学习/抑制条数	0
  ok	学习/坏行	0
  ```

  `exit=3`。把读位改回 `644` 后同一条命令是 `ok 学习/正向条数 2000`、`ok 学习/抑制条数 74`、
  `ok 学习/坏行 0`（2000+74=2074）。
- 默认根 `./build/huixin-doctor --tsv` 汇总 `warn 结论/总览 ok=17 warn=7 fail=0`（读位正常，本单不该动它）。
- 探针夹具已经存在，不用新造：`tools/doctor_probe.cpp:388-411` 建 `perm` 档
  （`permissions(permWeights, perms::none, replace)` + `::access(…, R_OK)` 校验），
  `:511-532` 只断言了事实行与建议行，**没有**断言这三行条数。
- `huixin-doctor` / `huixin-doctor-probe` 的 target 在 `CMakeLists.txt:300-318`；
  探针输出是 `total=N pass=N fail=N` 形式（`tools/doctor_probe.cpp:27` 的 `check()`）。
- 只改 `tools/`，`src/`、`data/` 都不动 → 按 `docs/VERSIONING.md` 与 `check-delivery` 口径
  **不需要**改 `VERSION`，也不要改。

## 要做

1. **`tools/doctor.h` 的 `checkLearning()`：三行条数按「表可读」判，而不是按 `enabled()`。**
   - 在统计分支之前算出 `weightsReadable`：文件存在且 `::access(path.c_str(), R_OK) == 0`。
     （若 `GlobalLearner` 头文件里已有表达「上次读盘失败/坏行」的标志能直接用，优先用它；
     但**不许**为此修改 `src/core/` 的任何文件，接口以 `src/core/global_learner.h` 现有声明为准。）
   - `weights.tsv` 存在但读不了时：三行走 `Status::Warn`，值写
     `0（学习表读不了）` / `0（学习表读不了）` / `未统计（学习表读不了）`，
     与现有 `:293-299` 那支的措辞保持一致（坏行那行现状是 `Status::Ok` + `0`，本单一并改成 warn + 未统计）。
   - 可读时（含 `learning/` 目录不存在、`weights.tsv` 缺失这两种现状）三行数字必须与现在**逐字节相同**：
     不许多算、不许少算、不许改列序与措辞。
2. **`tools/doctor_probe.cpp` 权限档补断言（`:511-532` 那块里加，不新造夹具）**：
   - `学习/正向条数`、`学习/抑制条数` 两行：以 `warn\t` 开头且值含 `读不了`；
   - `学习/坏行` 一行：以 `warn\t` 开头且值含 `未统计`（不允许是 `ok\t…\t0`）；
   - 一条汇总断言：权限档这三行**没有一行**是 `ok\t`。
   断言名用中文短句（与同文件现有风格一致），失败时把整行塞进 detail。
3. **`docs/verification/b137.md`**：按下面「交付物」贴原始输出，§4 逐条对验收点。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不改 `src/`、`data/`、`VERSION`、`tests/`，不改事实行（`学习/weights.tsv` 那四行）与任何建议措辞，
  不改退出码映射（0 / 2 / 3 / 4）。
- 工具必须只读：跑前跑后数据根的文件清单与 sha 必须一致，不许 `create_directories`／写文件。
- 不用仓库外的一次性脚本（`/tmp/*.py` 之类）；所有数字来自 `./build/huixin-doctor*` 的原始输出。
- 文档、注释、提交信息里不出现任何代理/IDE 工具名；文档里不写 `/home/<user>/…` 绝对路径（CI `lint` 会红），
  夹具路径写 `build/` 下相对路径。

## 交付物

- `tools/doctor.h`（`checkLearning()` 的可读性判定与三行状态）。
- `tools/doctor_probe.cpp`（权限档新增断言）。
- `docs/verification/b137.md`，必须有 `## 3. 原始输出`（PR 正文会自动摘这一节），至少含：
  - 权限档 `./build/huixin-doctor --dir build/b137-perm --tsv | grep '学习/'` 的完整输出
    （夹具自己造、跑完删；造法与 `tools/doctor_probe.cpp:397-411` 同：复制一份真实
    `weights.tsv` 或探针同款 3 行表，再 `chmod 000`）；
  - 同一份夹具 `chmod 644` 后的同一条命令输出（证明可读档没变，含 `正向条数` / `抑制条数` / `坏行`）；
  - `./build/huixin-doctor-probe` 末尾的 `total=… pass=… fail=…` 与新增断言逐条 `PASS` 行；
  - `./build/huixin-doctor --tsv | tail -1`（默认根汇总，应与改前 `ok=17 warn=7 fail=0` 相同）；
  - `./scripts/build.sh` 末尾 8 行。
- `## 4. 结论` 逐条核对「三行不再假 ok / 可读档数字不变 / 探针断言落地 / 只读 / 未动 VERSION」。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 24 轮，构建最多 3 次。

**第 3 次 Bash 之前先写出 `docs/verification/b137.md` 骨架**（节标题 + 口径写满），
**第 8 次 Bash 之前必须改过 `tools/doctor.h`**（一轮只读不写等于白跑，上一轮同类单就是这么废掉的）。
交付自检只认 `docs/verification/` 本轮有改动：文档缺失时整轮判废，代码连同分支一起丢。
数字边跑边填，收尾必须给真实输出，不许只写「自动项全过」。
