# 任务：长句增量解码（b337 第 2 轮，Refs #1398 / #788）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。`##` 七节不要增减。

## 背景

第 1 轮 PR #1403（分支 `task/task-b337-1223111244`，commit `2b49d10`）打回，两条阻断：

1. **CI 双构建编译失败**：`src/core/pinyin_core.cpp` 相关改动调用了
   `libime::PinyinContext::clearContextWords()` / `setContextWords()`（9 处），
   本机 `~/.local/opt/huixin-deps` 头文件是 libime 1.1.15（这两个接口 `@since 1.1.13`），
   22.04 / 24.04 系统 libime 没有，CI `build (ubuntu-22.04)` / `build (ubuntu-24.04)` 均红。
   本机 `./scripts/build.sh` 通过掩盖了它。
2. **#788 硬指标未达**：验收是「同窗口配对：17 键以上桶 p95、p99 都 ≤ main 的 60%」，
   桶按整串长度分（issue 表里 n=18/24/32 键，本机实测所有逐键样本 p95 = 17.09/16.30/17.37 ms，
   门槛约 ≤10.2 ms）。第 1 轮探针只统计按键位置 ≥17 的样本（`long_sample_start=17`），
   而 main 在那个窗口本来只有 ~3.35 ms；真正慢的是长串前 16 键的整串复算。

## 已核实事实

审查侧在 /tmp worktree 两侧各自 `./scripts/build.sh`，同窗口 `--long --repeat 3`
（把每长度桶的全部逐键样本 p95 一并打出；第 1 轮探针的 `long_all_p95` 是同量级）：

```text
main（origin/main 386b850，探针用本分支 tools/perf_probe.cpp 重编，只切探针）：
  len20 all-p95 = 18.09 / 19.70 / 21.28 ms
  len24 all-p95 = 16.84 / 16.99 / 18.16 ms
  len30 all-p95 = 17.88 / 18.55 / 17.97 ms
  long_all_p95=18.55 ms

第 1 轮分支（2b49d10）：
  len20 all-p95 = 18.01 / 18.88 / 19.75 ms
  len24 all-p95 = 16.80 / 16.71 / 16.65 ms
  len30 all-p95 = 17.45 / 16.94 / 17.67 ms
  long_all_p95=17.68 ms
```

- 按串长桶（全键样本）p95 只到 main 的 ~95%，不是 ≤60%。本轮把第 17 键后的 tail
  从 ~3.4 ms 压到 ~0.97 ms，但 20/24/30 键整串的 p95 仍在 ~17–21 ms，瓶颈未动。
- 第 1 轮 `docs/verification/b337.md` §3.2 自己写着 `long_all_p95=17.21 ms ... 只作记录`，
  却用 tail 窗口判 `gate=1`；§3.1 基线 `long_main_p95=3.36ms` 与 §3.2 `3.71ms` 同文件两套值。
- `long_main_p95=3.71ms` / `long_main_p99=4.34ms` 是写死在 `tools/perf_probe.cpp` 里的默认值，
  不是同窗口实测；`--long` 语料长度是 20/24/30，issue #788 表里是 18/24/32。
- 第 1 轮其余项实测通过（可复用）：`VERSION` 0.5.2→0.5.3 只动第三位；
  `tests/smoke/keys.txt` 24 串 md5 与 main 24/24 相同；session 38/38；`check-cli-selftest` 77/77；
  `--deb` 出 `huixin-ime_0.5.3_amd64.deb`；`check-deb` 66/66；
  真实日志 full 回放两侧逐项相同（commits=4231 top1=0.809 top3=0.923 miss=61）。
- `scripts/check-libime-compat.sh` 目前只拦 `candidateFullPinyin(`，漏掉 `clearContextWords` /
  `setContextWords` 这类 1.1.13+ 接口。
- 代码位置（2b49d10 复核）：长句阈值 `kLongIncrementKeys=16`、窗口 `kLongIncrementWindow=6`
  在 `src/core/pinyin_core.cpp:143` 起；`longIncrementActive()` 在 `:2532`，
  增量重建 `longIncrementRebuild()` 在 `:2663` 起；`candidates()` 在 `:3440`，
  调用增量在 `:3460`；`typeLower` 在 `:1913`，长句拦截在 `:1954`。
  `libime::PinyinContext::clearContextWords` / `setContextWords` 调用集中在 `:2607`–`:2859`。

