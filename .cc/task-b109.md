# 任务：retype 少键串再收一类——savable_top3 49 → ≥51（b109，Refs #675）

closes: no

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

## 背景

`#496` 的 retype 审计在冻结根下已到 `savable=65 savable_top3=49`（`#647` 的 ≥40 已过），
剩下 7 条目标**解得出、却排在第 5 名以后**。这一步只收其中一类：让至少 2 条进前 3。
上一轮 b103-r4 只认「片段是音节的严格前缀」，这七条里有五条不是那种形状，改动碰不到它们。

## 已核实事实

- `origin/main = 60bf22e`（`VERSION` 0.3.23）。开工前 `git fetch && cat VERSION` 现读，改完第三位 +1。
- 补全入口在 `src/core/pinyin_core.cpp:2078-2104`，两档门写死在这里：

  ```cpp
  2080:    const bool fullValid = Corrector::isValidPinyin(keys);
  2088:        if (keys.size() < kMinSegmentKeys ||
  2089:            !Corrector::completesTruncatedSyllable(keys)) {
  2090:            return out;
  ```

  合法全拼只认「插入一个字母、音节数不变、只动一个音节的韵母」（`2082-2087`）；
  非法串只认「末尾差半个音节」（`2088-2090`）。中间缺字母（`gdong` 缺 `un`、`jianc` 缺 `e`
  之后那一键）两侧都不收。
- 容错切分参数在 `src/core/correction.cpp:248-255`：`kMaxSyllableCost = 2`、
  `kMaxSegmentCost = 4`、`kMaxSegmentStates = 64`；缩写路径参数在 `:265-270`
  （`kMaxAbbrevPaths = 2`、`kMaxAbbrevBranch = 4`）。
- 冻结根复现口径（本机实测，命令原样可跑）：

  ```bash
  R=~/.hermes/cache/scratch/hx-frozen-647          # huixin/learning/{weights,ngram}.tsv
  XDG_DATA_HOME=$R ./build/huixin-replay --log ~/.local/share/qingjian/records/input-log.jsonl \
      --retype-audit --weights-dir $R
  # 尾两行实测：retype_audit total=189 truncated=46 extended=8 typo=17 redo=118
  #             retype_audit_savable audited=143 savable=65 savable_top3=49
  ```
- 七条现状（同一命令的 `retype` 行，`rank` 为行的最后一列）：

  ```text
  before=gdong     after=gundong      text=滚动     rank=5
  before=yxji      after=youxianji    text=优先级   rank=5
  before=zieng     after=zhineng      text=智能     rank=5
  before=jianc     after=jiance       text=检测     rank=8
  before=bjiqi     after=bianji       text=编辑     rank=8
  before=kaifjiad  after=kaifa        text=开发     rank=8
  before=lje       after=ljie         text=连接     rank=9
  ```

- `huixin-probe --keys <before>` 的来源列（`rule=`）显示三条通道不同：`gdong` 是 `rule=-`
  （整串宽松解码，前四是 广东/股东/主动/自动），`zieng` 也是 `rule=-`（前五是 自鞥/自/整/字/子），
  `lje` 前五条是 `rule=delete`（丢 `j` 读成 了/乐/勒/肋/嘞）。`yxji` 前三条是 `rule=segment`。
- 全量基线（`--mode full --weights-dir ~/dev/huixin-ime/build/m9-weights`，本轮实测）：
  `commits=2833 top1=0.978 top3=0.995 miss=3`（`miss_parse=1 miss_dict=2`）；holdout 0.2 侧
  `commits=560 top1=0.893 top3=0.955 miss=1`（`miss_dict=0`）。所以本单不许动召回，只动落位。

## 要做

1. 逐条判因，写进文档 `## 2. 判因`：七条各自 `rule=`、现在前 5 条是谁、被哪一档门挡住。
   这一节用 `huixin-probe --keys` 的原始输出，不许只写结论。
2. 只挑一类落地最小改动（例如「首音节是合法前缀但缺韵尾时也允许补一个字母」），
   让至少 2 条进前 3：目标名次 `gdong`/`yxji`/`zieng` 至少两条 ≤2（0 起算）。
   改动必须与具体键串无关，不许写 `if (keys == "gdong")` 一类分支。
3. 硬约束逐条自测并写进文档：`savable` 65 不减、`savable_top3` ≥ 51、
   现在 `rank ≤3` 的 49 条逐行不掉出、`--mode full` 与 `--holdout 0.2` 的
   `--report-diff` 都是 `moved_out_of_top3=0`、`duoguimk`/`quge` 名次不变。
4. 全部探针（`ls build/huixin-*-probe`，30 个）的 `total/pass` 与 main 逐项相同。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不改 `build/m9-weights/`、不改冻结根、不改 `data/typos.tsv`、不新增按串特判。
- 不动学习链路与 UI；不改 `--retype-audit` 的判据口径（`tools/replay.cpp`）。
- 文档、注释、提交信息里不出现代理/IDE 工具名。

## 交付物

- `src/` 里那一处改动（+ `VERSION` 第三位 +1）。
- `docs/verification/b109.md`，必须有 `## 3. 原始输出`（PR 正文自动摘这一节）：
  - 改前/改后各一次 `--retype-audit` 的尾两行 + 七条 `retype` 行；
  - 改后 `--keys gdong` / `--keys zieng` / `--keys yxji` 的前 6 条；
  - `--mode full` 与 `--holdout 0.2` 的 `--report-diff` 末行；
  - 21 组探针的 `total/pass` 逐项（与 main 对照）；
  - `./scripts/build.sh` 末尾 8 行、`./scripts/build.sh --deb` 的产物名。
- `## 4. 结论` 逐条核对上面第 3、4 条，未达的写「否」并说清差多少。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 40 轮，构建最多 2 次。**第 3 次 Bash 之前先写出 `docs/verification/b109.md` 骨架**
（七节标题 + 口径写满），第 8 次 Bash 之前必须改过 `src/`。交付自检只认
`docs/verification/` 本轮有改动：文档缺失时整轮判废，代码连同分支一起丢。
判因超过 15 轮仍没落到一处改动，就只交判因文档并在 `## 4.` 写「本轮判因，未改代码」。
