# 任务：解析类 miss 收口（b25，Closes #183）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

## 背景

M9 的排序已经达标（full `top1=0.974`），剩下的缺口是召回：`miss=18` 里 9 条是
「串能看懂、但严格切分不过就整条不解码」。这 9 条都是真实用户敲的（漏元音、多打字母、邻键）。
本单只做召回通道，不动排序、不动 UI。

## 已核实事实（2026-12-10 08:05，main `7da9ce4`，VERSION `0.2.8`）

1. 回放实况（本机 `./scripts/build.sh` 后现跑）：

   ```text
   base : commits=2727 top1=0.772 top3=0.948 mrr=0.861 avg_rank=0.530 miss=104
          miss_parse=74 miss_dict=30 miss_truncated=0 miss_parse_decodable=2
   full : commits=2813 top1=0.974 top3=0.996 mrr=0.986 avg_rank=0.042 miss=18
          miss_parse=9 miss_dict=9 miss_truncated=0
   holdout 0.2 : commits=545 top1=0.881 top3=0.963 mrr=0.924 avg_rank=0.325 miss=15
   ```

   `HUIXIN_DEBUG_MISS=1` 的 9 条解析类 miss（原样照抄）：

   ```text
   miss_parse	sigjiao	四个角
   miss_parse	smde	说明的
   miss_parse	doujais	都就爱上
   miss_parse	duoguimk	多轨模块
   miss_parse	gogntogn	个哦概念图哦功能
   miss_parse	jaingquang	景区昂
   miss_parse	fangjlai	放假来
   miss_parse	dygwei	第一个为
   miss_parse	fabyu	发布于
   ```

2. 修键只做**一处**编辑，且候选必须本身是合法拼音：`src/correction.cpp:229`
   `Corrector::variants()` 里 `:242 if (isValidPinyin(input)) return out;`，
   `:255-267` 的 `push` lambda 对每个候选判 `isValidPinyin(candidate)`，不需要的丢弃；
   `kMaxVariants=3`，顺序 typo → swap → delete → insert → neighbor。
   所以 `gogntogn`（两处以上）永远拿不到候选。

3. 解码入口：`src/pinyin_core.cpp:822-831` 只在 `shouldRepair(decodeKeys)` 时取
   `variants()`，且 `kMaxDecodedVariants=2`（`:66`）、`kMaxRepairableKeys=16`（`:77`）。
   `:905-910` 在整串切不出音节时把裸串垫在候选末尾（`kCorrectionItem`），
   只是兜底、不解决召回。

4. 现有探针基线：`huixin-probe` 11/11、`huixin-session-probe` 35/35、
   `huixin-perf-probe` p99=2.09ms（`--repeat 3`，342 键）。

## 要做

1. **放宽修键的编辑数**：`Corrector::variants()` 在不合法串上允许**最多 2 处**编辑
   （先 1 处、按现在顺序，再补 2 处），仍只收能被严格切分成音节的串；顺序仍是
   typo → swap → delete → insert → neighbor。合法串命中 `:242` 时必须原样返回空，
   合法串的候选列表要逐条不变（`baseline` 用例就是查这个）。
2. **宽松切分兜底**：整串切不出音节时，允许「某音节缺韵母 / 多一个字母 / 相邻两键颠倒」
   的切分参与解码，产出候选带现有 correction 标记（`ruleName()` 的非空值），
   排在全部合法候选之后，不插队、不改排序权重。
3. **用例**：`tests/correction/cases.tsv` 追加用例——上面 9 条里**至少 5 条**目标文本
   要出现在候选列表里；另加 3 条不可能串（如 `zxcvbnmq`、`qqqqqq`、`xzhqw`）验证不崩、不空指针。
   已有行一行不改，`#` 注释照旧。
4. **版本**：`VERSION` `0.2.8` → `0.2.9`（只进第三位）。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不动排序打分、权重表、bigram、词库（`miss_dict` 不变差即可，不在本单范围）。
- 不把具体键值写进 typo 表、权重表或特判分支；不针对评测集调参。
- 不改 `tests/session/cases.tsv` 已有行、不改 UI 与设置面板。
- 文档、注释、提交信息里不出现代理/IDE 工具名；中文注释、4 空格缩进、行尾不留空白。

## 交付物

