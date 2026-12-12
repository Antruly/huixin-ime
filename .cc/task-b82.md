# 任务：编辑距离 1 的已学 pattern 召回——把 39 条 target_missing 捞回候选（b82）

> **本单已作废，不要入队。** 接续单是 `.cc/task-b85.md`（同一目标、同一前置条件，门槛更严）。
> 原第 2 轮（`edc54d0`，PR #520）判回原因：nearby 目标无条件并进 `learned`，holdout 逐行
> `better=0 / worse=19`、前 3 名绝对条数 33 → 24、`avg_rank` 0.538 → 0.603；且把审计路径新接了一路钩子，
> `located=71` 属改口径（#496 明写 `tools/replay.cpp` 只许只读）。下面的门槛是旧版，已被 b85 取代。

closes: no

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 六节不要增减。

## 背景

b79（`docs/verification/b79.md`，PR #506 已合）把 99 条 `target_missing` 全部归因：
`user_only=95 / dict_present=0 / outside=4`。95 条的共性是**目标已经在学习权重表里**，
`--keys <正确的 keys>` 下 81 条已进前三，但用户敲错的 `before` 串一条都解不出目标（全部 `rank=-1`）。

这 95 条里有 **39 条**满足「`before` 与表里某个已学 pattern 编辑距离正好 1，且那个 pattern 学到的目标相同」，
例如 `yguai↔ygai`、`tub↔tup`、`fanda↔fangda`、`henping↔hengping`、`shanc↔shangc`。
现在这条通道完全是空的：`Corrector::variants()` 只做单键位 swap / delete / insert / neighbor，
不做「换成一个用户真学过的串」。

本单就是把这 39 条能捞的那一路落地。目标 `located 41 → ≥45`（#496 的验收线），
只动一个模块，**不碰标点、翻页、候选键位、联想**。

## 已核实事实

下面每条都在 `origin/main`（`7e05da5`）上实跑过，开工时先复跑一遍核对，数字必须逐字一致。

- 语料只读：`~/.local/share/qingjian/records/input-log.jsonl`（1028710 字节）。
- 审计基线（退出码 0）：
  ```text
  $ ./build/huixin-replay --log ~/.local/share/qingjian/records/input-log.jsonl \
      --retype-audit --retype-unlocated | tail -3
  retype_audit total=189 truncated=46 extended=8 typo=17 redo=118
  retype_audit_savable audited=143 savable=41 savable_top3=13
  retype_unlocated audited=143 located=41 invalid_keys=3 empty_decode=0 target_missing=99 other=0
  ```
  `located` 就是 `savable`：目标出现在**敲错的 `before` 串**的候选表里（`tools/replay.cpp` 的 `probeRetype()`）。
  所以「把目标补进候选」会直接抬 `located`。
- 全集基线（权重必须指主工作区，worktree 里 `build/m9-weights` 是空的）：
  ```text
  $ ./build/huixin-replay --log ~/.local/share/qingjian/records/input-log.jsonl \
      --mode full --report full-main.tsv --weights-dir /home/zwy/dev/huixin-ime/build/m9-weights | grep -E '^(commits|avg_rank)'
  commits=2834 top1=0.978 top3=0.995 mrr=0.987 avg_rank=0.132 miss=2
  avg_rank_located=0.132
  $ awk -F'\t' 'NR>1{f=$7+0; if(f==0)a++; else if(f>=0&&f<=2)b++; else if(f<0)c++} END{print a,b,c}' full-main.tsv
  2784 2832 31
  ```
- holdout 基线：
  ```text
  $ ./build/huixin-replay --log ~/.local/share/qingjian/records/input-log.jsonl \
      --mode full --holdout 0.2 --report hold-main.tsv | grep -E '^(rebuilt|commits)'
  rebuilt_weights=1049
  commits=559 top1=0.882 top3=0.943 mrr=0.917 avg_rank=0.701 miss=2
  ```
