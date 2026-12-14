# 任务：doctor 学习表建议按根因分档——目录 / 权限 / 坏行三分（b131，Closes #742）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

## 背景

`huixin-doctor` 对学习表的三种故障给不出各不相同的做法（issue #742，出处
`docs/verification/b126.md` §5 第一条）：`weights.tsv` 是目录时它叫人「挪走」（挪走一个目录
等于把用户压在里面别的东西一起丢掉），而 `weights.tsv` 在、但当前用户读不了时它**什么都不提示**
（事实行判 `ok`，用户根本看不到这条故障）。`docs/verification/b126.md` §5 第一条已把
「建议不能区分真坏与还没配」列为遗留。本单只改学习表这两行的事实判定与建议措辞，
不改诊断节结构、不改 CLI。

## 已核实事实

- `origin/main = ce93853`（`VERSION=0.3.35`），本机 `./build/huixin-doctor-probe` 是
  `total=34 pass=34 fail=0`（`scripts/build.sh` 出来的 Release 树）。
- `tools/doctor.h:438-446` 的建议分支现状：

  ```cpp
  if (row.item == "weights.tsv" || row.item == "undo.tsv") {
      if (missing) {
          return "还没学过词，不是故障：正常打字选几次词后再跑本工具，"
                 "这两个文件会自己出现";
      }
      return "学习表读不了：先备份再处理：mv " + learning + row.item +
             " " + learning + row.item +
             ".bak；文件不是普通文件时也可直接挪走";
  }
  ```

  判定条件只有 `missing`（`row.value` 里是否含「缺失」），其余一律走最后那句。
- **`buildAdvice()` 只给 `status != Ok` 的行生成建议**（`tools/doctor.h:503-509`，循环里
  `if (row.status == Status::Ok) continue;`）。某一行不变 `warn`，`adviceFor()` 写得再细
  也不会出现在输出里——权限档就是这种情况。
- 三套 `--dir` 夹具在 `ce93853` 上实测（临时根建在仓库外，跑完已删；三种退出码都是 0）：

  | 夹具 | 事实行 | 建议节 |
  |---|---|---|
  | `learning/weights.tsv` 是目录 | `warn 学习/weights.tsv … 不是普通文件` | `建议/学习/weights.tsv` = 「学习表读不了：先备份再处理：mv … .bak；文件不是普通文件时也可直接挪走」——**没有「目录」，反而叫人挪走** |
  | `chmod 000` 的普通文件（25 字节） | `ok 学习/weights.tsv … 存在 25 字节`、`ok 学习/正向条数 0`、`ok 学习/抑制条数 0` | **一条学习表建议都没有**；建议节里「权限」出现 0 次，只有 stderr 一行 `学习权重表读不动…` |
  | 有坏行的文件（55 字节、1 坏行） | `ok 学习/weights.tsv … 存在 55 字节`、`warn 学习/坏行 1` | `建议/学习/坏行` = 「坏行已被跳过…备份后手工删掉列数不对的行…」——**已含「坏行」，这一档现状已经是对的，不算本单收益** |

- 权限档的结论：`describeFile()`（`tools/doctor.h:159-192`）只用 `std::filesystem::status`
  与 `file_size`，`stat` 不看读位，读不了的文件照样 `ok`；而 `checkLearning()` 的
  `正向条数`/`抑制条数` 在 `chmod 000` 下也是 `ok 0`（`GlobalLearner` 仍 `enabled()`），
  并不存在「0（学习表读不了）」这一行。要让用户看见「权限」，只能让 `weights.tsv`/`undo.tsv`
  这一行本身在「存在、是普通文件、但读不了」时变成 `warn`。
- issue #742 把第 2 种（权限）写成「一律答先备份再处理…挪走」，实测是「什么都不提示」；
  按实测做，目标不变：三种情况各给一句能直接照做的做法。
- `tools/doctor.h:239` 已用 `::access(root.c_str(), W_OK)`，`:388` 已有 `rootIsFile(root)`
  这个只读辅助；判读位用 `::access(path, R_OK)` 即可，不需要新依赖，也不许链网络或第三方库。
- `tools/doctor_probe.cpp:375-379` 的三套夹具 `build/doctor-probe-empty|full|bad` 就是现成造法
  （`base = "build"`，跑完 `remove_all`）。
- `adviceFor(const Row &, const std::string &root)` 是纯函数（`tools/doctor.h:395`），只读、只拼字符串；
  `tools/doctor.cpp` 负责 CLI 与输出节。

## 要做

1. **事实行：让「存在但读不了」变成 warn**（`tools/doctor.h` 的 `checkLearning()`，只许动这一处）：

   对 `weights.tsv` / `undo.tsv`，在 `describeFile()` 已判 `Status::Ok` 之后补一次读位检查：
   `::access(<该文件路径>.c_str(), R_OK) != 0` 时把该行 `status` 降成 `Status::Warn`，并在
   `value` 末尾追加 `"，读不了"`（「存在 N 字节」前缀保持不变）。`ngram.tsv` / `typos.tsv`
   与其它节、其它项一个字都不许改。`describeFile()` 是四处共用的，**不要改它**。

