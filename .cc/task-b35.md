# 任务：简拼补档——缩写串把同键低频词补进候选（b35 第 2 轮，Closes #307）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。
**第 1 轮判死：跑偏。** 45 分钟窗口里只有 233 次 `Bash`（读词典、往 `/tmp/hxdiag` 灌语料、
翻 libime 头文件），`src/` 与 `docs/` 一个字节没写，工作区始终干净。这一轮把「先写代码」
写死，语料分析一律不做——需要的现状数字在本单里已经给全。

## 背景

缩写串（首字母串）交给 libime 解码，libime 按内部排序只给前若干条，低频词进不了表。
`yg` 打不出「一股」：日志里 `yg → 一股` 出现 20 次，用户翻页也选不到，学习链路
因此永远学不到，只能改打全拼 `yigu`。这一单只做「简拼补档」，不碰排序权重、
不碰标点、不碰学习写入侧。

## 已核实事实

- `origin/main` = `3784942`（b36 任务单入库），`VERSION` = `0.2.15`。
- 本机 main 构建复核：`commits=2727 top1=0.799 top3=0.950 mrr=0.876 avg_rank=0.496 miss=104`；
  `miss_parse=74 miss_dict=30 miss_truncated=0`，`miss_parse_decodable=2`。
- `HUIXIN_DEBUG_MISS=1` 的 `miss_parse` 里，同键低频词一族共 33 条：
  `yg`/一股 ×20、`my`/木有 ×5、`tx`/贪心 ×2、`sf`/算法 ×2、`nbn`/能不能 ×2、`dyg`/第一个 ×2。
- 候选现状（`./build/huixin-probe --keys yg`）：共 21 条，`0 一个 / 1 应该 / 2 有关 …`
  `20 yg`，**没有「一股」**；`--keys yigu` 第 0 条是「一股」，词典里有。
  `--keys my` 前 6 条是 `没有/美元/贸易/满意/每一/命运`，**没有「木有」**；
  `--keys muyou` 第 0 条是「木有」。
- `--mode full --holdout 0.2`：`commits=545 top1=0.883 top3=0.963 mrr=0.925 miss=15`。
- 词库索引：`WordIndex = unordered_map<string, vector<WordForm>>`（`src/pinyin_core.h:41`），
  只存 `text`/`pinyin`，**没有词频**。构建在 `buildDictionaries()`
  （`src/pinyin_core.cpp:185`），`trie->foreach(float prob, len, pos)` 的第一个参数
  就是该词形的概率，现在被丢弃（`[](...float, ...)` 直接忽略）。
- 「按键串能否打出这个词」已有 `matchesKeys()`（`src/pinyin_core.cpp:356`）；
  学过的目标注入在 `src/pinyin_core.cpp:973`（`learnedInsertPosition()`，接在首条之后）——
  前提是候选表里已经有这个词。
- 简拼候选补档上限常量 `kMaxContextCandidates = 3`（`src/pinyin_core.cpp:106`，只给上下文补词用）。
- 探针现状：`huixin-jianpin-probe` `total=8 pass=8`、`punct 75/75`、`key 22/22`、
  `smartpunct 93/93`、`paging 8/8`、`assemble 6/6`、`session 35/35`、`check-deb 31/31`。
- `tests/jianpin/keys.txt` 是回放的按键清单，不是断言表；断言写在
  `tools/jianpin_probe.cpp`（`jp: keys=... ok=1` 那些行）。
- 本机 libime 与 22.04 的接口差异不影响本单：只用 `PinyinDictionary::trie()->foreach`。

## 要做

0. **第一件事写文档骨架**：先建 `docs/verification/b35.md`，四节标题 + 待填，然后才动 `src/`。
   第 15 轮前必须已经改过 `src/pinyin_core.h` 或 `src/pinyin_core.cpp` 至少一次
   （哪怕只加结构体定义），否则停手，只交「为什么没写代码」的判死结论。
