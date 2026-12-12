# 任务：修正串段再抬 2 条进前三——savable_top3 16 → ≥18（b83，Refs #494）

closes: no

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

## 背景

PR #511（b78 第 2 轮，`13573b7`）把修正串候选从「按串分块」改成「按名次轮转」，`savable_top3` 13 → 16，
掉出前三 0 条。离 #494 的验收线 ≥18 还差 2 条，两条都停在第 4 名（`rank=3`）：

- `before=jainquan`（`after=jiaquan`）→「加权」在 `--keys jaiquan` 第 4 名；
- `before=pign`（`after=pin`）→「拼」在 `--keys pign` 第 4 名。

本单只把这两条各抬一位，`full` / `holdout` 与其他 39 条一条都不许动差。

## 已核实事实

本节数字都在 `origin/main` `13573b7` 上由审查侧实跑过，开工先复跑核对，必须逐字一致。

- 语料只读：`~/.local/share/qingjian/records/input-log.jsonl`。
- 审计基线（退出码 0）：
  ```text
  $ ./build/huixin-replay --log ~/.local/share/qingjian/records/input-log.jsonl \
      --retype-audit --retype-unlocated | tail -3
  retype_audit total=189 truncated=46 extended=8 typo=17 redo=118
  retype_audit_savable audited=143 savable=41 savable_top3=16
  retype_unlocated audited=143 located=41 invalid_keys=3 empty_decode=0 target_missing=99 other=0
  ```
- 41 条当前名次分布（`rank` 从 0 起，`rank<=2` 才进前三）：
  `rank0×10  rank1×5  rank2×1`（合计 16）`rank3×2  rank4×2  rank5×4  rank6×1  rank7×1  rank8×2
  rank10×3  rank11×1  rank12×1  rank16×1  rank17×1  rank18×1  rank19×1  rank22×1  rank28×2  rank30×1`。
- 两条目标的当前候选表（`./build/huixin-probe --keys <串>`，序号 0 起）：
  ```text
  jaiquan  0 阿吉全(swap, source=ajiquan)  1 甲醛(swap, jiaquan)  2 阿吉(swap, ajiquan)
           3 加权(swap, jiaquan)           4 啊(swap)              5 家犬(swap, jiaquan)
  pign     0 平(swap, source=ping)         1 品(segment, pin)      2 凭(swap, ping)
           3 拼(delete, pin)               4 瓶(swap, ping)        5 贫(delete, pin)
  ```
  这两条与 b78 抬起来的 3 条不是一类：那 3 条是被**别的串**整块压住，这两条是被**同一个修正串段里
  排在前面的高频单字 / 短串**压一位——`加权` 要越过 `阿吉`，`拼` 要越过 `凭`。
- 底线：`--keys bnush` 里 `部署` 现在是第 3 名（`rank=2`），正好卡在 top3 边缘，**不许动它**。
  b78 的 §5 记了 4 条被实测回退的路径（召回前置按分择优、碎词扣分、多字优先名额扫描、
  修正串按 libime 句子分归并），前三条都先撞 `部署`，第四条撞 holdout `keyogn → 可用 0→6`。
  本单不要再走这四条，也不要用「按分数整体重排」一类会动到原串段的尺子。
- full 基线（`--weights-dir` 必须指主工作区 `/home/zwy/dev/huixin-ime/build/m9-weights`，worktree 里那份是空的）：
  ```text
  commits=2834 top1=0.978 top3=0.995 mrr=0.987 avg_rank=0.131 miss=2
  events=2836 top1_all=0.977 top3_all=0.994 mrr_all=0.986
  miss_parse=1 miss_dict=1 miss_truncated=0
  ```
- holdout 基线（`--holdout 0.2`）：
  ```text
  rebuilt_weights=1049 commits=559 top1=0.882 top3=0.946 mrr=0.918 avg_rank=0.680 miss=2
  events=561 top1_all=0.879 top3_all=0.943 mrr_all=0.915
  ```
