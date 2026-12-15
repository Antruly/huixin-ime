# 任务：已学键权重低于前置门槛时保留缩写路径（task-b142，Closes #796）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

## 背景

`#467` 遗留（b133 §5 第 2 条）：某个键一旦进了 `learning/weights.tsv`，`Corrector::segments()`
就不再追加缩写路径，权重低于前置门槛时目标词两头落空——学习前置不插、缩写路径也不补。
本单只改 `src/core/correction.{h,cpp}` 的这条抑制判定，并升 `VERSION` 第三位。

## 已核实事实

以下均在 `origin/main 72be3a6`（`VERSION=0.3.38`）上用干净 worktree `./scripts/build.sh` 复现。

- 抑制点：`src/core/correction.cpp:1241`，条件
  `if (!last.empty() && input.size() >= kMinAbbrevKeys && input.size() <= kMaxAbbrevKeys && !learnedKeys_.contains(input))`，
  命中时跳过 `appendAbbrevPaths(input, abbrevPaths)`（[:1242](src/core/correction.cpp)）。
- `learnedKeys_` 由 `loadLearnedKeys(userPath, learnedKeys_)` 填（`:954`，定义 `:142-174`）：读
  `weights.tsv`，只取第一列纯字母 pattern 进 `unordered_set<std::string>`，**不看权重与来源档**。
- 前置门槛在 `src/core/pinyin_core.cpp:382-388` 与 `:706-714`：
  `kPromoteMinWeight = 0.5`（rank 0 / 导入）、`kPromoteMinSiblingWeight = 0.0025`（rank 1）、
  `kPromoteMinStrongWeight = 0.04`（rank ≥ 2）；权重表最后一列是来源档 rank
  （例：`wrzs\t无人值守\t1.0000\t2\t2\t2026-12-07T21:06:42\t2026-12-07T21:06:42\timport\t0`）。
- 基线（临时数据根，`learning/weights.tsv` 只放两行、权重 0.2、来源档 0）：

  ```text
  wrzs\t无人值守\t0.2000\t3\t3\t2026-12-07T21:06:42\t2026-12-07T21:06:42\timport\t0
  wurzs\t无人值守\t0.2000\t3\t3\t2026-12-07T21:06:42\t2026-12-07T21:06:42\timport\t0
  ```

  `env XDG_DATA_HOME=<该根> ./build/huixin-probe --keys wrzs | grep -n 无人值守` → 第 62 行
  `61	无人值守	correction=false	rule=-	source=wrzs`；`wurzs` → `59	无人值守	correction=false	rule=-`。
  同根 `head -4`：`0 污染指数 / 1 我日杂 / 2 污染砸 / 3 蛙人砸`（`wrzs`）。
- 清空数据根（`XDG_DATA_HOME=<空目录>`）：`0 污染指数 / 1 无人值守 correction=true rule=segment /
  2 污染知识 / 3 我日杂`，即缩写路径本身就能把目标排到第 1。
- **直接删掉 `!learnedKeys_.contains(input)` 会让默认根退步**（实测）：默认根
  `./build/huixin-probe --keys wrzs` 从 main 的 `0 无人值守` 变成
  `0 污染指数 / 1 无人值守 correction=true rule=segment`。原因：缩写路径先把目标放进候选表，
  `candidates()` 的前置按 `seen.contains(form.text)` 去重跳过插入（`src/core/pinyin_core.cpp:3138-3150`），
  前置名额白扔。所以必须保留「够格前置的键」这条抑制，只放开「权重不够前置」的键。
- 会话基线：`./build/huixin-session-probe --cases tests/session/cases.tsv` → `total=38 pass=38 fail=0`。

## 要做

1. `loadLearnedKeys`（`src/core/correction.cpp:142-174`）读 `weights.tsv` 时同时记下每键的最高
   前置资格：按最后一列来源档取门槛（0 → 0.5、1 → 0.0025、≥2 → 0.04，常数与
   `src/core/pinyin_core.cpp:382-388` 一致），权重 ≥ 门槛的键才算「够格前置」。解析只做一次，
   不改行格式，不新增 IO。
2. `segments()`（`:1241`）的抑制条件改成「该键**够格前置**才跳过缩写路径」：权重低于门槛的
   已学键照常 `appendAbbrevPaths`。够格前置的键行为与 main 完全一致（默认根目标仍第 0 位）。
3. 用临时数据根按上面两行夹具复测：`wrzs` / `wurzs` 目标进前 5 且 `rule=segment`；
   默认根与清空根下目标名次不高于 main（默认根仍 `0 无人值守`）。
4. `VERSION` 第三位 +1（开工时 `cat VERSION` 现读，写 0.3.38→0.3.39 前再核一遍）。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不改 `src/core/pinyin_core.cpp`、`tools/`、`data/`、`tests/`；只动 `src/core/correction.{h,cpp}`、`VERSION`、`docs/verification/b142.md`。
- 不写特判词表，不为了让夹具过而改解码顺序或门槛常数。
- 文档、注释、提交信息里不出现代理/IDE 工具名；文档里不写 `/home/<用户名>/…` 绝对路径（脱敏写 `~/…`）。
- 不碰 `~/.config/fcitx5/`，不跑 `fcitx5`、`dpkg`、`apt`、`systemctl`。

## 交付物

- `src/core/correction.h` / `src/core/correction.cpp` 的改动。
- `VERSION` 第三位递增。
- `docs/verification/b142.md`，必须有 `## 3. 原始输出`（PR 正文会自动摘这一节）：
  - 临时根夹具的 `huixin-probe --keys wrzs` / `--keys wurzs` 原始输出（含 `grep` 命中行前后）；
  - 默认数据根与空 `XDG_DATA_HOME` 下的 `--keys wrzs` 前 4 行；
  - `huixin-session-probe --cases tests/session/cases.tsv` 末行；
  - `huixin-replay` 前后对照的行级统计（`--mode full` 与 `--holdout 0.2`）；
  - `./scripts/build.sh` 末尾 8 行。
- `## 4. 结论` 逐条核对验收。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 30 轮，构建最多 3 次。**第 3 次 Bash 之前先建 `docs/verification/b142.md` 骨架**（节标题 + 口径写满），
**第 8 轮之前必须改过 `src/core/correction.cpp`**。交付自检只认 `docs/verification/` 本轮有改动：
文档缺失时整轮判废，代码连同分支一起丢。数字边跑边填，收尾必须给真实输出，不许只写「自动项全过」。
