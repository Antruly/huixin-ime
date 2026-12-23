你在仓库 ~/dev/huixin-ime 里工作。先读 `src/core/session_rank.*`（候选打分：`ranked.context`、整串吃完按键的判定、B17 r5 的「上下文加分只给整串吃完按键的候选」）、`src/core/pinyin_core.*` 的候选生成（部分消费 keys 的短候选如何进表）、`tools/probe.cpp --keys` 的输出字段（`rule=`/`source=`/消费长度），以及 `tools/key_probe.cpp`、`huixin-replay` 的 top1/miss 口径。

# 任务：B340 完整匹配优先——`shiba` 首条应是「是吧」，而不是只吃 `shi` 的「是」

## 用户反馈（附截图）

打 `shiba`，候选显示：

```
1 是      2 是吧     3 模四(si)八   4 模丝(si)芭   5 模斯(si)巴   6 模死(si)吧   7 模四(si)把
```

用户想打的是「是吧」（`shi`+`ba` 完整吃完 `shiba`），但第 1 位是只消费了 `shi` 的「是」。

> 「我想打的是『是吧』，为什么出现的是『是』在第一位」

## 口径

1. **完整匹配优先**：把按键串**完整吃完**的候选（消费长度 == keys 长度）排在**部分消费**的候选之前；部分消费的候选（如 `shiba` 下的「是」只吃 `shi`）不得占第 1 位，除非它有强信号（重打置顶 `1●`、同串重复选择置顶等既有置顶逻辑）
2. **不破坏既有行为**：
   - `nihao` 首条仍是「你好」（完整匹配）
   - 短串/无完整匹配时（例如 `shi` 只有「是」）不受影响
   - 简拼、双拼、纠错候选的既有排序规则不变
   - replay 的 full/holdout top1、miss、avg_rank 不下降（贴前后对比）
3. **与 b339 的关系**：b339 管「模糊变体只留 1 条」，本单管「完整匹配优先于部分匹配」，两者叠加后 `shiba` 应变成：`1 是吧  2 是  3 <一条最合适的模糊(si)候选>`（顺序以实测权重为准，但「是」不得在第 1 位）
4. **探针**：
   - `huixin-probe --keys shiba` → 首条「是吧」（`full_consume=1`），第 2 位「是」（`full_consume=0`）
   - `keys=nihao` → 首条「你好」不变
   - `keys=shi` → 首条「是」（无完整更长匹配，维持原状）
   - 断言：任何 `full_consume=0` 的候选不得排在 `full_consume=1` 的候选之前（除置顶信号外）
5. 文档 `docs/verification/b340.md`：规则、与置顶/模糊的优先级关系、探针输出、replay 前后指标

## 验收（硬指标，贴原始输出）

- `huixin-probe --keys shiba` 原始输出（前 5 行）与断言结果
- replay full/holdout 的 top1/miss/avg_rank 前后对比（不许下降）
- `./scripts/build.sh`、`check-deb`、`check-cli-selftest` 全过
- `VERSION` 第三位 +1

## 硬规则

- 不许碰用户桌面；不许 git commit / push / 开 PR / 合 PR；提交只加本单文件
- 文档不出现工具名与家目录绝对路径
