# 任务：解析类 miss 的深度解码通道（task-m9g，Refs #183）

closes: no

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。

## 执行纪律（第 13 轮，先看这一节；前 12 轮的轮次与 A 路线全部作废）

本轮**只交判死文档**。`src/`、`tools/`、`tests/`、`CMakeLists.txt` 冻结在 `6927f49` 那一份，不许再动。

第 12 轮（12-10 00:38 起，日志 `.cc/logs/cc-task-m9g.md-1210003851.log`）的失败原因已定位，两条都要避开：

1. **200 轮大半花在仓库外的一次性分析脚本上**。`/tmp` 下的脚本跑到被系统杀掉（工具返回
   `Exit code 137`），`docs/verification/m9g.md` 一个字没写。本轮不许写 python / awk / heredoc
   一次性脚本，不许在仓库外建原型或模拟器；唯一裁判是 `./build/huixin-replay`、
   `./build/huixin-probe`、`./build/huixin-session-probe`、`./build/huixin-perf-probe` 的原始输出。
2. **每轮都再试一次 A**。第 10（`f764391`）、11、12 三轮交的 `src/`、`tools/`、`tests/` 逐字节相同，
   `applyDeep()` 仍是段尾逐字槽，收益项零变化。本轮**只走 B**：不再尝试把救回条往前排，
   把「A 做不到」写成能复查的文档。

顺序：先建文档骨架，再跑测量，跑完一条填一条。文档没落地就算没做完。

### 已核实事实（第 13 轮）

- `origin/main` 是 `e580a6d`，`VERSION=0.2.0`。
- 深度通道代码在 `6927f49`（基于 `14d5c04`），审查在独立 worktree 复跑过：`./scripts/build.sh` 通过、
  `--cases` 20/20、perf p99 3.01–3.14 ms、deb 0.1.46、`check-deb` 29/29。
- 那一份的实测：full `commits=2811 top1=0.968 top3=0.995 miss=16 miss_parse=7 deep_rescue=4`；
  holdout `commits=545 top1=0.881 top3=0.963 miss=13 deep_rescue=2`。
- 11 条解析类 miss（键 → 目标）：

```text
lje → 了巨额      sigjiao → 四个角   smde → 说明的
doujais → 都就爱上  tiaoydian → 挑一点  duoguimk → 多轨模块
gogntogn → 个哦概念图哦功能  jaingquang → 景区昂
fangjlai → 放假来   dygwei → 第一个为   fabyu → 发布于
```

### 第 1 步（第 15 轮前）：骨架落地

新建 `docs/verification/m9g.md`，四个二级标题，先写「待填」：

- `## 1. 结论`：A 做不到，理由三条（名次上限、约束冲突、比率算术）。
- `## 2. 原始输出`：本单第 3 步的每一组命令输出，原样贴，不许摘写。
- `## 3. 11 条矩阵`：11 条解析类 miss 逐条「是否救回 / 最好名次 / 走哪条通道 / 类别」。
- `## 4. 留给人工`：#183 的门槛怎么办。

提交前自检，空输出就是文档没交：

```bash
git diff --name-only origin/main -- docs/verification/m9g.md
```

### 第 2 步（第 40 轮前）：代码落到当前 main 上

当前 `origin/main` 是 `0.2.0`（`e580a6d`），`6927f49` 基于 `14d5c04`。把 `6927f49` 的
`src/`、`tools/`、`tests/` 搬到工作区（`git checkout 6927f49 -- src tools tests` 即可），
`VERSION` 从 `0.2.0` 改成 `0.2.1`，只加第三位一次。跑一次 `./scripts/build.sh`。

- 编译过：往下走，代码到此为止。
- 编译不过：修编译错误最多两次；两次还不过就**整份丢掉代码**，回到干净 main，
  在 `## 1. 结论` 写明「深度通道搬不到 0.2.0，失败点是什么」，并按第 3 步在干净 main 上跑基线。
  这条路也算做完。

不论哪条，`applyDeep()` 的落位行为一行不许改。

### 第 3 步（第 50 轮前）：跑测量，原样贴进 `## 2. 原始输出`

```bash
./scripts/build.sh
./build/huixin-replay --log ~/.local/share/qingjian/records/input-log.jsonl --mode base
./build/huixin-replay --log ~/.local/share/qingjian/records/input-log.jsonl \
    --mode full --weights-dir build/m9-weights
./build/huixin-replay --log ~/.local/share/qingjian/records/input-log.jsonl \
    --mode full --weights-dir build/m9-weights --holdout 0.2
./build/huixin-probe --cases tests/correction/cases.tsv
./build/huixin-session-probe --cases tests/session/cases.tsv
./build/huixin-perf-probe --log tests/replay/sample.jsonl --repeat 3
./scripts/build.sh --deb && ./scripts/check-deb.sh
```

每组的 `commits=` / `total=` / `p99` 行不许漏。`--cases` 里救回条的名次照实写。

