# 任务：retype 审计里「键串少键」这一类进前 3（b103，Refs #496）

closes: no

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节与 `.cc/TEMPLATE.md`。`##` 七节不增减。

## 背景

`--retype-audit` 在冻结数据根上是 `audited=143 savable=61 savable_top3=34`：
61 条能把目标解出来，但只有 34 条落在前 3。剩下的 27 条里，形态最集中的一类是
**`before` 串比目标拼音少一两个键**（`shanc→上传`、`tiez→贴纸`、`shijk→时间`、`bejing→背景` …）。
本单只做这一类，不做换位、不做词库外、不改学习权重。

## 已核实事实

`origin/main = 37d503a`（`VERSION` = 0.3.14），独立 worktree `./scripts/build.sh` 通过，以下都是原始输出。

- 审计口径：`tools/replay.cpp:1966` 用 `rank = retypeRank(core, event.before, text)`
  ——量的是「用**打错的 `before` 串**去解，目标 `text` 排第几」，不是 `--keys after` 的名次。
  `rank <= 2` 计入 `savable_top3`。
- 冻结输入（两侧都要给，缺一数字就漂）：

  ```bash
  mkdir -p ~/.hermes/cache/scratch/w-b103/learning
  cp ~/.local/share/huixin/learning/weights.tsv ~/.hermes/cache/scratch/w-b103/learning/
  XDG_DATA_HOME=$HOME/.hermes/cache/scratch/w-b103 \
    ./build/huixin-replay --log ~/.local/share/qingjian/records/input-log.jsonl \
    --retype-audit --weights-dir $HOME/dev/huixin-ime/build/m9-weights
  ```

  2026-12-14 实测末两行：`retype_audit total=189 truncated=46 extended=8 typo=17 redo=118` /
  `retype_audit_savable audited=143 savable=61 savable_top3=34`。
- 27 条 `rank > 2` 的明细（`before → text @rank`，按名次排）：

  ```text
  henxiang→横向@4  jping→简评@4     shanc→上传@4    tiez→贴纸@4    yixiea→一下@4
  zhenyi→争议@4    shru→输入@5      ydao→引导@5     yxji→优先级@5  gdong→滚动@7
  bjiqi→编辑@8     jianc→检测@8     kaifjiad→开发@8 lje→连接@9     gztai→工作@10
  lduang→两段@10   xxibidui→详细@10 shijk→时间@11   anzn→按住@12   jai→家@16
  bfarw→并发@17    tjai→添加@18     shji→是@19      xiaojaui→小家@22
  bnush→部署@27    dadap→达到@28    bejing→背景@30
  ```

- 其中「`before` 是目标拼音的前缀截断」这一桶（`shanc`/`tiez`/`shru`/`jianc`/`shijk`/`anzn`/`lje`/`ydao`/`jping`/`bejing` 等）
  是唯一可能用一条规则收掉的；换位类（`ljie`/`henxiang`）与首键缺失类（`shji`/`shji`/`bnush`）不在本单。
- 现有宿主路径探针基线（改完必须逐项相同）：`session --cases tests/session/cases.tsv` 38/38、
  `money-key 18/18`、`smartset 13/13`、`retop 7/7`、`unlearn 12/12`、`undo 16/16`、
  `punct 75/75`、`paging 8/8`、`assemble 6/6`、`fuzzy 17/17`、`emoji 9/9`、`phrase 10/10`、
  `actions 31/31`、`assoc 14/14`、`shuangpin 92/92`、`key 22/22`、`money 21/21`、`mixed 14/14`、
  `context 4/4`、`jianpin 11/11`、`xrep 7/7`。

## 要做

1. **先证明能生效**：在冻结表上挑 3 条上面列出的截断串，改一处规则（例如纠错里对
   「末音节缺元音/缺首字母」给一个受约束的补全候选，按音节先验排序），把改前/改后的
   `--retype-audit` 对应行原样贴进文档。**一条都动不了就按「未达标」交卷并写清卡在哪**，不许继续堆总量。
2. 规则只许落在纠错通道（`src/core/correction.cpp` 的 `segments()` / 代价模型一侧），
   不许动 `pinyin_core.cpp` 的候选表拼接顺序、不许动学习权重、不许改 `kLearnedNearTopSlots` 之类名额常量。
