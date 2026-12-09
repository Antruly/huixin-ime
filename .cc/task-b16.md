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

## 第 2 轮补充（审查打回，上一轮 PR 只缺证据，没缺实现）

上一轮分支的构建、探针、打包都过了（`check-deb` 28/28、replay full `top1=0.968`、
holdout `0.881`、session `0.796`、perf `p99=1.96ms`、deb `0.1.44`），
代码路径也在（`noteSelection` / `queueSelection` / `SelectionInfo`），打回只因下面四条：

1. **`huixin-learn-probe --scenario frequency` 没做**。现在 `--help` 只认 `--cases`，
   没有任何用例走到 `GlobalLearner::noteSelection`，所以「选 5 次排第 1」这件事**没有任何证据**。
   必须按 issue #206 的输出格式逐行打印：
   ```
   case: name=frequency picks=<n> rank_before=<a> rank_after=<b> ok=<1|0>
   ```
   判定：1 次允许不变；3 次进前 2；5 次第 1；`rank_after` 随 picks 单调不升。
   数据目录用 `--dir build/…`，绝不写用户目录。
2. **`docs/verification/b16.md` 不存在**。上一轮 PR 正文自己写着「缺 docs/verification/b16.md」。
   这一轮必须随 PR 入库，放 `./scripts/build.sh`、frequency 探针、`huixin-replay` 三组
   （base/session、`--mode full --weights-dir …`、`--holdout 0.2`）、`check-deb` 的原始输出，
   `## 4. 结论` 逐条对验收点写「过 / 未验证」。
3. **PR 正文的 `Closes` 写错成 #203**（那是已合并的文档 PR）。本任务对应 issue 是 **#206**。
4. `src/global_learner.cpp` 里 `applyCapLocked` 的右花括号和 `applyPatternCapLocked` 的定义
   挤在同一行（`}void GlobalLearner::applyPatternCapLocked() {`），拆成两行。

做法：先让 frequency 探针跑通贴出 `picks=1/3/5/7` 四行，再写验收文档，最后补 deb 与 replay。
文档边跑边写，不要留到最后补。

## 预算

最多 12 轮，构建最多 3 次。第 6 轮之前 frequency 探针必须能跑通并贴出输出，
第 9 轮之前 `docs/verification/b16.md` 必须写完。