### 第 4 步（第 60 轮前）：把结论写成可复查的三条

`## 1. 结论` 必须回答，每条后面跟一行原始数据：

1. **名次上限**：11 条里救回几条、最好名次是多少、有没有一条进前 3。
   第 10–12 轮实测是 full `miss=16 miss_parse=7 deep_rescue=4`、holdout `miss=13 deep_rescue=2`，
   `--cases` 名次 `lje` 23、`smde` 16、`duoguimk` 17、`gogntogn` 19、`fangjlai` 17、`fabyu` 19，
   0 条 ≤3。本轮复测，数字不同就写新的。
2. **约束冲突**：这 11 条的键同时是高频合法串的前缀（如 `lje`、`smde`），
   要它们进前 3 就得压过同键已定位候选；压过就会让 full 逐事件出现变差。给出至少两条
   具体键的候选对照（`./build/huixin-probe --keys <键>` 前 10 行），说明为什么二者不能同时成立。
3. **比率算术**：`top1` 的分母是已定位 commit。救回条不在 rank 0 时，
   `2719/2817=0.9652` 低于门槛 0.967；#183 要的 `miss ≤14` 与 `top1 ≥0.967` 只在救回条
   全部落 rank 0 时同时成立。把这两个数按本轮实测重算一遍写进去。

`## 4. 留给人工` 给两个可选处置，不要自己关 issue、不要改 #183 的门槛数字：

- 处置一：按判死收尾，#183 由人决定改成「解析类 miss 记入已知缺口」，门槛挪到下一阶段。
- 处置二：保留门槛，换成补词库（`miss_dict=9` 那批）或改排序权重，需要人先定方向。

## 不许（第 13 轮）

- 不许再交第 10–12 轮那份代码：`applyDeep()` 落位、解码器、`cases.tsv` 一行都不动。
- 不许改 #183 或本单的门槛数字；不许写「已达标」「基本达标」。
- 不许在仓库外写脚本、跑临时分析；不许用 python 处理 replay 输出。
- 不许 `Closes #183`，正文只写 `Refs #183`。
- 不许动 `VERSION` 第二位，不许打 tag，不许 `git commit` / `git push` / `gh pr create`。
- 文档、注释、提交信息里不出现代理/IDE 工具名；不许把 `~/.local/share/qingjian/` 下的原始数据入库。

## 预算（第 13 轮）

最多 60 轮，`./scripts/build.sh` 最多 3 次。第 15 轮前文档骨架落地，第 40 轮前代码落定，
第 50 轮前测量跑完，第 60 轮硬停。到点没写完就按已有数据收尾，把缺哪条写进 `## 1. 结论`，
不要回头改代码。

---

以下为第 1–12 轮的历史任务描述与审查意见，只用于查证，不再执行；口径冲突时以本节以上为准。

## 执行纪律（第 8 轮，已作废）

本轮**不写新的解码逻辑**，只做核对与收尾；依据是文末「审查意见（PR #199 打回，第 8 轮）」，
起点是分支 `task/task-m9g-1209174644` 的提交 `3874709`（构建、探针、deb 已核，缺的只是文档与
逐事件核对）。

1. 第 1–20 轮：把 `3874709` 的 `src/`、`tools/`、`tests/`、`VERSION` 落到工作区，
   跑 `./scripts/build.sh` 一次，再跑 replay full / holdout 两组，数字先写进
   `docs/verification/m9g.md` 的 `## 4. 结论`（先落纸，后补细节）。
2. 第 20–50 轮：按第 7 轮第 1 条核对 full / holdout 逐事件名次；仍有变差只收窄插位条件，
   不动其他代码。
3. 第 50–100 轮：补 `## 3. 原始输出`（清单见第 8 轮第 3 条）与 11 条矩阵，写完即止。
4. 第 100 轮硬停。轮次以本节与第 8 轮预算为准，前几轮的轮次数字全部作废。
5. 不许在仓库外写模拟器、脚本或原型，也不许用临时目录；唯一裁判是
   `./build/huixin-replay` 与 `./build/huixin-probe` 的原始输出。
6. 文档优先：`docs/verification/m9g.md` 没落地就算没做完，代码细节排在它之后。

## 背景

上一轮（12-09 12:00）跑满 200 轮、仓库零改动出队。不是代理偷懒：任务单的前提写错了。
「解析不过就整条丢弃」不成立 —— `lje` 这类串一直在解码，缺的是目标没进前 20。按旧方向去放宽
`splitValid()`，指标不会动。本轮按实测事实重写范围与门槛。

## 已核实事实

- `src/pinyin_core.cpp:576` 主路径无条件调用 `context_->candidates()`，候选照常产生。
  `./build/huixin-probe --keys lje` 实跑 12 条：`0 了 correction=true rule=delete source=le`、
  `5 累计额`、`6 了解` … `source=lje`；目标 `了巨额` 不在前 20。
