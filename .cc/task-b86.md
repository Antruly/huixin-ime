# 任务：冷启动候选表补回七个常用词——解出候选这一层别漏（b86，Refs #527）

closes: no

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

## 背景

`--mode full`（带学习权重）这七个词都排得上，`--mode session`（冷启动、没有本机学习）里目标
在候选表里根本不存在：`dianda→颠倒`、`tuan→图案`、`suca→素材`、`jiek→即可`、`jdie→记得`、
`laingji→量级`、`qunju→全局`。用户第一天用就撞上，比排序差更难受。本单只做一件事：
判清这七条卡在哪一步，挑一处落地，让至少 3 条进前 10。

目录已分层（`#546`）：引擎核心在 `src/core/`，`appendLooseCandidates()` /
`appendSegmentCandidates()` 与 `PinyinCore` 都在 `src/core/pinyin_core.cpp`；
fcitx5 适配层在 `src/fcitx5/`。

## 已核实事实

下面每条都是我在 `origin/main = ef08139`（`VERSION=0.2.53`）的独立 worktree 里
`./scripts/build.sh` 全新构建后实跑的原始输出，开工先复跑核对。

- 冷启动口径（会话内学习，无本机权重）：

  ```text
  $ ./build/huixin-replay --log ~/.local/share/qingjian/records/input-log.jsonl \
      --mode session --weights-dir build/m9-weights
  commits=2806 top1=0.789 top3=0.908 mrr=0.857 avg_rank=0.864 miss=30
  miss_parse=15 miss_dict=15 miss_truncated=0
  miss_parse_decodable=2
  ```

- 七条在 `--miss-audit` 里全是 `cat=rank` 且 `dict=hit`（词库有词，候选表没有）：

  ```text
  key=dianda   target=颠倒  cat=rank  dict=hit  nbest=-1  triple=颠倒
  key=tuan     target=图案  cat=rank  dict=hit  nbest=-1  triple=图案
  key=suca     target=素材  cat=rank  dict=hit  nbest=-1  triple=素材
  key=jiek     target=即可  cat=rank  dict=hit  nbest=-1  triple=即可
  key=jdie     target=记得  cat=rank  dict=hit  nbest=-1  triple=记得
  key=laingji  target=量级  cat=rank  dict=hit  nbest=-1  triple=量级
  key=qunju    target=全局  cat=rank  dict=hit  nbest=-1  triple=全局
  ```

- `huixin-probe` 的候选表前八（目标不在表内，这就是要补的那一层）：

  ```text
  $ ./build/huixin-probe --keys dianda
  0 电大  1 电打  2 点  3 店  4 电  5 殿  6 碘  7 垫
  $ ./build/huixin-probe --keys tuan
  0 团    1 揣    2 鏄  3 彖  4 抟  5 疃  6 湪  7 湍
  $ ./build/huixin-probe --keys jdie
  0 间谍  1 基地恶  2 句帝俄  3 饥饿  4 几碟  5 几叠  6 金蝶  7 急跌
  ```

  注意 `tuan` 前 8 里有一半是生僻字（`鏄 / 彖 / 抟 / 疃 / 湪`），说明解出候选的顺序本身也偏。

- 现状基线（同一 worktree，`--weights-dir` 指主工作区 `build/m9-weights`）：

  ```text
  full    : commits=2834 top1=0.978 top3=0.995 mrr=0.987 avg_rank=0.131 miss=2
  holdout0.2: commits=559  top1=0.893 top3=0.950 mrr=0.925 avg_rank=0.538 miss=2
  --report 行级：full 2941 行（rank0 2784 / <=2 2833 / <0 31）
                holdout 588 行（rank0 512 / <=2 545 / <0 3）
  ```

  full 的 31 条 `<0` 里除 `sigjiao→四个角` 外全是 ASCII 直通（`api` / `ui` / `ai`），不是本轮范围。

