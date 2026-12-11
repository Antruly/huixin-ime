# 任务：holdout 首选补条——按分桶落地一处最小改动（task-b70，closes: no）

Refs #183 / #53 / #455。只做一件事：在**排序侧**改一处常量或一个分支，让 holdout 里
`full_rank==1` 的事件多出至少 3 条进首选。不改召回、不改评测口径、不动 UI。

## 背景

`#183` 七项门禁里只剩 holdout `top1` 不达标（`docs/verification/b62.md` §4.1：实测 0.866、门槛 0.881）。
b68 把 `full_rank==1` 的 25 条逐条判因写进了 `docs/verification/b68.md`，每桶都给了
「改点 / 预期救回天花板 / 对 full 侧的风险」。这一单就是照着那张清单动手。

**先看 b68 文档再改代码。** 那 25 条的分数构成（`base/session/global/context`）已经判过，
不要重新猜；文档里点名「取不到分」的条目（`ranked_` 与 `cands` 不同长）不在本单范围。

## 已核实事实（`origin/main` = `9288a62`，`VERSION=0.2.45`）

- 分数与名次同源：`src/pinyin_core.h:221` `const std::vector<RankedIndex> &rankScores() const`；
  `src/pinyin_core.cpp:1945` 注释写明「ranked_ 跟着 cache_ 一起重排，rankScores() 保持与列表同序」。
  所以名次差 = 分数差，不存在「排版 bug」这一路。
- 报表开关：`tools/replay.cpp:467` `struct Options`；`:505-506` `bool holdout` / `double holdoutRatio`。
  `--holdout 0.2` 与 `--report <tsv>` 可以同用（互斥表只挡 `--report-diff` 与 `--wide-cost`）。
- 磁盘权重从主工作区读：`--weights-dir build/m9-weights`（该目录 gitignore，只在主工作区存在）。
  worktree 里指到空目录会让数字塌掉，不是 main 坏了。

## 开工先量基线（不许照抄文档数字）

在 `origin/main` 上先跑一遍，把整行输出原样贴进文档：

```bash
./scripts/build.sh
./build/huixin-replay --log ~/.local/share/qingjian/records/input-log.jsonl --mode full \
    --weights-dir build/m9-weights --report b70_full_a.tsv
./build/huixin-replay --log ~/.local/share/qingjian/records/input-log.jsonl --mode full \
    --holdout 0.2 --weights-dir build/m9-weights --report b70_hold_a.tsv
```

b68 在 `cae16e8` 上量到 holdout `commits=554 top1=0.865 top3=0.933 avg_rank=0.939 miss=7`
（b67 合并后会有小幅变化，以你自己跑出来的为准）。

## 要做

1. 读 `docs/verification/b68.md` 的分桶表，按「预期救回天花板 ÷ 对 full 侧的风险」挑**一桶**。
   挑不出来的情况只有一种：文档没合进 `origin/main`——那就自己用 b68 的命令重跑一次报表，
   用一条 `awk` 把 `rank==1` 的事件按「差在哪一项」分桶（命令要贴全），再挑。
2. 只改那一处：一个常量、一个权重系数、或一个条件分支。**一次只改一处**，
   两处以上就判不出是哪一处生效的。
3. 改完重跑上面两条命令（报表写成 `_b.tsv`），逐行对比：

```bash
paste b70_full_a.tsv b70_full_b.tsv | awk -F'\t' '{a=$<名次列>; b=$<名次列+列数>; if(a!=b) print}'
```

   列号按报表实际表头填，把表头行一起贴出来。

4. 达标就交；不达标把实测写进文档并**说明这一桶为什么救不回来**，不要接着试第二桶
   （换桶是下一单的事）。

## 判据（绝对条数，不是比率）

分母不变（本轮不新增召回），所以按条数判：

| 项 | 要求 |
|---|---|
| holdout `rank==0` 条数 | 比基线 **≥ +3** |
| full `rank==0` 条数 | **不比基线少** |
| full `avg_rank` | 不高于基线（+0.005 以内算持平） |
| full 侧逐行 worse | **0 条**（基线 rank ≤3 的事件，改动后仍在 ≤3） |

四项全过才叫达标。任一项不过，如实写「未达标」并给差值。

## 不许

- 不新增/删除候选、不改召回路径、不改 `--holdout` 比例、不重新生成权重
- 不把具体键串、目标词、用户日志内容写进特判分支 / typo 表 / 权重表
- 不改 `tests/` 既有期望值，不改 UI，不改学习链路的持久化格式
- 不跑 `fcitx5`、`dpkg`、`apt`、`systemctl`；不 `git push`、不开 PR、不 `git switch main`
- 文档、注释、提交信息里不出现任何代理 / IDE 工具名

## 交付物

- 代码改动（一处）+ `VERSION` 0.2.45 → **0.2.46**
- `docs/verification/b70.md`，必须有 `## 3. 原始输出`（PR 正文自动摘这一节）：
  - 基线两条命令与整行输出；
  - 改动点（文件:行号 + 一句话）；
  - 改动后两条命令与整行输出；
  - 逐行对比的 `paste|awk` 命令与输出（含 worse 清单）；
  - `./scripts/build.sh` 末尾 8 行。
- `## 4. 结论`：四个判据逐条给「是/否 + 数字」，外加一句「这一桶的天花板与实际救回条数」。

## 预算

最多 3 轮，构建最多 2 次。第 1 轮出基线报表与挑桶结论；第 2 轮改代码 + 跑对比；
第 3 轮只补文档与结论。到预算没做完就停，把实测写进文档，写明缺什么。
