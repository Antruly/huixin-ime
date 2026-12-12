# 任务：编辑距离 1 的已学 pattern 召回——在冻结的审计口径下把 located 抬到 ≥45（b82 第 3 轮）

closes: no

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。

## 背景

第 2 轮（PR #520，分支 `task/task-b82-1212183406`）已打回，理由写在 PR 评论里，摘要：

- `located 41 → 71` 不是同一口径的对比：默认 `--retype-audit --retype-unlocated` 仍是 41，
  71 只在给 `--weights-dir` 且审计侧新接钩子后出现；#496 明写 `tools/replay.cpp` 只许只读、
  不许改审计口径与输出格式。
- holdout 比同一台机的改动前基线差：`top3 0.950 → 0.934`、`mrr 0.925 → 0.921`、`avg_rank 0.538 → 0.603`，
  逐行 `worse=19`。
- 全集 `avg_rank 0.131 → 0.132`、`0 < rank <= 2` 条数 49 → 48、逐行 `worse=3`。
- `p99` 没有有效证据（忙机 8.48–8.84 ms，门槛 8.00 ms）。

召回思路（距离 1 的已学目标 + 第二个钩子 + 候选头部补齐）可以沿用，但**审计工具一行都不许改**，
所有数字必须来自冻结口径。本轮真正要解决的是「补进来的目标把原 1–2 名往后推」。

## 已核实事实

下面每条都是审查侧在本机 `bd85002`（`origin/main`）上重新编译后实跑的结果，开工先复跑核对，数字必须逐字一致。
基线与分支用同一台机、同一份语料、同一份权重目录。

- 语料只读：`~/.local/share/qingjian/records/input-log.jsonl`（1028710 字节）。
- 审计基线（默认口径，不带 `--weights-dir`）：
  ```text
  $ ./build/huixin-replay --log ~/.local/share/qingjian/records/input-log.jsonl \
      --retype-audit --retype-unlocated | tail -3
  retype_audit total=189 truncated=46 extended=8 typo=17 redo=118
  retype_audit_savable audited=143 savable=41 savable_top3=18
  retype_unlocated audited=143 located=41 invalid_keys=3 empty_decode=0 target_missing=99 other=0
  ```
- 全集基线（权重目录固定指主工作区，worktree 里 `build/m9-weights` 是空的）：
  ```text
  $ ./build/huixin-replay --log ~/.local/share/qingjian/records/input-log.jsonl \
      --mode full --report full-main.tsv --weights-dir /home/zwy/dev/huixin-ime/build/m9-weights | grep -E '^(commits|avg_rank)'
  commits=2834 top1=0.978 top3=0.995 mrr=0.987 avg_rank=0.131 miss=2
  avg_rank_located=0.131
  $ awk -F'\t' 'NR>1{f=$7+0; if(f==0)a++; else if(f>0&&f<=2)b++; else if(f<0)c++} END{print a,b,c}' full-main.tsv
  2784 49 31
  ```
- holdout 基线（同一台机复跑，**不是**上一轮任务单写的 0.701）：
  ```text
  $ ./build/huixin-replay --log ~/.local/share/qingjian/records/input-log.jsonl \
      --mode full --holdout 0.2 --report hold-main.tsv | grep -E '^(rebuilt|commits)'
  rebuilt_weights=1049
  commits=559 top1=0.893 top3=0.950 mrr=0.925 avg_rank=0.538 miss=2
  ```
- 本机 1 分钟负载长期 4–9（`qemu-system-x86` 常驻），`huixin-perf-probe` 在负载 8.6 时 p99 是 10.48 ms。
  空闲窗口不保证存在，停手规则见「验收」第 6 条。
- `VERSION` 基数**开工时现读**（本单落笔时 `0.2.53`，b84 先合就会更高）。本单改 `src/`，
  **必须把它第三位 +1**（例：`0.2.53` → `0.2.54`），否则 `version-bump` 红。第二位不许动。
- 上一轮分支 `task/task-b82-1212183406` 保留可参考，但它的 `tools/replay.cpp` 改动**不许带进来**。
- 现有代码落点（`origin/main` 实测行号）：
  - 候选补齐块：`src/pinyin_core.cpp:1918` 起（`if (globalTargets_ && !keys_.empty())`）。
  - 钩子声明：`setGlobalTargets()` `src/pinyin_core.h:213`，成员 `globalTargets_` `src/pinyin_core.h:444`；
    类型 `GlobalTargets` `src/session_rank.h:137`。
  - 接线：`src/huixin.cpp:1148`。
  - 落位：`learnedInsertPosition()` `src/session_rank.cpp:752`，空表返回 0，否则接在首条之后。
- 39 条的判据（在 `build/m9-weights/learning/weights.tsv` 上逐条算过）：`lev(before, pattern)==1 && pattern 的 target == text`，
  39 条全部落在 b79 的 `user_only` 桶内，`before` 一条都不等于 `pattern`。
- `--keys` 首条基线（`md5` 是全量输出前 8 位，证明没顶掉第一名）：
  ```text
  wrzs      5ba22da7 | first=无人值守     wursz     50b73ab5 | first=污染水质
  tub       45055f90 | first=图表         yguai     f87fa6f9 | first=妖怪
  tup       c8ca6348 | first=图片         ygai      bf45d213 | first=应该
  dangzi    1a5b1155 | first=档子         dul       8be3b0c9 | first=独立
  jiayxie   9e3a2b25 | first=加一些       haimei    95a2b902 | first=还没
  henping   e479b5c1 | first=很平         fanda     56ff3276 | first=反打
  ```

