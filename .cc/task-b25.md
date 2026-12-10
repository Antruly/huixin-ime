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
