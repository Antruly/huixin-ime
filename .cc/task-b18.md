你在仓库 ~/dev/huixin-ime 里工作。先读 `src/session_rank.cpp`（`noteRetype` / `decayed` / 排序段）与 `docs/verification/b16.md`。

# 任务：B18 一次重打就该置顶（用户实测不达标）

## 现象

用户实测：`yg` → 选「一股」→ 退格 → 重打 `yg` → 选「一个」→ 退格 → **第三次 `yg`，第一条仍是别的**；
要连续重打 3 次以上，「一个」才靠双轨置顶冒到第一。

期望：**同一串第一次纠错之后，下一次同串输入就该把新目标放第一**，不需要攒三次。

## 根因方向

1. 会话加成是累加的（`1 - exp(-λ·positive)`），单次 retype 的 `positive` 太小，压不过语言模型差值
2. τ=180s 的衰减把「几十秒内重打」的权重吃掉了一部分
3. 门（B14）保证了只对被重打目标生效，但也把强度上限压住了

## 改法（按优先级，都要有报表对比）

1. **重打即置顶**：记录 `(keys → target)` 的「重打意图」时，直接给该 target 在该 keys 下打一个**会话级置顶标记**（不是加权），有效期内该 keys 的第一候选强制是它；标记过期时间 = 90 秒，可配置
2. 置顶只在「候选里有该 target」时生效；没有就退回加权排序，不许造候选
3. 置顶不跨 keys、不跨词：只对完全相同的输入串生效
4. 置顶时第一候选的 label 仍是 `1●`，序号可见
5. 保留原加权逻辑作为兜底（置顶过期后靠权重）

## 验收（硬指标）

- `huixin-assoc-probe` 或新 `huixin-retop-probe`：
  - `retop: keys=yg target=一个 before_rank=<n> after_rank=0 ok=<0|1>` —— 重打一次后 must be 0
  - `retop: expire=<n>s after_expire_rank=<n>` —— 过期后回到加权排序
  - `retop: other_keys=... rank=<n>` —— 不影响其它输入串
- 真机用例（用户亲手，必过）：`yg` 选「一股」→退格→重打→选「一个」→退格→**第三次 `yg` 第一条就是「一个」，且带 `1●`**
- `huixin-replay` full top1 ≥ 0.968、holdout ≥ 0.881
- `check-deb` 25/25
- `docs/verification/b18.md` 贴原始输出

## 硬规则

- 不许碰用户桌面；不许 git commit / push / 开 PR / 合 PR
- `keyEvent` 里不许文件 IO；置顶表只在内存
- `VERSION` 第三位 +1
