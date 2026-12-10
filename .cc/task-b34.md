# 任务：补 g 变体并入解码候选，按得分统一排序（b34 第 2 轮，Closes #305）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。
**第 1 轮已判死**：在修键层（`Corrector::variants()`）做补 `g`，收益恒为 0，见下。

## 背景

`miss=104` 里有一组形态一致：串尾的 `n` 本该是 `ng`，用户漏了 `g`
（`din`/定、`yidin`/一定、`quedin`/确定、`den`/等、`zhenchang`/正常）。
第 1 轮把补 `g` 放进修键变体，实测 `rule=coda` 行数 0、两侧 `--report` 逐行
`diff 0`——根因是这些串（`di'n`、`de'n`、`zhe'n'chang`）本来就被判为合法拼音，
**永远进不了只处理非法串的修键层**。这一轮换入口：在解码之后补一次 `+g` 解码，
让两个解读进同一份候选表按得分排。

## 已核实事实

- `origin/main` = `a3d2333`（b35 任务单入库），`VERSION` = `0.2.15`。
- 本机 main 构建复核：`commits=2727 top1=0.799 top3=0.950 mrr=0.876 avg_rank=0.496 miss=104`；
  `miss_parse=74 miss_dict=30 miss_truncated=0`。
- `--mode full --holdout 0.2`：`commits=545 top1=0.883 top3=0.963 mrr=0.925 miss=15`。
- 漏 `g` 的 12 条事件：`din`/定 ×4、`yidin`/一定 ×4、`quedin`/确定 ×2、`den`/等 ×1、
  `zhenchang`/正常 ×1。
- 本机候选现状（`./build/huixin-probe --keys <串>`，前两条）：
  `din` 地暖/低能、`den` 扥/扽、`zhenchang` 真唱/真长——目标都不在表里；
  补 `g` 的串 `ding` 定/顶、`deng` 等/灯、`zhengchang` 正常/整场，目标都是首条。
- libime 得分（第 1 轮实测，`--report-detail` 同口径）：
  `din` 地暖 -14.2999、`ding` 定 -12.6453；`den` 扥 -14.7208、`deng` 等 -11.1088；
  `zhenchang` 真唱 -14.7281、`zhengchang` 正常 -12.2766。补 `g` 侧得分都更高。
- 合法串里 `n` 结尾很常见（`ren` 人/任、`men`、`san`），所以**不能无条件替换**，
  必须有硬不变量兜住；`ren` 的正确首条是「人」，不能被 `reng` 顶掉。
- 解码入口：`PinyinSession::decodeInto()`（`src/pinyin_core.cpp:820` 起），
  主串解码后 `rerank()` 统一给分排序；`kMaxDecodedVariants=2`（`src/pinyin_core.cpp:66`）。
  修键入口 `Corrector::variants()`（`src/correction.cpp:230`）本轮**一行不改**。
- 探针现状：`punct 75/75`、`key 22/22`、`smartpunct 93/93`、`paging 8/8`、
  `assemble 6/6`、`session 35/35`、`jianpin 8/8`、`correction cases 11/11`、`check-deb 31/31`。

## 要做

1. **补 `g` 解码**（`src/pinyin_core.cpp`，主串解码之后、`rerank()` 之前）：
   当 `keys` 纯字母、长度 2–16、末位是 `n` 且倒数第二位不是 `g` 时，用
   `keys + "g"` 再走一遍 `decodeInto()`，把结果去重后并入同一份 `cache_`。
   并入项的 `correction` 为 false、`rule` 为 `-`（这不是纠错，是漏键补全）。
2. **统一排序**：并入后照旧由 `rerank()` 统一给分排序，不前置、不额外加分。
3. **硬不变量**（达不到就降级，见第 4 步）：
   - main 上名次 ≤3 的事件，分支上仍 ≤3，位移清单条数 **0**；
   - `top1` 不低于 `0.799`、`top3` 不低于 `0.950`；
   - holdout `top1` 不低于 `0.883`；
   - `ren`、`men`、`san`、`ding`、`deng` 这类合法串前两条顺序不变。
4. **降级档（允许，但不许跳过 3 的测量）**：若 3 的不变量做不到，把并入项改成
   **只追加到候选尾部、不参与重排加分**，然后重新跑一遍 3 的全部测量。
   这一档仍要求：`din`/`den`/`zhenchang`/`yidin`/`quedin` 的目标出现在候选表
   （名次写进文档）、`miss_dict` 从 30 降到 ≤18、位移清单 0、`top1`/`top3` 不变。
   文档里写清走的是哪一档、为什么。
5. **探针**：`tests/correction/cases.tsv` 追加 `repair` 五行（`din`→`定`、
   `yidin`→`一定`、`quedin`→`确定`、`den`→`等`、`zhenchang`→`正常`，断言目标在候选内）
   与 `baseline` 四行（`ren`、`men`、`san`、`ding`，断言首条不变），已有行一行不改。
6. `VERSION` 第三位 +1（按开工时 `cat VERSION` 的实际值加一；写单时是 `0.2.15`，
   但 b36 可能先合入，开工一律以磁盘上的值为准）。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不改 `Corrector::variants()` 的枚举顺序与上限、不改 `kCorrectionMargin`、
  不改 `kMaxDecodedVariants` 的语义。
- 不按键值特判：不许出现 `if (keys == "din")` 这一类写法。
- 不加新的全局加分、不改标点分支、不改学习写入侧、不改 `rerank()` 的公式。
- **不许在 `/tmp` 或仓库外写一次性诊断程序、自建测量工具**（b35 第 1 轮就是这么烧掉整个 45 分钟窗口的）。
  只许 `grep` / `sed -n` 读源码、`./scripts/build.sh`、`./build/huixin-*` 探针、`./build/huixin-replay`；
  要证明补 `g` 有没有进来，就用 `tests/correction/cases.tsv` 的断言，不要另写 `main()`。
- 不用仓库外的一次性程序充当验收证据；所有数字必须来自 `./build/` 下的探针与回放。
- 文档、注释、提交信息里不出现代理/IDE 工具名。

## 交付物

- `src/pinyin_core.cpp` 的补 `g` 解码改动、`tests/correction/cases.tsv` 九行、`VERSION`。
- `docs/verification/b34.md`（覆盖上一轮内容重写），必须有 `## 3. 原始输出`：
  - `./build/huixin-probe --keys din|yidin|quedin|den|zhenchang|ding|deng|zhengchang|ren|men|san`
    的原始行；
  - main 与分支各跑一次 `--mode full --report a.tsv|b.tsv` 的 `commits=` 统计行，
    以及逐行 diff：`rows N diff M`、「main ≤3 掉到 ≥4」条数、`up/down` 条数，
    位移清单（`keys<TAB>text<TAB>a_rank→b_rank`）；
  - `--mode full --holdout 0.2` 的 `commits=` 行；
  - 九项探针与 `check-deb` 的 `total=` 末行；
  - `./scripts/build.sh` 末尾 8 行。
- `## 4. 结论` 逐条写：走的是哪一档、`din`/`den`/`zhenchang` 的目标名次、
  位移条数、`top1`/`top3`/holdout、`miss_dict` 前后值。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 60 轮，构建最多 3 次。**第 20 轮之前 `src/pinyin_core.cpp` 必须已有第一处改动**（不是分析、不是临时程序）；
第 45 轮之前 `## 3. 原始输出` 里的两侧 `--report` 统计行必须已落地；否则停止改代码，只交判死结论
（写清是变体没生成、被名额截断，还是排序把它压下去）。