2. **建议：`weights.tsv` / `undo.tsv` 分支按根因分档**（`adviceFor()`，四档各一句、互不相同）：

   - 是**目录**（`std::filesystem::is_directory`） → 说清「这里应该是一个文件」，给出把目录改名
     （例如加 `.dir` 后缀）后重跑的做法，**不要**说备份权重，也不要叫挪走；
   - 存在但不是普通文件（断开的符号链接、fifo 等） → 指出 `ls -l` 看一眼类型，再换掉这个路径；
   - 普通文件但**读不了**（`value` 含「读不了」，或 `::access(R_OK) != 0`） → 只讲权限：
     `ls -l`、`chmod u+r`、属主不对用 `chown`；**明说不要挪走**（挪走等于清零已学权重），
     这条里「挪走」「删掉」只能出现在「不要……」里；
   - 普通文件、读得了、但**格式坏** → 讲备份后重建，并指向 `学习/坏行` 那一项。

   判据只用 `Row` 字段 + `std::filesystem`/`::access`；不许改诊断节名称、顺序、条数，
   不许改 `huixin-doctor` 的 CLI 与退出码语义。

3. **`tools/doctor_probe.cpp` 加夹具断言**（现有 34 条一条不许删改弱，总数 ≥37）：三套夹具分别把
   `<root>/learning/weights.tsv` 造成「目录」/「`chmod 000` 的普通文件」/「列数不对的坏行文件」，
   各跑一次 `huixin-doctor --dir <夹具根>`（在探针进程内直调 `run()`，照 `doctor-probe-*` 的造法），断言：

   - **目录档**：事实行 `学习/weights.tsv` 是 `warn`，`建议/学习/weights.tsv` 含 `目录`、不含 `挪走`；
   - **权限档**：事实行 `学习/weights.tsv` 必须是 `warn` 且含 `读不了`；`建议/学习/weights.tsv` 含 `权限`、
     不含 `挪走`、不含 `删掉`（这一档在未改动代码上一条学习表建议都没有，是红的第一条证据）；
   - **坏行档**：`建议/学习/坏行` 含 `坏行`（**现状已绿，只作防回归，不许算成本单收益**）；
   - 三档里 `建议/学习/weights.tsv`（坏行档是 `建议/学习/坏行`）的句子两两不同；
   - 三次退出码都是 0（warn 不是 fail）——这只是护栏，不算证据。

   `chmod 000` 的夹具要能在 root 环境以外复现；探针里用 `std::filesystem::permissions` 打权限，
   跑完先恢复再 `remove_all`，别留下删不掉的夹具。**每条新断言先在未改动构建上跑一遍**确认是红的
   （坏行那条除外），红/绿两段都要贴进文档。

4. **默认数据根回归**：改动前后各跑一次 `./build/huixin-doctor`（`XDG_DATA_HOME` 不设）并逐行 `diff`，
   本机学习表健康（`weights.tsv` 可读），两次必须完全一致；文档里贴命令与空 diff。

## 不许

- 不改 `src/`、`data/`、`assets/`、`.cc/`、`CMakeLists.txt`（本单只动 `tools/doctor.h`、
  `tools/doctor_probe.cpp` 与新建的验收文档；`VERSION` 不动，`tools/` 不在版本门禁内）。
- 除第 1 条那一处读位判定外，不改 `checkLearning()` 的收集逻辑，不改 `describeFile()`。
- 不改诊断节的名称、顺序与 `huixin-doctor` 的 CLI 选项、退出码语义；不加新选项。
- 建议里不许出现「两种可能」「也可…」这类含糊句。
- 建议里不许写 `/home/<user>/` 绝对路径，路径一律按 `root` 变量拼；命令只打印不执行。
- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不跑 `fcitx5`、`fcitx5 -rd`、`fcitx5-remote`、`dpkg`、`apt`、`systemctl`，不改 `~/.config/fcitx5/`。
- 文档、注释、提交信息里不出现代理/IDE 工具名。

## 交付物

- `tools/doctor.h` 的读位判定 + 四档建议；`tools/doctor_probe.cpp` 的夹具断言（总数 ≥37）。
- `docs/verification/b131.md`：`## 1. 口径` / `## 2. 改动` / `## 3. 原始输出` / `## 4. 结论` / `## 5. 遗留`，§3 必须贴：
  - 三套夹具**改动前**与**改动后**各自的 `学习/weights.tsv` 事实行 + 建议行全文
    （改动前三行必须与上面「已核实事实」的表一致，对不上说明跑的不是这份树）；
  - `./build/huixin-doctor-probe` 的汇总行（`total=` / `pass=` / `fail=`），`fail` 必须为 0；
  - 默认数据根改动前后 `huixin-doctor` 输出的 `diff`（必须为空，贴命令与退出码）；
  - `./scripts/build.sh` 末尾 8 行、`./scripts/build.sh --deb` 的产出包行、`./scripts/check-deb.sh` 汇总行。
- `## 4. 结论` 逐条核对验收点（三档建议互不相同 / 关键词 / 34→≥37 / 默认根零差异 / 出包）。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 15 轮，构建最多 3 次。**第 3 次 Bash 之前先写出 `docs/verification/b131.md` 骨架**（五节标题 + 口径写满），
第 6 次 Bash 之前必须已改过 `tools/doctor.h`。先读 `adviceFor()` 与 `buildAdvice()` 全函数、
`doctor_probe.cpp` 里 `doctor-probe-*` 三套夹具的造法，照着造第四、五、六套，别另写夹具框架。

**第 10 分钟前先建 `docs/verification/b131.md` 骨架**（节标题 + 口径写满），再动 `tools/`。
交付自检只认 `docs/verification/` 本轮有改动：文档缺失时整轮判废，代码连同分支一起丢。
数字边跑边填，收尾必须给真实输出，不许只写「自动项全过」。