- `decodeInto()` 的 `requireSyllables`（`src/pinyin_core.h:199` 默认 true，判定在
  `src/pinyin_core.cpp:469`）只挡修正变体与双拼回退，主路径不走它。
- 名额常量：`kMaxCandidates=20`（`:50`）、`kMaxDecodedVariants=2`（`:66`）、
  `kPerVariantCandidates=5`（`:70`）、`kMaxRepairableKeys=16`（`:77`）。
- `tools/replay.cpp:716` 的注释「解析口径与解码路径一致」与代码不符：`:721` 的 `miss_parse`
  只是 `!Corrector::isValidPinyin(event.keys)` 的标签，不代表解码被跳过。
- 基线实跑（12-09 12:20，main `858385c`，VERSION 0.1.41，`--mode full --weights-dir build/m9-weights`）：
  `commits=2811 top1=2719(0.96727) top3=2798(0.99538) mrr=0.982 avg_rank=0.052 miss=20`；
  `miss_parse=11 miss_dict=9 miss_truncated=0`，且没有 `miss_parse_decodable` 行 —— 11 条目标
  连 `decodesTarget()`（`maxSentenceLength=35`）都取不到。留出 0.2：
  `commits=545 top1=480(0.88073) top3=525(0.96330) miss=15 miss_parse=13`。
- 门槛算术：top1 比率的分母是已定位 commit。救回 6 条后分母 2817，若救回条不在 rank 0，
  `2719/2817=0.9652`，低于旧门槛 0.967。旧单「miss≤14 且 top1≥0.967」只在救回条全部落 rank 0
  时才成立，实际做不到。本轮改成绝对命中数 + 比率下限。
- 上一轮日志（`.cc/logs/cc-task-m9g.md-1209111502.log`）在仓库外试到：n-best 提到 64 能取回
  7/11，名次 2–20。未入库，本单需在仓库内复测。
- 11 条 `miss_parse`（键 → 目标），`HUIXIN_DEBUG_MISS=1` 打出：

```
lje → 了巨额      sigjiao → 四个角   smde → 说明的
doujais → 都就爱上  tiaoydian → 挑一点  duoguimk → 多轨模块
gogntogn → 个哦概念图哦功能  jaingquang → 景区昂
fangjlai → 放假来   dygwei → 第一个为   fabyu → 发布于
```

## 要做

1. `src/pinyin_core.cpp:522` 的 `candidates()` 末尾加一条深度解码通道：`!Corrector::isValidPinyin(decodeKeys)`
   且键数 ≤ `kMaxRepairableKeys` 时，用独立 `PinyinContext`（`setMaxSentenceLength(35)` 量级）
   重解一次；结果按文本去重后**追加**在现有候选之后，上限用新常量（名字写进源码）。
   **必须进 `rerank()` 的候选池**（`base_` 里带上），排在原有已定位候选之后即可；
   接在 rerank 之后追加的话，救回条永远只剩 rank≥21，只会抬高分母，比率反而下降（见文末审查意见第 1 条）。
   已有候选的相对顺序不许主动打乱（rerank 之后按名次走，见审查意见第 3 条）。
2. 追加的候选带 `correction=true` 和明确的规则名（沿用 `Candidate` 现有的 rule 字符串体系，
   新名字定义成常量），`source` 记用户实际敲的串。
3. 合法串路径逐字节不变：`isValidPinyin(decodeKeys)` 为真的串不进新通道；`--cases` 的
   `baseline` 用例必须继续逐条相同，`repair` 用例不得改期望。
4. `tools/probe.cpp` 增加 `contain` 模式（第 3 列写 `contain`）：断言第 2 列文本出现在候选
   列表任意位置，且命中项的 `correction` 为 true。`repair` / `baseline` 语义不动。
5. `tests/correction/cases.tsv` 追加 ≥6 条 `contain`，其中 ≥4 条取自上面 11 条清单
   （优先 `sigjiao` 缺元音、`jaingquang` 邻键、`doujais` 多打、`fabyu`）；另加 3 条不可能串
   （如 `qwxz`、`bbbbbb`、`khgfj`）断言不崩、有逐字候选。已有行一条不改。
6. `tools/replay.cpp:716` 的注释改成「miss_parse 是解析标签，不是解码开关」，并让
   `miss_parse_decodable` 覆盖新通道，救回的条要在 replay 里看得见。
7. `docs/verification/m9g.md` 的 `## 4. 结论` 给 11 条逐条矩阵：是否救回、名次、走哪条通道；
   救不回的写类别（缩写 / 缺词 / 多字错）。纯首字母缩写允许救不回，但不许为它们写特判。
