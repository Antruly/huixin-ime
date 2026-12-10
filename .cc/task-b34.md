# 任务：补 g 变体并入解码候选并进首条（b34 第 3 轮，Closes #305）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

**第 1 轮判死**：在修键层（`Corrector::variants()`）做补 `g`，收益恒为 0——这些串是合法拼音，进不了只处理非法串的修键层。
**第 2 轮判死**：解码后补 g 可行（召回拿到了），但候选追加在 `rerank()` 之后到表尾，目标落在第 21 条，`净增 top1 = 0`，见下。

## 背景

`miss=104` 里有一组形态一致：串尾的 `n` 本该是 `ng`，用户漏了 `g`
（`din`/定、`yidin`/一定、`quedin`/确定、`den`/等、`zhenchang`/正常）。
第 2 轮在解码之后补一次 `+g` 解码，候选确实进了表、`miss_dict` 30 → 18，
但只追加在 `rerank()` 之后：11 条落在第 21 条（0-based 20），1 条（`den`→等）
落在第 4 条。用户要翻 4 页才看见，而 #305 的验收是「净增 top1 ≥ 12 条」。
本轮要把这 12 条送进首条：补 g 的候选必须在 `rerank()` **之前**并入，
并且用与原始候选**同一把尺子**（libime 句子分）决定位置。

## 已核实事实

- `origin/main` = `dbaec9d`（b37 任务单入库），`VERSION` = `0.2.16`。
- main 本机复核：`--mode full` → `commits=2727 top1=0.799 top3=0.950 mrr=0.876 avg_rank=0.496 miss=104`，
  `miss_parse=74 miss_dict=30 miss_truncated=0`；`--holdout 0.2` → `commits=545 top1=0.883 top3=0.963 mrr=0.925 miss=15`。
- 漏 `g` 的 12 条事件：`din`/定 ×4、`yidin`/一定 ×3、`quedin`/确定 ×2、`den`/等 ×1、
  `zhenchang`/正常 ×1、`zhenshifabu`/正式发布 ×1。
- libime 句子分（第 1 轮实测，`--report-detail` 同口径）：
  `din` 地暖 -14.2999 / `ding` 定 -12.6453；`den` 扥 -14.7208 / `deng` 等 -11.1088；
  `zhenchang` 真唱 -14.7281 / `zhengchang` 正常 -12.2766。补 g 侧首条分数都明显更高。
- `rerank()` 的 base 分按**列表位置**给（`base = (n-1-i)/(n-1)`，`src/pinyin_core.cpp`），
  这是第 2 轮两版都卡住的原因：并入项进 `cache_` 后列表变长，后面每条 base 都被摊薄。
  第 2 轮实测：按句子分归并（甲版）位移 51 条、main ≤3 掉到 ≥4 共 24 条；
  追加在 `cache_` 尾部再 `rerank()`（乙版）位移 12 条、holdout 上 `din` 0→12、`jian` 10→8。
- 第 2 轮交付（PR #323）实测：`rows 2936 diff 12`，全部 `-1 → 数`，
  `net new rank1 = 0`；`commits=2739 top1=0.795 top3=0.946`；`miss_dict=18`；holdout 两侧一致。
- 解码入口 `PinyinSession::decodeInto()`，主串解码后 `rerank()` 统一给分排序；
  `kMaxDecodedVariants=2`。修键入口 `Corrector::variants()` 本轮**一行不改**。
- 探针现状：punct 75/75、key 22/22、smartpunct 93/93、paging 8/8、assemble 6/6、
  session 35/35、jianpin 8/8、split 12/12、`--cases` 21/21、check-deb 31/31。

## 要做

1. **补 g 解码并入重排之前**：保留第 2 轮的解码入口（`keys` 纯字母、长 2–16、存在该补的 `n`），
   但候选必须进 `rerank()` 之前的候选表，由 `rerank()` 统一排序。
   位置由 libime 句子分决定——并入项与原始候选混排时按分数落位，
   不许前置、不许额外加分常量、不许按键特判。
2. **位置分摊薄必须解决**：可以给并入项按其 libime 分算 base，或让位置分按合并后的列表
   重算且不动原串相对顺序，任选其一；文档里写清选了哪种、为什么可行，并贴两侧逐行证据。
   不许用「分母变大所以比值降」当理由结案（第 2 轮就是这样结的，已判死）。
