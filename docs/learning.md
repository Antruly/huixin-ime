# 会心学习模型：三层权重、边际递减与 Delete 分层降权

本文是 `src/core/global_learner.h`、`src/core/session_rank.h` 里学习参数的唯一口径说明。
所有数字都是 `LearnConfig` 的默认值，改参数时同步改这里。

## 1. 三层作用域

优先级从高到低：

| 层 | 存储 | 触发 | 排序位置 | 标记 |
|---|---|---|---|---|
| Context（上下文） | 会话排序器的上下文 bigram / 重打置顶 | 上下搭配、退格重打、撤回改选 | 最高，置顶优先于其余信号 | 命中时带 `●` |
| App（应用） | `learning/app-weights.tsv`，按 `inputContext->program()` 分桶 | 当前应用的干净选择、拼装、重打 | 插在上下文与全局之间 | 不带 `●`，不设 retop |
| Global（全局） | `learning/weights.tsv`（旧文件原样兼容） | 所有应用的干净选择、拼装、重打 | 最低 | 不带 `●`，不设 retop |

- 应用层按程序名分桶，不同应用互不影响；应用名为空（探针或旧调用方）时只写全局层。
- App 与 Global 只调整排序/提位，不写 `retop`，也不产生 `●`；`●` 仍只来自上下文重打与
  会话重打置顶。
- 一次干净选择同时写入 App（应用名非空时）与 Global 两层；App 的步长与权重都高于 Global。
- Context 沿用既有的上下文 bigram 与重打置顶机制，不新建持久化表。

## 2. 系数

全部定义在 `LearnConfig`（`src/core/global_learner.h`）：

| 符号 | 配置键 | 默认值 | 含义 |
|---|---|---|---|
| `step_ctx` | `stepCtx` | 0.30 | 上下文层单次增量起点 |
| `step_app` | `stepApp` | 0.06 | 应用层单次增量起点 |
| `step_global` | `stepGlobal` | 0.012 | 全局层单次增量起点 |
| `K_ctx` | `kCtx` | 1.0 | 上下文层边际递减常数 |
| `K_app` | `kApp` | 0.75 | 应用层边际递减常数 |
| `K_global` | `kGlobal` | 0.5 | 全局层边际递减常数 |
| `w_ctx` | `wCtx` | 1.70 | 上下文项在最终得分里的权重 |
| `w_app` | `wApp` | 0.75 | 应用项在最终得分里的权重 |
| `w_global` | `wGlobal` | 0.50 | 全局项在最终得分里的权重 |
| `wMax_ctx` | `wMaxCtx` | 1.0 | 上下文层权重封顶 |
| `wMax_app` | `wMaxApp` | 1.0 | 应用层权重封顶 |
| `wMax_global` | `wMaxGlobal` | 1.0 | 全局层权重封顶 |
| `window` | `consecutiveWindowSeconds` | 300 | 连续选择短窗口（秒） |
| `stepDel_app` | `stepDelApp` | 0.01 | 应用层 Delete 首次扣减 |
| `del_global` | `delGlobal` | 0.0005 | 全局层 Delete 固定扣减 |
| `floor_app` | `delFloorApp` | 0.001 | 应用层降权地板 |
| `floor_global` | `delFloorGlobal` | 0.0005 | 全局层降权地板 |

约束：`step_ctx > step_app > step_global`、`w_ctx > w_app > w_global`、`K_ctx > K_app > K_global`、
`stepDel_app > delGlobal`（20 倍）。`SessionRanker` 的默认打分权重与服务端对齐：
`kContextWeight = 1.70`、`kAppWeight = 0.75`、`kGlobalWeight = 0.50`。

## 3. 边际递减公式

对每个 `(scope, app(若有), pattern, target)` 累计选择次数 `n = picks`（本次选择之前的值），
第 `n+1` 次选择的增量为：

```text
delta(n+1) = step_scope * amp / (1 + n / K_scope)
amp = min(k, 3) / 3
```

- `k` 是同一词在 `consecutiveWindowSeconds`（默认 300 秒）内的连续选择次数，首次为 1。
  孤立一次（`k=1`）乘 `1/3`，仍大于 0；连续 2 次乘 `2/3`，3 次及以上乘 `1`。
