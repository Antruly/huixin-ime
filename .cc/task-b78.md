# 任务：retype 可救回前三收口——沿用第 2 轮轮转落位把 savable_top3 抬到 ≥18（b78 第 3 轮，Closes #494）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

## 背景

第 2 轮（PR #503，分支 `task/task-b78-1212140909`，commit `d4eab15`）把 `src/pinyin_core.cpp`
里修正串候选从「按串分块」改成「按名次轮转」，实测 3 条进前三、0 条掉出、full / holdout 不倒退。
但 `savable_top3` 只到 **16**，判据要 **≥18**，差 2 条；PR 标题写「抬 ≥5 条进前三」，
实际进 `rank<=2` 的只有 3 条（`pign`、`jaiquan` 只到 `rank=3`，即第 4 名）。
据此打回并关 PR，分支保留。本轮在同一个机制上继续推到 ≥18。

## 已核实事实

- **第 2 轮代码起点**：`d4eab15` 的 `src/pinyin_core.cpp` 改动（分支已保留，`git fetch origin
  task/task-b78-1212140909` 后 `git show d4eab15 -- src/pinyin_core.cpp` 可看全文）。
  位置在 `PinyinSession::candidates()` 的修正串分支，原代码是「每条修正串解 5 条整段 push 进 `cache_`」，
  改成先各解到 `variantCands`，再按 `rank` 外层循环、串内层交错 push，并去重：
  ```cpp
  std::vector<std::vector<Candidate>> variantCands;
  variantCands.reserve(variants_.size());
  for (const auto &variant : variants_) {
      std::vector<Candidate> decoded;
      double topScore = 0.0;
      decodeInto(variant.keys, true, ruleName(variant.rule), decoded,
                 &topScore, true, nullptr, kPerVariantCandidates);
      if (decoded.empty()) continue;
      if (!hasCorrectionTop || topScore > correctionTop) {
          correctionTop = topScore;
          hasCorrectionTop = true;
      }
      variantCands.push_back(std::move(decoded));
  }
  for (std::size_t rank = 0; rank < kPerVariantCandidates; ++rank) {
      for (auto &decoded : variantCands) {
          if (rank >= decoded.size()) continue;
          if (!seen.insert(decoded[rank].text).second) continue;
          cache_.push_back(std::move(decoded[rank]));
          originIndex_.push_back(kCorrectionItem);
      }
  }
  ```
  `kPerVariantCandidates = 5` 已在 `src/pinyin_core.cpp:127`，`decodeInto` 签名见 `:1520`。
  **本轮从这个状态继续，不要从 main 的旧分块代码从零重写**。取法：`git apply` 本单末尾
  「附：第 2 轮 diff 原文」那块（存成 `/tmp/b78-r2.patch` 后 `git apply /tmp/b78-r2.patch`，
  已在 `origin/main` 上 `git apply --check` 验证干净）；分支还能取到时也可
  `git show d4eab15 -- src/pinyin_core.cpp` 对照。
- **本轮审查基线**（worktree 自建自跑，`./scripts/build.sh` 退出码 0，`origin/main f95e029`）：
  ```text
  $ ./build/huixin-replay --log ~/.local/share/qingjian/records/input-log.jsonl --retype-audit | tail -2
  （origin/main，VERSION 0.2.50）
  retype_audit total=189 truncated=46 extended=8 typo=17 redo=118
  retype_audit_savable audited=143 savable=41 savable_top3=13

  （d4eab15，VERSION 0.2.51）
  retype_audit total=189 truncated=46 extended=8 typo=17 redo=118
  retype_audit_savable audited=143 savable=41 savable_top3=16
  ```
  41 条按 `(before,text)` 逐条配对：掉出前三 0 条，新进前三 3 条（`jaigou` 架构 5→1、
  `jaishang` 加上 5→1、`zuoyixa` 做一下 5→1），前移 5 条，变差 0 条。
- **名次口径**：`retype` 明细的 `rank=` 从 0 起，`rank<=2` 才是前三；`rank=3` 是第 4 名，不算。
  `savable_top3` 按 `rank<=2` 累加（`tools/replay.cpp:1963`）。判据里不许把 `rank=3` 数进前三。
