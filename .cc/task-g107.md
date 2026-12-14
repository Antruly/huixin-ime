# 任务：原串解码类三条少键串进前 3（g107，Refs #647）

closes: no

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

## 背景

b105-r4（PR #661，`d8f87b6`）把插入类两条 `henxiang → 横向`、`zhenyi → 争议`
从第 5 名提到第 2 名，`savable_top3` 40 → 42。#647 的 7 条里还剩三条停在 `rank=4`，
它们**不走**插入规则（不是 `rule=insert`），是原串自己解码出来的候选卡在第 4：

```text
before=gdong     text=滚动   rank=4
before=lduang    text=两段   rank=4
before=xxibidui  text=详细   rank=4
```

这三条进前 3，`savable_top3` 到 45，#647 的门槛（≥40）就留出了余量。

## 已核实事实

`origin/main = d8f87b6`（`VERSION` 0.3.21）。冻结数据根：`weights.tsv` sha256
`82dd9e9b76807eadff8a9fdcd2281929e2d4bffd4884cecf3eb5a162881ba899`，
`input-log.jsonl` sha256 `a48500705b9c30b7ef030d1e0a16dfc67d9a20c87d984dfcb597b26096113104`，
`XDG_DATA_HOME` 与 `--weights-dir` 都指这份拷贝。审查侧在 `d8f87b6` 实测：

```text
$ XDG_DATA_HOME=$FROZEN ./build/huixin-replay --log "$LOG" --retype-audit --weights-dir $FROZEN
retype_audit total=189 truncated=46 extended=8 typo=17 redo=118
retype_audit_savable audited=143 savable=61 savable_top3=42
```

三条的 `--keys`（同一冻结数据根，名次 0 起算，均为 `correction=false`、`rule=-`）：

```text
gdong     0 广东  1 股东  2 主动  3 感动  4 滚动  5 改动
lduang    0 路段个  1 路段  2 垄断  3 两端  4 两段  5 论断
xxibidui  0 信息比对  1 信息  2 学习  3 消息  4 详细  5 休息
```

对照（本轮不许退）：`henxiang` 的 `横向`、`zhenyi` 的 `争议` 现在都在第 2 名；
`shanc → 上传`、`yixiea → 一下`、`fanda → 放大` 都在第 2 名以内。

## 要做

1. 先判因，写进 `docs/verification/g107.md` §1：三条各自在哪一段候选表里生成、
   被哪一处排序压到第 4。逐条给 `src/core/pinyin_core.cpp` 的行号，别只写结论。
   注意 `gdong` 的第 0 名 `广东` 与第 4 名 `滚动` 都是 `rule=-`，`lduang` 第 0 名
   `路段个` 带尾字残片——先判清这三条是不是同一处成因，不同就分开写。
2. 只改一处入口，让这三条里**至少两条**落到 `rank <= 2`。不许按串特判：
   代码里不出现 `gdong`、`lduang`、`xxibidui` 字面量，不加串表，不动 `weights.tsv`。
3. 每改一处就复跑三条 `--keys`，原始输出贴进 §3.2，再决定下一步；不许一次改五处再量。
4. 冻结口径跑改前（任务分支起点构建）与改后的 `--retype-audit`，两段原始输出进 §3.1；
   full 与 `--holdout 0.2` 的 `--report-diff` 计数进 §3.3；21 组既有探针逐项进 §3.4；
   `./scripts/build.sh` 与 `./scripts/build.sh --deb` 末尾进 §3.5。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不改 `data/`、`assets/`、`tests/`；不动 `weights.tsv`、不改 `input-log.jsonl`。
- 不改 `savable_top3` 的 `rank <= 2` 口径，不换数据根，不挑子集。
- 不在 `/tmp` 的副本工程里做多组试验：上一轮整窗耗在副本里被信号杀掉，判「未产出改动」。
- 文档、注释、提交信息里不出现代理/IDE 工具名。

## 交付物

- `src/core/` 下的最小改动 + `VERSION` 第三位 +1（0.3.21 → 0.3.22）。
- `docs/verification/g107.md`，必须有 `## 3. 原始输出`（PR 正文会自动摘这一节）：
  - 改前 / 改后两段 `--retype-audit_savable` 原始行；
  - 三条 `--keys` 改前 / 改后各前 8 行；
  - full 与 holdout 的 `--report-diff` 五段计数；
  - 21 组探针逐项 `exit/total/pass/fail`；
  - `./scripts/build.sh` 末尾 8 行、`--deb` 出包文件名与 sha256。
- `## 4. 结论` 逐条核对硬门槛。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 60 轮，构建最多 8 次。第 10 分钟前先建 `docs/verification/g107.md` 骨架
（节标题 + 口径写满），再动 `src/`；第 30 分钟前必须有第一条 `--keys` 改后输出落地。
到预算还没达标，就在 §4 写清卡在哪条门槛、为什么，不许留「待填」。

硬门槛：`savable_top3 >= 45`；`savable = 61`、`audited = 143`、四桶
`truncated=46 / extended=8 / typo=17 / redo=118` 不变；`henxiang`/`zhenyi`
仍是第 2 名，`shanc`/`yixiea`/`fanda` 不退；full 与 holdout 两侧
`moved_out_of_top3=0`、`moved=0`；21 组探针 `total/pass` 与 `d8f87b6` 逐项相同。
