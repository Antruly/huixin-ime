你在仓库 ~/dev/huixin-ime 里工作。先读 AGENTS.md、.github/issues/M9.md（issue 全文）、docs/PLAN.md §4.3。对应 issue：https://github.com/Antruly/huixin-ime/issues/53

# 任务：排序达标（M9）

现状（已实测，不要重新测一遍当探索）：真实日志 2916 条 commit，我方统一解码 2717 条，
`top1=0.537 top3=0.668 avg_rank=3.36 miss=199`；现用输入法在同语料上 `top1=0.896`。
功能齐全，排序不能用。目标：`top1>=0.85 top3>=0.95 miss<=54`，留出段 `top1>=0.80`。

## 已核实事实（省轮次，直接用）

- 构建：`./scripts/build.sh`（无 sudo，走 `~/.local/opt/huixin-deps`）；打包 `--deb`。
- 回放：`./build/huixin-replay --log <path> [--mode logged|base|session|full] [--weights-dir <dir>] [--global-weight <x>] [--by-keys] [--stats tsv] [--sample N --seed S --out path]`
- 真实日志（只读）：`~/.local/share/qingjian/records/input-log.jsonl`，3647 行；
  现测 `commits=2723 top1=0.538 top3=0.669 avg_rank=3.353 miss=199`。
  分母随日志增长，比较时以同一次命令的输出为准。
- **`--weights-dir` 只在 `--mode full` 生效**：实测 `base` 与 `base --weights-dir <dir>` 逐项相同
  （commits=2723 top1=0.538 top3=0.669 miss=199）。带权重的达标口径是 `full`，
  `base` 只作无权重对照，别拿 `base --weights-dir` 的数字当证据。
- `--weights-dir` 传**数据根目录**，权重落在 `<dir>/learning/weights.tsv`
  （`src/global_learner.cpp:110`；夹具 `tests/replay/full-weights/learning/weights.tsv`）。
- 探针：`./build/huixin-session-probe --cases tests/session/cases.tsv`（现 13/13）、
  `./build/huixin-perf-probe --log tests/replay/sample.jsonl --repeat 3`
- 迁移源数据（本机、只读）：`~/.local/share/qingjian/learning/`
  - `user-choices.tsv` 2099 行：输入串 \t 词 \t 次数（最直接的排序先验）
  - `user.tsv` 907 行：词 \t 次数
  - `user-ngram.tsv` 3881 行：前词 \t 后词 \t 次数
  - `user-words.tsv` 21 行：词 \t 拼音 \t 词频
- 权重目录：`~/.local/share/huixin/learning/` 本机**不存在**，程序首次写入才建。
  回放一律用独立根目录（`build/m9-weights`），别把实验数据写进真实数据目录；
  `~/.local/share/huixin` 只在 `--to` 缺省时才用。`weights.tsv` 格式见 docs/PLAN.md §4.4。

## 允许改动的文件

`src/**`、`tools/**`、`tests/**`、`data/**`、`CMakeLists.txt`、`VERSION`（→ 0.1.12）

`data/**` 只为 issue 工作项 1 的「首启向导加迁移入口 + M6 设置面板开关」放开：
加配置项与文案，默认关。「隐私默认关」不变。

不要动 `docs/`、`assets/`、`.github/`、`scripts/`。

## 执行顺序（一步一验，别跳）

1. **导入**：新增 `tools/import.cpp` → 可执行 `huixin-import --from <dir> [--to <root>] [--replace]`，
   `--to` 缺省 `~/.local/share/huixin`，产物写 `<root>/learning/`。
   把 `user-choices.tsv` 灌进 weights（pattern→target，count 当强度），
   `user.tsv` 灌进用户词频，`user-words.tsv` 补进用户词典，`user-ngram.tsv` 留给第 2 步。
   只打印计数，不打印内容；默认不覆盖已有权重。