- **还差谁**：25 条仍在 `rank>2`，第 2 轮后的名次分布——
  `rank=3`×2（`jaiquan` 加权、`pign` 拼）、`rank=4`×2（`jping` 简评、`tiez` 贴纸）、
  `rank=5`×4（`jianc` 检测、`shru` 输入、`ydao` 引导、`yxji` 优先级）、`rank=6`×1、`7`×1、
  `8`×2、`10`×3、`11`×1、`12`×1、`16`×1、`17`×1、`18`×1、`19`×1、`22`×1、`28`×2、`30`×1。
  离门槛最近的 8 条全在 `rank<=5`，从这 8 条里抬 5 条即可达标，但**不许只盯这 8 条做特判**。
- **这 8 条卡在哪**（`docs/verification/b78.md` §2 的判因，本轮已逐条复核）：
  `jaiquan`、`pign` 是修正串整段仍压在原串候选之前，只差一位；
  `jping`（酒瓶先于简评）、`tiez`（帖子先于贴纸）是原串自身同音高频词占位；
  `yxji`（游戏机）、`shru`（收入）、`jianc`（检查）、`ydao`（遇到）是切分/原串高频词占位。
- **第 1 轮试过的坑**：整体「按（解码串, 规则）轮转候选头部」能抬 5 条，但同一次里把
  `部署` 2→3、`机器` 1→3、`设置` 1→3 压出前三，判否。本轮任何机制都要先保证原 16 条一条不掉。
- **full / holdout 基线**（同 main、`build/m9-weights`，本轮审查复跑）：
  ```text
  commits=2832 top1=0.978 top3=0.995 mrr=0.987 avg_rank=0.132 miss=4
  events=2836 top1_all=0.977 top3_all=0.994 mrr_all=0.985
  miss_parse=1 miss_dict=3 miss_truncated=0
  （holdout 0.2）commits=558 top1=0.884 top3=0.943 mrr=0.918 avg_rank=0.701 miss=3
  ```
  第 2 轮后 holdout 是 `0.884 / 0.946`，属于变好，不回退。
- `VERSION` 在 `origin/main` 是 `0.2.50`；本单改 `src/` 则必须 `0.2.51`。
- 语料只读：`~/.local/share/qingjian/records/input-log.jsonl`（1028710 字节）。

## 要做

1. 起点就是第 2 轮的轮转落位（`d4eab15` 的 `src/pinyin_core.cpp` 改动，见「已核实事实」第一段）。
   在它上面再加**一处通用机制**（词频 / 通道权重 / 长度或切分惩罚 / 落位名额，任选其一或组合），
   把 `savable_top3` 从 16 抬到 **≥18**，且 41 条里原本 `rank<=2` 的 16 条一条不掉。
2. 每调一次都跑真实 `./build/huixin-replay --retype-audit` 做 41 条逐条配对，不许只报汇总；
   一轮里最多试 3 个方向，每个方向都要留下「动了哪一行 / 41 条谁进谁出」的记录。
3. `docs/verification/b78.md` 改成本轮版本：§2 保留 28 行判因表（第 2 轮已有），
   补一列「第 2 轮后名次」，并重写分桶统计使数字与条目自洽——第 2 轮那张分桶表最后一行写「6 条」
   却列了 7 个编号、还有一个 `×` 占位，本轮不许再出现对不上的表。
4. §3 给改动前后 `--retype-audit` 两行汇总、41 条逐条 `旧 → 新`、进前三与掉出前三各自单列；
   §4 逐条回答判据，「是 / 否」并指向 §3 的行号。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不许在 `/tmp` 写候选模拟器或自造评测程序代替真实构建；判据只认 `./build/huixin-replay`、
  `./build/huixin-probe`、`./build/huixin-session-probe`、`./build/huixin-perf-probe` 的原始输出。
- 不改 `tools/replay.cpp`、`tests/`、`data/`、`build/m9-weights/`、`.github/`；不改评测门槛与分母口径。
- 不针对具体键值、具体汉字、具体词加特判；不按 `after` 反查词典或日志凑名次。
- 不许把 `rank=3` 计作前三，不许在标题或结论里写超出实测的「抬 N 条」。
- 不许让 full / holdout 任何一项比基线差（`full top3` 2818 是底线、`miss` 不得增多）。
- 文档、注释、提交信息里不出现代理 / IDE 工具名。

