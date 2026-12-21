你在仓库 ~/dev/huixin-ime 里工作。先读 `src/core/session_rank.*`（会话贪心：上下文匹配、置顶、`contextWeight_`、`kContextChainWeight`、换上下文/清空时会话态如何置零）、`src/fcitx5/huixin.cpp` 里 `reset`/切应用/清空上下文对 `session` 的处理、`src/core/config.h`（新增配置项写法：ToolTipBool / ToolTipInt 及默认值）、`tools/session_probe.cpp`、`tools/context_probe.cpp`。

# 任务：B328 贪心（上下文）权重改成可配置的「长效渐进衰减」——不再一换上下文就全失效

## 用户原话（要点）

> 「贪心算法要添加一个配置，支持长效渐进式 降低效果，而不是一切上下文或是清空上下文直接全失效了，需要留存，可设置 1 小时或是 1 天 或是一周 等，渐进式降低效果，是需要在这个范围时间慢慢降低，或是设置字数，比如 1000 字以内渐进式，或是 10000 字以内，等等」

## 口径

1. **现状**：上下文贪心（会话级置顶/上下文加权）在切上下文、清空、切应用或会话重置时直接丢掉（全失效）。
2. **新增配置**（`config.h`，设置中心常规页可改；给默认值，别破坏老行为——**默认值 = 现行为：立即失效**；用户可选其它档）：
   - `GreedyDecayMode`：`off`（立即失效，默认）| `time`（按时间衰减）| `chars`（按字数衰减）
   - `GreedyDecayTime`：秒，预设 3600（1 小时）/ 86400（1 天）/ 604800（1 周）；滑条或下拉
   - `GreedyDecayChars`：字数，预设 1000 / 10000
3. **衰减语义**：权重 = 原值 × `factor(经过量)`，`factor` 从 1 线性（或指数，写清并用同一公式贯穿）降到 0：
   - `time` 模式：从最后使用/切换时刻起按 `GreedyDecayTime` 线性衰减，到 0 移除
   - `chars` 模式：从切换后开始统计**新上屏的字数**，在 `GreedyDecayChars` 字内线性降到 0
   - 衰减期内：该词仍参与贪心加分/置顶（幅度按 `factor` 缩小），不是直接清零；`factor` 降到 0 后条目移除
   - 衰减**不会**让权重变大；跨应用（app 变更）时同样适用（用同一份衰减态，除非用户设为 off）
4. **持久化**：衰减条目（词、原权重、上次用量、起始时间）需要跨「换上下文」保留——放内存会话态即可，但切应用/清空不能清；若要跨进程保留可写文件（可选，写清取舍；默认只内存）
5. **UI 可见**：`huixin-learn-report` 或探针能显示衰减中的条目与当前因子（如 `greedy_decay: word=就是 factor=0.42`）
6. **不回归**：`off` 模式必须与现行为逐字节一致（现有 session/context/retop 探针在默认配置下全过）

## 要做的

1. 配置项 + 衰减状态结构（条目表 + `factor()` 计算 + 定时/按量推进）+ 接入 `session_rank` 打分与置顶判定（按 factor 缩放）
2. 探针：`huixin-context-probe`（或新 `--decay`）断言
   - `off`：切上下文后上下文加成 = 0（与现行为一致）
   - `chars`+1000：切换后立刻打新字 → factor=1→0.9 附近仍有效；打满 1000 字 → factor=0，条目移除
   - `time`+3600：模拟时钟推进 1800s → factor≈0.5（权重减半但仍在）；3600s → 0 移除
   - 超期不复活、不放大；切应用保留
   - 设置中心/配置读取：`GreedyDecayMode` 非法值回退 `off`
3. 文档 `docs/verification/b328.md`：配置表、公式、探针输出

## 验收（硬指标，贴原始输出）

- 新探针与 session/context/retop/smartpunct 回归探针全过（贴 total/pass 与关键行）
- `./scripts/build.sh`、`check-deb`、`check-cli-selftest` 全过
- `VERSION` 第三位 +1

## 硬规则

- 不许碰用户桌面；不许 git commit / push / 开 PR / 合 PR；提交只加本单文件
- 文档不出现工具名与家目录绝对路径
