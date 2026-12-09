# 任务：上文感知排序，修「上下文把短候选抬到首位」的全拼回归（task-b17，Closes #207）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本轮是第 4 轮，上一轮 PR #229（提交 `f8ee8b9`）打回。

## 起点

本轮不是从 main 重写。第 3 轮的代码在 `origin/task/task-b17-1210012615` 的 `f8ee8b9`（基于 `e580a6d`，
`VERSION=0.2.1`）：`kContextWeight` 与上下文归一化、`keysMatchPinyin`、`tools/context_probe.cpp`、
`docs/verification/b17.md` 全在那一份里，main 上没有。先 `git fetch origin task/task-b17-1210012615`，
把该提交的改动落到工作区，再 rebase 到 `origin/main`（main 在其后只有 `.cc/`、`docs/` 两笔提交 #226、#230，
冲突按 main 版保留新任务单）。只改下面这一处回归，不重写上下文打分。

## 背景

上一轮把 `dal` / `dl` 两条验收做通了，回放、打包、探针全过，但引入一处用户可感知回归：
**有上文时，只能吃掉按键串一部分的短候选被上下文分抬到了首位**。审查给的例子是
`然后 + dale`——第一条从「打了」变成「打」，「打」只吃掉 `da`，`le` 两个字键没人接。
用户打 4 键拿回 1 个字的候选，这是错序。本轮只做这一件事，不重做打分、不重做补词。

## 已核实事实

- `VERSION` 以开分支时的 `origin/main` 为准，只把第三位 +1：本轮起点 `0.2.0` → `0.2.1`；
  若 m9g 先合并、main 已是 `0.2.1`，则改成 `0.2.2`（第二位不动）。
- 上一轮（`f8ee8b9`）审查时本机实测，全部可复现：构建通过；`huixin-context-probe`
  自造夹具 `total=3 pass=3`、真实 ngram `total=3 pass=3`；replay base `top1=0.772 top3=0.948`、
  session `top1=0.796 top3=0.950`、full `top1=0.973 top3=0.997`、holdout `top1=0.881 top3=0.963`；
  deb `0.2.1`、`check-deb total=29 pass=29`；`p99=2.78ms`；session 30/30、assoc 14/14、
  learn 13/13、config 14/14、retop 7/7、correction 11/11、shuangpin 92/92、emoji 9/9、
  punct 75/75、actions 31/31、phrase 10/10、fuzzy 17/17。
- 回归的原始行（真实 ngram，同一段前文「然后」）：
  - 无上文 `./build/huixin-probe --keys dale` → `0 打了`、`1 大乐`、`2 大了`、`3 打`；
  - 有上文 `--dump=dale` → `rank=0 text=打 base=0.7895 context=1.0000 score=1.8395`、
    `rank=1 text=打了 base=1.0000 context=0.8802 score=1.6463`。
- main 上 `kContextWeight=0.50`、上下文按 `min(1, count/4)`：「打了」= `1.0+0.5×1.0=1.5000`，
  「打」= `0.7895+0.5×1.0=1.2895`，「打了」在先。是本轮把权重提到 1.70、归一化换成
  「按候选列表最高次数 log1p 映射」（「打了」被压到 0.8802，「打」仍是 1.0000）之后才翻过来。
- `keysMatchPinyin(keys, 拼音)`（上一轮加在 `src/pinyin_core.cpp` 的匿名命名空间里）已经能判定
  「每个音节至少吃一键、键正好分完」：`dale` 对「打」= 假（剩 `le`），对「打了」（`da'le`）= 真；
  `dal` 对「打了」= 真（`da` + `l`）。这套判据是可复用的，但当前只在补词里用，没进打分。
- 上下文分在 `SessionRanker::rank()` 里算（`contexts` 数组 + `kContextWeight`），
  候选文本到读音的对照在这层拿不到：`PinyinSession` 有 `charPinyin_` / `wordIndex_` 与
  本次按键串。

## 要做

1. **上下文加分只对能整串吃完按键的候选生效**。判定用「每个音节至少吃一键、键正好分完」
   这条口径（上一轮的 `keysMatchPinyin` 就是它，挪到能被打分侧复用即可）。
   实现方式二选一，不要为任何输入串写分支：
   - 由 `PinyinSession` 在组装候选时算出「本条候选能否整串吃完按键」，把逐候选的资格位
     交给 `SessionRanker`（例如 `RankedIndex` 加一个 `bool contextEligible` 或
     `rank()` 多收一个等长 bool 数组）；
   - 或由 `PinyinSession` 直接把「上下文值」算好传进去，`SessionRanker` 不再自己调查询。
   不合格的候选上下文项按中性值处理，不加不减。
2. **不许动 `kContextWeight` 的取值方向**：`dal` / `dl` 两条验收是靠它翻过来的，
   把权重降回去会让 #207 复现。修的是「谁有资格拿上下文分」，不是「上下文分多大」。
3. **探针加一条**：`huixin-context-probe` 增加
   `case: name=then-dale ctx=然后 keys=dale first=打了 ok=1`，自造夹具与真实 ngram 两组都要
   `total=4 pass=4 fail=0`。真实 ngram 那条要用 `--ngram ~/.local/share/qingjian/learning/user-ngram.tsv`。
4. **文档如实改**：
   - `docs/verification/b17.md` §2.4 与 §4「已知边界」：`dale` 那条要写成本轮引入、本轮修好，
     并贴改前（`rank=0 打`）与改后（`rank=0 打了`）两段 dump；
   - §2.1 的「改前」算例要标明基线是上一轮被关分支的 `kContextWeight=1.20`（不是 main 的 0.50），
     另给一份 main（0.50）的同一算例；
   - §4 结论表补一行 `then-dale`。

## 不许

- 不许写死「打了」、不许按 `dale` / `dal` / `dl` 分支、不许删「打」这个候选、不许改夹具计数。
- 不许把 `kContextWeight` 降回 1.20 或更低来「顺带修好」全拼。
- 不许只拿自造夹具结案，真实 ngram 的 4 条 case 必须有原始行。
- 不许改 `VERSION` 第二位，不许打 tag，不许动 `~/.local/share/qingjian/` 下的原始数据。
- 不许把用户数据或日志提交进仓库，文档只写 `~` 或相对路径。
- `keyEvent` 里不许文件 IO、不许建表；读音表与词形表仍在 `PinyinCore` 构造时建。
- 文档、注释、提交信息里不出现代理/IDE 工具名。

## 交付物

- 代码（上下文资格判定 + 打分侧接线）。
- `docs/verification/b17.md` 更新（§2.1 基线、§2.4、§4）。
- PR 正文直接贴：两组 `huixin-context-probe` 的 `total=` 行、`check-deb` 的 `total=` 行、
  replay full 与 holdout 的 stats 行、`p99` 行；只贴 `Built target` 视为未交付。
- 数字门槛：真实 ngram `total=4 pass=4`；full `top1 ≥ 0.967`、`top3 ≥ 0.995`；holdout `≥ 0.881`；
  session `≥ 0.796`；`check-deb` 全过（29/29）；`p99 ≤ 8ms`；session 30/30、assoc 14/14、
  learn 13/13、config 14/14 不回退。

## 预算

最多 90 轮，构建最多 5 次。第 20 轮前 `then-dale` 两条（夹具 + 真实 ngram）要 `pass`；
第 50 轮前 §2.4 与 §4 改完；第 70 轮前 PR 正文贴齐原始行。到预算没做完就停，
把当前 `dump` 与缺口写进文档，不要只交代码。