3. 无调试残留：不许把环境变量开关或 `fprintf` 留在 `src/`（上一轮 `HUIXIN_B99_DEBUG` 被判废就是因为这个）。

## 不许

- 不执行 `git commit` / `git push` / `gh pr create` / `gh pr merge` / `git switch main`。
- 不做换位类、词库外类、学习权重类改动；不动 `tests/`、`.github/`、`data/`。
- 文档里不写本机绝对路径，不出现 AI/代理/IDE 工具名，不把任务编号写进生产代码。

## 交付物

- `src/core/` 的纠错改动 + `VERSION`（开工 `cat VERSION` 现读，第三位 +1）。
- `docs/verification/b103.md`，`## 3. 原始输出` 必须有：
  - 冻结命令下的改前/改后 `retype_audit_savable` 两行（`34` → 实测值）；
  - 至少 3 条逐串对照（`before` 行改前/改后 `rank=`）；
  - `--report a.tsv`（main）与 `--report b.tsv`（分支）各一份 + `--report-diff a.tsv b.tsv` 的
    `moved=` / `moved_out_of_top3=` / `a_top3` / `b_top3` / `avg_rank` 行（full 与 `--holdout 0.2` 各一组）；
  - 21 个既有探针的 `total=` 行；`./scripts/build.sh` 末尾 8 行。
- `## 4. 结论` 逐条核对；`## 5. 口径` 写清「改前改后都用冻结权重、同一台机同一时间窗」。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可。**

## 预算

最多 200 轮，构建最多 6 次。

**第 3 次 Bash 之前先建 `docs/verification/b103.md` 骨架**，**第 8 次 Bash 之前必须改过 `src/`**。
第 20 分钟前必须贴出「至少 1 条串的名次变了」的前后两行；贴不出就转成判死文档交卷，别再试新想法。

## 第 2 轮说明（判定：第 1 轮未达标，PR #637 已关）

第 1 轮（commit `315045f`，分支 `task/task-b103-1214051304`）的交付**不丢**：实现落在
`src/core/correction.cpp` 的 `appendCompletionPaths()` + `isSingleKeySlip()`（146 行），
构建/21 组探针/`--report-diff` 全过（`moved=0`、`moved_out_of_top3=0`、full 与 holdout 无退化），
验收文档也齐。判废只因为**覆盖面太窄**：

- `savable_top3` 34 → **35**，目标 ≥40，差 5 条；
- 本单目标类 8 条逐串对照里只有 `tiez → 贴纸` 动了（4 → 1），其余 7 条名次一字不变。

### 审查侧实测的根因（在 `315045f` 上编出来的 `build/huixin-probe`，`XDG_DATA_HOME` 指向空目录）

补全**路径确实生成了**，但它没有把目标词抬进前 3——瓶颈在候选排序，不在切分：

```text
$ ./build/huixin-probe --segments bejing:200 | grep "bei'jing"
0   bei'jing      ← 补全路径已经是第 0 条，而 --keys bejing 的「背景」仍排 30
$ ./build/huixin-probe --segments jianc:200 | grep "jian'ce"
5   jian'ce       ← 「检测」候选第 6
$ ./build/huixin-probe --segments jping:60
0 jiu'ping / 1 jian'ping / 2 jin'ping / 3 jie'ping   (count=4)   ← 「简评」候选第 4
$ ./build/huixin-probe --segments shru:60
0 shi'ru / 1 shou'ru / 2 shuo'ru / 3 shan'ru        (count=4)   ← shu'ru 根本不在
$ ./build/huixin-probe --segments shanc:200 | grep "shang'chuan"
(absent)                                                        ← 上传要 shang+chuan，两键缺在首音节
```

`--keys <before>` 实测名次（同一棵树）：`tiez 1`、`jping 4`、`shru 5`、`ydao 5`、`gdong 6`、
`jianc 6`、`bejing 30`、`shanc` 不在候选表。

### 第 2 轮怎么做（只补覆盖，不重写）

1. **从 `315045f` 出发**：`git show 315045f:src/core/correction.cpp`（或
   `git checkout 315045f -- src/core/correction.cpp`）取回那 146 行，别从零再写一遍。
