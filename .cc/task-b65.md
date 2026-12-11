# 任务：合法串宽解回捞的代价核算与门槛设计（task-b65，closes: no）

Refs #183。只做离线取证与门槛设计：不改引擎、不改词库、不改权重、不改测试。

## 背景

b63 审计（`docs/verification/b63.md` §4.1）：`miss=10` 里 7 条 `cat=dict` 全是**合法拼音串**
（`weilianjie`、`zhutiyem`、`zuiyoujiu` 等），目标在宽解 32 条内的下标是 1–5，
说明它们不是「词库没有这个词」，而是 `appendLooseCandidates()` 对合法串直接 return
（`src/pinyin_core.cpp:1764-1767`），宽解结果根本没进候选表。

要不要对合法串打开宽解回捞，唯一的反对理由就是代价：每条按键都宽解会把 p99 顶穿。
现在没有触发率、单次耗时、命中率这三组数，只能凭感觉。本单把它们测出来，
给出门槛和 go/no-go；**本单不实现回捞**。

## 已核实事实

- `src/pinyin_core.cpp:1764-1768`：`appendLooseCandidates()` 早退条件为
  `!ime_ || size < kMinSegmentKeys || size > kMaxRepairableKeys || Corrector::isValidPinyin(decodeKeys)`，
  合法串一律不进宽解。`kMinSegmentKeys = 4`（`:78`）、`kMaxRepairableKeys = 16`（`:125`）。
- 两个调用点：`:1211`（前置收集，只在 `frontLoad` 即非合法串时）与 `:1501`（整表排定后接末尾）。
- 宽解缓存：`wideDecoded()` 在 `:1002-1022`，不带撇号的串按去掉分隔符的键共享一项，
  `kDecodeCacheCap = 32`（`src/pinyin_core.h:374`），同一串同一 n-best 只解一次。
  `decodeWide()` 在 `:607`，`kWideNBest = 32`（`:88`）。
- b63 实测（`docs/verification/b63.md` §4.1）：7 条 `cat=dict` 的 `nbest` 分别为
  为连接 1、主题也没 1、就吗 1、你噢 2、最悠久 1、选不到 1、去个 5；同次运行 `miss=10`。
- `tools/replay.cpp:982` 的 `kAuditWideNBest = 32` 与 `:986` 的 `wideNbestIndex()` 已经是
  「parseUserPinyin + PinyinDecoder::decode」的同一条路径，本单复用它的计时与命中判定。
- p99 门槛 `8.00 ms`；main 现状约 7.0–7.3 ms（`./build/huixin-perf-probe --log tests/replay/sample.jsonl --repeat 3`，
  连跑三次取最差）。

## 要做

1. `tools/replay.cpp` 加 `--wide-cost`（默认关闭，只在离线回放里生效）。对
   `path == Candidate`、`Corrector::isValidPinyin(event.keys)` 为真、`keys.size()` 在 4–16 的事件，
   走与 `wideNbestIndex()` 相同的解码路径（nbest 32）并计时，逐条打一行 TSV：
   `key=<keys>\ttarget=<text>\twide_hit=<0|1>\ttarget_index=<int>\tus=<int>`
   末尾打汇总：`events_legal= unique_keys= hits= p50_us= p95_us= p99_us= cold_total_us=`。
2. 同一语料跑三遍，贴三份汇总（p99 取最差那次）。
3. 文档里写两个算式，不许只给结论：
   - **冷启动增量** = `cold_total_us / commits`，即每条提交平均多几微秒；
   - **缓存摊薄后** = 按 `unique_keys / events_legal` 的复用比折算每按键平均增量
     （同一会话内同串连续按键只解一次）。
4. 给门槛与 go/no-go：写清在什么条件下才宽解（候选表里没有 ≥2 字中文候选 / 首条分数低于 X /
   同一串只在首键解一次，三选一或组合），以及该门槛能覆盖 7 条里的几条、
   触发事件占全部合法事件的百分比、预计 p99 增量。
5. `VERSION` 第三位 +1（`0.2.42 → 0.2.43`）。

## 验收

| 项 | 要求 |
|---|---|
| `--wide-cost` 行数 | 等于同次汇总里的 `events_legal` |
| 7 条 `cat=dict` 键 | 全部出现在逐条输出里且 `wide_hit=1`，`target_index` 与 b63 §4.1 一致 |
| 汇总 | `p50_us/p95_us/p99_us` 有值，三遍都贴 |
| 不带开关的输出 | 与 main 同命令 `diff` 为 0 行 |
| p99 | 不劣于 main（本单不改引擎，同机三次配对，贴六行原文） |
| 构建/打包 | `./scripts/build.sh` 通过、`./scripts/build.sh --deb` 出包 |
| 探针 | `huixin-probe --cases tests/correction/cases.tsv` 与 `huixin-session-probe --cases tests/session/cases.tsv` 都 `fail=0` |

## 不许

- 不改 `src/`、`data/`、`tests/`、`docs/PLAN.md`、词库、权重表；只许改 `tools/replay.cpp`、
  `VERSION`、`docs/verification/b65.md`。
- 不改引擎行为：不带 `--wide-cost` 时 `--mode full` 的 stdout 必须与 main 逐字节相同。
- 不写死键值、不按目标文本分支；不针对 holdout 调参。
- 不写仓库外一次性脚本；数字只来自 `./build/huixin-*`。
- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 文字、注释、提交信息里不出现代理 / IDE 工具名。

## 交付物 `docs/verification/b65.md`

`## 3. 原始输出` 逐条贴原文，不手抄、不抽样：

- `./scripts/build.sh` 末尾 8 行；
- `--wide-cost` 的逐条输出全文（事件数不多时全贴）；
- 三遍汇总三行；
- 不带开关的 `diff` 行数与两份字节数；
- `huixin-probe` / `huixin-session-probe` 末行；
- p99 配对六行原文；
- `./scripts/build.sh --deb` 的包名一行 + `./scripts/check-deb.sh` 末行。

`## 4. 结论`：两个算式（带代入的数字）、门槛建议、覆盖条数、go/no-go 一句话。

## 预算

最多 4 轮，构建最多 3 次。第 2 轮前 `--wide-cost` 必须能跑出全部合法事件；
第 3 轮前算式与门槛写完。到预算没做到就停，把已有实测写进文档，不硬撑。