## 交付物

- `src/` 改动（第 2 轮轮转 + 本轮新机制）+ `VERSION` `0.2.50` → `0.2.51`。
- `docs/verification/b78.md` 五节齐全，`## 3. 原始输出` 至少包含：
  - 改动前后 `... --retype-audit | tail -2` 两行汇总与退出码；
  - 41 条逐条名次 `旧 → 新`（进前三、掉出前三逐条列，其余给计数）；
  - `... --mode full --weights-dir build/m9-weights` 的 `commits=` / `events=` / `miss_*` / `retype=` 行；
  - `--holdout 0.2` 的 `commits=` / `events=` 行；
  - `huixin-probe --cases tests/correction/cases.tsv`、`huixin-session-probe --cases tests/session/cases.tsv` 汇总行；
  - `huixin-perf-probe --log tests/replay/sample.jsonl --repeat 3` 三轮与 `worst_p99` 行，
    忙机要与 main 同机成对量、两列并排给数字（第 2 轮只给了结论性说明，本轮不许省）。
- `## 4. 结论` 按判据逐项核对，每项「是 / 否」。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

墙钟 45 分钟（`scripts/supervisor.sh:94` 的 `timeout 2700`），构建最多 3 次。
前 10 分钟先把第 2 轮轮转代码重放并跑出 16 的基线；第 25 分钟前新机制要编译通过；
第 40 分钟前跑完全量 `--retype-audit` 与 full / holdout 并写进验收文档。
到第 40 分钟仍 <18，就把本轮试过的方向与各自 41 条进出结果写进 §5，代码留在工作区，
不要用「自动项全过」收尾。

## 附：第 2 轮 diff 原文（`git apply` 用）

```diff
diff --git a/src/pinyin_core.cpp b/src/pinyin_core.cpp
index 03dcb83..3fc0c66 100644
--- a/src/pinyin_core.cpp
+++ b/src/pinyin_core.cpp
@@ -1656,20 +1656,36 @@ const std::vector<Candidate> &PinyinSession::candidates() const {
         };
         double correctionTop = 0.0;
         bool hasCorrectionTop = false;
+        // 修正串候选按名次轮转落位，不按串分块。
+        // 分块时第二个修正串的头一条要排在首串五条之后，目标明明排在
+        // 第二串第 1 条，名次却被压到第 6。轮转让各串的同名次并列，
+        // 串内次序原样保留；不挑串、不看字，任何串走同一条。
+        std::vector<std::vector<Candidate>> variantCands;
+        variantCands.reserve(variants_.size());
         for (const auto &variant : variants_) {
-            const std::size_t before = cache_.size();
+            std::vector<Candidate> decoded;
             double topScore = 0.0;
-            decodeInto(variant.keys, true, ruleName(variant.rule), cache_,
-                       &topScore);
-            if (cache_.size() > before) {
-                if (!hasCorrectionTop || topScore > correctionTop) {
-                    correctionTop = topScore;
-                    hasCorrectionTop = true;
+            decodeInto(variant.keys, true, ruleName(variant.rule), decoded,
+                       &topScore, true, nullptr, kPerVariantCandidates);
+            if (decoded.empty()) {
+                continue;
+            }
+            if (!hasCorrectionTop || topScore > correctionTop) {
+                correctionTop = topScore;
+                hasCorrectionTop = true;
+            }
+            variantCands.push_back(std::move(decoded));
+        }
+        for (std::size_t rank = 0; rank < kPerVariantCandidates; ++rank) {
+            for (auto &decoded : variantCands) {
+                if (rank >= decoded.size()) {
+                    continue;
                 }
-                for (std::size_t i = before; i < cache_.size(); ++i) {
-                    originIndex_.push_back(kCorrectionItem);
-                    seen.insert(cache_[i].text);
+                if (!seen.insert(decoded[rank].text).second) {
+                    continue;
                 }
+                cache_.push_back(std::move(decoded[rank]));
+                originIndex_.push_back(kCorrectionItem);
             }
         }
 
```
