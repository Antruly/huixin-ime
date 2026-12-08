你在仓库 ~/dev/huixin-ime 里工作。先读 `AGENTS.md`、`docs/PLAN.md` 第 3 节（会话贪心 / 双轨 / 纠错），再看 `src/session_rank.cpp`、`src/huixin.cpp` 的 `commitCandidate`。

# 任务：B13 学习闭环的可测性——证明「退格重打」真的把目标词推上去了

## 背景

核心机制（会话加权 τ=180s、双轨展示、纠错信号、全局半衰期）早就写完了，但**没有一条证据**
证明它在真机上有效：`huixin-replay --mode session` 与 `--mode base` 的历史数字曾经完全相同。
这一单只做「让它可测」，不加新玩法。

## 交付

### 1. `huixin-learn-probe --scenario retype`

用真实 libime + 真实 SessionRanker，在内存里跑序列：

```
键入 huaxue → 不选，退格清空 → 重新键入 huaxue → 选中「化学」
再做一次：键入 huaxue → 断言「化学」的 rank 严格小于第一次
```

输出固定前缀：
- `case: name=retype rank_before=<n> rank_after=<n> ok=<0|1>`
- `case: name=retract ...`（上屏后撤回再重选，同样断言 rank 下降）
- `case: name=split ...`（拆字拼装：分两次选完目标词，断言下一次整体输入时 rank 下降）
- `total=<n> pass=<n> fail=<n>`

三条都不许「本来就第一」——用例必须选一个初始 rank ≥ 3 的目标词，否则视为无效用例（fail）。

### 2. `huixin-replay --mode session --diff base`

在现有 replay 上加一个 `--diff <mode>`：同一次回放跑两遍，输出按事件类型的差异：

- `diff: retype n=<n> improved=<n> worsened=<n> unchanged=<n>`
- `diff: retract n=<n> improved=<n> worsened=<n> unchanged=<n>`
- `diff: top1 base=<x> session=<y> delta=<±z>`

要求：差异为零时也要明确打印 `delta=0.000`，不许静默。

### 3. `docs/verification/b13.md`

贴两条命令的原始输出；若 `diff` 显示 delta=0，**如实写下**并说明下一步要查什么，不许粉饰。

## 硬规则

- 不许碰用户桌面（`fcitx5` 等）；不许 git commit / push / 开 PR / 合 PR。
- `keyEvent` 里不许文件 IO。
- `VERSION` 第三位 +1。

## 做完了的标准

1. `./scripts/build.sh` 通过
2. `huixin-learn-probe --scenario retype` 三条用例全过，贴原始输出
3. `huixin-replay --diff base` 贴原始输出（含 delta）
4. `./scripts/check-deb.sh <deb>` 25/25
5. PR 正文含上述原始输出与 `docs/verification/b13.md`
