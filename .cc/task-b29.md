你在仓库 ~/dev/huixin-ime 里工作。先读 `src/session_rank.cpp`（置顶表、sessionBoost）、`src/global_learner.{h,cpp}`（权重落盘）、`src/huixin.cpp`（`keyEvent` 里 Delete/Backspace 分支与候选选择）。

# 任务：B29 候选上按 Delete 移除学习权重（撤销学错的置顶）

## 用户要求

`zg` 现在第一条是「中国」——被学进去了，但他要的是「这个」。需要一个**当场撤销**的手段：

- 候选条上按 **Delete** → 把该词在这个输入串上积累的权重**移除**
- 置顶（`1●`）和全局加成同时撤销
- 撤完再打同一个串，该词回到「没学过」的位置

## 要做的

0. **两种情况都要管**（用户补充）：
   - **有学习权重** → 清零（撤销）
   - **没有学习权重**（它本来就靠词典/语言模型排第一）→ 施加**抑制权重**（负向），让它下次不再占第一；抑制也按现有半衰期衰减，不是永久拉黑
   - 探测不到是否有学习权重时，直接走「抑制」分支，效果一致
1. **Delete 语义**：候选窗有候选时，`Delete`（不是 Backspace）作用于**当前光标所在候选**（默认第一条）：
   - 删除该 `(keys → 词)` 的会话加成与置顶标记
   - 删除全局权重里同一 `(keys, 词)` 的条目（写盘遵守现有节流，不许每次按键写文件）
   - 不删词典、不删用户短语、不影响其它词
2. **实时生效**（用户补充）：按 Delete 后**当次候选窗立刻重排**——被撤的词当场下移，下一条顶到第一，不需要退格重打
   - 重排后光标留在第一条
   - 被撤的词当次仍在列表里（可后悔），但标记去掉
3. **防误触**：
   - 两次 Delete 之间至少 **1 秒** CD，CD 内的按击直接忽略（不吞字符、不报错）
   - **一次输入（同一次组句/上屏周期）最多撤 3 个词**；要撤更多必须下次重新打
   - 计数在「重新起串」或「上屏」时复位
4. **不许误伤**：Delete 只在「有候选窗」时生效；无候选时按 Delete 照旧交给应用（删字符）
5. 撤销动作本身**不进学习**（不当作负面样本累加，只是清零/抑制）
6. 文档写清：这是「撤销/抑制」，不是「屏蔽」，该词随时还能被打出来

## 验收（硬指标）

新增 `huixin-unlearn-probe`：
- `unlearn: keys=zg word=中国 before_rank=0 after_rank=<n> ok=1`（撤销后不再是 0）
- `unlearn: keys=zg pinned_before=1 pinned_after=0 ok=1`
- `unlearn: other_keys rank unchanged ok=1`（不影响别的串）
- `unlearn: no_candidate delete_passthrough=1 ok=1`（无候选时 Delete 不吞）
- `total=<n> pass=<n> fail=<n>`

另需：replay full top1 ≥ 0.974、holdout ≥ 0.881 不回归；session 30/30、punct 75/75 不回归；check-deb ≥ 29/29；`docs/verification/b29.md` 贴原始输出。

**真机用例**（人做）：`zg` 首条「中国」→ 按 Delete → 再打 `zg`，「中国」不在第一。

## 硬规则

- 不许碰用户桌面；不许 git commit / push / 开 PR / 合 PR
- `keyEvent` 里不许文件 IO（撤销入待写队列，节流落盘）
- `VERSION` 第三位 +1