## 要做

1. **查询**：给 `GlobalLearner` 加只读方法，输入 pattern，返回表里与它**编辑距离正好 1** 的 pattern 学到的目标，
   按 w 降序、目标去重、上限 8 条。只查内存，不读盘、不写盘、不起线程；`targets()` / `listEntries()` 语义不变。
2. **钩子**：`PinyinSession` 加第二个查询钩子（与 `globalTargets_` 同一写法、默认空），
   在 `src/huixin.cpp:1148` 按 `learner_ && learner_->enabled()` 接上。
3. **接入**：候选补齐块里把「距离 1 的已学目标」并进 `learned`，同一个 `seen`、同一次 `learnedInsertPosition()` 落位，
   第 1 条留给解码原序。**只在精确命中为空时启用**，一次最多借 2 条。
4. **压住回退**：第 2 轮的 3 条全集回退、19 条 holdout 回退全部来自「借来的目标插进头部把原 1–2 名整体后推」。
   可以只借「目标本身已在该串原序里、被截断掉了」的情形，或只补尾部不占头部——做法自定，
   但必须让逐行 `worse=0`。
5. `VERSION` 第三位 +1（按开工时 `cat VERSION` 的实际值）。
6. `docs/verification/b82.md`，五节：`1 口径` / `2 改动点与不变量` / `3 原始输出` / `4 39 条逐条结果` / `5 结论`。
7. 跑 `./scripts/check-delivery.sh origin/main`，必须过。

## 验收（逐条给数字，缺一条就是没做完）

1. **默认口径**（原样，不带 `--weights-dir`，`tools/replay.cpp` 零改动）：`located` **≥ 45**，`savable_top3` **≥ 13**。
   若在前 10 分钟内确认「`before` 会话不加载学习表」使这一条在本口径下不可能达成，不要伪造窗口、不要改工具：
   把实测值、差值和根因写进 §5，按预算提前停手，交人判口径。
2. 全集：`rank==0` **≥ 2784**、`0 < rank <= 2` **≥ 49**、`avg_rank` **≤ 0.131**；逐行对比 `main` 与分支两份 tsv，
   `better` / `worse` 都要报，**`worse` 必须为 0**。
3. holdout：`top1` **≥ 0.893**、`top3` **≥ 0.950**、`mrr` **≥ 0.925**、`avg_rank` **≤ 0.538**；逐行 `worse` **必须为 0**。
4. 39 条里 **≥6 条**从 `rank=-1` 变成 `rank≥0`，其中 **≥1 条进前三**；点名必须包含
   `tub→图片`、`yguai→应该`、`henping→横屏`、`fangda→放大`。
5. 12 个基线键的 `--keys | head -1` 文本与 md5 **必须与基线一致**（首条不许被顶掉）。
6. `huixin-perf-probe --repeat 3`：先 `uptime`，1 分钟负载 **< 1.0** 才跑；三次 p99 最大值 **≤ 8.00 ms**，贴每次整行。
   负载降不到 1.0 就不要跑、不要贴忙机数字，直接在 §5 写明「无空闲窗口」并按预算停手。
7. `--cases tests/correction/cases.tsv` = `total=34 pass=34 fail=0`；`huixin-session-probe --cases tests/session/cases.tsv` 全过。

## 不许

- 不改 `tools/` 下任何文件（审计口径与输出格式冻结）；不改 `Corrector`、`data/typos.tsv`、标点判定、翻页键、
  候选键位、`src/smartset.cpp`、`tests/`（除非新增用例）。
- 不在 `keyEvent` 里加 IO / 网络 / 大分配；新查询只能在候选组装阶段跑。
- 不许放宽或重写验收门槛；不许只贴调参选出来的那一档数字。
- 不许在 `/tmp` 写模拟器、自造评测程序或自造计数；判据只认 `./build/huixin-replay`、`./build/huixin-probe`、
  `./build/huixin-perf-probe`、`./build/huixin-session-probe` 的原始输出。
- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 文档、注释、提交信息里不出现代理 / IDE 工具名。

## 交付物

- `src/global_learner.{h,cpp}`、`src/pinyin_core.{h,cpp}`、`src/huixin.cpp`、`src/session_rank.h` 的最小改动（按 §要做）。
- `VERSION` 第三位 +1（按开工时 `cat VERSION` 的实际值）。
- `docs/verification/b82.md`（`## 3. 原始输出` 会被摘进 PR 正文）。
- **不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

墙钟 45 分钟（`scripts/supervisor.sh:94` 的 `timeout 2700`），构建最多 3 次。
硬节奏：**前 10 分钟**跑 `uptime` 与上面四条基线，负载不合格按验收 6 直接停；
**前 25 分钟** `src/` 改完并 `./scripts/build.sh` 通过，打出第一条候选补齐的真实输出；
**前 40 分钟** 门槛数字落盘。到点还差就把实测值与差值写进 §5 交判死文档，不要继续试，也不要改任务范围。