- 上面第 1–4 项的改动。
- `docs/verification/b25.md`，必须有 `## 3. 原始输出`（PR 正文会自动摘这一节）：
  - `./scripts/build.sh` 末尾 8 行；
  - `./build/huixin-probe --cases tests/correction/cases.tsv`（`total=` 行 + 新增用例逐条）；
  - `./build/huixin-replay --log ~/.local/share/qingjian/records/input-log.jsonl --mode base` 的 `commits=` 行；
  - `... --mode full --weights-dir build/m9-weights2` 的 `commits=` 与 `miss_parse=` 行；
  - `... --mode full --weights-dir build/m9-weights2 --holdout 0.2` 的 `commits=` 行；
  - `HUIXIN_DEBUG_MISS=1` 那份 full 回放的 `miss_parse` 行（改后的剩余列表）；
  - `./build/huixin-session-probe --cases tests/session/cases.tsv` 的 `total=` 行；
  - `./build/huixin-perf-probe --log tests/replay/sample.jsonl --repeat 3` 的 `keys=` 行。
- `## 4. 结论` 逐条核对验收点。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 120 轮，构建最多 3 次。第 1 轮结束前必须建好 `docs/verification/b25.md` 骨架
（只允许用仓库里 `./build/*-probe|replay` 的原始输出，不许写仓库外的一次性脚本）。

## 第 2 轮（2026-12-10 08:45，审查打回 PR #268）

第 1 轮工程项全过（build、cases 21/21、session 35/35、p99 3.51ms、deb 0.2.9 sha256 97ad387d…、
check-deb 29/29），但 #183 的硬指标有两条不过，base 通道还有未说明的变化。第 2 轮只做下面的收口。

1. **#183 的 8 行验收一个数字都不许改**：full `miss ≤14`、`miss_parse ≤5`、`top1 ≥0.967`、
   `top3 ≥0.995`、holdout `top1 ≥0.881`、session-probe 15/15、p99 ≤8ms、`miss_dict` 不变差。
   第 1 轮实测：full `miss=11 miss_parse=2 top1=0.972 top3=0.993`、holdout `top1=0.866`
   （main 同口径 `commits=2813 top1=0.974 top3=0.996`，holdout `commits=545 top1=0.881`）。
   分母从 2813 涨到 2820，新增的可解码 commit 全在前 3 之外，top3 就是被这 7 条拉下去的。
2. **救回要进前 3**：7 条 `contains` 的名次是 24、60、23、26、23、40、21，0 条 ≤3。
   第 2 轮要求其中**至少 5 条排进前 3**（探针输出「第 N 条」就是名次）。
   不许改排序打分、权重表、bigram、词库；只能动宽松通道自己的候选顺序与名额
   （例如把宽松解码结果按解码得分并入前 3，或只在该串能给出前 3 候选时才启用）。
   改完 full `top3 ≥0.995`、holdout `top1 ≥0.881`，同时 `miss` 不许回到 14 以上。
3. **base 通道讲清楚**：第 1 轮 base `commits` 2727→2746、`top1` 0.772→0.760、`top3` 0.948→0.933。
   `corrector_` 在 base 也非空，`appendLoose()` 会触发。要么把它限定在学习/纠错开启的路径
   （base 与 main 逐条一致），要么在 b25.md §4 用逐事件对比证明这个变化不可避免，不能只写 miss 变好。
4. **文档**：`docs/verification/b25.md` §4.1 必须列 #183 的 8 行验收表（要求 / main / 改后 / 判定），
   `top3` 与 holdout `top1` 不许漏；§3 原始输出保留，改前改后同口径（同一日志、同一 `--weights-dir`）。
5. **版本**继续只进第三位：`0.2.9` → `0.2.10`。

出口 B：如果做完仍不能同时满足 `top3 ≥0.995` 与 `miss ≤14`，用逐事件名次表（每条 commit 的
main 名次 / 改后名次）证明在不动排序的前提下两者不可兼得，写清差几条、卡在哪一步，交人决策。
不许改验收数字，也不许只交「自动项全过」。

预算：80 轮，`./scripts/build.sh` 最多 3 次；`docs/verification/b25.md` 必须出现在 PR 文件列表里。

## 第 3 轮（2026-12-10 10:20，审查：第 2 轮 3 次尝试全部落空）

第 2 轮把预算全花在读日志和仓库外的一次性实验上，最后自述「宽松候选插到首位会让 base 掉 75 个 top1」，
但 `src/ tests/ tools/` 与第 1 轮（PR #268 分支 `1210080550`）**逐字节相同**，`docs/verification/b25.md`
一次都没写，交付自检连续 3 次报「docs/verification 下本轮没有任何改动」。

本轮审查在同一台机器、同一份日志、同一个 `build/m9-weights`（`huixin-import` 现导）上复跑：

```text
main 0576ace  base    commits=2727 top1=0.772 top3=0.948 miss=104
              full    commits=2813 top1=0.974 top3=0.996 miss=18
              holdout commits=545  top1=0.881 top3=0.963 miss=15
516c385       base    commits=2746 top1=0.760 top3=0.933 miss=85
（= #268）    full    commits=2820 top1=0.972 top3=0.993 miss=11
              holdout commits=551  top1=0.866 top3=0.946 miss=9
```

