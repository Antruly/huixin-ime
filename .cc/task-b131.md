# 任务：doctor 学习表建议按根因分档——目录 / 权限 / 坏行三分（b131，Closes #742）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

## 背景

`huixin-doctor` 的「建议」节把学习表的所有非「缺失」故障都给同一句「先备份再处理 … 直接挪走」。
`weights.tsv` 是目录、文件权限不够、文件格式坏，这三种情况的正确做法完全不同：
权限不够时照「挪走」执行会把用户已学的权重清零。`docs/verification/b126.md` §5 第一条已把
「建议不能区分真坏与还没配」列为遗留。本单只改建议的措辞与判定，不改诊断节结构。

## 已核实事实

- `origin/main = ce93853`（`VERSION=0.3.35`）。
- `tools/doctor.h:438-446` 现状：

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

  判定条件只有 `missing`（`row.value` 里是否含「缺失」），其余情况一律走最后那句。
- `tools/doctor.h:284/286` 学习计数只有两档措辞：`0（学习表读不了）` / `0（没有 learning 目录）`，
  前者同时覆盖「是目录」「权限不够」「格式坏」。
- `tools/doctor.h:387-392` 已有 `rootIsFile(root)` 这个只读辅助（`std::filesystem::exists` +
  `is_directory`），`std::filesystem::status/permissions` 在同文件已可用；判「是目录 / 非普通文件 /
  权限不够」不需要新依赖，不要链任何网络或新的第三方库。
- 本机 `./build/huixin-doctor-probe` 现状 `total=34 pass=34 fail=0`（Release 构建，0.3.35 树）。
  探针夹具目录在 `tools/doctor_probe.cpp:375-379`：`build/doctor-probe-empty`、`doctor-probe-full`、
  `doctor-probe-bad`（`base` 就是 `"build"`，跑完删除）。
- `tools/doctor.h` 的建议是纯函数 `adviceFor(const Row &, const std::string &root)`，只读、只拼字符串，
  不执行任何命令；`tools/doctor.cpp` 负责 CLI 与输出节。

## 要做

1. **`tools/doctor.h` 的 `weights.tsv` / `undo.tsv` 分支按根因分档**（唯一改动点，四档各一句，句子必须互不相同）：

   - 路径存在且是**目录** → 说清「这里应该是一个文件」，给出把目录改名后重跑的做法，**不要**说备份权重；
   - 存在但不是普通文件（断开的符号链接、fifo 等） → 指出 `ls -l` 看一眼类型，再删掉/换掉这个路径；
   - 普通文件但**读不了**（`permissions` 无 owner/group/others 读位，或 open 失败） → 只讲权限：
     `ls -l`、`chmod u+r`、属主不对用 `chown`；**明说不要挪走**（挪走等于清零已学权重）；
   - 普通文件、读得了、但**格式坏**（0 字节或全是坏行） → 讲备份后重建，并指向 `学习/坏行` 那一项。
     若读得了且没有坏行却仍被判定失败，沿用现有兜底句。

   分档判据只用 `std::filesystem` + 现有 `Row` 字段；不许为分档去改 `checkLearning()` 的收集逻辑，
   也不许改诊断节的名称、顺序、条数。

2. **`tools/doctor_probe.cpp` 加三条夹具断言**（现有 34 条一条不许删改弱，总数 ≥37）：
   三套夹具分别把 `<root>/learning/weights.tsv` 造成「目录」/「`chmod 000` 的普通文件」/「列数不对的坏行文件」，
   各跑一次 `huixin-doctor --dir <夹具根>`，断言：

   - 三份输出里 `学习/weights.tsv` 之后的建议行**两两不同**；
   - 目录档含 `目录`，权限档含 `权限` 且**不含** `挪走`，坏行档含 `坏行`；
   - 三次退出码都是 0（warn 不是 fail）。

   `chmod 000` 的夹具要能在 root 环境以外复现；探针里做 `chmod` 用 `std::filesystem::permissions`，
   跑完恢复权限再删目录，别留下删不掉的夹具。

3. **默认数据根回归**：改动前后各跑一次 `./build/huixin-doctor`（`XDG_DATA_HOME` 不设）并把输出逐行 `diff`，
   本机学习表健康，两次必须完全一致；文档里贴 `diff` 为空的那行命令与结果。

## 不许

- 不改 `src/`、`data/`、`assets/`、`.cc/`、`CMakeLists.txt`（本单只动 `tools/doctor.h`、
  `tools/doctor_probe.cpp` 与新建的验收文档；`VERSION` 不动，tools 不在版本门禁内）。
- 不改诊断节的名称、顺序与 `huixin-doctor` 的 CLI 选项、退出码语义；不加新选项。
- 建议里不许出现「两种可能」「也可…」这类含糊句；权限档不许出现「挪走」「删掉」。
- 建议里不许写 `/home/<user>/` 绝对路径，路径一律按 `root` 变量拼；命令只打印不执行。
- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不跑 `fcitx5`、`fcitx5 -rd`、`fcitx5-remote`、`dpkg`、`apt`、`systemctl`，不改 `~/.config/fcitx5/`。
- 文档、注释、提交信息里不出现代理/IDE 工具名。

## 交付物

- `tools/doctor.h` 的四档建议；`tools/doctor_probe.cpp` 的三条新夹具断言。
- `docs/verification/b131.md`：`## 1. 口径` / `## 2. 改动` / `## 3. 原始输出` / `## 4. 结论` / `## 5. 遗留`，其中 §3 必须贴：
  - 三套夹具各自的 `huixin-doctor --dir <夹具根>` 全文（含 `学习/weights.tsv` 行与建议行）；
  - `./build/huixin-doctor-probe` 的 `PASS` 逐行末尾 + 汇总行（`total=` / `pass=` / `fail=`）；
  - 默认数据根改动前后 `huixin-doctor` 输出的 `diff`（必须为空，贴命令与退出码）；
  - `./scripts/build.sh` 末尾 8 行、`./scripts/build.sh --deb` 的产出包行、`./scripts/check-deb.sh` 汇总行。
- `## 4. 结论` 逐条核对验收点（建议互不相同 / 关键词 / 34→≥37 / 默认根零差异 / 出包）。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 15 轮，构建最多 3 次。**第 3 次 Bash 之前先写出 `docs/verification/b131.md` 骨架**（五节标题 + 口径写满），
第 6 次 Bash 之前必须已改过 `tools/doctor.h`。先读 `adviceFor()` 全函数与 `doctor_probe.cpp` 里
`doctor-probe-*` 三套夹具的造法，照着造第四、五、六套，别另写一套夹具框架。

**第 10 分钟前先建 `docs/verification/b131.md` 骨架**（节标题 + 口径写满），再动 `tools/`。
交付自检只认 `docs/verification/` 本轮有改动：文档缺失时整轮判废，代码连同分支一起丢。
数字边跑边填，收尾必须给真实输出，不许只写「自动项全过」。
