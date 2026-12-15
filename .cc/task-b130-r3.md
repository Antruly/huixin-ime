# 任务：四～六键简拼生成成本收口（第三轮，closes: no，Refs #53）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

## 背景

同一条需求已经判退两轮：PR #746（`4fe7cfa`，引擎零改动）、PR #752（`7ad0d97`，热路径降下来了、
冷启动那一轮没进线、验收文档五节全是占位）。本单是第三轮。

`7ad0d97` 不是白做：它把**热路径**从 `p99 9.1 ms` 压到 `p99 2.9 ms`，名次零位移（`--report-diff
moved=0`）、24 条 `--keys` 逐字节相同、session 38/38、`check-deb` 36/36，全部复核过。

**本单只差一件事：冷启动那一轮（第一遍跑同一份日志时）的 `p99` 也进 8.00 ms。** 判定线不动。

## 已核实事实

审查在 `/tmp` worktree 双边构建（本单基线 `7ad0d97`，对照 `origin/main = 86e0de3 / VERSION 0.3.36`），
默认数据根（`XDG_DATA_HOME` **未设置**），日志
`~/.local/share/qingjian/records/input-log.jsonl`（1028831 字节 / 2941 commit / 11014 键）。
基线侧用 `7ad0d97` 的 `tools/perf_probe.cpp` 重编，保证同探针。`7ad0d97` 连跑三次（load 3.3–7.1）：

```text
round=1/3 p50=0.91ms p95=4.75ms p99=8.50ms  round=2/3 p99=3.00ms  round=3/3 p99=2.93ms
worst_p99=8.50ms worst_round=1/3 gate_ms=8.00 rounds_over=1 gate=0   EXIT=1

round=1/3 p50=0.92ms p95=4.75ms p99=8.56ms  round=2/3 p99=2.96ms  round=3/3 p99=2.92ms
worst_p99=8.56ms worst_round=1/3 gate_ms=8.00 rounds_over=1 gate=0   EXIT=1

round=1/3 p50=0.92ms p95=4.79ms p99=8.66ms  round=2/3 p99=2.92ms  round=3/3 p99=2.91ms
worst_p99=8.66ms worst_round=1/3 gate_ms=8.00 rounds_over=1 gate=0   EXIT=1
```

冷启动那一轮的分桶（`--repeat 1 --slow-top 10`）与同一份串在基线的分桶：

```text
7ad0d97  --repeat 1
bucket len=4 n=1422 p50=1.33 p95=6.61 p99=9.71 over8=37
bucket len=5 n=848  p50=1.41 p95=7.44 p99=10.60 over8=30
bucket len=6 n=463  p50=0.97 p95=8.72 p99=10.96 over8=28
bucket len=7 n=235  p50=0.89 p95=8.31 p99=12.00 over8=14
bucket len=8 n=88   p50=0.83 p95=11.62 p99=13.35 over8=15
bucket len=9+ n=70  p50=1.50 p95=12.12 p99=13.95 over8=19
slow smsm 18.43ms / bjyy 17.20ms / zmyl 16.53ms / zbhlm 14.79ms / jiaosm 14.51ms /
     gxqm 14.43ms / zuiyouj 14.31ms / zbhl 14.01ms / zbhaolm 13.98ms / gognqingtuan 13.95ms
worst_p99=8.45ms rounds_over=1 gate=0

86e0de3 --repeat 1（同探针）
bucket len=4 over8=58 / len=5 over8=52 / len=6 over8=39（p50 3.66 / 2.38 / 1.41）
```

关键读数：

- **热路径已经不用管**：第 2、3 轮 `p99 2.9 ms`、九桶 `over8` 全 0。判定线取 `worst_p99`，
  所以卡点只剩第一轮。
- **冷启动慢样本和基线是同一批串**（`smsm / bjyy / zmyl / zbhlm / jiaosm / gxqm`），
  说明这批串**首次解码**（缓存未命中）的成本基本没动；`7ad0d97` 优化的是重解。
