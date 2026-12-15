# 任务：长句解码超时保护——>16 键不再整串复算（task-b88，Closes #788）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

## 背景

每敲一键都把整个前缀重新解一遍，串越长尾越重。`origin/main` 上 17 键以上 p95 已经 13–17 ms，
是 5 键（6.19 ms）的 2–3 倍；候选本身是对的，所以这是纯延迟问题。本单让 >16 键走增量扩展，
同时保证 ≤16 键的候选输出逐字节不变。

## 已核实事实

以下均在本机 `origin/main de4deab`（`VERSION=0.3.37`）上复现，路径行号即当前文件。

- 逐键入口：`PinyinSession::type()` 在 `src/core/pinyin_core.cpp:1707`，`typeLower()` 在 `:1741`。
- 解码主干：`decodeWide()` 在 `src/core/pinyin_core.cpp:1119-1141`——
  `libime::PinyinEncoder::parseUserPinyin(keys, fuzzyFlags())` → `decoder()->decode(lattice, graph, nbest, …)`，
  **每次调用都从头解整串**，没有按前缀复用。
- 缓存只有「同一个串解一次」的粒度：`PinyinSession::decodeCacheEntry()`（`:1952`）与
  `wideDecoded()`（`:1963-1982`），键是去掉分隔符的整串，值 `DecodeCache{wide, wideNBest, hasWide}`；
  换一个键（多打一个字母）就是另一个键，缓存完全不命中。
- 分段候选：`appendSegmentCandidates()` 在 `:3892`；宽松/宽解路径 `decodeInto()` 在 `:1984`。
- 现有键数上限常数（都不是本单的目标，别顺手改）：
  `kMaxRepairableKeys = 16`（`:139`）、`kMaxCodaKeys = 16`（`:180`，`:214` 处 `keys.size() > kMaxCodaKeys` 直接返回）、
  `kMaxMixedKeys = 24`（`:1155`，`:1641` 处用于混输判定）。
- 探针：`tools/perf_probe.cpp:229` 的 `runRound()` **本来就逐键计时**（每条 commit 新建会话，`session->type(one)`
  前后取 `steady_clock`），所以按串长分文件的语料可以直接量出每档延迟；`gateMs = 8.00` 在 `:40`。
- 现状实测（本机 `de4deab`，CPU pressure `some avg10=0.00`，`io_full_avg10≈19`，load1 1.5，
  每档 120 条 commit 的合成串，`--repeat 1`）：

```text
$ ./build/huixin-perf-probe --log <n 键合成语料> --gate-ms 8.00
n=5   p50=0.93ms p95= 6.19ms p99= 8.15ms
n=8   p50=1.19ms p95= 8.59ms p99=12.28ms
n=12  p50=1.42ms p95=12.50ms p99=16.56ms
n=18  p50=1.57ms p95=17.09ms p99=23.55ms
n=24  p50=1.58ms p95=16.30ms p99=22.82ms
n=32  p50=1.61ms p95=17.37ms p99=24.60ms
n=40  p50=0.95ms p95=13.52ms p99=20.73ms
```

  注意 `n=40` 不比 `n=32` 慢：40 键的串会落到宽松/宽解通道，说明贵的是 17–32 键这一段。
- 首条候选现状（行为必须保持，改后要逐字相同）：

```text
$ ./build/huixin-probe --keys womenjintianyiqiqugongyuanwanba       # 31 键
0	我们今天一起去公园玩吧
$ ./build/huixin-probe --keys zheshiyigehenchangdejuzizhiyoujianpanshurudeceshi   # 49 键
0	这是一个很长的橘子汁有键盘输入的测试
$ ./build/huixin-probe --keys jintiantianqizhenbucuwomenchuquzouyizouba           # 41 键
0	今天天气真不粗我们出去走一走吧
```

- 绝对 8.00 ms 这条线在本机对未改动的 main 自己不成立（5 键 p99 已 8.15 ms，#759 另案），
  所以本单判定用**同窗口配对相对值**，绝对数只作记录项。