1. **首字母索引**（`src/pinyin_core.cpp` `buildDictionaries()` 内，构造时一次）：
   新建 `AbbrevIndex = unordered_map<string, vector<AbbrevForm>>`，键是「音节首字母序列」
   （`zhengchang` → `zc`，`yigu` → `yg`），值是 `{text, pinyin, prob}`。
   只收 2–4 个汉字的词形；`prob` 用 `foreach` 的 `float` 参数。
   同键内按 `prob` 降序、`text` 升序排好，构造后不再改。
   索引挂在 `PinyinCore` 上，`wordIndex()` 旁边加只读访问器；按键路径只查表。
2. **补档**（`src/pinyin_core.cpp` 候选组装尾部）：当 `Corrector::isValidPinyin(keys)` 为假、
   `2 <= keys.size() <= 6`、且串里不含分隔符时，查首字母索引取该键的词形，
   跳过 `seen` 里已有的文本，**追加到候选尾部**（`originIndex_` 用 `kCorrectionItem`），
   最多 `kMaxAbbrevSupplements = 8` 条。注释写清「低频词只补不退：排序交给学习」。
3. **不改序**：不得改动已有候选的相对顺序、不得插到已有候选之前、不参与 `rerank()` 加分。
4. **探针**（`tools/jianpin_probe.cpp`）追加三条断言，已有行一行不改：
   - `keys=yg contains=一股`（候选表里出现即可）
   - `keys=my contains=木有`
   - `keys=yg learned=一股 first=一股`：选中一次后同串再打，「一股」进前 2
     （用现有学习注入路径，若注入要求候选存在，这条同时验证第 2 步）。
5. `VERSION` 第三位 +1：照开工时 `origin/main` 上的值加一（写单时 `0.2.15` → `0.2.16`；
   若期间别的单先合入，按实际值递增，不许写更小的数）。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- **不许做语料/词典分析**：不写仓库外的一次性脚本（`/tmp/*.py`、`/tmp/hxdiag` 之类），
  不 grep 词典原始文件，不自己造 ngram 或夹具。需要的现状数字上面已给全；
  最多用仓库自带的 `./build/huixin-probe --keys …`、`./build/huixin-replay` 复核。
- 不在 `keyEvent` 路径上遍历词库或分配大对象；索引只能在构造时建。
- 不改 `kCorrectionMargin`、`rerank()` 打分公式、上下文补词（`injectContext`）、
  标点分支、学习写入侧。
- 不按键值特判：不许出现 `if (keys == "yg")` 这一类写法。
- 不把补档项插到已有候选之前，不用补档项改变前 3 名顺序。
- 文档、注释、提交信息里不出现代理/IDE 工具名。

## 交付物

- `src/pinyin_core.*` 的索引与补档改动、`tools/jianpin_probe.cpp` 三条断言、`VERSION`。
- `docs/verification/b35.md`，必须有 `## 3. 原始输出`（PR 正文自动摘这一节）：
  - `./build/huixin-probe --keys yg` 与 `--keys my` 的原始行（能看到「一股」「木有」及其名次）；
  - `./build/huixin-jianpin-probe` 的 `total= pass=` 末行与新增三条断言行；
  - main 与分支各跑一次 `--mode full --report a.tsv|b.tsv` 的 `commits= top1=` 行，
    加逐行 diff 的「前 3 名顺序变化条数」（必须是 0）；
  - `--mode full --holdout 0.2` 的 `commits= top1=` 行；
  - `./build/huixin-perf-probe` 的 p99 行、其余七项探针与 `check-deb` 的 `total=` 末行；
  - `./scripts/build.sh` 末尾 8 行。
- `## 4. 结论` 逐条写：`yg`/`my` 补档名次、前 3 名位移条数（0）、
  `top1`/`top3` 是否与 main 逐项相同、holdout 数值、p99。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 120 轮，构建最多 5 次，窗口 45 分钟。硬节奏：

- 第 1–5 轮：建 `docs/verification/b35.md` 骨架，读完 `buildDictionaries()` 与候选组装尾部。
- 第 6–25 轮：写完索引与补档，跑第一次 `./scripts/build.sh`。
- 第 26 轮起：验证与填文档，不再回头改结构设计。
- 第 50 轮前 `## 3. 原始输出` 里 main/分支两侧的 `--report` 统计行必须已落地；
  否则停手，只交判死结论（写清是索引没建起来、补档没触发，还是被名额截断）。