8. `VERSION` 第三位 +1（0.1.41 → 0.1.42）。第二位不许动。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不改排序权重、不动 UI（`panel`、`settings`）。
- 不针对这 11 条的具体键值写特判，不进权重表、纠错表。
- 不降低 `tests/` 现有断言，不删用例。
- 不把仓库外原型当交付：第 60 轮前必须先在仓库内改文件并跑一次 `./scripts/build.sh`。
- 文档、注释、提交信息里不出现代理/IDE 工具名；验收文档不写家目录点目录绝对路径。

## 交付物

- 上述代码、`contain` 用例与注释修正。
- `docs/verification/m9g.md`，必须有 `## 3. 原始输出`（PR 正文自动摘这一节）：
  - `./scripts/build.sh` 末尾 8 行；
  - `./build/huixin-probe --cases tests/correction/cases.tsv` 的全部输出（含 total= 行）；
  - `./build/huixin-probe --keys lje`、`sigjiao`、`doujais`、`jaingquang`、`fabyu` 各串前 25 行；
  - `huixin-replay` base / full / holdout 三组 stats 原始行；
  - `./build/huixin-session-probe --cases tests/session/cases.tsv`；
  - `./build/huixin-perf-probe --log tests/replay/sample.jsonl --repeat 3`；
  - `./scripts/build.sh --deb` 与 `scripts/check-deb.sh` 的 total= 行。
- 改动前后 `--report` 逐行对比：原本已定位的 (keys,text) 名次不得变差；留出段同样核。
- 门槛（相对上面基线，只许更好）：

| 指标 | 要求 |
|---|---|
| full `miss` | ≤ 16（至少救回 4 条） |
| full `miss_parse` | ≤ 7 |
| full top1 | 比率 ≥ 0.967（命中数 ≥ 2719） |
| full top3 | 比率 ≥ 0.995（命中数 ≥ 2798） |
| holdout top1 | 比率 ≥ 0.881（命中数 ≥ 480） |
| holdout `miss` | ≤ 15 |
| session-probe | 15/15 |
| p99 | ≤ 8 ms |
| 阶段 #53 | top1 ≥ 0.85、top3 ≥ 0.95、avg_rank ≤ 0.35、miss ≤ 54，一项都不许回退 |

- `## 4. 结论` 逐条核对上表，并给 11 条矩阵。

## 预算

以文末「审查意见（PR #199 打回，第 8 轮）」与开头的执行纪律为准：最多 100 轮，
`./scripts/build.sh` 最多 3 次。第 20 轮前数字落纸，第 50 轮前逐事件核对完，
第 100 轮硬停。到预算没做完就停，把现状写进 `## 4. 结论`，不硬撑。

## 审查意见（PR #187 打回，2026-12-09）

上一轮（`0c605e4`）构建、用例、探针全过：build 通过、`--cases` 20/20、session 15/15、p99 4.09 ms、
deb 0.1.42 与 check-deb 28/28、有效串候选与 main 逐字节相同。卡在两处，本轮必须补：

1. **救回条要进排序池**。上一轮接在 `rerank()` 之后，救回条最好只能到 rank 21，分母因此从
   2811→2817、545→549，比率全线下滑：full top1 `2719/2817=0.96521`（基线 0.96727）、
   full top3 `2798/2817=0.99326`（基线 0.99538）、holdout top1 `480/549=0.87432`（基线 0.88073），
   三条都低于 #183 的 0.967 / 0.995 / 0.881。深度候选要进 `base_` 一起 rerank，
   救回条才有机会落 rank 0–2；6 条全落 rank 0 时是 `2725/2817=0.96734`、`2804/2817=0.99539`、
   `484/549=0.88160`，才有余量。
2. **`docs/verification/m9g.md` 必须交**。上一轮完全没交，PR 正文自认「没有验收记录，交付不完整」。
3. **逐行对比必须交**，口径是每个 (keys,text) 目标文本的名次，不是同串其他候选的位置；
   原本已定位的目标名次不得变差，救回条要单列新增。full 与 holdout 各一份。

不许下调上面表格里的比率。命中数没退不等于比率达标，分母变大就是退。

## 审查意见（PR #192 打回，第 5 轮）

`05c9954` 构建、deb、探针都过，但 holdout 与交付物仍不过。审查已在 worktree 复跑，
数字如下（同一日志、同一 `build/m9-weights`）：

| 组 | 提交前 main `802b155` | `05c9954` | 判定 |
|---|---|---|---|
| full `miss` / `miss_parse` | 20 / 11 | 14 / 5 | 过 |
| full top1 / top3 | 0.967 / 0.995 | 0.969 / 0.995 | 过 |
| holdout top1 | 0.881（480/545） | **0.876（482/550）** | **不过** |
| holdout `miss` | 15 | 10 | 过 |

1. **holdout 比率退役**。分母涨 5，命中只涨 2。分母 550 时要过 0.881，命中至少 485
   （`485/550=0.8818`），当前 482。救回条必须落到 rank 0，落在 rank 3/4/7 只能改善 miss，
   改善不了比率。