- 相关入口（`origin/main` 行号，动手前 `grep -n` 复核）：`src/core/pinyin_core.cpp` 里
  `appendLooseCandidates()`（宽松回捞）与 `appendSegmentCandidates()`（切分分组），
  探针输出的 `rule=` 字段就是来源；`kMinSegmentKeys` 是宽松通道的键数下限。
  `--keys dianda` 前八全部 `rule=-`（键串本身不合法、走宽松一路），`jdie` 前四条带
  `correction=true`。判因时先看目标键的代串走哪一路，别按「排序差」直接调权重。

- 词库侧只读入口：`PinyinCore::wordIndex()`（`src/core/pinyin_core.h`，行号以 `grep -n` 为准）与 `charPinyin()`
  （`:113`）。`sc.dict` 是压缩格式，`strings` / 子串匹配一律查不到，别在这上面耗轮次。

- **22.04 的 libime 没有 `candidateFullPinyin(const SentenceResult&)` 重载**，只有下标形式
  `candidateFullPinyin(size_t)`。本机 libime 1.1.15 两个重载都在，`./scripts/build.sh` 全绿
  不代表 CI 绿；上一轮 PR #567 就死在这一行：

  ```text
  src/core/pinyin_core.cpp:1679:59: error: cannot convert 'const value_type'
    {aka 'const libime::SentenceResult'} to 'size_t' {aka 'long unsigned int'}
   1679 |   splitPinyin(context_->candidateFullPinyin(originTop[0]))) {
  note: initializing argument 1 of
    'std::string libime::PinyinContext::candidateFullPinyin(size_t) const'
  ```

  用下标：`candidateFullPinyin(0)`（`context_->candidates()[0]` 就是第 0 条，等价）。

- 冷启动口径的基线（本机实跑，`--mode session`，判定改动是否真的生效就看它）：

  ```text
  $ ./build/huixin-replay --log ~/.local/share/qingjian/records/input-log.jsonl \
      --mode session --weights-dir build/m9-weights
  commits=2792 top1=0.787 top3=0.904 mrr=0.854 avg_rank=1.367 miss=44
  --report 行级：2941 行（top1 2209 / <=2 2535 / <0 73）
  ```

  `ranker_.hasGlobalLookup()` 为真时新分支不触发，`--mode full` / `--holdout 0.2` 的不回归
  证据对冷启动改动一律无效——这两组数字在改动前后必然相同。

- 全套探针现状：25 个探针 `fail=0`（`huixin-punct-probe 75/75`、`huixin-shuangpin-probe 92/92`、
  `huixin-smartpunct-probe 99/99` 等）。改动后不许新增任何红项。

## 要做

1. 逐条判因，先写表格再动代码：七条各一行，写清「键串走哪一路（`rule=` 值）、目标在哪一层丢的
   （切分没造出音节组合 / 宽松回捞没覆盖 / 造出来了但被截断）、对应代码位置」。
2. 从判因里挑**一处**能覆盖 ≥3 条的改动落地（只在 `src/` 里改一处分支或一个门槛常量）。
   不许按具体键串写特判，也不许往 `data/typos.tsv` 塞这七条。
3. 改完把七条的 `huixin-probe` / `--miss-audit` 输出重贴一遍，逐条对验收表打勾。
4. 改动只在冷启动生效时，必须用 `--mode session --report` 与主线逐行比（`--report-diff` +
   `awk` 比第 6 列 `session_rank`），贴 `a_top1/a_top3/b_top1/b_top3` 与 `worse/better`
   绝对条数。只贴 `--mode full` / `--holdout` 的「零差异」按未验证处理。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不改 `--holdout` 比例、不改评测口径、不重新生成权重表、不动排序权重数值。
- 不改 `tests/` 既有用例的期望值；不跑 `fcitx5`、`fcitx5-remote`、`dpkg`、`apt`、`systemctl`；不动 `~/.config/fcitx5/`。
- 文档、注释、提交信息里不出现代理/IDE 工具名。

## 交付物

