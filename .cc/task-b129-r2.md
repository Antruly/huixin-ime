# 任务：末段裸声母展开重做——`shiy` → 试用且 p99 不退化（B129-r2，Refs #733）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

## 背景

`task-b129.md` 的 PR #739（`80ceef5`）判退：功能面成立（`--keys shiy` 40 条、`试用` 第 1 名、
原有 39 条相对顺序不变、22 行基线与同族 5 条不变、21 组探针 445/445），但三条不过：

1. **p99 硬指标退化**。同一份日志、同一数据根、两边都 Release：
   origin/main（d46ab41）`p95=6.05 p99=9.37–9.54`；`80ceef5` `p95=8.34 p99=12.01–12.53`。
   门槛 8.00ms 两边都不守（b128 §5 第 1 条已记），但 b128 留下的口径是
   「改动版与未改动版差 ≤0.1ms」，本单差 2.7ms。来源是展开分支：末段每个候选音节都
   `scratch_->clear()/type()` 解一次（`y` 开头十几个音节），另外每次候选生成都新建
   `unordered_set<std::string> original`。
2. **`kPerMissingKeyCandidate` 形同 1**。展开分支里 `split` 在候选循环外算好，循环内
   `readingSeen.insert(split.pinyin)` 的键是循环不变量，首条之后恒 false，每条读法最多收 1 条。
3. **验收文档口径混用**。§3.6/§4.6 的 `<=2=2797` 把 34 条负名次算进了 ≤2；非负 ≤2 实测
   main 2763、PR 2763（`--report-diff` 自己的 `b_top3=2763`）。

本单只修这三条，不重开功能口径：`shiy → 试用` 的名次要求、原有候选顺序、22 行基线、
同族 5 条、常数一个不改，全部沿用 `task-b129.md`。

## 已核实事实

审查在 `80ceef5` 的 /tmp detached worktree、默认数据根（`XDG_DATA_HOME` 未设置）、
自建 Release 构建上实测：

- `./build/huixin-probe --keys shiy` 40 条，`1\t试用\tcorrection=true\trule=insert\tsource=shiy`；
  `grep -v '^试用$'` 后与原 39 条逐行 `diff` 无差异。
- `--keys shiyong` / `--keys shi'yong` 里 `试用` 都是第 5 名（未变）。
- 同族：`chul@2 / bding@5 / wding@0 / bdin@2 / wdin@1`，与改前一致。
- `./build/huixin-perf-probe --log ~/.local/share/qingjian/records/input-log.jsonl --repeat 3`：
  - origin/main（d46ab41）：`round p50≈1.04 p95≈6.05 p99=9.37/9.40/9.54`，`gate_ms=8.00 gate=0`；
  - `80ceef5`：`round p50≈1.02 p95≈8.34 p99=12.01/12.10/12.53`，`rounds_over=3/3 gate=0`。
- `./build/huixin-replay --report-diff <main.tsv> <pr.tsv>`：`a_top1=2556 a_top3=2763 a_miss=35`、
  `b_top1=2556 b_top3=2763 b_miss=34`、`moved_out_of_top3=0`、`moved=1 keys=shiy text=试用 a=-1 b=39`。
- 展开读法的候选循环在 `src/core/pinyin_core.cpp` 的 `missingKeyTargets()` 新增块内；
  同一函数的裸声母分支用 `bareInitialSplit(*scratch_, i, candidate, reading)` 逐候选取读法，
  去重才有效。

## 要做

1. **把展开的解码成本压回去**。硬指标：同一份日志、`--repeat 3`，
   `worst_p95` 与 `worst_p99` 都不得比未改动 `origin/main` 高出 0.3ms 以上（未改动版实测
   `p95≈6.05 p99≈9.4`，即 p95 ≤6.35、p99 ≤9.7）。可选做法（择一或组合，判据只看数字）：
   - 解展开串之前先用**词库**筛：`dictHasWord()` 已有，但不该对每个音节都试；可以先用
     `matchWords()` 拿整词，再只对**有整词**的音节解一次；
   - 展开结果按读法缓存（同一 keys 的重复生成不再解码），缓存口径与现有 `DecodeCache` 一致；
   - 或者只在末段声母能补成的音节里**取前 N 个**（N 写死并说明依据），把解码次数压到个位数。