2. **救回条名次实测**：`lje→了巨额` rank 7、`smde→说明的` rank 4、`duoguimk→多轨模块` rank 3、
   `gogntogn→个哦概念图哦功能` rank 1、`fangjlai→放假来` rank 3、`fabyu→发布于` rank 1；
   `sigjiao`、`doujais`、`tiaoydian`、`jaingquang`、`dygwei` 的目标仍不在候选里。
   6 条救回，0 条落 rank 0。
3. **插位方式要改**：当前按解码名次把深度候选插进原始候选段第 j 位，会顶掉原本 rank 0 的位置。
   深度候选要么交给 `rerank()` 按分数落位，要么插在已定位候选之后；原本 rank 0 的目标必须仍是
   rank 0。不许用「先插到前面再靠 rerank 拉回来」这种依赖巧合的写法。
4. **`docs/verification/m9g.md` 仍缺**（连续两轮）。PR 正文自己都写着「没有验收记录」。
5. **`tests/correction/cases.tsv` 没动**，`contain` 用例 0 条，probe 的 `contain` 模式一次都没跑过。
   按第 5 条补 ≥6 条（≥4 条取自 11 条清单 + 3 条不可能串）。
6. **逐行对比没交**。审查自己跑过：full 2887 条已定位行、holdout 574 条，0 变差、0 丢失。
   这份对比仍要由交付方写进 `m9g.md`，并附 `--report` 的原文件路径与命令。
7. **PR 正文写 `Closes #183`**，任务单是 `Refs #183`。#183 的 holdout 门槛未过，
   合并即关总 issue 会让 M9-f 缺口消失。PR 正文统一用 `Refs #183`。

本轮先修 holdout 与插位，再补文档与用例；三样齐了再报指标，不要只交代码。

## 审查意见（PR #194 打回，第 6 轮）

`68e1ff1` 构建、探针、deb 全过：`./scripts/build.sh` 通过；`--cases` 20/20（含 9 条 `contain`）；
session 15/15；perf p99 3.15 ms；`--deb` 出 0.1.42，`check-deb` 28/28；分支基于 `origin/main`
单提交，VERSION 只动第三位，无夹带、无工具名。卡在排序口径与交付物：

1. **救回条全在候选尾部**。probe 实测 `lje→了巨额` 27、`smde→说明的` 24、`duoguimk→多轨模块` 23、
   `gogntogn→个哦概念图哦功能` 21、`fangjlai→放假来` 23、`fabyu→发布于` 21，0 条进前 3。
2. **抬 base 分没用**。审查把 `kDeepBaseScore` 从 -4.0 临时改 1.05 复跑，六条名次一条没动。
   根因是 `src/session_rank.cpp` 的候选 0 守卫：排第一的若 `baseIndex != 0` 且没有正的
   session/global/context 证据，整表按 baseIndex 回退；追加的深度候选 baseIndex 不是 0。
3. **一律前插也不行**。审查把所有深度候选插到 `cache_` 开头，holdout top1 0.881→0.751、full→0.960。
   `rw`、`sh` 这类短缩写串本来就有已定位目标，会被深度句顶掉。别再用「全体前插」。
4. **`docs/verification/m9g.md` 仍缺**（连续第三轮），`## 3. 原始输出`、11 条矩阵、逐事件对比都没有。
5. **PR 正文 `Closes #183`**。任务单没有 `closes: no` 行，supervisor 才默认写 Closes。本轮已补这一行。

### 口径裁定（作废第 5 轮第 1–3 条，本节生效）

深度通道让原本不可解的行变成 commit，分母 2811→2817、545→550。holdout 的 8 条 `miss_parse`
里只有 `fangjlai`、`fabyu` 能救回（`dygwei` 是缩写类），全落 rank 0 也只有 `(480+2)/550=0.876`，
0.881 永远到不了 —— 这是把召回增长记进分母，不是排序退步。所以排序门槛按 **main 的同一事件集**算，
门槛数字不变：

- `commits` 只含主解码可解的事件：full 2811、holdout 545。full top1 ≥0.967、top3 ≥0.995、
  holdout top1 ≥0.881 按这两个分母计。
- 深度通道救回的另记 `deep_rescue`，只算可见名次（<20，`kMaxCandidates`）；名次 ≥20 的不算救回，
  照旧计入 `miss`。
- full `miss` ≤16、`miss_parse` ≤7、holdout `miss` ≤15 不变。
- replay 判定候选是否来自深度通道：候选的 `rule` 是 `"deep"`（`kDeepRule`），不用加接口。

### 本轮按这个顺序做

1. 先改 `tools/replay.cpp`：命中目标且该条 `rule=="deep"` 时，名次 <20 记 `deep_rescue`、不进
   `commits`；名次 ≥20 记 `miss`。改完先在 main 的代码上复跑，确认 full `commits=2811 top1=0.967
   top3=0.995`、holdout `commits=545 top1=0.881` 一字不差。