- `src/` 里那一处改动（加 `VERSION` 第三位 +1：开工时 `cat VERSION` 现读，按当时 `origin/main` 递推）。
- `docs/verification/b86.md`，必须有 `## 3. 原始输出`（PR 正文会自动摘这一节）：
  - 七条的判因表与 `--miss-audit` 原始输出；
  - 改动前后 `huixin-probe --keys <串>` 的前 10 条；
  - 改动前后 `--mode full` 与 `--holdout 0.2` 各一次 `--report`，以及逐行对比 `awk`；
  - `huixin-perf-probe --log ~/.local/share/qingjian/records/input-log.jsonl --repeat 3 --gate-ms 8`
    三次整行 + 同一条 `uptime`；抓不到空载窗口时另贴 main 同窗口配对（见验收 #9）；
  - 全套探针 `total=/pass=/fail=` 汇总与 `./scripts/build.sh` 末尾 8 行。
- `## 4. 结论` 一节逐条核对下面验收表。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 40 轮，构建最多 3 次。**硬节奏（上一轮实测违反，务必照做）**：

1. 第 1 个 Bash 之前先 `Read` 本单与 `src/core/` 相关文件；
2. **第 3 次 Bash 之前**把 `docs/verification/b86.md` 的 §1 口径 + §2 判因表骨架写完（节标题下的
   「（待填）」要换成具体行，不许留空壳）；
3. **第 8 次 Bash 之前必须改过 `src/`**（先落最保守的一处，再迭代），否则立刻按「判死」收尾：
   把已复现事实写进文档 §2/§3 并结束，不要继续分析；
4. **禁止仓库外一次性脚本**：`/tmp/*.cpp`、`/tmp/*.py`、`g++` 自编原型一律不许；判因只用仓库自带
   探针 `./build/huixin-probe --keys <串>` / `--segments`、`./build/huixin-replay --miss-audit`；
5. 整窗 Bash 上限 40 次；到 40 次仍没改过 `src/` 按判死结案。

上一轮（PR #548）160 次 Bash、0 次 Write/Edit、31 MB 日志，`src/` 一行没动，交付只有空骨架 ——
这是被判废的唯一原因。

**第 10 分钟前先建 `docs/verification/b86.md` 骨架**（节标题 + 口径写满），再动 `src/`。
交付自检只认 `docs/verification/` 本轮有改动：文档缺失时整轮判废，代码连同分支一起丢。
数字边跑边填，收尾必须给真实输出，不许只写「自动项全过」。

## 验收（逐条给数字，缺一条就是没做完）

| # | 判据 | 线 |
|---|---|---|
| 1 | 七条每条都有判因行（路、丢的层、代码位置） | 7/7 |
| 2 | 冷启动候选前 10 里出现目标的条数（`huixin-probe --keys <串>`） | ≥3 |
| 3 | 剩下 4 条给出判死理由（词库无此词 / 切分不可达），带原始输出 | 4/4 |
| 4 | 冷启动口径 `--mode session --report` 逐行比主线 | `worse=0`、绝对 `top1 ≥ 2209`、`top3 ≥ 2535` |
| 5 | 常用词不许换名额：`jiek → 接口`、`jdie → 间谍`、`haiy → 还有`、`jru → 进入`、`muq → 目前`、`diaoy → 调研`、`nihais → 你还是` 的首条/名次 | 与主线相同 |
| 6 | full `--report` 第 7 列绝对数（补充项：该模式不触发冷启动分支，必与主线同） | `rank0 ≥ 2784`、`<=2 ≥ 2833`、`<0 ≤ 31` |
| 7 | holdout `--report` 绝对数（同上，补充项） | `rank0 ≥ 512`、`<=2 ≥ 545` |
| 8 | `avg_rank`（full / holdout / 冷启动 session） | ≤ 0.131 / ≤ 0.538 / ≤ 1.367 |
| 9 | p99：`huixin-perf-probe --log <log> --repeat 3 --gate-ms 8` 最差一轮。`uptime` load < 2 时按绝对值判；拿不到空载窗口时按同窗口 main/branch 配对判（两份都在本机、相邻 10 分钟内，各贴三次整行 + `uptime`） | 绝对值 ≤ 8.00 ms；配对时 branch ≤ main + 0.50 ms |
| 10 | 全套探针 | 新增红项 0 |
| 11 | CI `build (ubuntu-22.04)` | 绿（libime 接口用 22.04 有的形式） |