- `VERSION` 基数**开工时现读**（`cat VERSION`，本单落笔时是 `0.2.50`，但 b78 / b81 先合就会更高）。
  本单改 `src/`，**必须把它第三位 +1**（例：`0.2.50` → `0.2.51`；已是 `0.2.51` 就写 `0.2.52`），
  否则 `version-bump` 红（只查 `src/`、`data/`、图标 PNG、`CMakeLists.txt`）。第二位不许动。
- 39 条的判据（我在 `build/m9-weights/learning/weights.tsv` 上逐条算过）：
  `lev(before, pattern)==1 && pattern 的 target == text`，39 条全部落在 `user_only` 桶内，
  `before` 一条都不等于 `pattern`（所以不会与现有精确命中重复）。
- 现有代码落点（都读过，行号即当前 main）：
  - 候选补齐块：`src/pinyin_core.cpp:1830-1856`，注释「权重表里学过、这一轮 libime 没给出的目标，补进候选头部」。
    钩子是 `globalTargets_`（声明 `src/pinyin_core.h:437`，注入 `setGlobalTargets()` `src/pinyin_core.h:214`），
    类型 `GlobalTargets`（`src/session_rank.h:137`）是 `std::function<std::vector<std::string>(std::string_view)>`。
  - 落位：`learnedInsertPosition()`（`src/session_rank.cpp:752`，声明 `src/session_rank.h:52`），
    空表返回 0，否则接在首条之后。
  - 钩子接线：`src/huixin.cpp:1148`，lambda 调 `learner_->targets(pattern)`。
  - 学习表现成只读入口：`GlobalLearner::targets()` / `listEntries()`（`src/global_learner.h`），
    都是只读内存、不加副作用；`listEntries()` 按 w 降序返回全部正向条目。
- `--keys` 首条基线（用来证明没顶掉第一名；`md5` 是全量输出的前 8 位）：
  ```text
  wrzs      5ba22da7 | first=无人值守     wursz     50b73ab5 | first=污染水质
  tub       45055f90 | first=图表         yguai     f87fa6f9 | first=妖怪
  tup       c8ca6348 | first=图片         ygai      bf45d213 | first=应该
  dangzi    1a5b1155 | first=档子         dul       8be3b0c9 | first=独立
  jiayxie   9e3a2b25 | first=加一些       haimei    95a2b902 | first=还没
  henping   e479b5c1 | first=很平         fanda     56ff3276 | first=反打
  ```

## 要做

1. **查询**：给 `GlobalLearner` 加一个只读方法（名字自定，例如 `nearbyTargets`），
   输入一个 pattern，返回「表里与它编辑距离 ≤1 的 pattern 学到的目标」，按权重降序、去重、**上限 8 条**。
   只查内存，不读盘、不写盘、不加线程。`targets()` / `listEntries()` 的现有语义不改。
2. **钩子**：在 `PinyinSession` 上加第二个查询钩子（与 `globalTargets_` 同一写法、默认空），
   并在 `src/huixin.cpp:1148` 那一处按同样的 `learner_ && learner_->enabled()` 条件接上。
3. **接入**：在 `src/pinyin_core.cpp:1830-1856` 那个块里，把「距离 1 的已学目标」也并进 `learned` 列表
   （同一个 `seen` 去重、同一个 `learnedInsertPosition()` 落位、同一次 `cache_`/`originIndex_` 插入），
   保持「第 1 条永远留给解码原序」。
   **只加这一路**：不改解码顺序、不改 `Corrector`、不改 `kMaxTotalCandidates` 与模糊音上限、不改 `keyEvent` 路径（那里不许任何新增开销）。
