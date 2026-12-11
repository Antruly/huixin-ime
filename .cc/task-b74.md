# 任务：前三名收口——rank 3–4 三条抬进 top3（task-b74，closes: no）

Refs #183。b73 单里写明「排序权重、词库、相邻换位」归后续单，本单就做**排序侧抬名次**这一件。

## 背景

`#183` 现在只剩一条硬指标没过：full `top3` 0.994，门槛 0.995，**差 2 条**（b62 早就说过 top3 已零余量）。
召回线（`miss=4`、`miss_parse=1`）与 holdout `top1`（0.883 ≥ 0.881）都已达标，b72-r2 / b73 是 continue 线；
真正卡住阶段的是「已经在候选表里、但名次落在第 4 名及以后」的那 16 条。

b64 那单判的是 rank 1–2 的 61 条（第 2、3 名，本来就在 top3 内），对 top3 没有任何作用；本单只判 rank ≥ 3。

## 已核实事实（`origin/main = 73b1136`，`VERSION=0.2.47`，2026-12-12 06:1x 本机实跑）

命令与 summary 行（原样，`build/` 是 main 上 04:45 的构建，`73b1136` 相对 `7480f1a` 只动了 `.cc/task-b72-r2.md`，
`src/`、`data/`、`CMakeLists.txt`、`VERSION` 逐字节相同）：

```text
$ ./build/huixin-replay --log ~/.local/share/qingjian/records/input-log.jsonl \
    --mode full --weights-dir build/m9-weights --report /tmp/b74-full.tsv --report-detail
commits=2832 top1=0.977 top3=0.994 mrr=0.986 avg_rank=0.136 miss=4
miss_parse=1 miss_dict=3 miss_truncated=0

$ ./build/huixin-replay --log ~/.local/share/qingjian/records/input-log.jsonl \
    --mode full --weights-dir build/m9-weights --holdout 0.2 --report /tmp/b74-hold.tsv --report-detail
commits=554 top1=0.883 top3=0.939 mrr=0.916 avg_rank=0.890 miss=7
miss_parse=6 miss_dict=1 miss_truncated=0
```

1. `top3` 的门槛是比率，判定要换算成条数：`0.994×2832 = 2815.0`，实为 2816 条（2816/2832 = 0.99435）；
   **要过 0.995 需要 2818 条**（2818/2832 = 0.99506），即净增 2 条。
2. `--report` 里 `events==1` 的行才进 `commits`（口径同 b62 §2.1）。本机 rank 分布：

```text
rank0 2768  rank1 40  rank2 8  rank>=3 16  <0 4     合计 2836 = commits 2832 + 4（负名次不计入）
top3 内 = 2768+40+8 = 2816
```

   b73 单写的「full 2941 行 / `<0` 33」没过滤 `events==1`，两套数不能混用；本单只用上面这套，
   **agent 复跑后按自己的 awk 输出重新核对，不要抄这里的分母**。
3. 16 条 `full_rank ≥ 3` 逐条（`awk` 取 `keys / text / full_rank / first_text / first_kind / first_score-target_score`）：

```text
xian        仙             rank=3  first=先(F)        gap=0.579
xian        仙             rank=3  first=先(F)        gap=0.579
nyou        你又           rank=4  first=女友(F)      gap=0.311
gogntogn    个哦概念图哦功能 rank=5  first=过哦概念图哦功能(C) gap=0
shiu        谁             rank=7  first=似乎(C)      gap=0
nizlai      你再           rank=14 first=你再来(C)    gap=0
weilianjie  为连接         rank=20 first=未连接(S)    gap=1.007
zhutiyem    主题也没       rank=20 first=主题页面(S)  gap=1.354
jiuma       就吗           rank=20 first=舅妈(F)      gap=1.500
zuiyoujiu   最悠久         rank=20 first=最优就(S)    gap=1.344   （task-b72-r2 已判因）
quge        去个           rank=21 first=取个(F)      gap=1.542
jaingquang  景区昂         rank=29 first=啊经全国(C)  gap=0
smde        说明的         rank=34 first=什么的(C)    gap=0
dygwei      第一个为       rank=50 first=对应岗位(C)  gap=0
dinshi      但是           rank=-1 first=定时(C)      （task-b72-r2 已判因）
soudao      都到           rank=-1 first=搜到(F)      （task-b72-r2 已判因）
```

4. rank 3–4 这三条的分数构成（`--report-detail` 原值，八项顺序 `base/source/session/global/context/penalty/suppress/score`）：

