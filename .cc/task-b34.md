# 任务：修键补 -ng 尾漏 g，解析类 miss 12 条回正（b34，Closes #305）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

## 背景

`miss=104` 里有一组形态完全一致：串尾的 `n` 本该是 `ng`，用户漏了 `g`。
现有修键按「互换 → 删位 → 插位 → 邻键」枚举编辑距离 1 的变体，名额只有 3 个
（`kMaxVariants`），插入又是按位置、字母顺序走，`g` 排不进前三个；
`kMaxDecodedVariants=2` 再砍一刀，补 `g` 的串根本到不了解码那一步。
这一单只做「补 `g`」，不碰别的修键类型。

## 已核实事实

- `origin/main` = `e543172`（b33 合并），`VERSION` = `0.2.15`。
- 本机 main 构建（`./scripts/build.sh` 通过后）复核：
  `commits=2727 top1=0.799 top3=0.950 mrr=0.876 avg_rank=0.496 miss=104`；
  `miss_parse=74 miss_dict=30 miss_truncated=0`。
- `--mode full --holdout 0.2`：`commits=545 top1=0.883 top3=0.963 mrr=0.925 avg_rank=0.323 miss=15`。
- `HUIXIN_DEBUG_MISS=1` 里漏 `g` 的 12 条事件（key × 目标 × 条数）：
  `din`/定 ×4、`yidin`/一定 ×4、`quedin`/确定 ×2、`den`/等 ×1、`zhenchang`/正常 ×1。
- 补 `g` 后目标就是首条（本机实测，`./build/huixin-probe --keys <串>`）：
  `ding` → `0 定`、`yiding` → `0 一定`、`queding` → `0 确定`、`deng` → `0 等`、
  `zhengchang` → `0 正常`。
- 现状候选（`./build/huixin-probe --keys din`）：`0 地暖 / 1 低能 / 2 嫡女`，全部
  `correction=false rule=-`；`den` → `0 扥`，`zhenchang` → `0 真唱`，目标都不在表里。
- 修键入口：`src/correction.cpp:230` `Corrector::variants()`；
  `kMaxVariants=3` 在 `src/correction.cpp:252`；插位枚举在 `src/correction.cpp:289-296`；
  邻键替换在 `299-315`。规则名表在 `src/correction.cpp:133` `ruleName()`。
- 解码侧：`src/pinyin_core.cpp:845-853` 收变体（`kMaxDecodedVariants=2`，
  见 `src/pinyin_core.cpp:66`）；`src/pinyin_core.cpp:858-872` 逐个 `decodeInto`
  并记 `ruleName`；`src/pinyin_core.cpp:876-886` 是 `kCorrectionMargin=3.0`
  （`src/pinyin_core.cpp:60`）的「修正不如原串就整组丢」分支。
- 这些串的原串候选首条得分是 `1.000000`（`--report-detail` 的 `first_score`），
  余量门本身不会把 `ding` 的修正丢掉——挡路的是变体没生成。
- 探针现状（main）：`punct 75/75`、`key 22/22`、`smartpunct 93/93`、`paging 8/8`、
  `assemble 6/6`、`session 35/35`、`jianpin 8/8`、`check-deb 31/31`。
- 本次不需要新 libime / fcitx5 接口，纯字符串逻辑，22.04 与本机行为一致。

## 要做

1. **变体优先级**（`src/correction.cpp`）：新增 `CorrectionRule::Coda`，
   `ruleName()` 返回 `"coda"`。在互换之前先做 coda 修复：对串里每个 `n`
   （含串尾）尝试紧跟插入一个 `g`，只收 `isValidPinyin()` 通过的串，去重后
   占 `kMaxVariants` 的前几个名额。串长 < 2 的、本来合法的串不进这一步。
   注释用中文短句写清「`n` 后接辅音只能是 `ng`，不是猜测」。
2. **不被余量门丢掉**（`src/pinyin_core.cpp:876-886`）：只要变体表里有 `Coda`
   变体，就跳过「修正不如原串整组丢」这条清空分支（其它规则仍然照旧受它约束）。
   其余解码、去重、排序逻辑一行不改。
3. **探针**：`tools/probe.cpp` 只做只读输出，不加新断言也行；但
   `tests/correction/cases.tsv` 追加五行 `repair`（`din`→`ding`、`yidin`→`yiding`、
   `quedin`→`queding`、`den`→`deng`、`zhenchang`→`zhengchang`）与四行 `baseline`
   （`yin`、`min`、`n`、`ding`），已有行一行不改。
4. `VERSION` 第三位 +1：`0.2.15` → `0.2.16`。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不按键值特判：不许出现 `if (keys == "din")` 这一类写法，规则必须对任何
  「`n` 后补 `g` 合法」的串同样生效。
- 不改互换 / 删位 / 插位 / 邻键四类的既有枚举顺序与上限，不改 `kCorrectionMargin`
  的数值，不改标点、学习链路、会话排序，不加召回到词典。
- 不动 `ding`、`yiding`、`deng`、`yin`、`min` 这类本来就合法的串的解码路径。
- 文档、注释、提交信息里不出现代理/IDE 工具名。

## 交付物

- 两处代码改动（`src/correction.*`、`src/pinyin_core.cpp`）、`VERSION`、`tests/correction/cases.tsv`。
- `docs/verification/b34.md`，必须有 `## 3. 原始输出`（PR 正文自动摘这一节）：
  - `./build/huixin-probe --keys din|yidin|quedin|den|zhenchang|ding|yin|n` 的原始行（带 `rule=coda`）；
  - main 与分支 `--report a.tsv` / `b.tsv` 两侧 `commits=` 统计行与逐行 diff 清单
    （`keys<TAB>text<TAB>a_rank→b_rank`），以及「main 名次 ≤3 掉到 ≥4」的条数；
  - `--mode full --holdout 0.2` 的 `commits= top1=` 行；
  - 八项探针与 `check-deb` 的 `total=` 末行；
  - `./scripts/build.sh` 末尾 8 行。
- `## 4. 结论` 逐条核对：净增 top1 条数（≥12）、`miss_parse`（≤62）、
  位移条数（0）、holdout 数值、合法串未变。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 120 轮，构建最多 5 次。第 60 轮之前 `## 3. 原始输出` 里的 `--report` 两侧
统计行必须已落地；否则停止改代码，只交判死结论（写清是变体没生成、余量门、
还是解码名额的原因）。
