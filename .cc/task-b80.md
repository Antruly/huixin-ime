# 任务：truncated 46 条判因——删尾后目标在候选表的名次（b80，Closes #498）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

## 背景

b76 / b77 把 189 条 retype 分成四桶（`docs/verification/b76.md`、`b77.md` 已合）：
`truncated=46`、`extended=8`、`typo=17`、`redo=118`。后三桶（`audited=143`）都算了可救回名次，
`savable=41`、`savable_top3=13`、`target_missing=99`；**`truncated` 46 条从来没算过名次**。

这 46 条是「打多了再删尾」：用户为了拿到目标多敲了字母，删回去之后才选中。
要判断值不值得为它们改引擎，先得知道**删尾后的 `after` 键串**能不能把目标排进候选表：

- 已在 top3 → 多打与排序无关，算法侧救了也不减这一笔输入；
- 在 4 名以后或根本不在 → 长串排序 / 生成缺口，可与 b78 的 28 条合流。

本单**只判因、出数字**，不改引擎行为。

## 已核实事实

- 语料只读：`~/.local/share/qingjian/records/input-log.jsonl`（1028710 字节，mtime 2026-12-10 23:13）。
- 基线（b77 合入后 main，开工时先跑一遍核对，必须逐字一致）：
  ```text
  $ ./build/huixin-replay --log ~/.local/share/qingjian/records/input-log.jsonl \
      --retype-audit --retype-unlocated | tail -3
  retype_audit total=189 truncated=46 extended=8 typo=17 redo=118
  retype_audit_savable audited=143 savable=41 savable_top3=13
  retype_unlocated audited=143 located=41 invalid_keys=3 empty_decode=0 target_missing=99 other=0
  ```
- 四桶判定 `tools/replay.cpp:1782` `classifyRetype()`：`truncated` 的判据是
  `isProperPrefix(after, before)`（`:1765` 起 `isProperPrefix`）——`after` 是 `before` 的真前缀。
- **跳过名次的就这一行**：`tools/replay.cpp:1954` `if (bucket != RetypeBucket::Truncated) {`。
  本单把 `truncated` 也纳入，但**只在给了新开关时**，默认行为不动。
- 复用现成入口，不许另写解码器：`retypeRank()` `:1855`（内部 `setLearningEnabled(false)`、
  `typeKeys()`、`locate()`）、目标 commit 认定 `retypeCommit()` `:1891`、`typeKeys()` `:1743`
  （非 `a–z` 直接返回 false）、汇总打印 `:1984-2005`。
- 选项结构 `Options::retypeUnlocated` `:481`，解析 `:3278`，用法串 `:533`；新开关照这三处加。
- `VERSION` 开工时以 `origin/main` 为准（现为 `0.2.50`）。本单只改 `tools/`，不升 `VERSION`——
  b76（#490）、b77（#493）都是只改 `tools/replay.cpp` 且四项 CI 全绿。
- 当前 full / holdout（main `7fff945` 口径，用于确认语料没换）：
  `commits=2832 top1=0.978 top3=0.995 avg_rank=0.132 miss=4`；holdout 0.2 `commits=558 top1=0.884`。

## 要做

1. 加开关 `--retype-truncated`（无参数）：单给时等价于只跑审计（与 `--retype-audit` 同义），
   可与 `--retype-audit`、`--retype-unlocated` 同时给；与 `--sample` / `--stats` / `--diff`
   同给时按现有互斥规则退出码 `2`。不加这个开关时，所有输出行逐字节不变。
2. 只对 `bucket == truncated` 的事件判名次：键串取 `after` 去掉 `'` 之后的值；
   目标文本取 `retypeCommit()` 认到的那条 commit 的 `text`。
   逐条打一行（制表符分隔，46 行不许少）：
   ```text
   retype_truncated_line	before=<before>	after=<after>	keys=<after 去撇号>	text=<目标>	rank=<N>
   ```
   `rank=-1` 时再带上原因，取值沿用现有 `UnlocatedReason` 的名字
   （`invalid_keys` / `empty_decode` / `target_missing` / `other`）。
3. 在 `retype_audit_savable` 之后打一行汇总（不加开关时不打）：
   ```text
   retype_truncated total=46 located=<rank=0 的条数> top3=<rank<=2 的条数> unlocated=<rank<0 的条数>
   ```
   `top3 > located` 时退出码 `1`，与现有自检同风格。
4. 文档里给 46 行明细表与五档分布：`rank=0` / `1–2` / `3–5` / `>5` / `-1`（含各自条数），
   并回答「其中多少条是排序可救（`rank>2`），够不够开一个引擎单」。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不改 `src/`、`data/`、`tests/`、`.github/`、`build/m9-weights/`、`VERSION`。
- 不改四桶定义、`savable` 口径与已有输出行的格式和数值；不加开关时行为逐字节相同。
- 不为具体键串、汉字、词加条件分支；不按 `after` 反查日志或词典凑名次。
- 文档、注释、提交信息里不出现代理 / IDE 工具名。

## 交付物

- `tools/replay.cpp` 一处改动：开关 + 明细行 + 汇总行。
- `docs/verification/b80.md`，五节齐全，`## 3. 原始输出`（PR 正文自动摘这一节）至少包含：
  - 不加开关时 `--retype-audit --retype-unlocated | tail -3` 的三行，与上面基线逐字一致的对照；
  - 加 `--retype-truncated` 后的汇总行与 46 行明细（明细可直接贴 §2 表的 `rank` 列来源）；
  - 五档分布与逐档条数；
  - `./scripts/build.sh` 末尾 8 行、`./scripts/build.sh --deb` 产物名、`./scripts/check-deb.sh` 汇总行。
- `## 4. 结论` 逐条核对验收点，每项「是 / 否」并指向 §3 的具体行。
- `## 5. 没做到的事`：`rank=-1` 的条目为什么判不出（带原因与 `--keys` 原始输出）。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 10 轮，构建最多 2 次。第 3 轮前必须落下 46 行明细；第 8 轮汇总行还不对、
或加开关后已有输出行有任何一处变动，就停手只交判死文档（写清卡在哪一行）。