```text
xian→仙    first=先  base=1.0000000000 source=0.7682926829 session=0 global=1.0000000000 → score=1.6536585366
           target=仙 base=0.4210526316 source=0.7682926829 session=0 global=1.0000000000 → score=1.0747111682
           差 0.579 全在 base；source/global/session 两侧一样，penalty/suppress/context 两侧都是 0
xian→仙    同上第二行事件：source=0.8571428571，base 仍是 1.0000000000 vs 0.4210526316，gap=0.579
nyou→你又  first=女友 source=word   base=1.0000000000 source项=0.7500000000 → score=1.1500000000
           target=你又 source=sentence base=0.7894736842 source项=0.2500000000 → score=0.8394736842
           差 0.311 来自 source 项（0.750 vs 0.250）与 base（1.000 vs 0.789）叠加
```

   即：**单字 `xian` 的两条事件纯粹输在 base 先验（1.000 对 0.421），学习侧 session/global 两侧都是 0/1.0，
   用户选过「仙」这件事没有出现在分数里**；`nyou` 那条输在整句源权重与 base 的叠加。
   这两处都是机制问题（同一串被选过的单字要不要进 base、整句源权重怎么定），不是个别键串的特判能解决的。
5. 探针与性能现状（同一次运行，机器上有并行构建，p99 需空闲复测）：

```text
huixin-session-probe  total=35 pass=35 fail=0
huixin-probe --cases tests/correction/cases.tsv  total=34 pass=34 fail=0
huixin-perf-probe --repeat 3  worst_p99=8.02ms worst_round=1/3 gate_ms=8.00 rounds_over=1 gate=0
```

## 要做

1. **只改排序侧**（`src/` 里产生 `base` / `source` 权重的那几处，或学习信号进入该串候选的路径）。
   目标：让第 4 名及以后、且与第 3 名分差 < 0.6 的那几条里，**至少 2 条进到 top3**；
   优先做成一个机制同时覆盖 `xian` 那两条（同串同目标）。
2. 机制必须对 full 与 holdout 同时成立；holdout 只做交叉核对，不许按 holdout 调参。
3. 判据（绝对条数为主，先算再改）：

```text
full  top3 条数 ≥ 2818（比率 ≥ 0.995）      top1 条数 ≥ 2768（比率 ≥ 0.977）
full  miss ≤ 4（miss_parse ≤ 1 不变差）      full avg_rank ≤ 0.136
hold  top1 ≥ 0.883、top3 ≥ 0.939、avg_rank ≤ 0.890
worse = 0：main 上 rank ≤ 2 的同一 keys+text，改动后必须仍 ≤ 2；有位移逐条列出来
session-probe 35/35；correction ≥ 34/34；perf 最差轮 p99 ≤ 8.00 ms（空闲复测，贴 main 对照）
```

4. `VERSION` 第三位 +1（开工时按当时 `origin/main` 的 `VERSION` 核对基数，现在是 `0.2.47`）。
5. 不许改 `tests/` 既有行的期望值；可以追加用例，但每行必须真跑过。

## 硬节奏（违反即停）

1. 第 1 次写文件必须发生在第 10 次 Bash 之前：先 `Write` 建 `docs/verification/b74.md` 骨架
   （`## 1. 口径`、`## 2. 现状明细`、`## 3. 原始输出`、`## 4. 改动与效果`、`## 5. 没做到的事`），
   并把上面那条 baseline summary 行贴进 §3。上一单（b64）173 次 Bash、一行文件没落地被判出队。
2. 第 2 轮之前必须把 `--report` 的 rank 分布与 16 条明细重新算出并贴进 §2；数字对不上先查列口径，不要先分类。
3. 每改一处立刻 `./scripts/build.sh`，然后复跑两份 `--report` + 逐行 worse 对比 + 探针 + perf，
   原始行随手贴进 §3。**不许攒到最后一次性写。**

## 交付物

- `docs/verification/b74.md`（五节齐全，`## 3. 原始输出` 里逐条贴：build 末 8 行、两份 `--report` 的 summary 整行、
  rank 分布与 16 条明细的 `awk` 命令与输出、worse 逐行对比、两条探针的 total 行、perf 的 worst 行）。
- §4 要写清：改了哪个文件哪个函数、哪一行、分数怎么变、覆盖的是哪几条（用 keys 指代）、为什么不是特判。
- `VERSION` 变更（第三位 +1）。

## 不许

- 不许写死键串或目标词的分支、不许往 typo 表/权重表里塞具体键值（这类改动审查一律打回）。
- 不许动召回线（切分、宽解、词库内容）、不许动 UI、不许改门槛数字或 `--holdout` 比例。
- 不许把 `events==1` 的过滤去掉来凑分母，不许剔除 miss。
- 不执行 `git push`、`gh pr create`、`gh pr merge`、`git switch main`；不许跑 `fcitx5`、`fcitx5-remote`、
  `dpkg`、`apt`、`systemctl`；不许动 `~/.config/fcitx5/` 与真实语料日志（只读）。
- 文档、注释、提交信息里不出现任何代理/IDE 工具名。

## 预算

最多 4 轮，构建最多 4 次。第 1 轮落文档骨架 + baseline；第 2 轮出明细表并落一处改动；
第 3 轮必须已复跑出 top3 条数（≥2818 或写明差几条）。到预算没达标就停，把实测与差多少写进文档，不硬撑。

## 交付状态

closes: no