2. **量一量**：
   `./build/huixin-import --from ~/.local/share/qingjian/learning --to build/m9-weights`
   `./build/huixin-replay --log ~/.local/share/qingjian/records/input-log.jsonl --mode full --weights-dir build/m9-weights`
   记下 top1/top3/avg_rank/miss，并同跑一次 `--mode base` 作无权重对照。
   这一步通常能吃掉大半差距；先看数字再决定第 3 步怎么做。
3. **ring/上下文**：`HistoryBigram` 接进解码；`nbest` 提到 16–32；候选不足补齐。目标是把 `miss` 压到 ≤54。
   导入出来的 `ngram.tsv` 必须有人消费（上下文打分），否则不要写这份文件——不许留死数据。
4. **会话证据**：`--mode session` 与 `base` 在 M8 记录里完全相同，说明会话分支没生效。查 `SessionRanker` 在 replay 路径上的接线，修好后 session ≥ base。
5. **留出集（这一条是判据，不是补充）**：给 replay 加 `--holdout <ratio>`，按时间切。
   **学习侧只能用评测段之前的数据**：`user-choices.tsv` 是全量历史聚合、没有时间戳，
   直接拿它喂权重再在留出段评测等于背答案（上一轮实测：留出段 568/585 = 97.1% 的
   `(keys, text)` 直接出现在导入的 `weights.tsv` 里，剔掉这些对后 top1 从 0.945 掉到 0.689）。
   做法二选一：从日志前 80% 段的 commit 重建选择权重，或给 `huixin-import` 加时间窗参数。
   留出段 top1 ≥ 0.80，达不到就是没做完。

自己先量一遍泄漏面再过来说达标：

```bash
python3 -c '
import json,sys
log,wp=sys.argv[1],sys.argv[2]
W={(l.split("\t")[0],l.split("\t")[1]) for l in open(wp,encoding="utf-8") if l.count("\t")>=1}
c=[json.loads(l) for l in open(log,encoding="utf-8") if l.strip()]
c=[e for e in c if e.get("event")=="commit"]
h=c[int(len(c)*0.8):]
hit=sum(1 for e in h if (e.get("keys",""),e.get("text","")) in W)
print(f"holdout={len(h)} leaked={hit} ratio={hit/max(1,len(h)):.3f}")
' ~/.local/share/qingjian/records/input-log.jsonl <权重目录>/learning/weights.tsv
```

比例高于 0.5 就说明权重在背答案，先把学习侧的时间切分做对。

## 硬规则

- C++20，4 空格，无制表符，无行尾空白。
- **禁止** `fcitx5` / `fcitx5 -rd` / `fcitx5-remote` / `dpkg -i` / `apt` / `systemctl` / 改 `~/.config/fcitx5/` —— 会打断用户输入法。验收只用探针。
- 不要 `git commit` / `push` / 开 PR / 关 issue。
- 不要为了指标针对评测段手调参数；不许把日志内容硬编码。
- 不要改 libime 源码。
- **不许改 `tests/` 里已有用例的期望值来让探针变绿**。用例只在「产品行为确实该变」时改，
  并在 PR 里说明为什么。上一轮把 `tests/session/cases.tsv` 的 `expect-list` 和 `select`
  下标改了 13 行才凑到 13/13，用 main 的原版用例跑同一个构建只有 3/13。
- 键串本身可以当候选，但**不能顶到已学词前面**。上一轮把拉丁串插到第 2 位，
  「退格重打」后 top1 变成 `shijie` 而不是学到的「时节」，这是功能回归。

## 结束时输出

1. 改动文件清单
2. 七条验收命令的原始输出（build / import / replay base / replay full / replay full --holdout / session-probe / perf-probe），原样贴进 PR 正文，不要只贴构建通过
3. 每个指标相对基线的变化，以及没达标时你判断的卡点
4. 泄漏面那一行的输出（`holdout=... leaked=... ratio=...`）