- 冷启动轮 `>8 ms` 的样本：`37+30+28+14+15+19 = 143` 条。`p99` 取第 110 慢的样本，
  要进线得把这一轮的 `over8` 压到 110 以内；三桶 4/5/6 要全 0，7/8/9+ 合计不能超过 110。
- **`--repeat 3` 的 bucket 行只打最后一轮**，所以「三桶 over8=0」可能只是末轮读数。
  本单必须**同时贴 `--repeat 1` 与 `--repeat 3`** 两份输出。
- 代码位置（`7ad0d97`，改前 `git grep -n` 复核行号）：`decodeInto` 的整表路径在
  `src/core/pinyin_core.cpp:2081` 起（`sharedDecodeCache(ime_.get())` 命中判断在 `:2085`），
  `wideDecoded` 的宽解在 `:2041` 起，`CorrectorCache` / `TwoGenCache` 定义在文件头 `~:51`，
  `missingKeyTargets` 的读音缓存 `:2346` 起，`appendSegmentCandidates` 的切法缓存在 `~:4026`。
  冷启动轮全部是 `find()` 未命中，走的仍是一次 `scratch_->clear(); scratch_->type(keys)` +
  逐候选 `toString()`。
- 已知 `7ad0d97` 的遗留：`decodeInto` 里把整表截到 `kMaxCandidates`（`:2093` 的 `keep`），
  本单要说明这条截断在线性/整句路径上是否安全（24 条 `--keys` 与 `--report-diff` 已验零差异，
  但要想清楚，别把「省的那点」当成全部收益）。

## 要做

按这个顺序做，前一条没验过不进下一条：

1. **先定位冷启动首解成本**：拿 `--repeat 1 --slow-top 25` 的慢串（`smsm bjyy zmyl zbhlm jiaosm gxqm`）
   逐个量清一次首解花在哪几段（整句解码、`toString()` 转串、缺键回捞、切分变体、宽解），
   各段毫秒数与占比写进 `docs/verification/b130-r3.md` §2。**先量再改**，不许边猜边改。
2. **降首解成本**，只动 `src/core/pinyin_core.cpp`（允许只读辅助）：
   候选的整表一次解码、避免每条候选一次 `clear()/type()`、宽解深度按实际取用条数收口、
   同一个读音串的 `encodeFullPinyin` 结果复用。允许改 `7ad0d97` 已有的缓存结构。
3. **判定线（不变）**：
   - `worst_p99 ≤ 8.00 ms`，且 `--repeat 3` 里**第 1、2、3 轮 p99 都在线内**；
   - `--repeat 1`（冷启动轮）`bucket len=4/5/6 over8 = 0`；
   - `p95` 不高于同批基线 +0.3 ms；
   - 24 条 `--keys` 逐字节相同；`--report-diff` `moved_out_of_top3=0`。
4. **行为必须逐字节不变**：改动前后对 24 条键逐条跑 `--keys`（只比 stdout，stderr 时间戳不算），
   行序、名次、`correction`/`rule`/`source` 三列全同：
   `zbhl zbhlm zmyl smsm bjyy gxqm haolm zbhaolm jiaosm gognqingtuan gognqingtua gongzhognhao
   gongzhognh yidon weilianj duoguimk buxianshib shijianjingg shijianjing siyi wdhx wdhxl bdin wdin`。

## 不许

- 不改判定线：`--gate-ms` 默认仍是 8.00，`over8` 阈值仍是 8.00，不许把冷启动轮写成「环境长尾」或
  「首轮预热不算」了事。若确实认为口径该改，只能在 §5 写明证据交人决定，不许自己改。
- 不调 `kMaxCandidates` / `kPerMissingKeyCandidate` / `kMaxMissingKeyTargets` / `kMinMissingKeyKeys`
  这类名额常数，不删候选、不加抑制、不动学习权重、不改 `data/`。若 `kMaxCandidates` 上的截断
  确实影响正确性，先回退那条截断再谈收益。