2. 让补全路径**参与候选排序**而不是只进切分表：目标词的整串解码分/语言模型分要能压过同键的
   「整串近似重排」读法（`jiu'ping`、`shi'ru` 这类），否则路径排第 0 也没用。
   只许改 `src/core/correction.cpp`，**不许**顺手动 `pinyin_core.cpp` 的拼接顺序或名额常量。
3. 明确规定不做的：`shanc → 上传` 这类「一个音节缺两键、另一音节完整」的串**排除**（实测补全表里没有
   `shang'chuan`，属另一类）；换位类、首键缺失类照旧不动。
4. 验收写死：`savable_top3` **≥40**，并且下列 5 条逐串目标至少 **3 条**进前 3：
   `jping → 简评`、`shru → 输入`、`ydao → 引导`、`gdong → 滚动`、`jianc → 检测`；
   `bejing → 背景`（30 → 前 10 即算这一条达标，不必强求前 3）。文档逐条贴改前/改后 `rank=`。
5. 节奏：第 3 次 Bash 之前先把第 4 条那张逐串表填上「改前」两列；第 10 分钟前必须看到至少 1 条新串动；
   第 25 分钟前没到 ≥37 就转判死文档交卷，把「卡在哪一条、为什么」写清，别再换新想法。

## 第 3 轮说明（判定：第 2 轮打回，PR #639 已关）

第 2 轮（commit `1c481dd`）判废，按严重度：

1. `src/core/` 里留了 7 处开关与 `fprintf`：`correction.cpp` 的 `HX_SLIPTRACE`/`HX_NO_SEG`/`HX_NOSLIP`，
   `pinyin_core.cpp` 的 `HX_TRACE`×3 与 `HX_NO_SEG`。`origin/main` 上同类为 0 处。交卷前自查
   `git diff origin/main -- src/ | grep -nE 'getenv|fprintf'` 必须为空；留有输出即判废。
2. 改了 `src/core/pinyin_core.cpp`（`decodesTarget()` 里插 `HX_NO_SEG` 分支）。本单只许改
   `src/core/correction.cpp`。
3. `VERSION` 没动（分支 `0.3.15`，main `0.3.16`）。开工先 `cat VERSION`，第三位 +1。
4. `docs/verification/b103.md` 有 10 处「（待填）」就交卷，PR 正文照抄。文档里没有实测两行视为未交卷。
5. 分支基于 `9124fa1`（#637 合并前），与 main 冲突，CI 一条没跑。

第 3 轮从 `origin/main` 起分支，不要从 `9124fa1` 起：

```bash
git fetch origin main
git rev-parse --short origin/main   # 记录进文档
```

### 基线已漂，先重测再谈阈值

任务单正文写的 `savable=61 savable_top3=34` 在本机同一冻结命令下复现不出来（权重表 `sha256`
`d33dd5e5…4137` 前后一致）。实测（冻结 `XDG_DATA_HOME`、`--weights-dir build/m9-weights`、同一 `input-log.jsonl`）：

```text
9124fa1（第 1 轮前）  audited=143 savable=51 savable_top3=18
57db904（origin/main） audited=143 savable=50 savable_top3=19
1c481dd（第 2 轮）    audited=143 savable=50 savable_top3=23
```

开工第一件事按同一口径重测并贴进 `docs/verification/b103.md` 的 3.1，连同 `git rev-parse origin/main`
与权重表 `sha256` 一起记。达标线改用相对量：**`savable_top3` 相对同次测得的 `origin/main` 基线提升 ≥6 条**，
并且 `savable` 不降、既有探针总数不变、`--report-diff` 的 `moved_out_of_top3` 为 0。原「≥40」是 34+6 的写法，
基线漂了以后按相对量判，别再去凑绝对值。

### 保留可用的部分

- 第 1 轮的 `appendCompletionPaths()` + `isSingleKeySlip()` 已在 main（`57db904`），直接从它继续。
- 第 2 轮的 `completionChoices()`（按音节先验补 1–2 键片段）思路可留，但只留 `correction.cpp` 里不带开关的实现；
  实测它把 `savable_top3` 从 19 抬到 23，方向可用，覆盖不够。

