# 任务：四键串末段缺键回捞——`bdin` → 绑定、`wdin` → 稳定（B128，Closes #731）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

## 背景

`input-log.jsonl` 里有两次真实上屏是 `bdin`→`绑定`、`wdin`→`稳定`，而现在这两条串的候选表里根本没有目标：
`bdin` 60 条、`wdin` 59 条，全是「芭蒂娜 / 乌迪内 / 洼地你」这类逐字碎片。
同族串 `bding`→绑定 第 4 名、`wding`→稳定 第 0 名，都能出——说明词库和读音都在，缺的是
「末段少一个字母」这条回捞路径在**首段是裸声母**时的判定。

## 已核实事实

全部在本轮 `origin/main = 6700b1f`（`VERSION = 0.3.34`）、新编 detached worktree、
默认数据根 `~/.local/share/huixin` 上实测。

- `./build/huixin-probe --keys bdin` 前 6 条原始输出：
  ```text
  0	芭蒂娜	correction=true	rule=-	source=bdin
  1	比拟	correction=true	rule=segment	source=bdin
  2	地暖	correction=true	rule=segment	source=bdin
  3	不敌能	correction=true	rule=-	source=bdin
  4	本地你	correction=false	rule=-	source=bdin
  5	本地能	correction=false	rule=-	source=bdin
  ```
  60 条候选里没有「绑定」。
- `./build/huixin-probe --keys wdin`：`乌迪内 / 卧底你 / 洼地你 / 地暖 / 外地你 / 无敌你`，59 条里没有「稳定」。
- 对照（同一进程、同一根）：
  - `--keys bding` → `必定, 拔钉, 地嗯, 比嗯, 绑定`，绑定在第 4 名；
  - `--keys wding` → `稳定, 无敌嗯, 卧底嗯, 洼地嗯, 屋顶`，稳定在第 0 名；
  - `--keys "b'd"` → `不断, 变得, 报道…`（绑定只在 `w'd`/`b'ding` 形态下出）。
- 回捞入口：`src/core/pinyin_core.cpp:3013` 调 `missingKeyTargets(decodeKeys, results[0].score())`，
  函数体在 `:2144`。非法串分支：
  - `:2166` 要求 `Corrector::completesTruncatedSyllable(keys)` 为真；
  - `:2170-2176` 找「最长合法前缀」求 `startPos` / `prefixSyllables`，循环条件 `p >= 2`，
    所以 `b`、`w` 这种单字母声母**永远不会被当成分段**；
  - `:2211-2213` 用 `splitFullPinyin(candidate, count, split)` 切读音，`count` = `prefixSyllables + 1`
    （非法串分支），`startPos == 0` 时 `count == 1`，`bding` / `wding` 两音节整串切不出来 → 这一串直接 continue，
    目标根本进不了候选。
- 插入位置常数：`kMissingKeyPosition = 1`（`:166`，用在 `:3033`）；
  `kMinMissingKeyKeys = 3`、`kMaxMissingKeyTargets = 8`、`kPerMissingKeyCandidate = 5`、`kMissingKeyLead = 0.0`（`:168-172`）。
- 改前基线（`--keys` 前三条，逐字照抄；改后除 `bdin`/`wdin` 两行外必须一致）：
  ```text
  nihao	你好,拟好,你
  shi	是,时,使
  yig	一个,一根,一共
  zg	中国,这个,资格
  sm	什么,生命,说明
  sj	时间,世界,设计
  yg	一个,应该,有关
  yigu	一股,一句,已故
  jian	见,件,间
  jian'	见,件,间
  ji'an	吉安,积案,几案
  dinshi	但是,电视,胆识
  soudao	都到,都倒,窦道
  zuiyo	最有,最要,最优
  gdong	广东,股东,感动
  lduang	路段个,路段,芦荡
  xxibidui	信息比对,信息,学习
  fangjlai	放进来,方剂来,防具来
  duoguimk	多股imk,多鬼门开,多规模可
  wrzs	污染指数,无人值守,污染知识
  wurzs	污染指数,无人值守,污染知识
  chul	出来,畜力,出老
  shiy	使用,食欲,是要
  ```
  `wrzs` / `wurzs` 两行正在被 b127 改，开工时按当时 main 重测，本单一条都不许再动。