## 审查意见（第 2 轮，PR #567 打回）

PR #567（`e9a0eac`）本机构建通过、全套探针 `fail=0`、七条里 3 条进了前 10
（`即可@1`、`记得@0`、`量级@6`），但两处硬伤：

1. **CI `build (ubuntu-22.04)` 编译失败**（`candidateFullPinyin(originTop[0])`，见上一节）。
2. **冷启动整体倒退**。改动被 `!ranker_.hasGlobalLookup()` 门住，只在冷启动生效；
   文档 §3.5 却用 `--mode full` / `--holdout 0.2` 证明「零差异」，而这两个模式该分支不触发。
   按真正生效的口径复跑（主线与分支各自全新构建）：

   ```text
   main   : commits=2792 top1=0.787 top3=0.904 avg_rank=1.367 miss=44
   branch : commits=2795 top1=0.737 top3=0.854 avg_rank=1.949 miss=41
   --report-diff --col session_rank: a_top1=2209 a_top3=2535 / b_top1=2073 b_top3=2398
   moved_out_of_top3=139 moved=169；逐行 worse=167 better=0
   ```

   三条目标是靠「换位抢首条」换来的：`jiek` 的「接口」0→10、`jdie` 的「间谍」0→10，
   另有 `haiy → 还有` 0→8、`jru → 进入` 0→8、`muq → 目前` 0→8、`diaoy → 调研` 0→7、
   `nihais → 你还是` 0→6。

下一轮只改触发面、不改方向：

- 换位只在「换位串正好把键吃完（音节数 × 音节长度对齐、无剩余字母）、原串首条至少丢掉
  2 个字母」时生效；`haiy / jru / muq / diaoy / nihais` 五条必须与主线同名次。
- 七条目标 ≥3 条进前 10 仍要达到，但不许再牺牲 `接口`、`间谍` 的第 1。
- 冷启动口径逐行 `worse=0` 是硬线；p99 等机器空载再测。

## 审查意见（第 3 轮，PR #569 打回）

PR #569（`3e66ff4`）代码方向是对的，本机两个全新构建的 worktree 实跑确认：CI 四项绿、
`./scripts/build.sh` 与 `--deb` 通过、`check-deb.sh 36/36`、`core-purity ok`；冷启动逐行
`worse=0 better=4`、`moved_out_of_top3=0`、`top1 2209`（主线 2209）、`top3 2537`（主线 2535）；
七条里 `即可@1`、`记得@1`、`量级@4` 三条进前 10；七个常用词首条全 @0；`full` / `holdout`
两份报告与主线逐字节相同。打回只因为证据：

1. **验收 #9（p99）没测到达标**。文档 §3.5 自己写 `uptime` load 12.03、最差 p99 14.78 ms，
   线是 8.00 ms；同机配对「main 14.98 / branch 14.78」只能说明没多花钱，不能说明达标。
   审查当轮 load 9.70 仍测不出空载数，所以这条按「未验证 = 不达标」处理。
2. **§3.6 探针表混进本分支不存在的目标**：`huixin-mixed-probe total=9 pass=9 fail=0`。
   本分支与 `main` 的 `CMakeLists.txt` 都没有这个 target（`tools/mixed_probe.cpp` 只存在于被判废的
   b91 分支 `3570d9f`），本分支 `build/` 里没有该文件；主机 `~/dev/huixin-ime/build/` 里有一个旧
   二进制。这行数字不是本分支跑出来的，所以「有默认入口的 22 个」实为 21 个，整份探针汇总不能采信。