2. **修 `readingSeen`**：去重键必须是逐候选算出来的读法（照裸声母分支的写法），或者直接用
   `candidateFullPinyin(i)`；修完后 `kPerMissingKeyCandidate` 真能收满 5 条。若你有意「每个读法只收 1 条」，
   就在文档里写清并把常数语义讲明——不许留一个不生效的循环。
3. **验收文档口径改正**：`rank0`/`<=2`/`neg` 三个数一律按同一口径（非负名次进 `<=2`，负名次单列 `neg`），
   并且**必须**把 `huixin-perf-probe` 的原始输出（两边、`--repeat 3` 的三轮行 + 汇总行）贴进
   `## 3. 原始输出`，p99 结论只能在 §4 引用，不许只出现在 §5。
4. 功能面照旧：`shiy` 候选表里 `试用` 名次 **≤3**；原有 39 条相对顺序不变；22 行基线除 `shiy` 行逐字不变；
   同族 5 条不退化；常数一个不改。

## 不许

- 不改 `tools/`、`data/`、`assets/`、`.cc/`；只动 `src/core/pinyin_core.cpp`（必要时 `src/core/correction.*` 的只读辅助）。
- 不为凑名次调 `kMinMissingKeyKeys / kMissingKeyPosition / kMaxMissingKeyTargets /
  kPerMissingKeyCandidate / kMissingKeyLead / kMinSegmentKeys`，不加抑制、不删候选、不动学习权重。
- 不把 p99 写成「既有问题」了事：未改动版与本单的对照数字必须并排放进文档。
- 不用 `/tmp` 下的临时脚本做分析；判据一律来自 `./build/*-probe` 与 `./build/huixin-replay` 的原始输出。
- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不跑 `fcitx5`、`fcitx5 -rd`、`fcitx5-remote`、`dpkg`、`apt`、`systemctl`，不改 `~/.config/fcitx5/`。
- 文档、注释、提交信息里不出现代理/IDE 工具名；文档里不写 `/home/<user>/` 绝对路径（用 `~/`）。

## 交付物

- `src/core/pinyin_core.cpp` 的展开分支改法（成本 + `readingSeen`）；`VERSION` 第三位 +1（开工时现读）。
- `docs/verification/b129-r2.md`：`## 1. 口径` / `## 2. 改动` / `## 3. 原始输出` / `## 4. 结论` / `## 5. 遗留`：
  - §3 贴 `--keys shiy` 全文、`shiyong` 与 `shi'yong` 的 `试用` 名次行、22 行基线、同族 5 条、
    21 组探针汇总、`--mode full --report` 汇总、`--report-diff` 与改动前的对照、
    **`huixin-perf-probe` 两边各自的原始输出**、`build.sh` 末尾 8 行、`--deb` 出包行、`check-deb.sh` 汇总；
  - §4 逐条核对，p99/p95 必须同时给「未改动版 / 本单」两列数字与差值；
  - §5 只写确实没做完的，不再重复既有 p99 长尾（除非本单后仍高于 9.7ms）。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 20 轮，构建最多 4 次。

**第 3 次 Bash 之前先写出 `docs/verification/b129-r2.md` 骨架**（五节标题 + 口径写满），
第 6 次 Bash 之前必须已改过 `src/core/pinyin_core.cpp`。先读 `missingKeyTargets()` 里现有的
三条形态与 `scratch_` 的用法，把展开的解码次数算清楚再动手；交付自检只认 `docs/verification/` 本轮有改动。
