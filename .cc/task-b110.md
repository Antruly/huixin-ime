# 任务：retype 少键串落位第二阶段——savable_top3 49 → ≥53（b110，Refs #675）

closes: no

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

## 背景

`#675` 的终点是 `savable_top3 49 → ≥53`（7 条 rank≥4 的少键串里 4 条进前 3）。
b109 只做第一阶段（2 条进前 3，≥51），本单是第二阶段：把 b109 没碰到的那一类再收 2 条。
上一轮 b103-r4 只认「片段是音节的严格前缀」，这七条里有五条不是那种形状，改动碰不到它们。

## 已核实事实

本轮在 `origin/main = b08e8f4`（`VERSION` 0.3.25）上实测，命令原样可跑。冻结根开工时重建，
`sha256` 对不上就不是同一份数据，别拿它当基线（`R` 别放在会被清理的会话缓存目录）：

```bash
R=/tmp/hx-frozen-b110
mkdir -p $R/huixin/learning
cp ~/dev/huixin-ime/build/m9-weights/learning/{weights,ngram}.tsv $R/huixin/learning/
sha256sum $R/huixin/learning/*.tsv
# 4029eeb513c371914273380db5308009462502530927e3740f23f51cee3321c6  ngram.tsv
# 98eeffd172214aa510e62878f1507d6b3746b3881e18c76f410f7f7101ceaa88  weights.tsv

XDG_DATA_HOME=$R ./build/huixin-replay --log ~/.local/share/qingjian/records/input-log.jsonl \
    --retype-audit --weights-dir $R
# 尾两行实测（2026-12-14 17:12）：retype_audit total=189 truncated=46 extended=8 typo=17 redo=118
#                                retype_audit_savable audited=143 savable=65 savable_top3=49
```

不设 `XDG_DATA_HOME` 就是读 `~/.local/share/huixin` 的现网学习数据，名次会变（`gdong` 下 `滚动`
会跑到第 3），那种结果不能当基线。

七条目标现状（同一命令的 `retype` 行，`rank` 是行尾最后一列）：

```text
retype	bucket=redo	before=lje	after=ljie	of=97	keys=ljie	text=连接	rank=9
retype	bucket=redo	before=gdong	after=gundong	of=128	keys=gundong	text=滚动	rank=5
retype	bucket=redo	before=bjiqi	after=bianji	of=367	keys=bianji	text=编辑	rank=8
retype	bucket=redo	before=zieng	after=zhineng	of=63	keys=zhineng	text=智能	rank=5
retype	bucket=redo	before=yxji	after=youxianji	of=116	keys=youxianji	text=优先级	rank=5
retype	bucket=extended	before=jianc	after=jiance	of=328	keys=jiance	text=检测	rank=8
retype	bucket=redo	before=kaifjiad	after=kaifa	of=865	keys=kaifa	text=开发	rank=8
```

`huixin-probe --keys` 的原始前六条（`XDG_DATA_HOME=$R`，不挂全局钩子；`rule=` 是来源通道，
与审计的 `rank` 口径不同，**别拿 probe 名次去对审计 rank**，但本块里 `滚动`/`优先级`/`智能` 的
位次与审计 `rank=5` 是对得上的）：

```text
-- gdong
0	广东	correction=false	rule=-	source=gdong
1	股东	correction=false	rule=-	source=gdong
2	主动	correction=false	rule=-	source=gdong
3	感动	correction=false	rule=-	source=gdong
4	自动	correction=false	rule=-	source=gdong
5	滚动	correction=false	rule=-	source=gdong
-- yxji
0	游戏机	correction=true	rule=-	source=yxji
1	业绩	correction=true	rule=segment	source=yxji
2	袭击	correction=true	rule=segment	source=yxji
3	续集	correction=true	rule=segment	source=yxji
4	也相继	correction=true	rule=-	source=yxji
5	优先级	correction=true	rule=-	source=yxji
-- zieng
0	自鞥	correction=false	rule=-	source=zieng
1	自	correction=false	rule=-	source=zieng
2	整	correction=false	rule=-	source=zieng
3	字	correction=false	rule=-	source=zieng
4	子	correction=false	rule=-	source=zieng
5	智能	correction=false	rule=-	source=zieng
```

会话里全局权重钩子恒挂，挂上 `--global-lookup` 又是另一套名次：`gdong` 第 5 位会多出字面 `gdong`，
`滚动` 退到第 6。落位改动要在两种条件下都进前 3，只在无钩子条件下成立不算（g107 就栽在这）。

