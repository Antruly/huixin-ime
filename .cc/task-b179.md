你在仓库 ~/dev/huixin-ime 里工作。先读 `data/prof-*.tsv`、b122 引入的专业词库包加载代码、`tools/perf_probe.cpp`、`docs/verification/b122.md`。

# 任务：B179 专业词库包扩容 50 → 2000 条/包（M12 收尾）

## 背景

b122 落地的三包专业词库（code / med / law）每包只有 50 条占位，路线图写的是 2000 条/包。现在能加载但不够用。

## 要做的

1. 每包扩到 **≥2000 条**，格式与现有 tsv 完全一致（列定义不改）
2. 内容真实可用、去重、无单字词：分别覆盖编程术语、常见病名/症状/检查/药品通用名、法条名/程序/责任类型/合同术语
3. 新词只在**用户显式开启该包**时注入，默认关闭（与 b122 一致）；关闭时 replay 与 main 逐项相同
4. 注入后性能不退化：`huixin-perf-probe` p99 不比开包前差 >0.3ms
5. 加上限保护：超过 `kMaxProfessionEntries`（自己定，例如 5000）拒绝加载并打日志，不许静默截断

## 验收（硬指标，逐行贴原始输出）

- 三包各 `size=2000+ bad=0`；全关闭时注入 `count=0`
- 开 code 包后给出 3 条具体 keys→词 命中断言
- `huixin-perf-probe` 开包前后 p99 对比行
- replay full/holdout 与 main 逐项相同
- `check-deb` 全过 + deb 内三个 tsv 字节数
- `docs/verification/b179.md` 含五节与原始输出

## 硬规则

- 不许碰用户桌面；不许 git commit / push / 开 PR / 合 PR
- 提交只加本单文件（不许 `git add -A`）
- `VERSION` 第三位 +1
