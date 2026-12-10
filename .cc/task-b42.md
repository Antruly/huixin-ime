# 任务：解析类召回——容错切分，把 `miss_parse` 从 11 降到 ≤5（Closes #183）

## 背景

`huixin-replay` 的 `miss` 里绝大多数是 `miss_parse`：串本身是能看懂的手滑
（漏元音、多打字母、邻键），严格切分不过就整条不解码。这一单只修召回：
**不动排序、不动权重、不动 UI、不动词库**。

## 已核实事实（开工前先照着读一遍，别猜接口）

- 口径定义在 `tools/replay.cpp:recordMiss()`：`Corrector::isValidPinyin(keys)` 为
  `false` 就记 `miss_parse`。这个函数是**严格切分**：整串必须一次切完。
- 同处已记 `miss_parse_decodable`（`session.decodesTarget()`）：缩写通道本来就能解出的
  那些条**不是**本单缺口。基线先看这个数，本单只负责 `miss_parse − miss_parse_decodable`。
- 解码入口 `PinyinSession::candidates()`（`src/pinyin_core.cpp` 起，`decodeKeys` 之后那段）：
  先 `corrector_->shouldRepair(decodeKeys)` 决定要不要修，再 `corrector_->variants()` 逐个
  `decodeInto()`，然后原串候选接在后面去重。
  `shouldRepair` 目前只对「不合法串或敲错表命中」放行，`variants()`（`src/correction.cpp:229`）
  产出的是 `CorrectionVariant{keys, rule}`，规则枚举有 `Typo/Swap/Delete/Insert/Neighbor`。
- 用例文件 `tests/correction/cases.tsv`：`输入<TAB>正确串<TAB>模式`，
  `repair` = 候选 0 必须等于正确串候选 0 且 `correction=true`；`baseline` = 合法串候选列表
  必须与关闭纠错时逐条相同。跑法 `./build/huixin-probe --cases tests/correction/cases.tsv`，
  末行 `total=N pass=N fail=0`。

## 要做的

1. 让「严格切分失败、但能切成合法音节」的串也进解码：漏元音、多打字母、邻键替换三类都要覆盖。
   优先复用 `Corrector` 已有的编辑距离通道扩 `variants()`，不要另写一套解码器。
2. `tests/correction/cases.tsv` 追加用例，**已有行一行不改**：issue #183 列出的 11 条里
   至少 6 条目标文本要出现在候选里（`repair` 模式，候选 0 允许不是目标，但目标必须在列表里，
   这种行用 `contains` 注释写清），另加 3 条不可能串验证不崩（退出码 0、无候选、无段错误）。
3. 合法串路径不许变：`baseline` 行必须全绿，`tests/session/cases.tsv` 仍是 15/15。

## 硬约束

- 不针对评测集调参：不许把具体键值、具体词写进敲错表、权重表或 `if (keys == "...")` 特判。
  唯一允许的输入是「切分算法本身」。
- 不改 `VERSION` 以外的构建/打包配置；`VERSION` 按开工时 `origin/main` 的实际值 +1（第三位）。
- 只做这一件。排序、上下文、双拼、标点、UI、`settings` 子命令全部不在范围。
- 45 分钟窗口内交不出全部三类就**先交一类 + 完整文档**，文档里写清哪类没做、下一步怎么接。
- 禁止仓库外的一次性脚本：所有分析用 `./build/*-probe|replay` 的原始输出。

## 验收（原始输出贴 `docs/verification/m9f.md`，PR 正文同样贴）

开工先记基线，逐条命令都要留原始输出：

```bash
./scripts/build.sh
./build/huixin-probe --cases tests/correction/cases.tsv
./build/huixin-session-probe --cases tests/session/cases.tsv
HUIXIN_DEBUG_MISS=1 ./build/huixin-replay --log ~/.local/share/qingjian/records/input-log.jsonl \
    --mode full --weights-dir build/m9-weights 2>miss.txt
./build/huixin-replay --log ~/.local/share/qingjian/records/input-log.jsonl \
    --mode full --weights-dir build/m9-weights
./build/huixin-replay --log ~/.local/share/qingjian/records/input-log.jsonl \
    --mode full --weights-dir build/m9-weights --holdout 0.2
./build/huixin-perf-probe --log tests/replay/sample.jsonl --repeat 3
```

| 指标 | 要求 |
|---|---|
| `huixin-probe --cases` | `fail=0`，且新增 6 条以上 `repair` 用例全过 |
| full `miss_parse` | ≤ 5 |
| full `miss` | 不高于开工实测基线（2026-12-11：18） |
| full `top1` | ≥ 0.974（开工实测，老口径 `commits=` 分母） |
| full `top3` | ≥ 0.996 |
| holdout `top1` | ≥ 0.876（开工实测） |
| `miss_dict` | 不许变差（基线 9） |
| session-probe | 15/15 |
| p99 | ≤ 8 ms |

开工实测（2026-12-11，`origin/main` 已含 #343，命令见下方验收段）：

```text
full:    commits=2818 top1=0.974 top3=0.996 miss=18 miss_parse=9 miss_dict=9
holdout: commits=547  top1=0.876 top3=0.962 miss=14 miss_parse=12
```

issue #183 里的 `miss=20 / top1=0.967 / miss_parse=11` 是 2026-12-09 的旧快照，日志已增长；
除 `miss_parse ≤5` 这一条沿用 issue 外，其余门槛以上表实测值为准。

基线数字因日志增长可能和 issue 里写的不同：**以开工实测为准**，文档里两套都列，
判据用「`miss_parse` 绝对条数 ≤5」和「其余指标不低于基线」。

## 交付

- 分支 `task/task-b42-<时间戳>`，PR 正文 `Closes #183`
- `docs/verification/m9f.md` 必须含 `## 3. 原始输出`，贴上面每条命令的原始行
  （`total=`, `commits=`, `events=`, `miss_parse=`, `p99`）
- PR 正文写「改了什么 / 验证 / 未做的部分」
