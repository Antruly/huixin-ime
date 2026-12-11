# [B72] 纠错通道漏捞 3 条：dinshi/soudao/zuiyo 逐条判因 + 一处落位

Refs #183。召回线剩下的 `cat=rank` 三条（`dict=hit`，词条在库）在候选表里根本找不到，
不是排序问题、是纠错通道没把目标捞进表。这一单只做这三条：判清各自卡在哪一步，只动一处。

## 实测基线（`origin/main` = `c9881b5`，`VERSION=0.2.47`，2026-12-12 04:5x，本机）

```text
$ ./build/huixin-replay --log ~/.local/share/qingjian/records/input-log.jsonl \
    --mode full --weights-dir build/m9-weights
commits=2832 top1=0.977 top3=0.994 mrr=0.986 avg_rank=0.136 miss=4

$ ./build/huixin-replay ... --holdout 0.2
holdout_from=2026-12-07T02:06:13+08:00 learning_commits=2353 holdout_commits=588 ...
commits=554 top1=0.883 top3=0.939 mrr=0.916 avg_rank=0.890 miss=7
```

`--miss-audit` 的三条（原样）：

```text
key=dinshi  target=但是  cat=rank  dict=hit  nbest=-1  triple=但是
key=soudao  target=都到  cat=rank  dict=hit  nbest=-1  triple=都到
key=zuiyo   target=最优  cat=rank  dict=hit  nbest=-1  triple=最优
miss_parse=1 miss_dict=3 miss_truncated=0
```

（`zuiyo` 只在 holdout 段是 miss；同一目标在 `--mode full` 的报表里 rank=0，说明差异来自 holdout 重算权重，
不是两套口径。）

`--report` 的行级基线（判据用绝对条数，不看比率）：

| 口径 | 行数 | `full_rank==0` | `<=2` | `<0` |
|---|---|---|---|---|
| full | 2941 | 2780 | 2828 | 33 |
| holdout | 588 | 490 | 522 | 8 |

## 已核实事实（先用探针复现，别按猜测改）

```text
$ ./build/huixin-probe --keys dinshi      # 21 条，前 3：定时 / 地暖是 / 地暖
$ ./build/huixin-probe --keys soudao      # 20 条，前 3：搜到 / 艘 / 搜
$ ./build/huixin-probe --keys zuiyo       # 20 条，前 3：最哟 / 最 / 嘴
$ ./build/huixin-probe --keys danshi      # 20 条，第 1 条就是 但是
```

- 三条目标都不在这 20 来条里，`都到`/`最优`/`但是` 一个都没有出现在候选表；`danshi` 一字之差就拿得到 但是。
- 三条分别对应：`i`↔`a` 替换（dinshi→danshi）、`s`↔`d` 替换（soudao→doudao）、漏一个 `u`（zuiyo→zuiyou）。
- `src/correction.h` 的 `Corrector::segments()` 注释写明「覆盖漏元音、多打字母、敲错一位三类」，
  `src/correction.cpp` 里 `segments()` 在 372 行起、`variants()` 在 286 行起。
  **要先查清这两路在这些串上到底返回了什么、结果在哪一层被丢掉**，再决定改哪里——别另起一套纠错。
- 合法串的解码路径必须与现在完全一致；`sigjiao`/`nio` 等其它 miss 不在本单范围。

## 判据（全部绝对条数，不看比率）

1. 三条里 **≥2 条离开 `-1`**（目标出现在候选表）且 **≥1 条进前 5**；剩下的那条若判定词库外/不可达，
   文档要给出代码位置与探针原始输出，不许一句「不可救」了事。
2. full `--report`：`full_rank==0` ≥ 2780、`<=2` ≥ 2828、`<0` ≤ 33。
3. holdout `--report`：`full_rank==0` ≥ 490、`<=2` ≥ 522。
4. `avg_rank` 不高于 0.136（full）/ 0.890（holdout）；逐行 worse = 0（同一 `keys+text` 不许从 ≤2 掉出去）。
5. `huixin-perf-probe --repeat 3` 最差一轮 p99 ≤ 8.00 ms。测量前确认机器空闲（没有别的构建/回放在跑），
   并同时贴一份同机 `main` 的 p99 做对照：两者差 ≤ 1.00 ms 视为持平，超门槛但持平 `main` 不算本单退化。
6. 本单不许改评测口径、门槛数字、`--holdout` 比例，不许把这三条从分母里剔掉。

## 硬节奏（违反即停）

1. **第 1 次写文件必须在第 10 次 Bash 之前**：`Write` 建 `docs/verification/b72.md`，
   含标题、基线命令与整行输出、3 行判因表空表头、§5 空节。
2. 判清 1 条就 `Edit` 填 1 行，不许攒到最后。
3. 判因表填完再动代码；只改一处，改完立刻 `./scripts/build.sh` + 重跑三条探针与两份 `--report`。
4. 预算用完还在分析 → 把已有判因与原始输出落进文档，写清哪条没判清、缺什么证据。

## 交付物

- `docs/verification/b72.md`：§1 口径、§2 三行判因表（`key` / `目标` / 读音 / 卡在哪一步
  （`严格切分 | 纠错变体 | 落位过滤 | 词库外`）/ 一行判语）、§3 原始输出、§4 改动与效果、§5 没做到的事。
- 一处代码改动（若判定三条都不可救，只交文档 + 代码位置证据也算合格结论）。
- `./scripts/build.sh` 与 `./scripts/build.sh --deb` 的末 8 行。

## 不许

- 不许一次动两处以上逻辑；不许调排序权重（那是 b70 的范围）；不许碰 `segments()` 之外的解析路径顺便重写。
- 不执行 `git push`、`gh pr create`、`gh pr merge`、`git switch main`；
  不许跑 `fcitx5`、`fcitx5-remote`、`dpkg`、`apt`、`systemctl`；不许动 `~/.config/fcitx5/`。
- 不改 `~/.local/share/qingjian/records/input-log.jsonl`（真实语料，只读）。
- 文档、注释、提交信息里不出现任何代理/IDE 工具名。

## 交付状态

closes: no