- `VERSION` 基数**开工时现读**（`cat VERSION`，本单落笔时是 `0.2.51`），改 `src/` 就第三位 +1，
  第二位不许动。b81 若先合会把它抬到 `0.2.52`，照现读值走。

## 要做

1. 一处通用机制，把 `加权`、`拼` 抬进各自候选表的前三（`rank<=2`）。方向自选
   （例如修正串之间的先后改按串的首条得分 / 目标词长 / 该串在权重表里有无排序），
   但必须**所有串同一套规则**，不许出现具体键值、汉字、词的分支，也不许对 `jaiquan` / `pign` 单独处理。
2. 41 条逐条不许变差：现在 `rank<=2` 的 16 条保持 `rank<=2`，其余 25 条名次只许不变或前移。
3. full / holdout 不许倒退（`top1`、`top3`、`miss_*` 逐项不低于上面基线），full 两份 tsv 逐行比 `worse=0`。
4. `VERSION` 第三位 +1。
5. `docs/verification/b83.md` 六节：`1 口径` / `2 改动点与不变量` / `3 原始输出` / `4 41 条逐条结果` /
   `5 结论` / `6 没做到的事`。

## 验收（缺一条就是没做完）

1. `--retype-audit --retype-unlocated | tail -3`：`savable_top3` **≥18**，`savable` 仍 41，`located` 仍 41。
2. 41 条逐条 `旧 → 新` 表：新进前三的点名，**掉出前三 0 条、名次变差 0 条**。
3. `--keys jaiquan | head -4`、`--keys pign | head -4` 里目标在**前三**（贴原始行，不许只写结论）。
4. `--keys bnush | head -4` 里 `部署` 仍在 `rank<=2`。
5. full / holdout 两个汇总行 + 两份 tsv 逐行比的 `better` / `worse` 计数；`worse` 里名次掉 ≥5 的要逐条列出并说明。
6. correction `total=34 pass=34 fail=0`、session `total=35 pass=35 fail=0`、`check-deb.sh total=36 pass=36`。
7. p99：先 `uptime`；1 分钟负载 ≥1.0 就记为「忙机不可测」写进 §6，不许拿忙机数字判过。
   空闲时 `huixin-perf-probe --repeat 3` 三次整行 + 最差轮 `worst_p99`，最差 ≤8.00 ms。

## 不许

- 不改 `tools/replay.cpp`、`tests/`（新用例除外）、`data/`、`build/m9-weights/`、`.github/`；
  不放宽验收门槛、不改分母口径。
- 不走 b78 §5 记的四条已回退路径（会撞 `部署` 或 holdout `可用`）；不按分数整体重排原串段。
- 不针对具体键值、具体汉字、具体词加特判；不按 `after` 反查词典或日志凑名次。
- 不在 `keyEvent` 里加 IO / 网络 / 大分配。
- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 文档、注释、提交信息里不出现代理 / IDE 工具名；不许写关闭关键字（#494 由审查侧在达标后处理）。

## 交付物

- `src/` 最小改动（只这一处机制）+ `VERSION` 第三位 +1。
- `docs/verification/b83.md`，`## 3. 原始输出` 至少包含本单「验收」1–6 的原始行。
- **不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算（硬节奏。上一单连续 3 轮都死在「缺验收文档」，代码连同整轮一起丢）

墙钟 45 分钟（`scripts/supervisor.sh:94` 的 `timeout 2700`），构建最多 3 次。

- **第 10 分钟前**：先建 `docs/verification/b83.md` 骨架（六节标题 + §1 口径写满），再碰 `src/`。
  调度器的交付自检只认 `docs/verification/` 本轮有改动，没有文档整轮判废，代码也不进 PR。
- 第 25 分钟前：`src/` 改完、`./scripts/build.sh` 通过，跑出第一条真实「旧 → 新」对比行。
- 第 40 分钟前：41 条表 + full / holdout 数字落进文档。
- 到第 40 分钟仍不够 18，就把试过的方向、41 条谁进谁出写进 §6 交判死文档，代码留在工作区，
  不要空手结束，也不要改任务范围。