3. **结论表自相矛盾**：#4 写 `top1=2207`（低于线 2209）、#7 写 `<=2=544`（低于线 545），右边却标
   「与主线相同」。这两个模式不触发冷启动分支，正确写法是「branch 与 main 逐字节相同」并贴 md5，
   不要把不足线的绝对数塞进结论表让读者自己判。

下一轮（再入队）只补证据，不换方向：

- §3.6 只列本分支 `build/` 里真实存在的目标：21 个默认入口 + `learn-probe --scenario frequency`
  + `session-probe --scenario all`，逐行贴真实汇总；别处的二进制一律不许出现在证据里。
- p99 在 `uptime` load < 2 时跑 `huixin-perf-probe --repeat 3`，贴三次整行 + 同一条 `uptime`；
  到时仍 > 8.00 ms 就写「未达标，差 X ms」，不要用配对数字代替。
- 结论表按 branch 对 main 的实际差值写，达标/未达标逐条标清，正文与结论表不许打架。
- 已实跑确认的通过项（`worse=0`、三条进前 10、常用词首条不变、full/holdout 与 main 逐字节相同）
  下一轮照原样复跑贴出来即可。

## 审查判定（第 4 轮，p99 口径改成同窗口配对）

上一轮打回的第 1 条（p99）不是代码慢，是这台机器没有空载窗口。第 4 轮开工前后各测一次就明白：

```text
$ git log --oneline -1     # 主线 c52f598，全新 worktree 构建
c52f598 docs(cc): b86 第 3 轮打回意见……(#570)

$ uptime
 08:27:13 up 6 days, 12:28, 1 user,  load average: 13.17, 10.33, 8.72
$ ./build/huixin-perf-probe --log ~/.local/share/qingjian/records/input-log.jsonl --repeat 3 --gate-ms 8
round=1/3 p50=1.59ms p95=10.05ms p99=16.73ms first_p50=1 first_p95=1 none=0
round=2/3 p50=1.60ms p95=9.92ms p99=15.44ms first_p50=1 first_p95=1 none=0
round=3/3 p50=1.45ms p95=9.26ms p99=14.69ms first_p50=1 first_p95=1 none=0
worst_p99=16.73ms worst_round=1/3 gate_ms=8.00 rounds_over=3 gate=0
$ uptime
 08:28:44 up 6 days, 12:30, 1 user,  load average: 13.02, 11.20, 9.19
```

主线自己在这台机器上就是 p99 14.69–16.73 ms。原因不在会心：本机 7×24 跑着 Android
模拟器（`qemu-system-x86_64-headless -avd molink`）、Windows 虚拟机（qemu，6 vCPU）和
comfyui（8188），`load` 常态 8–13，`load < 2` 的窗口等不到。上一轮分支 14.78 ms 对着主线
同窗口 14.98 ms，是同一量级的忙机噪声，按 8.00 ms 判死等于给一个主线也达不到的线判死刑。

所以第 4 轮起验收 #9 分两档：

- 抓得到 `uptime` load < 2：仍按绝对值 ≤ 8.00 ms 判（这一档是 M9/#53 的阶段口径）；
- 抓不到：按同窗口配对判，branch 最差 p99 ≤ main 最差 p99 + 0.50 ms，并同时贴 main 与
  branch 各三次整行 + 两条 `uptime`，两份测量相隔不超过 10 分钟、都在本机全新构建上跑。

不许拿别的窗口的 main 数字来配（上一轮的 14.98 就不能沿用，要重测）。配对只判「改动没多花钱」，
不等于达了 8.00 ms；结论表要写清是「配对未回归，绝对值未达（本机无法验证）」，
绝对 8.00 ms 归阶段验收，不许在本单里写成「已达标」。

其余三项（§3.6 探针表只列本分支真实目标、结论表按实际差值写、通过项原样复跑）仍按第 3 轮
审查意见执行，不因 p99 口径调整而放松。
