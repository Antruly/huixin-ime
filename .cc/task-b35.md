# 任务：简拼补档——缩写串把同键低频词补进候选（b35 第 3 轮，Closes #307）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。
**第 1 轮判死：跑偏。** 45 分钟窗口里只有 233 次 `Bash`（读词典、往 `/tmp/hxdiag` 灌语料、
翻 libime 头文件），`src/` 与 `docs/` 一个字节没写，工作区始终干净。
**第 2 轮判死：方向对、范围越界（PR #329 已关，a3c9a18）。** 补档确实把「一股」「木有」
补进了表，工程项全过（build、deb 0.2.17 sha256 271abfce…、check-deb 31/31、7 项探针、
CI 4/4、VERSION 只动第三位、无夹带），但：① 索引几乎收了整本词典（264251/264319 条，
单字与 5 字以上都在，`prob > 0` 过滤没生效）；② 名额从 8 放大到 128，单子没授权；
③ `top1`/`top3` 与 main 不逐项相同（0.799→0.791、0.950→0.942，holdout 0.883→0.881）。
三者都必须在下一轮收口。

## 背景

缩写串（首字母串）交给 libime 解码，libime 按内部排序只给前若干条，低频词进不了表。
`yg` 打不出「一股」：日志里 `yg → 一股` 出现 20 次，用户翻页也选不到，学习链路
因此永远学不到，只能改打全拼 `yigu`。这一单只做「简拼补档」，不碰排序权重、
不碰标点、不碰学习写入侧。

第 2 轮已经证明「只追加、不改序」可行：26 行名次变动全部是 `-1 → 深处`，名次 ≤2 的行
一条没动，top1/top3 命中数两侧都是 2190/2604。比值下降只是回放把「原本 miss 的事件」
并进了 `commits` 分母，这一口径由 #325 / b41 修正。本轮把范围收回到单子内，指标改用
b41 之后的新口径，不再拿被分母污染的比值判死。

## 已核实事实

- `origin/main` = `16b873f`，`VERSION` = `0.2.16`；本单开工时按实际值 +1（应为 `0.2.17`）。
- 本机 main 复核（`~/.local/share/qingjian/records/input-log.jsonl`，2936 行）：
  `--mode full` → `commits=2727 top1=0.799 top3=0.950 mrr=0.876 avg_rank=0.496 miss=104`，
  命中数 top1=2190 / top3=2604；`--mode full --holdout 0.2` →
  `commits=545 top1=0.883 top3=0.963 mrr=0.925 miss=15`。
- 第 2 轮分支实测（同一日志）：`commits=2753 top1=0.791 top3=0.942 mrr=0.868 miss=78`，
  holdout `commits=546 top1=0.881 top3=0.962`；26 行名次变动为
  `yg/一股 → 40`、`my/木有 → 139`、`bw/帮我 → 98`，其余同名次；**名次 ≤2 变动 0 行**；
  命中数 2190/2604 与 main 相同。
- 系统词库 `trie->foreach` 的 `prob` 对同键词形恒为 0，所以「按 prob 降序」实际退化为
  「按文本升序」；按文本序，`一股` 是 `yg` 键第 19 条补档、`木有` 是 `my` 键第 119 条。
  这就是 8 条名额覆盖不到目标的原因——**8 是写单时的估算错误，本轮上限明确为 128**。
- 第 2 轮索引 264251 条 ≈ 词形 264319 条，说明「2–4 个汉字、`prob > 0`」两条过滤都没生效；
  `my` 键候选由 21 条涨到 149 条，`yg` 同为 149 条。
- 探针现状（main）：jianpin 8/8、punct 75/75、key 22/22、smartpunct 93/93、paging 8/8、
  assemble 6/6、session 35/35、check-deb 31/31。
- 候选组装顺序：整串垫底、模糊组、学习注入都在补档之前；补档接在 `candidates()` 尾部。

## 要做

0. **先确认 #325（b41 回放口径）已合入 main**。没合入就停手，只交一句
   「等 b41 口径落地再判」的结论，不要先写代码。
1. **索引**（`buildDictionaries()` 内，构造时一次）：`AbbrevIndex` 只收 **2–4 个汉字**、
   且音节数 == 字数的词形；`prob > 0` 时按 `prob` 降序，`prob` 全为 0 时按文本升序，
   注释写清退化原因。单字、5 字以上、音节数不符的一律不收。
   索引挂在 `PinyinCore` 上，`wordIndex()` 旁边加只读访问器；按键路径只查表。
