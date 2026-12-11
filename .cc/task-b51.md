# 任务：学习数据清理——`settings learn prune`（task-b51，Closes #383）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

## 背景

正向表里的条目只会因为 `w<=0` 消失。`GlobalLearner::decay()` 把抑制表缩到地板以下的
直接丢掉，正向表却一直留着——衰减到 0.001 的老条目照样占 `maxEntries=2000` 的名额，
也照样出现在 `learn list` 里。需要一个按地板清理的出口，先把「会删什么」摊开，再动手。

## 已核实事实

- `GlobalLearner::decay()`（`src/global_learner.cpp:847`）只衰减，不删正向条目；
  抑制表在同一函数里按 `kSuppressFloor` 删除（`src/global_learner.cpp:867` 起）。
- `kSuppressFloor = 0.01`（`src/global_learner.h:186`），半衰期 `halfLifeDays = 30.0`
  （`src/global_learner.h:35`），条数上限 `maxEntries = 2000`（`src/global_learner.h:26`）。
- 只读访问器：`listEntries()`（h:151）、`listSuppressions()`（h:155）、
  `size()`（h:145，`w>0` 条数）、`dump()`（h:161，`weights.tsv` 正文，不含头行）。
- 写盘路径：`undo()` / `dropEntry()` 都是「改内存 → `dump()` → 先写 `.tmp` 再 rename」，
  新命令复用这一条，不另写序列化。
- `learn` 子命令分发在 `tools/settings.cpp:1259` `runLearn`，`doctor` 分支在 `:1329`；
  `usage()` 在 `:2501`；`--selftest` 在 `:1493`，第 41 项是 `learn explain 两张表与只读`
  （`tools/settings.cpp:2427`），本轮接在其后，实际编号以开工时代码里的 `harness.check`
  顺序为准。
- 退出码 `kExitOk=0 / kExitFail=1 / kExitUsage=2`（`tools/settings.cpp:37`）。

## 要做

1. `GlobalLearner` 补两个接口（`src/global_learner.{h,cpp}`）：
   - `std::vector<LearnedRecord> belowFloor(double floor) const;`
     只读：把每条正向权重按半衰期衰减到此刻，返回 `w < floor` 的条目（按 w 升序）；
     不改内存、不刷盘。
   - `std::size_t pruneBelow(double floor);`
     删掉衰减后 `w < floor` 的正向条目，走现有原子写路径落盘，返回删除条数；
     不动抑制表、不动 `first/last/source`、不触发重新排序。
2. `tools/settings.cpp` 加 `learnPrune(root, floor, confirmed, out, err)`：
   ```
   floor=0.0100	below=<n>	entries=<n>	kept=<n>
   D	<pattern>	<target>	<w 四位>	<last>
   ...
   removed=<n>
   ```
   明细最多 5 条（`D` 行取 `belowFloor()` 的前 5 条，w 是**衰减后**的值）；
   没有 `--yes` 时 `removed=0` 且不写盘，有 `--yes` 时才调 `pruneBelow()`，
   `removed` 是实际删除条数。
3. `runLearn` 接 `prune`：`argc` 3–5，认 `--yes` 与 `--floor F`（0 < F ≤ 1，
   非法值 → `kExitUsage`）；`usage()` 补
   `learn prune [--yes] [--floor F]（默认干跑，--yes 才删）` 一行。
4. `--selftest` 追加一项：临时根造一条 0.5000（近期）与一条 0.0005（400 天前），
   断言干跑 `below=1 removed=0` 且文件哈希不变；`--yes` 后 `removed=1`、`size()==1`；
   再跑一次 `prune --yes` 得 `removed=0`（幂等）。
5. `VERSION` 第三位 +1（开工时读 `origin/main` 实际值）。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 只许改 `src/global_learner.{h,cpp}`、`tools/settings.cpp`、`VERSION`、
  `docs/verification/b51.md`。
- 不改加载语义（`load()`/`reload()`）、不改衰减公式、不改 `maxEntries` 淘汰规则。
- 不改 `list/drop/export/import/reset/doctor/explain` 的输出与退出码；
  `dump()` 的正文格式一个字不动。
- 文档、注释、提交信息里不出现代理/IDE 工具名。

## 交付物

- `src/global_learner.{h,cpp}` 的两个接口、`tools/settings.cpp` 的 `prune` 与自检项。
- `docs/verification/b51.md`，必须有 `## 3. 原始输出`（PR 正文会自动摘这一节）：
  - 临时数据根上「干跑 → `--yes` → 复查 → 再干跑」四次调用的原始输出与 `echo $?`；
  - 干跑前后、`--yes` 前后 `weights.tsv` 的 `sha256sum`（干跑必须不变）；
  - `./build/huixin-settings --selftest` 末尾 `total=` 行；
  - `./build/huixin-replay --log ~/.local/share/qingjian/records/input-log.jsonl --mode full
    --weights-dir build/m9-weights` 的 `commits=` 与 `miss` 行，与开工基线逐项相同
    （2026-12-11 实测基线：`commits=2818 top1=0.975 top3=0.996 miss=18`、
    `miss_parse=9 miss_dict=9`；权重目录不存在时先
    `./build/huixin-import --from ~/.local/share/qingjian/learning --to build/m9-weights`）；
  - `./scripts/build.sh` 末尾 8 行、`./scripts/build.sh --deb` 的包名一行。
- `## 4. 结论` 逐条核对验收点。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 20 轮，构建最多 3 次。第 4 轮前 `prune` 干跑与 `--yes` 两条路径都要能跑；
到 20 轮只交判死说明（写清卡在哪一条），不硬撑。