- 不改 `tools/` 下除 `perf_probe.cpp` 以外的文件；不改 `scripts/`、`data/`、`assets/`、`.cc/`。
- 不许交骨架文档：`docs/verification/b130-r3.md` 五节里出现「本节要放什么」「待填」这类占位即整轮判废，
  `scripts/check-delivery.sh` 已能挡（`7ad0d97` 就是靠「本节要放什么」绕过旧门禁的）。
- 不自己另建 `main` worktree，不自称真机验收；验收只用 `./build/*-probe` 与 `./build/huixin-replay`。
- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`；
  不跑 `fcitx5`、`fcitx5 -rd`、`fcitx5-remote`、`dpkg`、`apt`、`systemctl`，不改 `~/.config/fcitx5/`。
- 文档、注释、提交信息里不出现代理/IDE 工具名；文档里不写 `/home/<user>/` 绝对路径（用 `~/`）。
- 不把注释并到代码行尾、不挤行、不留缩进错位的闭合花括号（`7ad0d97` 在 `:1843`、`:2794` 与
  `variantCands` 循环上各留了一处）。

## 交付物

- `src/core/pinyin_core.cpp` 的冷启动成本改法（必要时只读辅助）；`tools/perf_probe.cpp` 若需补口径
  可小改（不加新开关以外的功能）；`VERSION` 第三位 +1（开工时 `cat VERSION` 现读，别抄本文档）。
- `docs/verification/b130-r3.md`，五节 `## 1. 口径` / `## 2. 改动` / `## 3. 原始输出` / `## 4. 结论` /
  `## 5. 遗留`：
  - §2 写清冷启动首解的各段耗时与占比（改前改后各一份）、缓存键、以及 `kMaxCandidates` 截断的判断；
  - §3 贴**改前（`7ad0d97`）与改后**两份完整原始输出：`--repeat 3 --slow-top 25` 与
    `--repeat 1 --slow-top 25` 各一次、24 条 `--keys` 的 `diff` 退出码与行数、
    `--report-diff` 的 `moved`/`moved_out_of_top3`、`build.sh` 末尾 8 行、`--deb` 出包行、
    `check-deb.sh` 汇总、两次 `uptime`；
  - §4 逐条核对：① `worst_p99 ≤ 8.00` 且三轮 p99 在线内；② 冷启动轮 `len=4/5/6 over8 = 0`；
    ③ `p95 ≤ 基线+0.3`；④ 24 条 `diff` 全空；⑤ `--report-diff moved_out_of_top3=0`；⑥ `VERSION` 只动第三位；
  - §5 只写确实没做完的。
- 收尾自检原始输出（进 §3）：`git diff --stat origin/main -- src/`（必须非空）、
  `grep -cE '待填|本节要放什么' docs/verification/b130-r3.md`（必须 0）。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 22 轮，构建最多 3 次。

- **第 1 次 Bash 之前**：先落地 `docs/verification/b130-r3.md` 的五节骨架（每节先写本节要放什么），
  再动手读代码。骨架里的占位句在提交前必须全部替换成真内容。
- 第 3 次 Bash 之前：只读 `src/core/pinyin_core.cpp` 的 `:1-160`（两代缓存）、`:2020-2140`（`decodeInto` /
  `wideDecoded`）、`:2330-2400`（读音缓存）三段，不翻其他文件。
- 第 8 次 Bash 之前：冷启动首解的各段占比已经量出来并写下。
- 第 16 次 Bash 之前：`--repeat 1` 的 `len=4/5/6 over8` 至少有一桶到 0；三桶都没动就停下，
  把占比与卡点写进 §5，不要硬撑到预算耗尽。
- 结束前：`worst_p99 ≤ 8.00`（含第 1 轮）与 `over8` 数字出来，24 条 `diff` 全空，`src/` 有改动。