其余约束不变：七节文档、21 组探针 `total=`、`--report-diff` full 与 `--holdout 0.2` 各一组、
逐串对照至少 3 条、不执行 `git commit`/`git push`/`gh pr create`。

## 第 4 轮说明（判定：第 3 轮打回，PR #642 已关）

PR #642（commit `980f9ff`，基于 `origin/main = 951b207`，单 commit，`VERSION` 0.3.17 → 0.3.18）
判废，按严重度：

1. **交付物没交**：`docs/verification/b103.md` 从 254 行删到 48 行，`### 3.1`–`### 3.5` 与
   `## 4. 结论` 全部是「（待填）」；PR 正文「验证」节同样全空。21 组探针、`--report` /
   `--report-diff`、`build.sh` / `--deb` 一行输出都没有。审查侧在 `/tmp` worktree（detach `980f9ff`）
   自跑：`build.sh` exit 0、`huixin-ime_0.3.18_amd64.deb` 生成、`scripts/check-deb.sh` 36/36、
   `session --cases tests/session/cases.tsv` 38/38 —— 构建不是问题，缺的是证据。
2. **退化**：同机、同冻结权重（`XDG_DATA_HOME=~/.hermes/cache/scratch/w-b103`、
   `--weights-dir build/m9-weights`、权重表 `sha256` `d33dd5e5…4137`），两侧同窗口各跑
   `--mode full --report`：

   ```text
   full:    a_top1=2792 a_top3=2843 a_miss=31 / b_top1=2791 b_top3=2842 b_miss=32
            moved_out_of_top3=1  moved=5
            keys=duoguimk text=多轨模块 a=1 b=24
            keys=quge     text=去个     a=21 b=-1
   holdout: a_top1=516 a_top3=549 a_miss=2 / b_top1=516 b_top3=553 b_miss=2
            moved_out_of_top3=0  moved=7
   ```

   `moved_out_of_top3` 必须为 0，这一条直接不过。
3. **未达标**：`savable_top3` 同次测得 main `35` → 分支 `38`，相对提升 **+3**，门槛 +6。
   提交标题写「相对 main +6」，与实测不符。8 条目标串（`--keys`，空 `XDG_DATA_HOME`，两侧同权重）：

   ```text
   before  text  main  branch
   tiez    贴纸  1     1
   jping   简评  4     1
   shru    输入  5     2
   ydao    引导  5     1
   gdong   滚动  6     3
   jianc   检测  6     6
   bejing  背景  30    30
   shanc   上传  absent absent
   ```

   5 条进前 3（`jping`/`shru`/`ydao`/`gdong`/`tiez`），已过第 2 轮说明里「5 条至少 3 条」那一项；
   `jianc`/`bejing`/`shanc` 没动，总量差 3 条。

### 这版改法可用，第 4 轮从它出发

`980f9ff` 的实质是：`segments()` 在 `completionPaths` 非空时早退，且**不再把补全路径 push 进 `out`**
（3 行）——整串交回原生解码。实测 `--segments tiez:6` 变成 `count=0`（main 是 4 条：
`tie'zhi`/`tie'zai`/`tie'zhe`/`tie'zi`），纠错通道对这类串不再产生变体，目标名次反而普遍前移。
代价就是上面那两处退化（`duoguimk` 1→24、`quge` 21→-1）。

第 4 轮要求：

1. 从 `980f9ff` 的这 3 行出发，不要推回「把补全路径塞进 out」那套。先修 `duoguimk`、`quge`
   两处退化，让 full 的 `moved_out_of_top3` 回到 0、`a_miss` 不涨。
2. 再补 `jianc`、`bejing` 至少一条进前 3（`bejing` 进前 10 即算这一条达标）；`shanc` 仍排除。
3. `savable_top3` 相对**同次测得的** main 基线 ≥ +6；`savable` 不降；21 组探针总数不变。
   第 3 轮说明里记的 `savable_top3=19` 在本机已复现不出来（同权重 sha256、同日志），
   一律按「同次两侧同时测」判，不许引用旧数。
4. `## 3. 原始输出` 五节全填，逐项贴原始行；PR 正文「验证」节不许出现「（待填）」。
   交卷前自查 `grep -c '（待填）' docs/verification/b103.md` 必须为 0。
