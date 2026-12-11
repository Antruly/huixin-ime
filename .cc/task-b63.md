# 任务：miss_dict 逐条判因审计模式（task-b63，closes: no）

Refs #183。本单只加一个离线取证模式，不改引擎、不改词库、不改权重表。

## 背景

b61 收口解析类召回后，`full miss` 里剩下的大头是 `miss_dict`（b61 开工核对：`miss=12`，
`miss_parse=3`，由此 `miss_dict=9`）。这 9 条为什么定位不到，现在没有逐条依据：
是词库里根本没有这个词，是目标本身不是中文词（`ci`、`linux` 这类），还是候选被名额/落位截掉。
没有这张表，补词库还是改召回只能靠猜。本单把这个判因变成一条可重跑的命令。

## 已核实事实

- `tools/replay.cpp:824` 已有 `HUIXIN_DEBUG_MISS` 开关，只按 `miss_parse / miss_dict / miss_truncated`
  三桶打印，**不给每条的键、目标、词典命中与深名次**。本单要补的就是这四列。
- 词库挂了 `libime::PinyinDictionary`，取法在 `main:src/pinyin_core.cpp:343-352`：
  `ime.dict()` → `dict->trie(libime::PinyinDictionary::SystemDict)`，空指针要判。
- 词库键的格式在 `main:src/pinyin_core.cpp:341-359` 的注释与 `suffix()` 里写明：
  `编码拼音 + '!' + 词`，例如 `ni'hao!你好`。判「词典有没有这个词」按同一格式拼键。
- trie 的精确查询接口已确认：`libime::Darts::exactMatchSearch(std::string_view)`
  （`~/.local/opt/huixin-deps/usr/include/LibIME/libime/core/datrie.h:90-92`）。
  词典文件候选路径见 `main:src/pinyin_core.cpp:37-40`。
- 回放口径不变：`./build/huixin-replay --log tests/replay/sample.jsonl --mode full --weights-dir build/m9-weights`。
  语料与权重目录按 `#183` 的命令。

## 要做

1. **`tools/replay.cpp` 加 `--miss-audit`**（默认关闭）。开启时，对每个 miss 事件多打一行，
   字段固定、用 `\t` 分隔：
   ```
   key=<原键>\ttarget=<日志里的目标文本>\tcat=<dict|symbol|rank|parse>\tdict=<hit|miss>\tnbest=<最深下标或-1>\ttriple=<命中词条或->
   ```
   - `cat=parse`：b61 口径的解析类（严格切分不通且纠错通道解不出）；
   - `cat=symbol`：目标里没有汉字（ASCII/emoji/标点），这类不算词库缺口，但要单列；
   - `cat=dict`：目标含汉字且拼完的词条在 trie 里查不到；
   - `cat=rank`：词条在 trie 里有，但解码 n-best 里没有它（`nbest=-1`）。
   四类必须互斥，且条数加总等于 `miss`。
2. **`nbest` 列**用现有宽解路径取最深下标（`kWideNBest` 不调，沿用 main 值），
   不许为这一列新增按键路径逻辑；`--miss-audit` 只在离线回放里走。
3. **不许改动既有输出**：不带 `--miss-audit` 时，`--mode full` 的 stdout 必须与 main 逐字节相同
   （`diff` 两次输出，贴第 0 行差异数）。
4. `VERSION` 第三位 +1（开工时按 `origin/main` 实值读，+1 不加 2）。
5. **顺带改一处注释**（只改注释，不动常量值与逻辑）：`src/pinyin_core.cpp` 里
   `kMaxSegmentWideVariants` 上方那句「`sigjiao` 的 si'ge'jiao 由整串宽解覆盖」与实测相反
   （b61 实测 `full_rank=-1`，`四个角` 在整串宽解第 64 条，见 `docs/verification/b61.md` §4.3），
   改成「`sigjiao` 需要整串宽解取到 64 条才看得到，代价超 p99，本阶段放弃」。

## 验收

| 项 | 要求 |
|---|---|
| `--miss-audit` 行数 | 等于同次运行的 `miss` 值 |
| 四类条数加总 | 等于 `miss` |
| 不带开关的输出 | 与 main 同命令输出 `diff` 为 0 行 |
| `./scripts/build.sh` | 通过 |
| `./scripts/build.sh --deb` | 出包 |
| `huixin-probe --cases tests/correction/cases.tsv` | `fail=0` |
| `huixin-session-probe --cases tests/session/cases.tsv` | `fail=0` |
| p99 | 不劣于 main（同机配对各 3 次，贴 6 行原文） |

判因表要能直接支撑决策：表末给一段「最小补词集建议」，列出 `cat=dict` 的每条
（词、全拼、语料里出现的行数、现有同音词条），供人决定是否进词库；**本单不动词库**。

## 不许

- 不改 `src/`、`data/`、`tests/`、`docs/PLAN.md`、权重表、词库数据。
- 不做头部插入、不改 `rerank()`、不改落位；不动 `kWideNBest` / `kMaxLooseCandidates`。
- 不写死键值：不许出现 `keys == "..."` 或按目标文本分支，判因只能靠通用规则（有汉字 / trie 命中 / n-best 下标）。
- 不针对 holdout / 评测集调参，不新增 `tests/correction/cases.tsv` 行。
- 不写仓库外一次性脚本；数字只来自 `./build/huixin-*`。
- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 只许改 `tools/replay.cpp`、`VERSION`、`docs/verification/b63.md`，以及 `src/pinyin_core.cpp` 里
  `kMaxSegmentWideVariants` 上方那一条注释（第 5 项，只改注释文字，不碰常量与逻辑）。
- 文字、注释、提交信息里不出现代理 / IDE 工具名。

## 交付物

`docs/verification/b63.md`，`## 3. 原始输出` 逐条贴原文，不手抄：

- `./scripts/build.sh` 末尾 8 行；
- `--miss-audit` 的完整输出（9–12 行，逐行原样）；
- full 的 `commits=` / `events=` / `miss_parse=` 三行；
- 四类条数的 `awk` 统计命令与输出；
- 不带开关输出的 `diff` 行数；
- correction / session 探针末行；
- p99 配对 6 行原文（本单 3 次 + main 3 次）；
- `./scripts/build.sh --deb` 的包名一行 + `./scripts/check-deb.sh` 末行。

`## 4. 结论`：判因表（键 / 目标 / cat / dict / nbest / 词条）+「最小补词集建议」+ 一句话说明
`miss_dict` 里有多少条是真词库缺口。

## 预算

最多 6 轮，构建最多 3 次（含 main 侧对照构建）。第 2 轮前 `--miss-audit` 必须能跑出非空输出；
第 4 轮前文档写完。到预算没做到就停，把已有实测写进文档，不硬撑。
