你在仓库 ~/dev/huixin-ime 里工作。先读 `src/global_learner.{h,cpp}`、`src/session_rank.cpp`、`src/pinyin_core.cpp` 里 `matchesKeys()` 与候选注入路径。

# 任务：B66 全拼与简拼之间要互相传递权重（单向增强 + 简拼降权）

## 用户要求（原意）

1. 打**全拼**（`yigu`）选中「一股」后，**对应的简拼**（`yg`）也要给「一股」加权
2. 打**简拼**（`yg`）时如果选的是第 2、第 3 条而不是第一条，那么**原来第一条要适当降权**（不是清零，是让它下次不轻易占第一）
3. **全拼路径不受简拼侧的降权影响**——`yigu` 的首选不能被 `yg` 的降权拖下去

## 要做的

1. **表示归一**：为每个候选算出它的「键族」：
   - 全拼串的**首字母串**（`yigu` → `yg`）用音节切分得到，不许简单取每段首字母凑错
   - 该词的所有键（全拼、首字母串）共享同一份学习权重记录，但**分别记**（`keys → 词`），因为不同键的基线分布不同
2. **全拼 → 简拼 单向增强**：全拼选择成功时，除记 `(yigu → 一股)` 外，同强度记 `(yg → 一股)`（可乘一个略小于 1 的系数，例如 0.8，写进常量）
3. **简拼降权**：简拼下选择第 k 条（k ≥ 2）时：
   - 被选中的词照常加权
   - **原来的第 1 名**在同一简拼键下施加**抑制权重**（沿用 b29 的 suppress 机制，幅度比正向增强小，例如 −0.5×）
   - 抑制只作用于**该简拼键**，不许波及该词的全拼键
4. **全拼不受影响**：任何简拼侧的抑制都不得改变全拼键的排序；用一个断言证明
5. 全部走现有学习落盘与衰减（30 天半衰期），不新造存储格式

## 验收（硬指标）

新增 `huixin-xrep-probe`，逐行打印：
- `xrep: full=yigu pick=一股 then abbrev=yg rank_after=<n> ok=1`（简拼里「一股」名次上升）
- `xrep: abbrev=yg picked_rank=1 suppressed=中国 w_before=<x> w_after=<y> ok=1`（原第一被抑制）
- `xrep: full_key_unaffected keys=yigu rank=<n> same_as_before=1 ok=1`（全拼不受简拼降权影响）
- `xrep: no_cross_keys keys=zg rank=<n> unchanged=1 ok=1`（不串到无关键）
- `total=<n> pass=<n> fail=<n>`

另需：replay full top1 ≥ 0.974、holdout ≥ 0.866（不许回退）；learn/settings 探针全不回归；check-deb ≥ 35/35；`docs/verification/b66.md` 贴原始输出。

## 硬规则

- 不许碰用户桌面；不许 git commit / push / 开 PR / 合 PR
- `keyEvent` 里不许文件 IO
- 提交只加本单文件（不许 `git add -A`）
- `VERSION` 第三位 +1