3. **硬指标（全部按 `--mode full` 实际输出）**：
   - `--report` 两侧逐行比：**净增 top1 ≥ 12 条**（#305 第 1 条），12 条目标全部进首条；
   - `top1` ≥ `0.799`、`top3` ≥ `0.950`（分子分母一起看，比值口径）；
   - main 上名次 ≤3 的事件掉到 ≥4 的条数 **0**；
   - 位移清单只允许「`-1 → 有` 且落到前 3」与「分数排序导致的 ≤3 内互换」；出现 `down` 一律查清；
   - holdout `top1` ≥ `0.883`，且 holdout 上不许出现 `din` 0→12、`jian` 10→8 这类位移（第 2 轮乙版实测）。
4. **合法串不回归**：`ren`/`men`/`san`/`ding`/`deng` 前两条顺序与 main 逐条相同；
   `huixin-probe --keys` 的原始行贴进文档。
5. **探针用 `repair` 断言首条**：`tests/correction/cases.tsv` 追加 `repair` 五行
   （`din`→定、`yidin`→一定、`quedin`→确定、`den`→等、`zhenchang`→正常）与
   `baseline` 四行（`ren`、`men`、`san`、`ding`）。第 2 轮自造的 `contains`
   模式（名次不限）**不许当验收断言**；若保留该模式，必须另起一行说明用途，不得替代 `repair`。
6. `VERSION` 第三位 +1：按开工时 `origin/main` 的实际值递增（写单时 `0.2.16` → `0.2.17`）。

## 不许

- 不许走尾附加档（`rerank()` 之后 append）交差；不许「目标进 top3 就算过」。
- 不许按键值特判（`if (keys == "din")` 这类），不许新增全局加分常量、不许给并入项前置特权。
- 不改 `Corrector::variants()` 的枚举顺序与上限、不改 `kCorrectionMargin`、不改 `kMaxDecodedVariants` 语义。
- 不改 `rerank()` 里会话证据/全局学习的加分公式；只允许处理位置 base 分与并入项的衔接。
- 不改标点分支、不改学习写入侧。
- **不许夹带**：其它任务单（如 `.cc/task-b38.md`）、`.cc/` 运行态、与本单无关的文件一律不许进提交。
  第 2 轮夹带了下一单的任务单，本轮按打回处理。
- 不用仓库外的一次性程序充当验收证据；所有数字必须来自 `./build/` 下的探针与回放。
- 文档、注释、提交信息里不出现代理/IDE 工具名。
- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。

## 交付物

- `src/pinyin_core.cpp`（如需 `src/pinyin_core.h`）的补 g 并入重排改动、`tests/correction/cases.tsv` 九行、`VERSION`。
- `docs/verification/b34.md`（覆盖前两轮内容重写），必须有 `## 3. 原始输出`：
  - `./build/huixin-probe --keys din|yidin|quedin|den|zhenchang|ding|deng|zhengchang|ren|men|san`
    的原始行（目标位次直接可见，不许只贴 `head -2`）；
  - main 与分支各一次 `--mode full --report a.tsv|b.tsv` 的 `commits=` 统计行，
    逐行 diff（`rows N diff M`、「main ≤3 掉到 ≥4」条数、`up/down`、位移清单
    `keys<TAB>text<TAB>a_rank→b_rank`）；
  - `--mode full --holdout 0.2` 两侧的 `commits=` 行；
  - 九项探针与 `--cases tests/correction/cases.tsv` 的 `total=` 末行；
  - `scripts/check-deb.sh` 末行与 `./scripts/build.sh` 末尾 8 行；
  - 本次 `--deb` 产物的 sha256。
- `## 4. 结论` 逐条写：12 条目标各自的名次（0-based 与 1-based 各写一次）、净增 top1 条数、
  位移条数、`top1`/`top3`/holdout、`miss_dict` 前后值、位置 base 分怎么衔接的。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 120 轮，构建最多 5 次。第 60 轮之前两侧 `--report` 统计行必须落地；
否则停止改代码，只交判死结论（写清是分数尺子、位置 base 分，还是候选名额把它压下去）。