2. 排序沿用 `05c9954` 的按解码名次插位（那版 6 条都进了前 7），按新口径逐事件核对：full 2811 条、
   holdout 545 条已定位事件里，原本 rank 0 的必须仍是 rank 0，名次 0 变差、0 丢失；深度救回至少
   4 条可见（<20），其中 ≥1 条进前 3。出现变差就收窄插位（只插解码分高于该处候选的句子），
   不许用「全体前插」或「抬 base 分」绕。
3. `tests/correction/cases.tsv` 的 9 条 `contain` 保留，已有行不改，不加新断言。
4. `docs/verification/m9g.md`：`## 3. 原始输出` 放 build 尾部 8 行、`--cases` 全量（含 total= 行）、
   `lje`/`sigjiao`/`doujais`/`jaingquang`/`fabyu` 各前 25 行、replay base/full/holdout 三组 stats
   原始行、session-probe、perf-probe、`--deb` 与 `check-deb` 的 total= 行；`## 4. 结论` 逐条核对
   门槛表 + 11 条矩阵（是否救回、名次、通道），并附 full 与 holdout 逐事件 `--report` 对比的
   命令与计数（0 变差、0 丢失）。
5. 任务单已加 `closes: no`，PR 正文必须是 `Refs #183`。

## 预算（第 6 轮）

最多 120 轮，`./scripts/build.sh` 最多 3 次。第 30 轮前 replay 口径改完并复现 2811/545；
第 80 轮前插位与逐事件核对完成；第 100 轮前 `m9g.md` 写完。到预算没做完就停，
把现状写进 `## 4. 结论`，不硬撑。

## 审查意见（PR #197 打回，第 7 轮）

`8573e47` 构建、探针、deb 全过：`./scripts/build.sh` 通过；`--cases` 11/11、session 17/17、
p99 3.39 ms、deb 0.1.43、`check-deb` 28/28；分支基于 `f253841` 单提交，VERSION 只动第三位，
无夹带、无工具名、正文 `Refs #183`。指标按第 6 轮口径也达标：full `top1=0.972 top3=0.996
miss=14 miss_parse=5 deep_rescue=6`、holdout `top1=0.884 top3=0.954 miss=10 deep_rescue=5`，
救回 6 条、4 条进前 3。卡在排序回归与交付物：

1. **逐事件名次变差**。同日志两份 `--report` 按 (keys,text) 对齐：full 2936 行 17 条变差、
   holdout 587 行 17 条变差，0 丢失。`sm→生命` 0→1（原本 rank 0）、`bwo→帮我` 2→3、
   `nizlai→你再` 8→12，字面串 `cc`/`duos`/`md`/`wj` 20→24。第 6 轮「原本 rank 0 的必须仍是
   rank 0、0 变差」未做到。
2. **holdout top3 0.963→0.954**（525→520/545），是第 1 条的连带结果。
3. **`docs/verification/m9g.md` 连续第四轮缺失**；`tools/probe.cpp` 无 `contain` 模式、
   `cases.tsv` 未动（11 条、0 条 contain）。第 6 轮第 3 条写的「9 条 contain 保留」在 main 上
   不存在，本轮从零加，不能跳过。

本轮按这个顺序做：

1. 插位收窄：深度候选只能放在解码分高于该处候选的位置，已定位目标一个都不许后移；
   先跑 full/holdout `--report` 与 main 逐行对比，17 条变差清零、0 丢失再往下走。
2. 补 `contain` 模式与 ≥6 条用例（≥4 条取自 11 条清单 + 3 条不可能串），已有 11 条行不改。
3. 补 `docs/verification/m9g.md`：`## 3. 原始输出` 按第 6 轮第 4 条列全，`## 4. 结论` 给
   门槛表对照、11 条矩阵、full 与 holdout 逐事件对比的计数。
4. 门槛数字不变；救回条名次照实写。

预算：最多 120 轮，`./scripts/build.sh` 最多 3 次。第 40 轮前 17 条变差清零，
第 80 轮前 `contain` 用例全过，第 100 轮前 `m9g.md` 写完。

## 审查意见（PR #199 打回，第 8 轮）

`3874709` 构建、探针、deb 0.1.43、`check-deb` 全过，但运行预算在 check-deb 之后耗尽：
`docs/verification/m9g.md` 连续第五轮缺失（正文自认「没有验收记录」），没有 `## 3. 原始输出`、
11 条矩阵与 full/holdout 逐事件对比，第 7 轮第 1 条的 17 条名次变差也没有核对结果。

本轮**不许重写解码逻辑**，只做核对与收尾，顺序固定：

