# 任务：M9-f 验收记录——按 #183 验收表逐项核对（task-b75，closes: no）

Refs #183。本单只交一份文档 `docs/verification/m9f.md`，不改任何源码、词库、测试与门槛。

## 背景

`#183` 的验收表此前一直按「未达标」对待（b74 单仍在追 full `top3` 差 2 条）。本轮在 `origin/main`
（`a17b99c`，`VERSION=0.2.48`）上复跑，`top3` 已到 0.995、`miss_parse` 已到 1，b72-r2 落进
`data/typos.tsv` 的那 5 行把此前 rank 3 的两条顶进了前 3。现在缺的不是改动，而是**一份能对账的验收记录**：
没有它，`#183` 只能靠口头判断能不能收口。

## 已核实事实（2026-12-12 08:2x 本机实跑，`origin/main = a17b99c`，`VERSION=0.2.48`）

`build/` 是 08:05 的构建；`a17b99c` 相对上一版只动了 `data/typos.tsv`、`VERSION` 与文档，`src/` 逐字节相同。

```text
$ ./build/huixin-replay --log ~/.local/share/qingjian/records/input-log.jsonl \
    --mode full --weights-dir build/m9-weights
commits=2832 top1=0.978 top3=0.995 mrr=0.987 avg_rank=0.132 miss=4
miss_parse=1 miss_dict=3 miss_truncated=0

$ ./build/huixin-replay --log ~/.local/share/qingjian/records/input-log.jsonl \
    --mode full --weights-dir build/m9-weights --holdout 0.2
rebuilt_weights=1049
commits=554 top1=0.884 top3=0.940 mrr=0.918 avg_rank=0.877 miss=7
events=561 top1_all=0.873 top3_all=0.929 mrr_all=0.906
miss_parse=6 miss_dict=1 miss_truncated=0

$ ./build/huixin-replay --log ~/.local/share/qingjian/records/input-log.jsonl --mode base
commits=2763 top1=0.767 top3=0.905 mrr=0.846 avg_rank=0.860 miss=73
```

`--report`（full）里只取 `events==1` 的行，rank 分布与 #183 的门槛换算：

```text
rank0 2770  rank1 43  rank2 5  rank>=3 14  <0 4     合计 2836 = commits 2832 + 4（负名次不进分母）
top3 内 = 2770+43+5 = 2818，2818/2832 = 0.99506 → 过 0.995
top1 = 2770/2832 = 0.97810 → 过 0.967
```

`build/m9-weights/learning/{weights,ngram}.tsv` 的 mtime 是 2026-12-11 09:59，本轮没被重写，
以上数字用仓库里现存权重即可复现。复跑时按自己的输出重算，不要抄这里的数。

## 要做

1. 建 `docs/verification/m9f.md`，五节固定：`## 1. 口径`、`## 2. 现状数据`、`## 3. 原始输出`、
   `## 4. 验收表逐项核对`、`## 5. 未达标项与残余缺口`。
2. §3 原样贴下列命令的**完整输出行**，每段带命令本身：
   - `./scripts/build.sh` 末 8 行（含 `warning:` 计数，按干净构建核，别照抄 0）
   - `./build/huixin-replay ... --mode full --weights-dir build/m9-weights` 的 `commits=` 与 `miss_parse=` 两行
   - 同上加 `--holdout 0.2` 的 `commits=`、`events=`、`miss_parse=` 三行
   - `./build/huixin-replay ... --mode base` 的 `commits=` 一行
   - `--report` 的 rank 分布（贴出你的 `awk` 命令与输出，`events==1` 过滤要看得见）
   - `./build/huixin-probe --cases tests/correction/cases.tsv` 的 `total=/pass=/fail=` 行
   - `./build/huixin-session-probe --cases tests/session/cases.tsv` 的 `total=` 行
   - `./build/huixin-perf-probe --log tests/replay/sample.jsonl --repeat 3` 的**每一轮**整行（`worst_p99`、`gate`），
     并在命令前先跑 `uptime` 贴 load average
3. §4 表格逐项对 `#183` 验收表（一行一项）：指标 / 要求 / 实测 / 判定。要求的原值：
   full `miss` ≤14、full `miss_parse` ≤5、full `top1` ≥0.967、full `top3` ≥0.995、
   holdout `top1` ≥0.881、session-probe 15/15、p99 ≤8 ms。
4. §5 只写**确实没过或没测到**的项：写清是「未达标」还是「本轮没测」，附原始行；不要替未来单下结论。
   若 p99 超线，必须同时贴 `uptime` 与同机 main 对照说明是否为负载所致，不许写「持平即放过」。

## 硬节奏（违反即停）

1. 第 1 次写文件必须发生在第 5 次 Bash 之前：先 `Write` 建 `docs/verification/m9f.md` 五节骨架，
   把上面 full `commits=` 行先贴进 §3（这条来自 main 实跑，可先占位，复跑后覆盖成自己的输出）。
2. 第 2 轮之前必须已经把 build、两份 `--report`、两条 probe 跑完；跑一条贴一条，不许攒到最后。
3. 全单最多 10 轮、构建最多 2 次。到预算没跑完就如实写「未测」，不要编数字。

## 交付物

- `docs/verification/m9f.md`（五节齐全，§3 每段含命令 + 原始输出行，§4 表格判定与 §3 行一一对应）。
- 不动 `VERSION`（本单不碰 `src/`、`data/`、`assets/`、`CMakeLists.txt`）。

## 不许

- 不许改 `src/`、`data/`、`tests/`、`scripts/`、`CMakeLists.txt`、`VERSION`、`build/m9-weights/` 下任何内容。
- 不许改门槛数字或 `--holdout` 比例，不许去掉 `events==1` 过滤凑分母，不许剔除 miss。
- 不许在仓库外写一次性脚本或用 `/tmp` 下的临时 python 做统计（只允许仓库自带的 `build/*-probe|replay` 与 shell 内 `awk`）。
- 不执行 `git push`、`gh pr create`、`gh pr merge`、`git switch main`；不跑 `fcitx5`、`fcitx5-remote`、
  `dpkg`、`apt`、`systemctl`；不动 `~/.config/fcitx5/` 与真实语料日志（只读）。
- 文档、注释、提交信息里不出现任何代理/IDE 工具名，也不写关闭关键字（issue 由人在收口时处理）。

## 交付状态

closes: no