`contains` 七条名次 24 / 60 / 23 / 26 / 23 / 40 / 21，0 条 ≤3，与第 1 轮完全相同——第 2 轮要的
「至少 5 条排进前 3」一条都没做到。

### 这一轮只做两件事，先文档后代码

1. **先建文档**：前 10 次工具调用内建 `docs/verification/b25.md` 骨架，把上面这组数字先抄进 `## 3. 原始输出`；
   之后每跑出一组新数字立刻补进去。`huixin-replay --report <tsv>` 就能出逐事件名次，不要再另写分析工具。
   骨架没建好不许动 `src/`。
2. **只验一个准入假设**：宽松读法只在「每个敲入段是对应音节的字面前缀」时才启用（上一轮代理自己提出、
   没来得及验的规则）。允许改一处准入判断，不许动打分、权重表、bigram、词库。`./scripts/build.sh` 最多 3 次，
   每个判据只跑一次：`huixin-probe --cases tests/correction/cases.tsv`、`huixin-replay --mode base`、
   `--mode full`、`--mode full --holdout 0.2`。
   判据（全部成立才交代码）：full `top3 ≥0.995`、holdout `top1 ≥0.881`、full `miss ≤14`、
   base 与 main 逐条不差（`commits=2727 top1=0.772`）。
3. **拿不到判据立刻停**，按出口 B 交文档：七条逐事件名次表（main 名次 / 改后名次）、
   「head 插入让 base 掉 75 个 top1」的复现命令与原始输出（上一轮只写在会话里，没进仓库，等于没验）、
   top3 分母 2813→2820 与 holdout 545→551 的来源，写清「不动排序 + 不漏 base + 三条硬指标同时成立」
   为什么不成立，交人决定是改验收口径还是放开排序。**这一轮不许再开新的实验方向。**
4. **版本**：`VERSION` `0.2.8` → `0.2.9`。main 是 `0.2.8`，不是 `0.2.9`；第 2 轮写成 `0.2.10` 是错的，别照抄。
5. **交付**：`docs/verification/b25.md` 必须在 PR 文件列表里；不许提交 `.cc/` 下的运行态文件
   （`queue.lock`、`driver.lock`、`state.json`、`failed.txt`）。

预算：60 轮，`./scripts/build.sh` ≤3 次，禁止在仓库外另写一次性分析工具。

## 第 4 轮（2026-12-10 10:55，审查：第 3 轮有代码但硬指标不过，且引入位移）

第 3 轮（PR #271，commit `0a829a8`）工程项全过：`./scripts/build.sh` 通过、deb `0.2.9`
（sha256 `c2246f3ac403110818ce478235ea22f5100c055e89ee2b7870e8c82fd74b05d7`）、
`check-deb` 29/29、`huixin-probe` 21/21、`session-probe` 35/35、p99 3.29ms、
base 与 main 逐字相同、`miss` 18→11、`miss_parse` 9→2。

审查在 `/tmp` 的 worktree 独立复跑（同一份 `~/.local/share/qingjian/records/input-log.jsonl`、
同一份 `build/m9-weights2`）确认两条硬指标不过，并且本轮**多出两处候选位移**。

### 已核实事实（审查复跑原始数字）

```text
main 5e2036b  base     commits=2727 top1=0.772 top3=0.948 miss=104
              full     commits=2813 top1=0.974 top3=0.996 miss=18 miss_parse=9
              holdout  commits=545  top1=0.881 top3=0.963 miss=15
0a829a8       base     commits=2727 top1=0.772 top3=0.948 miss=104（逐字相同）
              full     commits=2820 top1=0.972 top3=0.993 miss=11 miss_parse=2
              holdout  commits=551  top1=0.866 top3=0.946 miss=9
```

两份 `--report` tsv 行序一致（同一 2936 条事件）：

```text
main  top1=2753 top3=2815 定位不到=53
head  top1=2751 top3=2813 定位不到=47
```

召回 +6 条，top1 与 top3 的绝对命中**各少 2 条**：不是分母稀释，是排序变差。
逐条位移（rank 1 起，main → 本分支）：

```text
full     gztai → 工作台    1 → 11
full     chuly → 处理      3 → 6
full     vlog              1 → 3
full     rgx               4 → 定位不到
holdout  srf → 输入法      1 → 11
holdout  bbhao → 版本号    1 → 11
holdout  xiayg → 下一个    1 → 11
```

`docs/verification/b25.md` §4.3 写的「不是排序变差」不成立；§4.6「不可兼得」因此还没有证据。

### 这一轮只做两件事

