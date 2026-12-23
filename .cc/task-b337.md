你在仓库 ~/dev/huixin-ime 里工作。先读 issue #788 与 `src/core/pinyin_core.*` 的切分/解码路径（>16 键时的整串复算、`kMaxKeys` 类常量）、`src/fcitx5/huixin.cpp` 的 `keyEvent`（不许在按键路径做大分配）、`tools/perf_probe.cpp` 与 `huixin-replay --keys`（可测长串 p95/p99）。

# 任务：B337 长句解码超时保护：>16 键不再整串复算（p95 降到 main 的 ≤60%）

## 目标（对应 issue #788）

- 现状：17 键以上长串每次按键都整串复算，p95 约 17.37 ms（main 基线）
- 要求：超过阈值（建议 16 键，可配常量）时**只对最后 N 个键增量解码**（N 建议 4–6，写清），前面已解码部分复用缓存结果；候选质量不倒退（长句首条不变）
- 硬指标：**17 键以上 p95 ≤ main 的 60%**（即 ≤ 10.4 ms 量级，按实测基线算），并且 full/holdout 的 top1/miss 不下降

## 要做的

1. 长串增量解码：维护「已消费前缀 → 解码结果」缓存，按键时只解码尾部窗口；边界（退格、清空、切上下文）正确失效
2. `keyEvent` 内不做大块分配（沿用现有约束），缓存有上限（条数/键数）
3. 探针：`huixin-perf-probe`（或 replay）新增 `--long` 场景：20/24/30 键长串各跑 N 次取 p95/p99，输出 `long_p95`、`gate`（≤ main 60% 判定）
4. 质量回归：`huixin-replay` full/holdout 的 top1/miss/avg_rank 前后对比，不许下降
5. 文档 `docs/verification/b337.md`：阈值与窗口取值、前后 p95/p99、质量对比

## 验收（硬指标，贴原始输出）

- `long_p95` 与 `gate` 原始输出（贴前后两组数字）
- replay 质量指标前后对比贴出
- `./scripts/build.sh`、`check-deb`、`check-cli-selftest` 全过
- `VERSION` 第三位 +1

## 硬规则

- 不许碰用户桌面；不许 git commit / push / 开 PR / 合 PR；提交只加本单文件
- 文档不出现工具名与家目录绝对路径
