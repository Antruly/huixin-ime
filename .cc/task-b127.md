# 任务：wrzs / wurzs 首条进「无人值守」（B73 收口，Refs #467）

`closes: no`

## 背景

#467（B73）要求 `wrzs`、`wurzs` 两条串的目标「无人值守」进候选表、≥1 条进第 1、两条都进前 5。
上一轮交付只做到「进前 5」：两条串的第 0 条都被 `污染指数` 占着，`无人值守` 停在第 1 条。
本单只解决「首条」这一条，别的一律不动。

## 已核实事实（`origin/main = cadd920`，`VERSION = 0.3.33`，本轮新编 worktree 实测）

- `./build/huixin-probe --keys wrzs`（默认数据根 `~/.local/share/huixin`）前三条：

  ```text
  0	污染指数	correction=true	rule=-	source=wrzs
  1	无人值守	correction=true	rule=segment	source=wrzs
  2	污染知识	correction=true	rule=-	source=wrzs
  ```

- `./build/huixin-probe --keys wurzs` 前三条与之相同（`污染指数` / `无人值守` / `污染知识`）。
- 两个目标走的通道不同：`污染指数` 是 `rule=-`（解码器 n-best 直接产出，来自 `pinyin_core.cpp:1957` `wideDecoded` /
  解码段），`无人值守` 是 `rule=segment`（`appendSegmentCandidates`，`pinyin_core.cpp:3660`）。
  非前置路径的下单顺序在 `pinyin_core.cpp:3449-3450`：先 `appendSegmentCandidates(decodeKeys)` 再
  `appendLooseCandidates(decodeKeys)`，两路都只往列表尾部接；前置路径的收集在 `:2583` / `:2587`（`collect=true`）。
- `appendLooseCandidates`（`:3913`）对合法串有分数门槛 `kLegalLooseScoreGate`，`收集/学习关闭/无全局权重` 时直接 return。
- 同机同二进制 `--mode full --weights-dir ~/.local/share/huixin`：`commits=2828 top1=0.899 top3=0.965
  avg_rank=0.666 miss=8`（`miss_parse=7 miss_dict=1 miss_truncated=0`）；
  `--holdout 0.2`：`commits=560 top1=0.893 top3=0.966 avg_rank=0.414 miss=1`；
  `--retype-audit`：`total=189 savable=61 savable_top3=47`。以上数字只用于配对比较，**不是达标线**。
- 21 条常用串 `--keys` 前三条基线（改前逐字照抄，改后必须一致；只有 wrzs/wurzs 两行允许变）：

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
  ```

## 要做

1. 先量清两条串里 `污染指数` 从哪一路出来（`rule=-`、`source=wrzs`，看它是解码段还是宽解段）、
   `无人值守` 从哪一路出来（`rule=segment`），把依据写进文档 §2（函数名 + 行号 + 判定分支）。
2. 让「四键以上、整串全 a–z、每一键都吃成首字母且音节数 == 键数」的切分候选压过同串的宽解候选，
   改动只落在 `src/core/pinyin_core.cpp`（前置/落位一处即可）。宁可窄：只对这一形态生效，
   其它串的候选顺序一律不许变。
3. `污染指数` 必须仍在候选表前 3（不许靠删候选/加抑制把它挤掉，也不许改 `data/`、不许动词库）。
4. `VERSION` 第三位 +1（开工时 `cat VERSION` 现读，别照抄本文的 0.3.33）。

## 验收（`docs/verification/b127.md` §4 逐条判定，每条都要贴原始行）

1. `--keys wrzs` 与 `--keys wurzs` 第 0 条都是 `无人值守`，`污染指数` 仍在第 1–3 条之间。
2. 上面 21 行基线里，除 `wrzs`/`wurz` 两行外，前三条逐字不变（贴改后同一命令的输出）。
3. `--mode full` 与 `--holdout 0.2` 的绝对 `top1` 条数不低于改前（`2828×0.899` / `560×0.893` 同一口径，
   用 `--report a.tsv` / `--report b.tsv` + `--report-diff` 贴 `worse=0`）、`avg_rank` 不高于改前。
4. `--retype-audit` 的 `savable_top3` 不低于 47（改前实测）。
5. `./scripts/build.sh` 通过、`./scripts/build.sh --deb` 出包、`./scripts/check-deb.sh` ≥ 35/35。
6. `./build/huixin-perf-probe --repeat 3` 三次最差 p99 原样贴出；超 8.00 ms 就照实写「未达标」，
   不许解释成「与 main 持平即通过」。p99 未达时本单按部分交付结案，**不关 #467**（任务单已写 `closes: no`）。

## 不许

- 不改 `data/`、`assets/`、`tools/`、`templates` 之外的东西；不动试换位、不调 `weights.tsv`、不加抑制条目。
- 不跑 `fcitx5`、`fcitx5 -rd`、`fcitx5-remote`、`dpkg`、`apt`、`systemctl`，不改 `~/.config/fcitx5/`。
- 不新增仓库外一次性脚本（`/tmp/*.py` 一律不许）；不在文档里写 `/home/<user>/` 绝对路径（用 `~/`）。
- 文档、注释、提交信息里不出现代理/IDE 工具名。

## 交付物

- `src/core/pinyin_core.cpp` 的改动 + `VERSION`。
- `docs/verification/b127.md`：`## 1. 口径`、`## 2. 改动与通道判定`、`## 3. 原始输出`、`## 4. 结论`、`## 5. 遗留`。
  §3 必须含：两条串改前/改后 `--keys` 原始输出、21 行基线改后输出、`--report-diff` 的 `worse=` 行、
  `--retype-audit` 尾行、`check-deb` 汇总、`./scripts/build.sh` 末尾 8 行。

## 预算

- 第 3 次 Bash 之前先写出 `docs/verification/b127.md` 骨架（五节标题写满）；
- 第 8 次 Bash 之前必须已改过 `src/core/pinyin_core.cpp`；
- 交付自检只认 `docs/verification/` 本轮有改动：文档缺失时整轮判废，代码随工作区一起丢。