- 回放基线（同机同根）：
  - `--mode full --weights-dir ~/.local/share/huixin`：`commits=2828 top1=0.899 top3=0.965 mrr=0.934 avg_rank=0.666 miss=8`；
    `--report a.tsv` 逐行数第 7 列：`rows=2941 rank0=2566 <=2=187 neg=37`；
  - `--mode full --holdout 0.2`：`commits=558 top1=0.884 top3=0.948 mrr=0.920 avg_rank=0.815 miss=3`；
  - `--retype-audit`（必须带 `XDG_DATA_HOME=$HOME/.local/share`，不带它读数不同）：
    `total=189 savable=61 savable_top3=47`。
  以上是配对基线，**不是达标线**。

## 要做

1. 先把根因落到行上：在 `missingKeyTargets` 的非法串分支里，`bdin` 走到哪一步被 continue 掉
   （`completesTruncatedSyllable`、最长合法前缀 `p >= 2`、`splitFullPinyin(candidate, count)` 三处逐个打印/单步确认），
   把「哪一行挡住的」写进文档 §2，附带你实测的 `startPos` / `prefixSyllables` 值。
2. 只改 `src/core/pinyin_core.cpp` 这一处判定，让「首段是裸声母 + 末段缺一个字母」的串也能回捞出整词。
   改动范围必须窄到：只在插入后整串是合法全拼、且该读音切得出完整音节、且词库里有整词时才收；
   读法/插入位置的枚举方式、`kMaxMissingKeyTargets`、`kPerMissingKeyCandidate`、`kMissingKeyLead` 都不许放宽。
3. `VERSION` 第三位 +1（开工时 `cat VERSION` 现读，别照抄本文的 0.3.34）。

## 不许

- 不改 `src/` 下除 `pinyin_core.cpp` 以外的文件；不动 `data/`、`tools/`、不吃换位补读、不调 `weights.tsv`、不加抑制条目。
- 不许靠删候选、加抑制或降权把「芭蒂娜 / 乌迪内」挤掉——只准从末尾/插入位补目标。
- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不跑 `fcitx5`、`fcitx5 -rd`、`fcitx5-remote`、`dpkg`、`apt`、`systemctl`，不改 `~/.config/fcitx5/`。
- 不新增仓库外一次性脚本（`/tmp/*.py` 一律不许）；文档里不写 `/home/<user>/` 绝对路径（用 `~/`）。
- 文档、注释、提交信息里不出现代理/IDE 工具名。

## 交付物

- `src/core/pinyin_core.cpp` 的改动 + `VERSION`。
- `docs/verification/b128.md`，五节 `## 1. 口径` / `## 2. 改动与根因` / `## 3. 原始输出` / `## 4. 结论` / `## 5. 遗留`；
  §3 必须贴：
  - `--keys bdin`、`--keys wdin` 改后前 8 条原始输出（要看得见目标名次）；
  - 上面 21 行基线改后同一命令的输出；
  - `--report a.tsv` / `--report b.tsv` + `--report-diff` 的 `worse=` 行；
  - `--retype-audit` 尾行（带 `XDG_DATA_HOME=$HOME/.local/share`）；
  - `check-deb.sh` 汇总行；
  - `./scripts/build.sh` 末尾 8 行。
- §4 逐条判定下列验收，每条都要贴对应的原始行：

  1. `--keys bdin` 含「绑定」且名次 ≤5；`--keys wdin` 含「稳定」且名次 ≤3。
  2. 21 行基线里除 `bdin`/`wdin` 外前三条逐字不变。
  3. `--report` 数出的 `rank0` 绝对条数不低于 2566、`neg` 不高于 37，`--report-diff` 逐行 `worse=0`；
     full 的 `avg_rank` 不高于 0.666，holdout 的 `top1` 绝对条数不低于改前、`avg_rank` 不高于 0.815。
  4. `--retype-audit` 的 `savable_top3` 不低于 47。
  5. `./scripts/build.sh` 通过、`./scripts/build.sh --deb` 出包、`./scripts/check-deb.sh` ≥ 35/35。
  6. `./build/huixin-perf-probe --repeat 3` 三次原样贴出；worst 超过 8.00 ms 就照实写「未达标」，
     不许写成「与 main 持平即通过」。p99 未达时本单按部分交付合并，**#731 保持 open**。

## 预算

最多 30 轮，构建最多 5 次。

**第 3 次 Bash 之前先写出 `docs/verification/b128.md` 骨架**（五节标题 + 口径写满），第 8 次 Bash 之前必须已改过
`src/core/pinyin_core.cpp`。交付自检只认 `docs/verification/` 本轮有改动：文档缺失时整轮判废，代码连同分支一起丢。
禁止用仓库外的临时脚本做分析；要看中间值就在探针里 `Read` 源码 + 用现成的 `./build/huixin-probe`。
