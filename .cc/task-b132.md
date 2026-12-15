# 任务：复核 #731 三条少键串产出并出处置结论（b132，Closes #731）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

## 背景

issue #731 记的是**生成缺口**：main `6700b1f` 上 `shiy`／`bdin`／`wdin` 三条少键串的上屏词
根本不在候选表里（39／60／59 条里都没有），权重怎么调都提不上来。

此后两次合并各补了一半生成：PR #736（`task-b128`，四键串末段缺键回捞 `bdin`／`wdin`）、
PR #748（`task-b129-r2`，末段裸声母按整音节展开，`shiy` → 试用）。本单在 origin/main 干净构建上
一次跑完三条串、留原始输出、出处置结论：够格就随本 PR 关掉 #731；不够格就写清还差哪一条，
不让 issue 悬着。

## 已核实事实

- issue #731 正文（main `6700b1f`、默认数据根 `~/.local/share/huixin`、`huixin-probe --keys` 实测）：
  `shiy` 39 条候选里没有「试用」、`bdin` 60 条里没有「绑定」、`wdin` 59 条里没有「稳定」；
  同族 `chul` → 处理 第 4 名（0-based）本来就在表内。
- origin/main 现在是 `0bdd42e`（`feat(b131)` 之后），#736 与 #748 都已在内。
- 调度侧在 `0bdd42e` 工作区二进制上跑 `--keys`（0-based 名次）：`shiy` 0 使用／1 试用／2 食欲，
  `bdin` 0 芭蒂娜／1 必定／2 绑定，`wdin` 0 乌迪内／1 稳定／2 屋顶，三条目标词 `rule=insert`。
  **这组读数来自在飞任务的工作区二进制，只当线索**：本单必须用自己从 origin/main 干净构建出的
  二进制重跑，不许把这组数字抄进验收文档。
- 探针与回放接口：`./build/huixin-probe --keys <串>` 每行 `名次\t词\tcorrection=\trule=\tsource=`；
  `--keys` 可叠 `--global-lookup`（挂恒返回 0 的钩子，复现插件会话）与 `--weights-table <dir>`；
  `--dict-lookup <词>[,<词>...]` 直接查词库；`./build/huixin-replay --retype-audit` 打
  `audited=/savable=/savable_top3=` 汇总行。
- 验收文档路径 `docs/verification/b132.md`（任务名去掉 `task-` 前缀）。

## 要做

1. **干净构建 + 口径留证**：工作区已在 origin/main 派生的任务分支上，直接跑 `./scripts/build.sh`。
   记录 `git rev-parse --short HEAD`、`cat VERSION`、构建前后各一行 `uptime`、数据根
   （默认根就写「默认 `~/.local/share/huixin`，`XDG_DATA_HOME` 未设置」）。
2. **三条串逐条实测**：`--keys shiy`、`--keys bdin`、`--keys wdin` 各跑一次，原始输出整段贴进 §3
   （至少到目标词之后 3 行，不许截成前 6 行就完事）；再叠 `--global-lookup` 跑同样三条，
   两组输出都给。目标词在表内就写 0-based 名次与 `rule`／`source` 两列的实际值。
3. **对照组**：`--keys chul`（issue 里的达标对照）与 `--dict-lookup 试用,绑定,稳定`。
   词在词库里、却不在候选表里，要写清是生成层丢的还是排序层压的。
4. **回归记录**：`./build/huixin-replay --retype-audit` 跑一次，贴 `audited=/savable=/savable_top3=`
   汇总行；并说明 b128／b129-r2 之后 `chul` 等对照串没掉出表。本单不改 `src/`，回归只作记录、不设门槛。
5. **结论**：三条全部在候选表且目标词名次 ≤2 → §4 写「达标，#731 随本 PR 关闭」；
   任一条缺表或名次 >2 → 写「未达标」+ 缺哪条 + 判成生成还是排序，并在 §5 给出下一单方向。
   **本单不写代码**，缺什么只登记、不改。

## 不许

- 不改 `src/`、`tools/`、`data/`、`scripts/`、`assets/`、`CMakeLists.txt`、`VERSION`：
  本单是复核，代码或版本号有改动即整轮判废。
- 不改 `.cc/` 下除本单任务单以外的任何文件；不碰 `~/.config/fcitx5/`。
- 不跑 `fcitx5`、`fcitx5 -rd`、`fcitx5-remote`、`dpkg`、`apt`、`systemctl`；不自称真机验收，
  验收只用 `./build/huixin-probe` 与 `./build/huixin-replay`。
- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 文档里不写家目录绝对路径（一律用 `~/`）；不出现代理/IDE 工具名；不留「（待填）」。

## 交付物

- `docs/verification/b132.md`，五节 `## 1. 口径` / `## 2. 改动` / `## 3. 原始输出` / `## 4. 结论` / `## 5. 遗留`：
  - §2 写「本单无代码改动，只复核」+ 复核走的路径（`--keys` 两组、`--dict-lookup`、`--retype-audit`）；
  - §3 必须有：`git rev-parse --short HEAD`、`cat VERSION`、两次 `uptime`、三条串 `--keys` 与
    `--global-lookup --keys` 的原始输出、`--keys chul`、`--dict-lookup` 输出、`--retype-audit` 汇总行、
    `./scripts/build.sh` 末尾 8 行；
  - §4 逐条核对三条串（在表否／名次／rule）并给「达标」或「未达标」结论；
  - §5 只写确实没做完的，没有就写「无」。
- 收尾自检原始输出进 §3：`git status --porcelain`（除 `docs/verification/b132.md` 外应为空）、
  `grep -c 待填 docs/verification/b132.md`（必须 0）。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 12 轮，构建最多 1 次。第 1 次 Bash 之前先落地 `docs/verification/b132.md` 五节骨架
（`scripts/check-delivery.sh` 只认 `docs/verification/` 本轮有改动，缺文档整轮判废）；
第 6 次 Bash 之前三条串的 `--keys` 原始输出必须在手。数字边跑边填，收尾不许留占位。
