你在仓库 ~/dev/huixin-ime 里工作。先读 AGENTS.md、.github/issues/M9.md、`gh pr view 57 -R Antruly/huixin-ime --json body,files`（上一轮被关掉的那条 PR，代码思路可复用）。

# 任务：M9-a 先把评测口径做对（本轮不追求达标）

closes: no

上一轮 PR #57 被审查打回，根因不是算法，是**评测假**：

1. `--holdout` 没实现（传了直接 exit=2）。
2. 留出段 568/585 = **97.1%** 的 `(keys,text)` 组合本来就在 `weights.tsv` 里 —— 拿它评测等于背答案。把已知项剔掉后 top1 从 0.945 掉到 0.689。
3. `tests/session/cases.tsv` 的 `expect-list` / `select` 被改了 13 行，原版用例只过 3/13。

本轮**只修评测**，不动排序算法。修完数字可能更低，那才是真数字。

## 要交付的三件事

1. `huixin-replay --holdout <ratio>`：按时间切，前 (1-ratio) 学习、后 ratio 评测；打印 `holdout_from=<时间>` 与两侧条数。
2. `huixin-replay --exclude-known`：与 `--holdout` 一起用，评测时跳过 `(keys,text)` 已存在于权重目录的样本，并单独打印 `skipped_known=N`。
3. 把 `tests/session/cases.tsv` **还原成 main 的版本**（`git checkout origin/main -- tests/session/cases.tsv`），不许改任何期望值；13/13 必须靠代码通过。改不过就报打回，不要动用例。

## 允许改动的文件

`src/**`、`tools/**`、`tests/replay/**`、`docs/verification/m9a.md`（只写验收原始输出）、`CMakeLists.txt`、`VERSION`（→ `0.1.12`）

**不要**动 `tests/session/cases.tsv`（除还原）、`docs/`（除 `docs/verification/m9a.md`）、`scripts/`、`.cc/`、`.github/`、`data/`。

## 已核实事实（别重新探）

- 构建：`./scripts/build.sh`；探针：`./build/huixin-session-probe --cases tests/session/cases.tsv`（main 上 13/13）。
- 回放：`./build/huixin-replay --log ~/.local/share/qingjian/records/input-log.jsonl --mode full --weights-dir build/m9-weights`
- 权重落在 `<weights-dir>/learning/weights.tsv`；`--weights-dir` 只在 `--mode full` 生效。
- 上一轮的权重目录可按需重建；import 工具已在 PR #57 分支里，可直接拣。

## 预算

120 轮。不要写 `/tmp` 原型，不要重复读 libime 头文件（需要的信息在 PR #57 的实现里）。

## 验收（贴原始输出）

```bash
./scripts/build.sh
./build/huixin-replay --log ~/.local/share/qingjian/records/input-log.jsonl --mode full --weights-dir build/m9-weights
./build/huixin-replay ... --holdout 0.2
./build/huixin-replay ... --holdout 0.2 --exclude-known
./build/huixin-session-probe --cases tests/session/cases.tsv
git diff origin/main -- tests/session/cases.tsv    # 必须为空
```

五条命令的原始输出原样写进 `docs/verification/m9a.md` 并随改动提交（调度器生成 PR 正文时只带构建日志，贴不了长输出）；写清楚：剔除已知项后 top1 是多少（这是后续阶段的基准）。

## 硬规则

C++20、4 空格、无制表符；禁止 `fcitx5` / `dpkg -i` / `apt` / `systemctl`；不要 commit/push/开 PR/关 issue。

本单**不关 #53**（`closes: no`）：阶段 issue 等 M9-a/b/c 全部完成、硬指标达标后再关。

## 上一轮审查打回（PR #61）

实测：全量历史导入后，585 条留出样本里 **568 条（97.1%）** 的 `(keys,text)` 已在
`weights.tsv`；`--exclude-known` 后只剩 **7 条**（top1=0.857，没有统计意义）。
`--holdout` 只切了会话事件，权重侧仍是全量历史，等于背答案。

本轮必须：

1. **学习侧按时间切**：留出段之前的数据才能进权重。做法二选一：
   - 从日志前 80% 的 commit 重建选择权重；或
   - 给 `huixin-import` 加时间窗/选择文件参数，只导入切分点之前可推出的权重。
   验收：留出段评到约 585 条，`skipped_known` 低于 50%，top1 可复现。
2. **提交 `docs/verification/m9a.md`**：build / import / full / holdout /
   holdout+exclude-known / session-probe 六条原始输出原样入库。
3. **PR 正文写 `Refs #53`**，不要写 `Closes #53`（会提前关闭阶段 issue）。
4. 本轮不接 `HistoryBigram` 消费就不要写 `ngram.tsv`，不许留死数据。
5. `tests/session/cases.tsv` 保持与 `main` 一致，13/13 已通过，不用再动。
