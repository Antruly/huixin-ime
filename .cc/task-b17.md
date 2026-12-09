你在仓库 ~/dev/huixin-ime 里工作。先读 `AGENTS.md`、`src/session_rank.cpp`（contexts/global 打分）、`src/pinyin_core.cpp`（候选组装与 `lastCommittedText`）。

# 任务：B17 上文感知排序——「然后 + dal」要给「打了」

## 问题（用户实测）

打「然后」上屏后，再打 `dal`，第一条是「大量」；打 `dl` 也给不到「打了」。
理论上「然后」后面接「打了 / 打通 / 打算」这类动词的概率远高于「大量」，而 `dl` 是 `打了` 的简拼。

根因方向：
1. `contexts[i]` 存在但权重太低，压不过语言模型；或者只在特定路径算
2. 上文用的是「上屏文本整体」，没有退化成「末 1–2 词的 bigram」
3. 简拼（`dl`）没有走同一套上下文打分，或者被当作低置信度排到后面

## 改法

1. **上文取词**：用 `lastCommittedText` 取末尾 1–2 个词（用 `user-ngram` 的词表做最大匹配切分；切不出词就退化成末 1–2 字）
2. **上下文打分**：对每个候选，用 `(上文末词, 候选首词)` 在 user-ngram 里查条件概率，映射到 0–1；缺失时用 0.5 中性值，不要 0（否则会误杀）
3. **权重提升**：`kContextWeight` 从当前值提到能压过语言模型差值的水平，用报表调，不许拍脑袋——同一批用例里 `然后+dal` 必须「打了」第一
4. **简拼同样走上下文**：`dl` 与 `dale` 走同一条上下文打分路径，不许有分叉
5. 不做跨句记忆；上下文只在同一输入框内有效，失焦清空

## 验收（硬指标）

`huixin-context-probe`（新增）：
- `case: name=then-dal ctx=然后 keys=dal first=打了 ok=<0|1>`
- `case: name=then-dl  ctx=然后 keys=dl  first=打了 ok=<0|1>`
- `case: name=no-ctx    keys=dal first=<词>`（无上文时回到语言模型原始顺序，断言不被污染）
- `total=<n> pass=<n> fail=<n>`

另外：
- `huixin-replay` 全量 `top1` 不低于 0.796、留出段不低于 0.881
- `check-deb` 25/25
- `docs/verification/b17.md` 贴原始输出（含两条 case 的原始行）

## 硬规则

- 不许碰用户桌面；不许 git commit / push / 开 PR / 合 PR
- `keyEvent` 里不许文件 IO；上下文表只查内存
- `VERSION` 第三位 +1