1. 第 1–10 轮：`git fetch origin task/task-m9g-1209174644`，以 `3874709` 的 `src/`、`tools/`、
   `tests/`、`VERSION` 为起点落地（`git cherry-pick -n FETCH_HEAD` 或按路径 `git checkout FETCH_HEAD --`），
   跑 `./scripts/build.sh` 一次，再跑 replay full/holdout 两组，第 20 轮前把
   `top1/top3/miss/deep_rescue` 与 `--report` 计数先写进 `m9g.md` 的 `## 4. 结论`（数字先落纸）。
2. 第 10–50 轮：按第 7 轮第 1 条核对逐事件名次；仍有变差只收窄插位条件，不动其他代码，改一次跑一次对比。
3. 第 50–100 轮：补 `## 3. 原始输出`，内容按第 6 轮第 4 条列全（build 尾部 8 行、`--cases` 全量含
   `total=` 行、`lje`/`sigjiao`/`doujais`/`jaingquang`/`fabyu` 各前 25 行、replay base/full/holdout
   三组 stats、session-probe、perf-probe、`--deb` 与 `check-deb` 的 `total=` 行），并给 11 条矩阵。
4. 文档写完再补剩余代码细节；第 100 轮硬停，写不完就停，不许把预算再花在排序实验上。

门槛表与口径不变：救回条名次照实写，不许为凑门槛改判据。`VERSION` 0.1.43 保持第三位。

## 审查意见（PR #213 打回，第 10 轮）

`bf48ffd` 工程项全过（审查在独立 worktree 复跑，数字与正文一致）：`./scripts/build.sh` 通过；
`--cases` 20/20（6 条 contain 命中）；session 24/24；perf p99 2.96 ms；deb 0.1.45、
`check-deb` 28/28；单提交、基于 `ce9ae1e`、`VERSION` 只动第三位、正文 `Refs #183`、无工具名。
逐事件对比审查自己跑了两份 `--report`：full 2936 行、holdout 587 行，**0 变差、0 丢失**，这条过。

卡在收益：

1. **#183 的验收数字没到**：full `miss=16`（要求 ≤14）、`miss_parse=7`（要求 ≤5）。
   第 6 轮把门槛写成 16/7 是审查侧的让步，不等于 #183 改了口径，#183 正文仍是 14/5。
   6 条救回里只有 4 条 <20（`lje` 23、`gogntogn` 20 不可见），少 2 条就少 2 个 miss。
2. **0 条进前 3**（第 6 轮第 2 条要求 ≥1 条）。救回条全在 17–20，正好卡在候选页尾部。
   根因是落位方式：只替换原串段尾的逐字槽，名次上限被槽位钉死，进不了前排。
3. **`src/session_rank.cpp` 的 `RankItem.base = 0` 是排序打分侧的绕道**。第 6 轮明写不许用 base 分绕，
   本轮换成压 0 又用了一次。本轮删掉它复跑；删掉就变差说明落位没解好，不是靠压分能遮。
4. 文档小错：`holdout deep_rescue=2`，矩阵只写了 `fangjlai` 18，`huix` 19 也是可见救回，漏列。
   另：`tests/replay/sample.jsonl` 里没有解析类串，perf 覆盖不到深度通道；审查拿 42 条解析类
   串自建日志实测 p99 6.3 ms，离 8 ms 不远，落位改动不许再加解码次数。

第 10 轮只改深度候选的落位，不动解码与 rerank 公式；前面几轮的轮次预算作废，以本节为准。
起点 `bf48ffd`。

1. 6 条救回全部落到 <20（full `miss` ≤14、`miss_parse` ≤5），其中至少 1 条 ≤3。
   尾部逐字槽到不了，改回按解码名次插入；插入点只选在没有已定位目标的区间，
   先跑 full/holdout `--report` 与 main 逐行对比，0 变差、0 丢失再往下。
2. 删掉 `RankItem.base` 覆盖，`session_rank` 回到 main 的写法；排序侧不许再开新口子。
3. 若「6 条全可见 + ≥1 条进前 3」在 0 变差前提下确实做不到，停手写结论，
   由人改 #183 的门槛；不许自己再放宽任务单里的数字。
4. `docs/verification/m9g.md` 矩阵补 `huix` 19，门槛表按 #183 原文的 14/5 列。

预算：最多 80 轮，`./scripts/build.sh` 最多 3 次。第 40 轮前 6 条可见且 0 变差，
第 70 轮前文档改完；第 80 轮硬停。

## 审查意见（PR #217 打回，第 11 轮）

`f764391` 工程项全过（审查在独立 worktree 复跑，数字与正文一致）：`./scripts/build.sh` 通过；
`--cases` 20/20；session 24/24；perf p99 3.09–3.64 ms；deb 0.1.45、`check-deb` 28/28；
`VERSION` 只动第三位；正文 `Refs #183`；无工具名。

卡在两处：

1. **#183 门槛仍是 16 / 7**。复跑 full `miss=16 miss_parse=7`、holdout `miss=13 top1=0.881`，
   与上一轮打回时一模一样，`miss` 一条没减；#183 要 14 / 5。