2. **补档**（候选组装尾部）：`!Corrector::isValidPinyin(keys)`、`2 <= keys.size() <= 6`、
   串里不含分隔符时，查该键词形，跳过 `seen` 里已有的文本，**追加到候选尾部**
   （`originIndex_` 用 `kCorrectionItem`），最多 `kMaxAbbrevSupplements = 128` 条。
   注释写清「低频词只补不退：排序交给学习」。
3. **不改序**：不得改动已有候选的相对顺序、不得插到已有候选之前、不参与 `rerank()` 加分。
   不许出现 `if (keys == "yg")` 一类按键特判。
4. **指标**（b41 落地后的新口径）：`--mode full` 的 `events`、`top1_all`、`top3_all`
   与 main **逐项相同或更好**；老口径 `top1`/`top3` 允许因分母变化下降，但文档里必须
   给出「命中数 / 分母」算式，并列出 26 条 `-1 → 深处` 的来源。holdout 两组数都贴。
5. **探针**（`tools/jianpin_probe.cpp`）：第 2 轮新增的三条保留，已有行一行不改——
   `keys=yg contains=一股`、`keys=my contains=木有`、
   `keys=yg learned=一股 first=…`（选中一次后同串再打进前 2）。
6. `VERSION` 第三位 +1，按开工时 `origin/main` 的实际值递增，不许写更小的数。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- **不许做语料/词典分析**：不写仓库外的一次性脚本（`/tmp/*.py`、`/tmp/hxdiag` 之类），
  不 grep 词典原始文件，不自己造 ngram 或夹具。
- 不在 `keyEvent` 路径上遍历词库或分配大对象；索引只能在构造时建。
- 不改 `kCorrectionMargin`、`rerank()` 打分公式、上下文补词（`injectContext`）、
  标点分支、学习写入侧。
- 不放大 `kMaxAbbrevSupplements = 128`，不改 VERSION 第二位，不打 tag。
- 不把补档项塞进 `base_`；`ranked_` 里那条默认分数要么给出理由，要么不写。
- 不把补档项插到已有候选之前，不用补档项改变前 3 名顺序。
- 文档、注释、提交信息里不出现代理/IDE 工具名。

## 交付物

- `src/pinyin_core.*` 的索引与补档改动、`tools/jianpin_probe.cpp` 三条断言、`VERSION`。
- `docs/verification/b35.md`，必须有 `## 3. 原始输出`（PR 正文自动摘这一节）：
  - `./build/huixin-probe --keys yg` 与 `--keys my` 的原始行（能看到「一股」「木有」及其名次）；
  - `./build/huixin-jianpin-probe` 的 `total= pass=` 末行与新增三条断言行；
  - main 与分支各跑一次 `--mode full --report a.tsv|b.tsv` 的 `commits= top1=` 行、
    b41 的 `events= top1_all=` 行，加逐行 diff 的「名次 ≤2 变化条数」（必须是 0）
    与 26 条变动行清单；
  - `--mode full --holdout 0.2` 两侧的 `commits= top1=` 行；
  - `./build/huixin-perf-probe` 的 p99 行、其余七项探针与 `check-deb` 的 `total=` 末行；
  - `./scripts/build.sh` 末尾 8 行。
- `## 4. 结论` 逐条写：`yg`/`my` 补档名次、名次 ≤2 位移条数（0）、命中数与分母、
  `top1_all`/`top3_all` 是否与 main 逐项相同、holdout 数值、p99。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 120 轮，构建最多 5 次，窗口 45 分钟。硬节奏：

- 第 1–5 轮：确认 b41 已合入；先建 `docs/verification/b35.md` 四节骨架；读
  `buildDictionaries()` 与 `candidates()` 尾部。
- 第 6–25 轮：改索引过滤与补档，跑第一次 `./scripts/build.sh`。
- 第 26 轮起：验证与填文档，不再回头改结构设计。
- 第 50 轮前 `## 3. 原始输出` 里 main/分支两侧的 `--report` 统计与 ≤2 位移必须已落地；
  否则停手，只交判死结论（写清是过滤没收住、名额不够，还是位移超了）。