- 补全入口在 `src/core/pinyin_core.cpp` 的 `completesTruncatedSyllable` 两档门
  （b08e8f4 上在 `2092-2093`，以开工 `grep -n` 现查为准）：
  合法全拼只认「插入一个字母、音节数不变、只动一个音节的韵母」；
  非法串只认「末尾差半个音节」。中间缺字母（`gdong` 缺 `un`）两侧都不收。
- 容错切分参数在 `src/core/correction.cpp:248-255`：`kMaxSyllableCost = 2`、
  `kMaxSegmentCost = 4`、`kMaxSegmentStates = 64`。
- `kMinSegmentKeys = 4`（`pinyin_core.cpp:80`）；宽松回捞入口
  `PinyinSession::appendLooseCandidates()`（`pinyin_core.cpp:3636`），整串宽松解码走
  `decodeWide()`（`:1092`）。
- 换位补读刚在 b108（#677，`b08e8f4`）合入，动过 `pinyin_core.cpp:2519` 附近的 `room`
  与 `:2813` 起的 `place()`：改排序/落位前先 `git log --oneline -5` 与本轮 diff 看有没有撞车。
- b109 若已合入，它的改动就是本单的起点，不许回退；本单只补它没碰到的那一类。
- 探针清单：`ls build/huixin-*-probe`，本轮 29 个，与 main 逐项对比。

## 要做

1. 在文档 `## 2. 判因` 里给七条逐条判因：各自 `rule=`、现在前五是哪些、被哪一档门挡住。
   用 `huixin-probe --keys` 的原始输出，不许只写结论；b109 已判清的部分可引用它的
   `docs/verification/b109.md`，别重跑定位。
2. 只挑**一类**与具体键串无关的改动（例如「首音节缺韵尾但余下按键正好拼成合法音节时也补一个字母」），
   让开工时仍未进前 3 的那几条里至少 2 条进前 3（审计 `rank ≤2`，且 `--keys` 在默认与
   `--global-lookup` 两种条件下都要在前 3），
   交付要求 `savable_top3 ≥ max(53, 开工实测 + 2)`。不许写 `if (keys == "gdong")` 一类分支。
3. 硬约束逐条自测并写进文档：`savable` 65 不减；开工时 `rank ≤3` 的条目逐行不掉出
   （贴当轮条数）；`--mode full` 与 `--holdout 0.2` 的 `--report-diff` 都是
   `moved_out_of_top3=0`；`duoguimk`/`quge` 名次与开工时相同。
4. 全部探针的 `total/pass` 与 main 逐项相同（改了排序就同时贴 `--keys` 前三条两侧逐字对比）。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不改 `build/m9-weights/`、不改冻结根、不改 `data/typos.tsv`、不新增按串特判。
- 不动学习链路与 UI；不改 `--retype-audit` 的判据口径（`tools/replay.cpp`）。
- 文档、注释、提交信息里不出现代理/IDE 工具名。

## 交付物

- `src/` 里那一处改动（+ `VERSION` 第三位 +1，开工 `cat VERSION` 现读）。
- `docs/verification/b110.md`，必须有 `## 3. 原始输出`（PR 正文自动摘这一节）：
  - 改前/改后各一次 `--retype-audit` 的尾两行 + 七条 `retype` 行；
  - 改后 `--keys` 前六条（两条被推进前 3 的串 + `duoguimk`/`quge` 对照）；推进的那两条要
    默认与 `--global-lookup` 两套输出都贴；
  - `--mode full` 与 `--holdout 0.2` 的 `--report-diff` 末行；
  - 29 组探针的 `total/pass` 逐项（与 main 对照）；
  - `./scripts/build.sh` 末尾 8 行、`./scripts/build.sh --deb` 的产物名。
- `## 4. 结论` 逐条核对上面第 3、4 条，未达的写「否」并说清差多少。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 40 轮，构建最多 2 次。**第 3 次 Bash 之前先写出 `docs/verification/b110.md` 骨架**
（七节标题 + 口径写满），第 8 次 Bash 之前必须改过 `src/`。交付自检只认
`docs/verification/` 本轮有改动：文档缺失时整轮判废，代码连同分支一起丢。
判因超过 15 轮仍没落到一处改动，就只交判因文档并在 `## 4.` 写「本轮判因，未改代码」。