2. **第 1 条没做**。`applyDeep()` 还是把整句填进原串候选段**尾部**的逐字槽，注释也这么写，
   没有改成「按解码名次插入到没有已定位目标的空档」。名次因此还是 16–23：`lje` 23（不可见）、
   `smde` 16、`duoguimk` 17、`gogntogn` 19、`fangjlai` 17、`fabyu` 19，0 条进前 3。
3. 文档名次两套：§3.2 与 §3.5 的 `smde` 16/17、`fangjlai` 17/18、`fabyu` 19/18、`gogntogn` 19/20
   互相矛盾；holdout `deep_rescue=2`，逐条表列了 5 条。
4. 首个提交 `13b88d8` 标题 `docs(b18)` 却带进 `.cc/task-b18.md` 与全部 m9g 改动；该任务单已由 #216
   进 main。分支基于 `3b22bc2`，落后 main `73a45aa`，合并前需 update-branch 去掉这层。

第 11 轮只做这一件事：把落位改成「按解码名次插入，插入点只选没有已定位目标的区间」，不许再用段尾槽位。
验收仍是第 10 轮那三条：6 条全 <20、至少 1 条 ≤3、full/holdout 逐事件 0 变差、full `miss ≤14` 且
`miss_parse ≤5`。若 0 变差前提下做不到，按上面第 3 条停手，把不可达数据写进
`docs/verification/m9g.md` 的 `## 4. 结论`，交人改 #183 门槛；不许用同样的落位再交一轮。

预算：最多 80 轮，`./scripts/build.sh` 最多 3 次；第 40 轮前出可见名次，第 70 轮前文档落纸，第 80 轮硬停。

## 审查意见（PR #222 打回，第 12 轮）

`6927f49` 的工程项全过（审查在独立 worktree 复跑）：`./scripts/build.sh` 通过；`--cases` 20/20；
perf p99 3.01–3.14 ms；deb 0.1.46、`check-deb` 29/29；基于 `14d5c04` 单提交、无夹带、
`VERSION` 只动第三位、正文 `Refs #183`、无工具名。但本轮要求的那一件事没做：

1. **代码与第 10 轮的 `f764391` 逐字节相同**。`git diff f764391 6927f49 -- src tools tests`
   扣掉 main 上 b18 的重打置顶改动后一行不差，整份提交只多 `VERSION` 0.1.45→0.1.46。
   `applyDeep()` 仍是段尾逐字槽（头文件注释原文「填进原串候选段尾部的逐字槽」），
   第 11 轮要的落位改动没有发生。
2. **收益项零变化**：full `miss=16 miss_parse=7`、holdout `miss=13`，与第 10 轮打回时相同；
   `--cases` 名次 `lje` 23（不可见）、`smde` 16、`duoguimk` 17、`gogntogn` 19、`fangjlai` 17、
   `fabyu` 19，0 条 ≤3。
3. **`docs/verification/m9g.md` 连续第六轮缺失**，PR 文件列表里没有该文件。

第 12 轮只有两种交付，二选一，不许再交同一份代码：

**A. 落位做到**：6 条救回全部 <20，至少 1 条 ≤3；full/holdout 逐事件对比 0 变差、0 丢失；
full `miss ≤14`、`miss_parse ≤5`（#183 原文，不许改数字）。

**B. 判死**：用 `./scripts/build.sh` 与 full/holdout 两组 replay 说明「0 变差前提下 A 做不到」，
把不可达的事实写进 `docs/verification/m9g.md` 的 `## 4. 结论`：哪几条做不到、卡在哪个约束、
差多少。这是第 10 轮第 3 条给的出口，走 B 也算做完。

无论 A/B，`docs/verification/m9g.md` 必须出现在 PR 文件列表里：`## 3. 原始输出` 按第 6 轮第 4 条
列全，`## 4. 结论` 带 11 条矩阵（是否救回、名次、通道）。提交前自检两条：

```bash
git diff --name-only origin/main -- docs/verification/m9g.md   # 空输出 = 文档没交
git diff origin/main -- src/pinyin_core.cpp                     # 空输出 = 代码没动
```

任一为空就不要提交，先补齐。审查侧本机实测（同一日志、同一 `build/m9-weights`）：
full `commits=2811 top1=0.968 top3=0.995 miss=16 miss_parse=7 deep_rescue=4`、
holdout `commits=545 top1=0.881 top3=0.963 miss=13 deep_rescue=2`。重跑不会让名次前移。

`--session-probe` 在 main `14d5c04` 上就是 29/30（`重打置顶-不跨串`），不是本单引入的，
不在本单范围，不要动它。

预算：最多 60 轮，`./scripts/build.sh` 最多 3 次。第 30 轮前 A/B 定下来，第 50 轮前文档落纸，
第 60 轮硬停。到点没定就按 B 收尾，把已得数据写进结论。

