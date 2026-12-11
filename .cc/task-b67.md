# 任务：合法串宽解回捞落地（task-b67，closes: no）

Refs #183 / #451。只做一件：让**合法拼音串**在门槛内走宽解回捞，接在候选表末尾。
不改前置路径、不改词库、不改权重、不调参。

## 背景

b65 把代价测完了（`docs/verification/b65.md` §4.4）：合法串、4–16 键、首条重排分 < 1.55、
同一串只解一次，摊薄后**每条提交多 17.4 µs**，覆盖 7 条 `cat=dict` 里的 6 条，
触发面 22.6%。结论是「有条件 go」。本单把这条件落进引擎。

`miss_dict` 这一档的目标在 32 条宽解里都存在（下标 1–5），进不了候选表只有一个原因：
`src/pinyin_core.cpp:1764-1767` 对合法串直接 return。

## 已核实事实（`origin/main` = e53c7c6）

- `src/pinyin_core.cpp:78` `kMinSegmentKeys = 4`；`:125` `kMaxRepairableKeys = 16`；
  `:88` `kWideNBest = 32`；`:92` `kMaxLooseCandidates = 32`。
- `appendLooseCandidates()` 在 `:1761`，早退条件 `:1764-1767`：
  `!ime_ || size < kMinSegmentKeys || size > kMaxRepairableKeys || Corrector::isValidPinyin(decodeKeys)`。
- 两个调用点：`:1211`（前置收集，外层 `frontLoad` 条件在 `:1198-1205`，同样排除合法串与带分隔符串）
  与 `:1501`（整表排定后接末尾，`:1448` 已跑过 `rerank()`）。
- 末尾追加只做 `cache_.push_back` + `originIndex_.push_back(kCorrectionItem)`，并给 `ranked_` 补零分占位
  （`:1800-1808`），不会把已有候选往后挤。
- `wideDecoded()` 在 `:1003`，按串缓存，容量 `kDecodeCacheCap = 32`（`src/pinyin_core.h:374`）。
- 首条重排分：`rankScores()` 返回 `ranked_`（`src/pinyin_core.h:221`），`RankedIndex::score`
  是总重排分（`src/session_rank.h:89-91`）。学习关着时 `rerank()` 直接 return（`:1809-1811`），
  `ranked_` 为空，此时没有分可判。
- main 实测（`--mode full --weights-dir build/m9-weights`）：
  `commits=2826 top1=0.973 top3=0.995 mrr=0.984 avg_rank=0.106 miss=10`、
  `miss_parse=1 miss_dict=9 miss_truncated=0`。
  同一语料 `--report` 报表：2836 条事件里 `full_rank==0` 2751 条、`full_rank<=2` 2812 条、`full_rank<0` 10 条。
- holdout 实测（`--holdout 0.2`）：`commits=553 top1=0.866 top3=0.935 mrr=0.905 avg_rank=0.902 miss=8`。

## 要做

1. `src/pinyin_core.cpp` 顶部常量区加 `kLegalLooseScoreGate = 1.55`，注释写明来源
   `docs/verification/b65.md` §4.2（分数门槛在 1.55 是拐点：1.50 → 1.55 覆盖 5→6）。
2. `appendLooseCandidates()` 的早退拆两段，行为按串类型分：
   - 非合法串：与现在完全一致（`size` 4–16 就宽解，进前置或末尾由调用点决定）。
   - 合法串：只有 `size` 在 4–16、且**不是前置调用**（`collect == false`）、且 `ranked_` 与 `cache_`
     同长（学习开着）、且 `ranked_[0].score < kLegalLooseScoreGate` 时才继续宽解；
     其余情况照旧 return。学习关着时合法串不宽解，保持 main 行为。
3. 合法串的宽解结果**只从末尾追加**，不参与前置、不插到任何已有候选之前，
   不改 `recall_`，不给已有候选打纠错标记，不写死任何键值或目标文本。
4. `VERSION` 第三位 +1（开工时 `origin/main` 是 `0.2.43` → `0.2.44`；若已被别单抬到 `0.2.44` 就写 `0.2.45`）。

## 验收（硬指标，逐项贴原始输出）

| 项 | 要求 |
|---|---|
| `miss_dict` | `--mode full` 从 9 降到 **≤ 4**，同时 `miss` 从 10 降到 **≤ 5** |
| 绝对 top1 | 分支 `--report` 的 `full_rank==0` 条数 **≥ 2751**（main 实测），命令与数字都贴 |
| 绝对 top3 | 分支 `full_rank<=2` 条数 **≥ 2812**，`full_rank<0` **≤ 5** |
| `avg_rank` | 分支不高于 **0.106** |
| 位移 | main 上 `full_rank<=2` 的事件在分支上仍 `<=2`；逐行比两份报表，`worse` 计数为 **0**，有位移必须逐条列清单 |
| holdout | `--holdout 0.2` 三次：`top1 ≥ 0.866`、`top3 ≥ 0.935`，取最差那次 |
| p99 | `./build/huixin-perf-probe --log tests/replay/sample.jsonl --repeat 3` 三次都 **≤ 8.00 ms**，贴每行原文 |
| 探针 | `huixin-probe --cases tests/correction/cases.tsv`、`huixin-session-probe --cases tests/session/cases.tsv`、config / smartset / settings-selftest / punct 全 `fail=0` |
| 打包 | `./scripts/build.sh` 通过、`./scripts/build.sh --deb` 出包、`./scripts/check-deb.sh` **≥ 35/35** |
| 9 条 dict miss | `--miss-audit` 先列出当时的 `miss_dict` 键；每条都写「是否合法串 / 键长 / 是否在门控内」，不在门控内的写明原因 |

## 不许

- 不许碰 `data/`、词库、权重表、`tests/` 的期望值；不按 holdout 调 `kLegalLooseScoreGate`。
- 不许改前置路径（`:1198-1211`）与 `appendSegmentCandidates()` 的行为。
- 不许把合法串宽解结果插到已有候选之前，也不许为了抬名次改 `rerank()`。
- 不许写仓库外的一次性脚本分析数字；数字只来自 `./build/huixin-*` 与一行 `awk`。
- 不许 `git commit` / `git push` / `gh pr create` / `gh pr merge`；不许碰用户桌面、不许跑 fcitx5。
- `keyEvent` 里不做文件 IO、不做大分配。

## 交付物

`docs/verification/b67.md`，`## 3. 原始输出` 里逐条贴：

- `./scripts/build.sh` 末尾 8 行；
- 改动前后两条 `--mode full` 的 `commits=` 与 `miss_parse/miss_dict/miss_truncated` 行；
- 两份 `--report` 的绝对计数命令与输出（2751 / 2812 / ≤5 要对上）；
- 逐行 `worse` 比对命令与输出；
- 三次 holdout 与三次 p99 的整行；
- 探针与 `check-deb` 的 `total=/pass=/fail=` 行。

## 预算

最多 4 轮。第 1 轮建文档骨架并跑出 main 侧基线；第 2 轮必须改过 `src/`；
第 3 轮前 `miss_dict` 要降到 ≤ 4；到预算没做到就停，把实测写进文档，不硬撑。