- `n` 与 `picks` 是同一计数，跨重启保存在权重文件第 9 列。
- 权重封顶：`w = min(wMax_scope, w + delta)`；同一会话同一 `(pattern, target)` 只加一次会话数，
  但每次选择仍计入 `picks`，与原口径一致。
- 全局层默认数字：首次 0.012/3 = 0.004（与原 `etaSelect` 首击一致）；之后递减；
  连续第 5 次增量 0.001333 < 首次 0.004；第 10 次 0.000632、第 11 次 0.000571，
  均小于首次的 1/4（0.001）。应用层同公式，步长 5 倍。
- 半衰期仍是 30 天：`w *= 0.5 ^ (days / 30)`，读/写/结算前都会补齐衰减；重启不重置。
- 强信号（拼装 `assemble`、当场纠正 `retype`、会话结算的 `retract`/`split`）沿用
  `etaStrong=0.30`、`etaWeak=0.08` 与 `(1 - w/wMax)` 惯性项，不参与上述选择递减公式。

## 4. 最终得分

`SessionRanker::rank()` 的顺序：

```text
score = base
      + 0.20 * source
      + 0.60 * session
      - 0.50 * penalty
      + 1.70 * context      (w_ctx)
      + 0.75 * app          (w_app)
      + 0.50 * global       (w_global)
      - 0.35 * suppress
```

- App 项插在 Context 与 Global 之间；三层都按 `[0, 1]` 归一。
- 学习补词的基础分垫高对 App 与 Global 都生效（取两者较大值）。
- 提位（只挪位、不写 retop、不带 `●`）：App 一次选择进前 2、跨 3 个会话置顶；
  Global 一次选择进前 2、跨 5 个会话置顶。Context 重打置顶优先于两者。
- 重打置顶（`retop`）仍由 `SessionRanker` 判定，命中候选显示 `1●`；App/Global 不会产生 `●`。

## 5. Delete 分层降权

候选上按 Delete 时，会话撤销照旧清会话置顶/证据，同时作用 App 与 Global 两层：

- **App 层**：同一 `(app, pattern, target)` 的连续 Delete 次数记为 `hit = 1, 2, 3…`，
  本次扣减 `stepDel_app / hit`（`/1`、`/2`、`/3`…，首次最重，之后递减），
  `w_app = min(w_app, max(floor_app, w_app - stepDel_app / hit))`。
  再次选择同一个词会把连续计数清零。
- **Global 层**：每次固定扣减 `del_global`，不随连击次数变化，也不套用首次最重：
  `w_global = min(w_global, max(floor_global, w_global - del_global))`。
- 两层都有地板（`floor_app` / `floor_global`），一击不会清零；
  降权后仍写一条 `source=suppress` 的抑制条目（权重 0.30，按半衰期衰减），
  让候选立刻让位，仍可在重新选择后恢复。
- 没有正向权重的词只写抑制条目，与原行为一致。

## 6. 落盘格式与兼容

- `<data>/learning/weights.tsv`：全局层，格式不变，8 列（旧）或 9 列：
  `pattern target w nEff sessions first last source [picks]`，正向表在前、抑制表在后。
  旧文件照常读入，缺 `picks` 列时按 0 处理；不丢旧数据。
- `<data>/learning/app-weights.tsv`：应用层独立文件，首行注释
  `# huixin-app-weights v1`，每行 10 列：
  `app pattern target w nEff sessions first last source picks`。
  文件缺失当空表；写入走 `.tmp` + 原子 rename 并保留 `.bak`。
- `<data>/learning/undo.tsv`：撤销栈格式不变，仍只覆盖全局表；应用层不写撤销栈，
  Delete 连击计数只在内存。
- 应用层同样使用 30 天半衰期、每 pattern 最多 `maxTargetsPerPattern=8` 个目标、
  总条目上限 `maxEntries=2000`。
- `huixin-learn-report` 默认行为不变（只列 global，TSV 仍是原 8 列）；
  新增 `--scope global|app|all` 与 `--app <名字>`：
  `--scope app` 的 TSV 首列是 `app`（9 列），`--scope all` 首两列是 `scope app`（10 列，全局 app 记 `-`）。
- 原有保护全部保留：同会话同一对只计一次、退格作废待定选择、密码框整组不学、
  半衰期衰减、撤销栈、抑制按半衰期衰减。
