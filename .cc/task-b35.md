# 任务：简拼补档——缩写串补同键低频词（b35 第 2 轮，Closes #307）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

**第 1 轮已判失败**：45 分钟全花在 `/tmp` 自建诊断程序（diag1…diag40）上，`src/` 零改动，
调度器判「代理未产出改动」出队。这一轮先改代码再测量，顺序不许倒。

## 背景

缩写串（首字母串）交给 libime 解码，libime 只给内部排序的前若干条，低频词进不了表。
`yg` 打不出「一股」：日志里 `yg → 一股` 出现 20 次，翻页也选不到，学习链路因此永远学不到，
只能改打全拼 `yigu`。本单只做「简拼补档」：构造时建首字母索引，组装候选时把同键词形追加到尾部。
不碰排序权重、不碰标点、不碰学习写入侧。

## 已核实事实

- `origin/main` = `3784942`（b36 任务单入库），`VERSION` = `0.2.15`（开工以 `cat VERSION` 为准）。
- 候选现状（main 构建，`./build/huixin-probe`）：
  - `--keys yg` 共 21 条：`0 一个 / 1 应该 / 2 有关 / … / 20 yg`，**没有「一股」**；
  - `--keys yigu` 第 0 条是「一股」（词典里有）；
  - `--keys my` 前 6 条 `没有 / 美元 / 贸易 / 满意 / 每一 / 命运`，**没有「木有」**；
  - `--keys muyou` 第 0 条是「木有」。
- `miss_parse` 里同键低频词一族共 33 条（`HUIXIN_DEBUG_MISS=1` 可复现）：
  `yg`/一股 ×20、`my`/木有 ×5、`tx`/贪心 ×2、`sf`/算法 ×2、`nbn`/能不能 ×2、`dyg`/第一个 ×2。
- 词库构建：`buildDictionaries(const libime::PinyinIME &ime, PinyinOfChar &chars, WordIndex &index)`
  （`src/pinyin_core.cpp:185`）；`trie->foreach([...](float prob, std::size_t len, std::uint64_t pos)`
  （`:197`）的第一个参数现在没名字，词频被直接丢掉；`trie->suffix(key, len, pos)` 拿到的 key 形如
  `拼音!词`（`!` 后是词）。
- `WordIndex = unordered_map<string, vector<WordForm>>`（`src/pinyin_core.h:41`），`WordForm` 只有
  `text` / `pinyin`，没有词频——概率只能在 `foreach` 里取。
- 学过的目标注入在 `src/pinyin_core.cpp:973`（`learnedInsertPosition()`，接在首条之后），
  前提是候选表里已经有这个词——补档做完这条链路自然生效，本单不必碰。
- 上下文补词上限 `kMaxContextCandidates = 3`（`src/pinyin_core.cpp:106`），只服务上下文，不共用。
- 探针现状（main）：`huixin-jianpin-probe total=8 pass=8`、`punct 75/75`、`key 22/22`、
  `smartpunct 93/93`、`paging 8/8`、`assemble 6/6`、`session 35/35`、`split 8/8`、`check-deb 31/31`。
- 回放基线（本机 main）：`commits=2727 top1=0.799 top3=0.950 miss=104`；holdout `commits=545 top1=0.883`。
- `tests/jianpin/keys.txt` 是回放的按键清单，不是断言表；断言写在 `tools/jianpin_probe.cpp`。

## 要做

1. **首字母索引**（`src/pinyin_core.cpp` 构造路径里一次建好）：
   `AbbrevIndex = unordered_map<string, vector<AbbrevForm>>`，键是音节首字母序列
   （`zhengchang` → `zc`、`yigu` → `yg`），值是 `{text, pinyin, prob}`；只收 2–4 个汉字的词形；
   `prob` 用 `foreach` 的 `float` 参数；同键内按 `prob` 降序、`text` 升序排好，构造后不再改。
   索引挂在 `PinyinCore` 上，`wordIndex()` 旁边加只读访问器（`src/pinyin_core.h`），按键路径只查表。
2. **补档**（`src/pinyin_core.cpp` 候选组装尾部）：当 `Corrector::isValidPinyin(keys)` 为假、
   `2 <= keys.size() <= 6`、且串里不含分隔符时，查索引取该键词形，跳过已经在 `seen` 里的文本，
   **追加到候选尾部**（`originIndex_` 用 `kCorrectionItem`），最多 `kMaxAbbrevSupplements = 8` 条。
   注释写清「低频词只补不退：排序交给学习」。
3. **不改序**：已有候选的相对顺序与条数一条不变，补档项只追加在尾部，不参与 `rerank()` 加分。
4. **探针**（`tools/jianpin_probe.cpp`）追加两条断言，已有行一行不改：
   - `keys=yg contains=一股`
   - `keys=my contains=木有`
5. `VERSION` 第三位 +1（按开工时 `cat VERSION` 的实际值加一；写单时是 `0.2.15`）。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- **不许在 `/tmp` 或仓库外写一次性诊断程序、自建测量工具**（上一轮就是这么烧掉整个窗口的）。
  只许：`grep` / `sed -n` 读源码，`./scripts/build.sh` 构建，`./build/huixin-*` 探针，
  `./build/huixin-replay`。要证明索引建起来了，就用第 4 步的探针断言，不要另写 `main()`。
- 不在 `keyEvent` 路径上遍历词库或分配大对象；索引只在构造时建。
- 不改 `kCorrectionMargin`、`rerank()` 打分公式、上下文补词（`injectContext`）、标点分支、学习写入侧。
- 不按键值特判：不许出现 `if (keys == "yg")` 这一类写法。
- 不把补档项插到已有候选之前，不用补档项改变前 3 名顺序。
- 文档、注释、提交信息里不出现代理/IDE 工具名。

## 交付物

- `src/pinyin_core.h` / `src/pinyin_core.cpp` 的索引与补档改动、`tools/jianpin_probe.cpp` 两条断言、`VERSION`。
- `docs/verification/b35.md`，必须有 `## 3. 原始输出`（PR 正文自动摘这一节）：
  - `./build/huixin-probe --keys yg` 与 `--keys my` 的原始行（能看到「一股」「木有」及各自名次）；
  - `./build/huixin-jianpin-probe` 的 `total=` 末行与两条新增断言行；
  - main 与分支各跑一次 `--mode full --report a.tsv|b.tsv` 的 `commits= top1=` 行，
    加逐行 diff 的「前 3 名顺序变化条数」（必须是 0）；
  - `--mode full --holdout 0.2` 的 `commits= top1=` 行；
  - 其余八项探针与 `./scripts/check-deb.sh build/*.deb` 的 `total=` 末行；
  - `./scripts/build.sh` 末尾 8 行。
- `## 4. 结论` 逐条写：`yg`/`my` 补档后的名次、前 3 名位移条数、`top1`/`top3` 与 main 的对比、holdout。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 60 轮，构建最多 3 次。**第 20 轮之前 `src/pinyin_core.h` 与 `src/pinyin_core.cpp` 必须已有改动**
（不是分析、不是临时程序）。第 45 轮之前两条探针断言与 `## 3. 原始输出` 必须落地；
否则停手，只交判死结论（写清是索引没建起来、补档没触发，还是被名额截断）。