## 要做

按顺序做，前一条没验过不进下一条：

1. **去掉 1.1.13+ libime 接口依赖**：`src/core/pinyin_core.cpp` 中不再出现
   `clearContextWords()` / `setContextWords()`（或按可用头文件版本条件编译，保证 22.04/24.04
   的系统 libime 能编）。尾窗上下文词若必须保留，只能用 22.04 已有公开接口实现；
   否则去掉上下文词并给出候选质量不降的证据。把这两个符号加进
   `scripts/check-libime-compat.sh` 的拦截清单（并给 selftest 补坏夹具断言），
   本机用 `--selftest` 验证 3/3 仍过。
2. **按 #788 口径做到硬指标**：按整串长度分桶（18/24/32 键；语料沿用 `--long` 的 20/24/30 也可以，
   但必须同时给 18/24/32 桶或说明差哪几个长度），每个桶的**所有逐键样本** p95、p99
   都要 ≤ 同窗口 main 的 60%（不是只统计按键位置 ≥17）。慢点在长串前 16 键的整串复算，
   只优化第 17 键以后不算；要让长串从早期键起就复用前缀解码结果，同时
   - `tests/smoke/keys.txt` 24 串 `huixin-probe --keys` md5 与 main 24/24 相同；
   - `--report-diff` `moved=0 moved_out_of_top3=0`，holdout top1 不低于 main；
   - `tests/session/cases.tsv` 38/38，不许改已有期望；
   - ≤8 键桶 p99 不高于 main + 0.50 ms。
3. **探针口径改正**：`huixin-perf-probe --long` 的判定行必须由**长度桶全键样本**的 p95/p99 计算，
   基线参数不要写死，输出同窗口 main 实测值（本单审查读数约 18.5 / 25 ms 量级，按你自己的
   同窗口重测填），保留原 `--long` 输出字段的兼容；输出 `long_bucket_p95/p99` 或
   18/24/32（20/24/30）每桶 all-key p95/p99，`gate` 按 ≤60% 判。文档 §3.1 与 §3.2 用同一套基线。
4. **保留第 1 轮已通过的部分**：`VERSION` 按当前 main 第三位 +1（只动第三位）；
   `docs/verification/b337.md` 写清阈值/窗口、改前改后长度桶全键 p95/p99 与 tail 窗口两组数字、
   质量对比、探针与 `check-deb` 原始输出；`./scripts/build.sh`、`--deb`、
   `check-deb.sh`、`check-cli-selftest.sh` 全过。
5. `src/core/correction.cpp` 的 `alignCost` / `splitValid` / `syllableViews` 改动如保留，
   须单独给出它对长串 p95 的贡献实测（关掉它差值多少）与 `m>=16` 行为不变的说明；否则砍掉。

## 不许

- 不碰用户桌面；不 git commit / push / 开 PR / 合 PR / 切 main；只改工作区文件。
- 不改 `VERSION` 第二位，不打 tag，不发 release。
- 不用 22.04 系统 libime 没有的接口，不做「本机前缀能编就行」的交付。
- 不改 `tests/session/cases.tsv` 既有期望，不改 `--gate-ms` 默认值。
- 文档与代码注释不出现工具名与家目录绝对路径。

## 交付物

- `src/core/pinyin_core.{h,cpp}`、`tools/perf_probe.cpp`、`scripts/check-libime-compat.sh`
- `docs/verification/b337.md`（含长度桶全键 p95/p99 前后原始输出、tail 参考值、质量对比）
- `VERSION`（第三位 +1）

## 预算

最多 40 轮，构建最多 3 次。前 10 轮先让 22.04/24.04 可编译（去掉 1.1.13+ 接口），
前 20 轮必须给出长度桶全键 p95/p99 ≤ main 60% 的实测数据；到 30 轮还没达标就把现状写进文档停手。
