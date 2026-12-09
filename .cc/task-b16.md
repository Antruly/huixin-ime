你在仓库 ~/dev/huixin-ime 里工作。先读 `AGENTS.md`、`src/global_learner.{h,cpp}`、`src/session_rank.cpp`（`queueStrong` 里 `SignalKind::Selection` 目前直接 `return`）。

# 任务：B16 高频选择进全局学习（弱信号）

## 问题（用户实测）

`cs` 想打「测试」，选了不知道多少次，还是排第 3。原因是**普通选择根本没进学习**：
`queueStrong(SignalKind::Selection, …)` 第一行就 `return;`，全局权重只吃 retype/retract/split 这些强信号。
结果就是：你不犯错，它就永远不学。

## 改法

1. `Selection` 不再丢弃，改为**弱信号**：
   - 记录 `(keys, target)` 的出现次数，跨会话累计（用现有的 session id / app 维度）
   - 权重增量比强信号小一个量级（强信号 +0.02，选择从 +0.004 起）
   - 同一 (keys,target) 的对数增长：第 n 次增量 ∝ 1/sqrt(n)，防止刷分
2. 有效期与衰减：沿用全局半衰期（30 天），不新增参数
3. 上限：每个 keys 下最多保留 8 个 target，超出按权重淘汰
4. 只在「候选数 ≥2 且选中的不是第 1 条」时记弱信号——第 1 条本来就是默认，选了也没信息量
5. 不写日志噪声：还是 `source` 保持原样，学习记录另存

## 验收（硬指标）

- `huixin-learn-probe` 追加 `--scenario frequency`：
  ```
  同一 keys 连续选目标 1、3、5、7 次后，目标在该 keys 下的 rank 必须单调下降
  case: name=frequency picks=<n> rank_before=<a> rank_after=<b> ok=<1|0>
  ```
  1 次时允许不变；3 次必须进前 2；5 次必须第 1
- `huixin-replay` 全量 `top1` 不低于 0.796（session 模式）、留出段不低于 0.881
- `check-deb` 25/25
- `docs/verification/b16.md` 贴原始输出
- **真机用例**：连续 5 天（或 5 次重开应用）打 `cs` 选「测试」，第 5 次后 `cs` 的第一条必须是「测试」

## 学习要「干净」才作数（用户规则）

同一次输入（run）里，只要发生过退格、撤回或删后重选，这次的选择**不算学到**：

1. 上屏时先产生**待定 (pending)** 学习记录，不立刻落盘
2. 立刻退格删掉这次上屏 → 作废这条 pending，本次不学
3. 删掉后重打并选了别的词 → 只学最后那个（新）目标，旧的不学
4. 连续正常输入到下一次上屏（或超过 5 秒无退格）→ pending 转正，才真正计入权重
5. 强信号（retype/retract/split）不受影响，走原有路径

一句话：**没有退格干扰的一次选择，才配进权重表**。

## 硬规则

- 不许碰用户桌面；不许 git commit / push / 开 PR / 合 PR
- `keyEvent` 里不许文件 IO；写盘走既有异步保存
- `VERSION` 第三位 +1