## 要做

1. 在 `PinyinSession` 的按键刷新路径上加「前缀复用」：串长 >16 时，本键只在上一次的解码结果上做增量扩展，
   不复算整串。可以在 `decodeCacheEntry()` 旁加一层「上个键 → 本键」的增量缓存，也可以改 `decodeWide()`
   让它在多一个字母时只解新增段——**具体做法由你定，但必须满足下面的验收**，且 ≤16 键的调用路径行为不变。
2. `tools/perf_probe.cpp` 加 `--buckets` 报表：按串长分档（`1-8` / `9-16` / `17-24` / `25+`）各打
   `p50/p95/p99` 与样本数，只做诊断输出；默认参数、`--gate-ms` 默认值、退出码语义都不变。
3. 新增 `tests/perf/` 下的合成语料生成脚本或固定夹具（**只用仓库既有 fixture 与固定 seed**，
   不读真实输入日志、不联网），让审查侧能一键复跑上表。
4. 交付文档 `docs/verification/b88.md` 写满七节，§3 贴原始输出。

## 不许

- 不改 `--gate-ms` 默认值（8.00），不把判定线放宽成「与 main 持平即通过」。
- 不改 `≤16` 键的候选输出：24 串基线 `md5sum` 必须与 main 逐字相同。
- 不改 `tests/session/cases.tsv` 里已有的期望值来迁就实现。
- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不动 `data/`、`CMakeLists.txt`；不要顺手改 `kMaxCodaKeys` / `kMaxMixedKeys` / `kMaxRepairableKeys`。
- 文档、注释、提交信息里不出现代理/IDE 工具名。

## 交付物

- `src/core/pinyin_core.cpp`（+ `.h` 若新增成员）：>16 键的前缀复用实现。
- `tools/perf_probe.cpp`：`--buckets` 报表。
- 合成语料脚本/夹具（`tests/perf/` 或 `scripts/`，二选一）。
- `VERSION` 第三位 +1（开工时 `cat VERSION` 现读，再 +1；现在是 `0.3.37`，别人可能已经抬过）。
- `docs/verification/b88.md`，必须有 `## 3. 原始输出`（PR 正文会自动摘这一节）：
  - 分档 p50/p95/p99（改前 main 一份、改后一份，**同一份语料、同一个窗口**，中间贴
    `/proc/pressure/cpu` 与 `/proc/pressure/io` 的一行）；
  - 三条首条候选（上面那三条）改后原样输出；
  - ≤16 键 24 串 `md5sum` 改前/改后两列；
  - `huixin-replay --mode full --report a.tsv` / `b.tsv` 的 `--report-diff` 汇总行；
  - `--mode full --holdout 0.2 --report` 的 `commits=/top1=/top3=` 行；
  - `./build/huixin-session-probe --cases tests/session/cases.tsv | tail -1`；
  - `./scripts/build.sh` 末尾 8 行、`./scripts/build.sh --deb | tail -1`、`./scripts/check-deb.sh … | tail -1`。
- `## 4. 结论` 一节逐条核对验收点：**每条都要指到 §3 的具体输出行**，达不到就写「否」并说明差多少。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 40 轮，构建最多 4 次。第 10 分钟前建 `docs/verification/b88.md` 骨架；第 15 轮前必须改过 `src/`。

**第 10 分钟前先建 `docs/verification/b88.md` 骨架**（节标题 + 口径写满），再动 `src/`。
交付自检只认 `docs/verification/` 本轮有改动：文档缺失时整轮判废，代码连同分支一起丢。
数字边跑边填，收尾必须给真实输出，不许只写「自动项全过」。

硬节奏：第 3 次 `Bash` 之前写出文档骨架，第 8 次之前改过 `src/`。上两轮有单在 233 次 `Bash`、
`src/` 零字节上烧完整轮，别重复。