4. `VERSION` 第三位 +1（按开工时 `cat VERSION` 的实际值，不写死）。
5. `docs/verification/b82.md`，五节：`1 口径` / `2 改动点与不变量` / `3 原始输出` / `4 39 条逐条结果` / `5 结论`。
   - §3 至少包含：审计三行（含退出码）；`--mode full` 的 `commits/avg_rank` 行与 `awk` 数出的
     `rank0 / <=2 / <0`；`--holdout 0.2` 的 `rebuilt_weights` 与 `commits` 行；
     12 个键的 `--keys <k> | head -1` 对比（同时贴 md5 与首条文本）；
     `--cases tests/correction/cases.tsv` 的 `total=` 行；`./scripts/build.sh` 末尾 8 行。
   - §4 是 39 条的表：`before / keys / text / main 名次 / 分支名次 / 命中的 pattern`，一条不少；
     没救回的要写原因（被截断、落位在 8 名外等）。
6. 跑 `./scripts/check-delivery.sh origin/main`，必须过。

## 验收（逐条给数字，缺一条就是没做完）

1. `--retype-audit --retype-unlocated | tail -3`：`located` **≥ 45**（基线 41），`savable_top3` **≥ 13**。
2. `--mode full --weights-dir <主工作区>/build/m9-weights`：第 7 列 `==0` 的条数 **≥ 2784**，
   `avg_rank` **≤ 0.132**。逐行对比 main 与分支的两份 tsv（行序一致，`paste` 后比第 7 列），
   报 `better` / `worse` 条数；`worse` 的事件里名次掉 ≥5 的要列出来并说明。
3. `--holdout 0.2`：`top1` **≥ 0.882**、`avg_rank` **≤ 0.701**（这两个数在同一 holdout 上会随改动浮动，掉了就判没做完）。
4. 39 条里 **≥6 条**从 `rank=-1` 变成 `rank≥0`，其中 **≥1 条进前三**。
   点名必须包含这 4 条：`tub→图片`、`yguai→应该`、`henping→横屏`、`fangda→放大`（都是 `--keys <before>` 现在 `-1`）。
5. 12 个基线键的 `--keys | head -1` 文本与 md5 **必须与基线一致**（首条不许被顶掉）。
6. `huixin-perf-probe --repeat 3`：先 `uptime` 确认 1 分钟负载 < 1.0，再跑；三次 p99 **最大值 ≤ 8.00 ms**，
   贴每一次的整行。忙机上的数字不算数（本机历史 6.6–6.9 ms）。
7. `--cases tests/correction/cases.tsv` = `total=34 pass=34 fail=0`；
   `huixin-session-probe --cases tests/session/cases.tsv` 全过。

## 不许

- 不改 `Corrector`、`data/typos.tsv`、标点判定、翻页键、候选键位、`src/smartset.cpp`、`tests/`（除非新用例，见交付物）。
- 不在 `keyEvent` 里加 IO / 网络 / 大分配；新查询只能在候选组装阶段跑。
- 不许放宽或重写验收门槛；不许只贴调参选出来的那一档数字。
- 不许在 `/tmp` 写模拟器、自造评测程序或自造计数；判据只认 `./build/huixin-replay`、`./build/huixin-probe`、
  `./build/huixin-perf-probe`、`./build/huixin-session-probe` 的原始输出。
- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 文档、注释、提交信息里不出现代理 / IDE 工具名。

## 交付物

- `src/global_learner.{h,cpp}`、`src/pinyin_core.{h,cpp}`、`src/huixin.cpp`、`src/session_rank.h` 的最小改动（按 §要做）。
- `VERSION` 第三位 +1（按开工时 `cat VERSION` 的实际值，例：`0.2.51` → `0.2.52`）。
- `docs/verification/b82.md`（`## 3. 原始输出` 会被摘进 PR 正文）。
- **不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

墙钟 45 分钟（`scripts/supervisor.sh:94` 的 `timeout 2700`），构建最多 3 次。
硬节奏：**前 10 分钟**建 `docs/verification/b82.md` 骨架 + 复跑四个基线；
**前 25 分钟** `src/` 改完并 `./scripts/build.sh` 通过，打出第一条「补进候选」的真实输出；
**前 40 分钟** 39 条表填完、五个门槛数字落盘。到第 40 分钟门槛还差，就把实测值与差值写进 §5 交判死文档，
不要继续试，也不要改任务范围。
