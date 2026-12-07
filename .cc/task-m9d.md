你在仓库 ~/dev/huixin-ime 里工作。先读 AGENTS.md 与 `.github/issues/M9.md`（阶段 issue #53 全文）。

# 任务：M9-d 收口 miss（139 → ≤54）

closes: no

M9-c 已合入，基线以 `docs/verification/m9c.md` 的最新原始输出为准，不要照抄本单里的旧数字。
阶段 #53 的目标：`top1>=0.85`、`top3>=0.95`、`avg_rank<=0.35`、`miss<=54`、留出段 `top1>=0.80`。

本单只修 miss。avg_rank 的收益是上一单的，不要为了让 miss 好看把它退回去。

## 上一轮实测（别重复）

nbest 从默认提到 16（`ime_->setNBest(16)`）单独提到 main，实测：

```
full commits=2844 top1=0.938 top3=0.962 avg_rank=0.307 miss=92
     miss_parse=44 miss_dict=48 miss_truncated=0
base commits=2844 top1=0.741 top3=0.913 avg_rank=1.168 miss=92
session-probe total=15 pass=12 fail=3   FAIL 分次选字-保留剩余（got=外见 want=外间 / want=外）
perf p99=2.22ms
```

结论：单独调 nbest 只到 92，还会打破 `tests/session/cases.tsv` 的候选列表，不能这么交。
另外 `commits` 只统计能定位到名次的行，miss 下降会让 `commits` 变大、top1 比例被摊薄；
比 top1 时同时报绝对行数（总行数 = commits + miss），不要只拿比例跟上一单比。

## 要做的事

1. 用 `HUIXIN_DEBUG_MISS=1` 导出三个桶（`miss_parse` / `miss_dict` / `miss_truncated`）的 keys 与 text，
   按桶计数写进 `docs/verification/m9d-miss.md`（只贴原始输出与计数，不写结论式感想）。

   ```bash
   HUIXIN_DEBUG_MISS=1 ./build/huixin-replay --log ~/.local/share/qingjian/records/input-log.jsonl \
       --mode full --weights-dir build/m9-weights 2> /tmp/m9d-miss.tsv
   ```

2. 按最大一档修：
   - `miss_dict`（词典里没有）：只允许用 `~/.local/share/qingjian/learning/user-words.tsv`（21 行）
     与 `user.tsv` 补词，不许手写词表，不许把评测段的 `(keys,text)` 灌进词库或权重。
   - `miss_parse`（`Corrector::isValidPinyin` 判死的串）：先看明细，能归到纠错规则的补规则；
     归不进去的在文档里写明这档最终占多少 miss，别假装修好了。
   - `miss_truncated` 现在是 0，别再动候选上限，改了只会让 avg_rank 变差。
3. 每一处改动都要能单独回放复现：贴出改动前后同一条命令的输出差异。

## 硬指标

- `full` 的 `miss` ≤ 54，三个桶加总等于 `miss`；
- `top1` 的绝对行数不低于 M9-c（0.949 × 2797），`avg_rank` 不高于 0.240；
- 留出段 `--holdout 0.2` 的 top1 ≥ 0.847，`--exclude-known` ≥ 0.676；
- 探针 15/15（`tests/session/cases.tsv` 一个字都不许改），`p99` ≤ 8ms。

任何一条没达到就是没做完。阶段 issue #53 的硬指标全部达标后再关，本单不关它。

## 允许改动的文件

`src/**`、`tools/**`、`tests/replay/**`、`docs/verification/m9d*.md`、`CMakeLists.txt`、
`VERSION`（第三位 +1，从当前 main 的值加 1，不要写死）。

**不要**动 `tests/session/cases.tsv`（15 条必须保持全过）、`data/`、`scripts/`、`.cc/`、`.github/`。

## 已核实事实（别重新探）

- 构建：`./scripts/build.sh`；打包：`./scripts/build.sh --deb`（本机走 `~/.local/opt/huixin-deps/usr`）。
- 权重：`./build/huixin-import --from ~/.local/share/qingjian/learning --to build/m9-weights --replace`
  → `weights=2167 ngram=4241`；`--weights-dir` 只在 `--mode full` 生效。
- 留出段的权重只从切分点之前的 commit 重算，磁盘权重不参与；这条语义不许改。
- 探针：`./build/huixin-session-probe --cases tests/session/cases.tsv` 在 main 上 15/15。

## 做法约束

- 前 20 轮内必须有一次源码改动落到工作区，并跑一次 `./scripts/build.sh`。
- 不整份读头文件、不整份读日志：先 `grep -n` 定位，再只读相关 40 行。
- 单条命令输出超过 100 行就重定向到文件，再看片段；不要把整份数据读进上下文。
- 每 20 轮做一次 `git status` + 构建；可编译的改动不要攒到最后。

## 验收（原始输出写进 `docs/verification/m9d.md`，PR 正文贴摘要）

```bash
./scripts/build.sh
./build/huixin-import --from ~/.local/share/qingjian/learning --to build/m9-weights --replace
./build/huixin-replay --log ~/.local/share/qingjian/records/input-log.jsonl --mode base
./build/huixin-replay --log ~/.local/share/qingjian/records/input-log.jsonl --mode full --weights-dir build/m9-weights
./build/huixin-replay --log ~/.local/share/qingjian/records/input-log.jsonl --mode full --weights-dir build/m9-weights --holdout 0.2
./build/huixin-replay --log ~/.local/share/qingjian/records/input-log.jsonl --mode full --weights-dir build/m9-weights --holdout 0.2 --exclude-known
./build/huixin-session-probe --cases tests/session/cases.tsv
./build/huixin-perf-probe --log tests/replay/sample.jsonl --repeat 3
```

PR 正文必须贴出这些命令的原始行（`full` 的 commits/top1/top3/avg_rank/miss 与三个桶、`base` 对照、
两档留出段、探针 `total/pass/fail`、perf 的 `p99`），并附两个文件：
`docs/verification/m9d.md`（验收输出）与 `docs/verification/m9d-miss.md`（分桶明细）。
缺一个文件或一行原始输出，按没做完处理。

## 预算

90 轮。不要写 `/tmp` 原型；要试就直接改 `src/` 或 `tools/` 再跑探针。连续两轮无改动就停并报卡点。

## 硬规则

C++20、4 空格、无制表符；禁止 `fcitx5` / `dpkg -i` / `apt` / `systemctl`；不要 commit/push/开 PR/关 issue。
