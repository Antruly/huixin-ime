你在仓库 ~/dev/huixin-ime 里工作。先读 `AGENTS.md`、`docs/verification/b14.md`、`src/session_rank.{h,cpp}`。

# 任务：B14b 在「不误伤」的前提下扩大会话学习的命中面

## 现状（b14 已合）

加门之后，同一语料逐条对比：

```
improved=7 worsened=3 unchanged=2926
avg_rank  base 0.530253 → session 0.529886
top1      base 0.771911 → session 0.773744
```

方向对了，但收益太小——只有真正被退格重打过的**目标原文**才吃加成，命中面太窄。

## 目标

把 `improved` 拉到 **≥ 20**，同时 **worsened ≤ improved/2**，且 `session avg_rank ≤ base`、`top1` 不低于 0.775。

## 允许的扩面手段（任选组合，逐个用报表验证）

1. **重打目标的前缀候选**：目标文本的前 k 个字也吃会话加成（k=1..2），系数按长度衰减
2. **retract / split 信号并入同一张门**：现在只有 retype 开闸，把 `queueStrong(Retract|Split)` 也计入
3. **同串多次输入**：同一 keys 在会话内被输入 ≥2 次且最终选了同一个词，给该词半强度加成
4. **惩罚保留**：负面证据不受门限制（现状），用来压住被删过的词

每加一条都要跑完整对比，并把数字写进 `docs/verification/b14b.md`：

```
./build/huixin-import --from ~/.local/share/qingjian/learning --to build/m9-weights --replace
./build/huixin-replay --log ~/.local/share/qingjian/records/input-log.jsonl --weights-dir build/m9-weights --mode base    --report /tmp/base.tsv
./build/huixin-replay --log ~/.local/share/qingjian/records/input-log.jsonl --weights-dir build/m9-weights --mode session --report /tmp/session.tsv
```

报告必须给出每一步的 `improved / worsened / unchanged`、两组 `avg_rank`、两组 `top1`，以及**哪一条手段有效、哪一条无效**（无效的可以撤掉）。

## 硬规则

- 不许碰用户桌面；不许 git commit / push / 开 PR / 合 PR
- 不改 τ 的默认值除非报表证明有必要；改了要说明
- `VERSION` 第三位 +1

## 做完了的标准

1. `./scripts/build.sh` 通过
2. 上面的对比报表：`improved ≥ 20`、`worsened ≤ improved/2`、`session avg_rank ≤ base`、`top1 ≥ 0.775`
3. `huixin-session-probe --cases tests/session/cases.tsv` 仍全过
4. `./scripts/check-deb.sh <deb>` 25/25
5. `docs/verification/b14b.md` + PR 正文贴原始输出