1. **位移归零**：main 上 rank ≤3 的事件，本轮实现里必须仍在 rank ≤3。用同一 `--report`
   两份 tsv 按行逐条比，把完整位移清单贴进 `docs/verification/b25.md`，条数必须是 0。
   上表 7 条就是本轮要修的对象。`appendLoose()` 与 `variants(twoEdits)` 只许往候选表尾部追加；
   只有「该串在 main 上完全定位不到（`--report` 里 main 侧是 `-1`）」时才允许前置——
   这类串没有合法候选可顶，前置不会造成位移。
2. **救回要进前 3**：7 条 `contains` 里至少 4 条进 rank ≤3（现在是 24/60/23/26/23/40/21）。
   允许动宽松通道自己的名额与顺序（`kLooseSeedCandidates`、`kLooseVariantCandidates`、
   `kLooseNBest`、切分候选的排序），不许动 `SessionRanker`、权重表、bigram、词库、
   也不许在 `score()` 里加针对某些键值的特判。

### 判据

- hold 住 #183 的 8 行验收，一个数字不许改：full `miss ≤14`、`miss_parse ≤5`、`top1 ≥0.967`、
  `top3 ≥0.995`、holdout `top1 ≥0.881`、session 全过、p99 ≤8ms、`miss_dict` 不变差。
- base 与 main 逐字相同（`commits=2727 top1=0.772 miss=104`）。
- 位移 0 条；7 条里至少 4 条进前 3。两条同时成立时 full `top3` 才有 0.995 的可能
  （2820 × 0.995 ≈ 2806，main 约 2802，差的 4 条只能来自救回的条目）。
- 文档同时给两套口径：原比率口径，以及「main 已定位的事件」固定分母。
  若位移归零、4 条进前 3 都做到而 holdout `top1` 仍不到 0.881，写清还差几条、
  差在哪几条（551 条里要 486 条 rank=1，main 是 480 条），交人决定口径。
  这一轮之后不再开第 5 轮，任务停在人工决策。

### 交付与版本

- `VERSION` `0.2.8` → `0.2.9`（只进第三位；main 是 `0.2.8`，#271 没合，别写 0.2.10）。
- `docs/verification/b25.md` 必须在 PR 文件列表里，含位移清单与两套口径的数字。
- 前 10 次工具调用内先改文档再动 `src/`；不许提交 `.cc/` 运行态文件。

预算：80 轮，`./scripts/build.sh` ≤3 次，禁止仓库外一次性脚本。

## 第 4 轮审查结论（2026-12-10 11:40，打回 PR #275）

审查在 `/tmp` 的独立 worktree 上从 main `68449db` 复跑，命令照 #183，权重目录
`build/m9-weights`（与 PR 正文用的 `m9-weights2` 结果一致）。head 是 `99ec442`。

### 复跑原始数字

```text
main  base     commits=2727 top1=0.772 top3=0.948 miss=104
      full     commits=2813 top1=0.974 top3=0.996 miss=18 miss_parse=9
      holdout  commits=545  top1=0.881 top3=0.963 miss=15
head  base     commits=2727 top1=0.772 top3=0.948 miss=104（逐字相同）
      full     commits=2820 top1=0.972 top3=0.994 miss=11 miss_parse=2
      holdout  commits=551  top1=0.871 top3=0.953 miss=9
```

两侧 `--report` 各 2936 行、按键与目标文本逐行对齐后比较 `full_rank`：
`rank≤3 → >3` 的事件 0 条，`main` 能定位而本轮定位不到 0 条，新救回 7 条。
`huixin-probe` 21/21、`smartpunct` 84/84、`punct` 75/75、`paging` 8/8、
`session` 35/35、`config` 15/15、perf p99 3.49ms、deb 0.2.9 sha256 `cc90de7b…`、
`check-deb` 29/29、CI 4/4。

### 不过的三条

1. #183 第 4 条：full `top3` 0.994 < 0.995（main 0.996）。
2. #183 第 5 条：holdout `top1` 0.871 < 0.881（main 0.881）。
3. 本单第 4 轮第 2 条：7 条救回 0 条进前 3（`smde` 24、`doujais` 51、`duoguimk` 23、
   `gogntogn` 21、`fangjlai` 23、`dygwei` 40、`fabyu` 21），要求 ≥4 条。

### 处置

- PR #275 不合并、正文的 `Closes #183` 不成立；阶段 issue #183 保持打开。
- 分支 `task/task-b25-1210104716`（`99ec442`）保留：召回 `miss_parse` 9 → 2、`miss` 18 → 11、
  位移 0 条，是可复用的底子。
- 按本单「不再开第 5 轮，任务停在人工决策」执行，不再入队。要继续只有两条路，需人定：
  1. 改验收口径（分母改成「main 已能定位的事件」）；
  2. 把宽松通道的落位交给排序侧（改 `SessionRanker` / 权重），这已超出本单范围。
