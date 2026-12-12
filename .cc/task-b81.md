# 任务：跨表示传权与重打纠正不生效——冷启动补档 + 重打置顶（b81 第 2 轮，Refs #507）

closes: no

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节与 `.cc/TEMPLATE.md`。

## 背景

用户装 0.2.50 真机敲键，两处「本该生效却没生效」：

- A：`yigu` 选「一股」成功、`ygu` 也出「一股」，但 `yg` 的候选里根本没有「一股」（不是靠后，是没有）。
- B：`my` 上屏「密钥」→ 退格删掉 → 重打 `my` 选「没有」→ 再打 `my` 第一条仍是「密钥」。

第 1 轮（16:32–17:02，45 分钟）出「代理未产出改动」：187 轮里 0 次 Edit、0 次 Write、98 次 Bash，
全耗在读代码与跑探针。当时任务单没有 `## 预算`，也没有已核实事实，等于让代理从零复现全部结论。
本轮把事实写全、把节奏写死，并先补探针：现在的 xrep 用例在 main 上本来就是 4/4 全过，
拿它当验收等于「什么都没改也算过」。

## 已核实事实

以下都在 `origin/main`（`91ccb7e`，VERSION 0.2.51）的 worktree 里由审查侧实跑，开工先复跑核对。

- 现有跨表示探针 4/4 全过（`./build/huixin-xrep-probe`，退出码 0）：
  ```text
  xrep: full=yigu pick=一股 then abbrev=yg rank_after=1 ok=1
  xrep: abbrev=yg picked_rank=1 suppressed=一个 w_before=0.0000 w_after=0.1500 ok=1
  xrep: full_key_unaffected keys=yigu rank=0 same_as_before=1 ok=1
  xrep: no_cross_keys keys=zg rank=0 unchanged=1 ok=1
  total=4 pass=4 fail=0
  ```
  它只证明**同一个进程内存**里传权生效（`w_before=0.0000 → w_after=0.1500`）。
  `tools/xrep_probe.cpp` 没有 `--dir`、没有 reload、没有第二个进程，落盘与冷启动这条路一条用例都没覆盖，
  所以这 4 行解释不了用户报的「`yg` 里根本没有一股」。
- 冷启动下的现状（`./build/huixin-probe --keys <串> | head`，序号 0 起）：
  ```text
  yg    0 一个  1 应该  2 有关  3 员工  4 英国  5 严格
  ygu   0 一股  1 缘故  2 远古  3 预估
  yigu  0 一股  1 已故  2 遗骨  3 遗孤
  my    0 密钥  1 没有  2 美元  3 贸易
  ```
- 只有 `huixin-learn-probe` 能做「写盘 → 重载」往返（`tools/learn_probe.cpp:384` 的 `reload` 命令，
  `--dir` 必须指到 `build/` 下）；它不检查跨表示，xrep-probe 也没有持久化入口。
- 现有 session 探针覆盖 retype（`tools/session_probe.cpp:619`），但没有「重打后目标置顶」这条用例，
  也没有 `my` / 没有 这组。
- `VERSION` 开工现读（本单落笔时 0.2.51），改 `src/` 就第三位 +1（→ 0.2.52），第二位不许动。
- full 回放的 `--weights-dir` 必须指主工作区 `/home/zwy/dev/huixin-ime/build/m9-weights`；
  worktree 里那份是空的。full / holdout 基线以本单开工实跑为准（相邻 b83 任务单在 `13573b7`
  记的是 `commits=2834 top1=0.978 top3=0.995 miss=2`、holdout `top1=0.882 top3=0.946`）。

## 要做

1. **冷启动传权**：选过 `yigu`→一股 之后，权重必须落盘；新进程加载同一目录后 `--keys yg` 前三里必须有「一股」。
   不许只在内存会话里成立——用户报的就是重启/新会话后的表现。
2. **简拼补档**：`yg` 的候选表要能容下跨表示授过权的词。先核 b35 的 `kMaxAbbrevSupplements` 名额
   与 `matchesKeys()` 是否把这类词挡在表外，再决定是改名额还是改入表条件；不许直接调大名额了事。
3. **重打纠正**：`my` → 上屏密钥 → 退格重打选没有 → 同会话再打 `my` 第一条是没有；重启后仍是没有。
4. **上下文**：上文末 1–4 词与该词有匹配时再上调；无匹配回落权重。
5. 「密钥」不许从候选里删掉，只降位。

## 不许

- 不改 `tools/replay.cpp` 的评测口径、不放宽门槛、不改分母；`tests/` 只许加用例。
- 不针对具体键值、具体汉字加特判；不按目标词反查日志凑名次。
- 不把 xrep 那 4 行原样当验收（它们现在就是全过，等于没测）；验收必须来自新增的冷启动与重打用例。
- `keyEvent` 里不做文件 IO、不做网络、不做大分配；同会话必须立即可见。
- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 文档、注释、提交信息里不出现代理 / IDE 工具名；不写关闭关键字（#507 由人真机验收后处理）。

## 交付物

- `src/` 改动（传权落盘 + 简拼入表 + 重打置顶）+ `VERSION` 第三位 +1。
- 探针改动：给 `huixin-xrep-probe` 加 `--dir` 与「写盘 → 重载/新进程 → 断言 `yg` 含一股」用例，
  重打置顶用例加进 `huixin-session-probe`；验收只认这些新用例的原始输出。
- `docs/verification/b81.md` 六节（`1 口径` / `2 改动点与不变量` / `3 原始输出` / `4 逐条结果` /
  `5 结论` / `6 没做到的事`），§3 至少含：
  - xrep 新旧两组原始行与 `total= pass= fail=`；
  - `--keys yg | head -10`、`--keys my | head -5`；
  - 重打用例原始行（同会话与重启各一条）；
  - `huixin-session-probe --cases tests/session/cases.tsv` 汇总行；
  - full / holdout 汇总行（`commits=` / `top1=` / `top3=` / `miss`）；
  - `./scripts/build.sh` 末尾 8 行与 `./scripts/check-deb.sh` 的 `total=` 行。
- **不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算（硬节奏）

墙钟 45 分钟（`scripts/supervisor.sh:94` 的 `timeout 2700`），构建最多 3 次。

- **第 10 分钟前**：先建 `docs/verification/b81.md` 骨架（六节标题 + §1 口径写满），再动 `src/`。
  交付自检只认 `docs/verification/` 本轮有改动，缺文档整轮判废，代码连同分支一起丢。
- **第 15 分钟前必须落下第一处 `src/` 改动**（Edit 或 Write 至少一次）。上一轮 45 分钟 0 改动就是这么废掉的；
  到第 15 分钟还没有改动，直接在 §6 写清卡在哪并结束，不许继续读代码。
- Bash 只用来跑本单「已核实事实」与「交付物」里列的命令；分析阶段的 Bash 上限 20 次，
  不许通读任务涉及文件以外的源码。
- 第 35 分钟前跑完全套验收；第 40 分钟前把逐条结果与 full / holdout 数字落进文档。
- 到 45 分钟仍未过，把试过的方向与各自原始输出写进 §6，代码留在工作区，不空手结束。
