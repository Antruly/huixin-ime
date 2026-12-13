# 任务：纠正召回缺口 located 42 → ≥46（b97，Refs #496）

closes: no

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节与 `.cc/TEMPLATE.md`。

## 背景

#496 自 b77 起一直停在 `target_missing` 这一桶：串能解出候选表，只是目标文本不在表里。
b79 §2 已把这 99 条归因分完桶，95 条落在 `user_only`——目标在学习权重表里，但敲错的串解不出来。
b94 那条任务单因验收文档全是占位被判废，b96（PR #603）只修了换位末尾补全的门。
本单只挑**一个**通用成因改一处召回，把 `located` 从 42 推到 ≥46，并按 issue 判据留全部原始输出。

## 已核实事实

以下在 `origin/main` = `339dd3a`、`VERSION` = `0.3.9`、本机 28 核、loadavg 1.5–2.2 上实测，
`./build/` 为本轮构建产物。

- 现状汇总（`./build/huixin-replay --log ~/.local/share/qingjian/records/input-log.jsonl`）：
  ```text
  retype_audit total=189 truncated=46 extended=8 typo=17 redo=118
  retype_audit_savable audited=143 savable=42 savable_top3=18
  retype_unlocated audited=143 located=42 invalid_keys=3 empty_decode=0 target_missing=98 other=0
  ```
- `docs/verification/b79.md` §2 桶计数：`user_only=95`、`dict_present=0`、`outside=4`，相加 99；
  99 条 `before` 串本身一条都解不出目标，差的是「敲错的串 → 学过的串」这一段召回。
- 红基线（`./build/huixin-probe --keys <before>` 前三条，照抄，跑过再贴）：
  ```text
  --keys yguai : 0 妖怪 rule=-  1 与该 rule=swap  2 雨盖 rule=swap      # 应该 不在表内
  --keys ygai  : 0 应该 rule=-                                        # 目标在 keys 下名次 0
  --keys tub   : 0 图表 rule=-  1 图标 rule=-    2 突变 rule=-        # 图片 不在表内
  --keys hufi  : 0 hufi rule=mixed  1 会 rule=segment  2 胡斐 rule=segment   # 回复 不在表内
  --keys shanc : 0 擅长 rule=-  1 傻妞擦 rule=segment  2 傻女 rule=segment    # 上传 不在表内
  --keys ranm  : 0 燃煤 rule=-  1 冉闵 rule=-    2 髯毛 rule=-        # 让 不在表内
  ```
  `ranm` 的 `before` 是 b79 第 95 行那一条；**别拿 `rang` 当红基线**——`--keys rang` 首条就是 `让 rule=- correction=false`。
- 现有纠正通道实测：`--keys vim` 首条 `vim rule=mixed`，其后是 `rule=neighbor`（`bim`/`cim`/…），
  没有 `rule=delete`；`--keys github` 首条 `github rule=mixed`，第 2 条 `个ithub rule=-`。
  规则名见 `src/core/correction.cpp` 的 `ruleName()`（typo/swap/delete/insert/neighbor/segment），
  但 delete/insert 在上面这些串上都没触发——先查清为什么，不要另写一套。
- perf 基线（`./build/huixin-perf-probe --log ~/.local/share/qingjian/records/input-log.jsonl --repeat 3`）：
  ```text
  round=1/3 p50=0.87ms p95=5.87ms p99=9.35ms
  round=2/3 p50=0.97ms p95=6.82ms p99=11.14ms
  round=3/3 p50=0.89ms p95=6.06ms p99=9.76ms
  keys=11014 samples=11014 worst_p99=11.14ms worst_round=2/3 gate_ms=8.00 rounds_over=3 gate=0
  ```
  即 `origin/main` 自己就超线。判定线不放宽，但要知道基线在这台机上。

## 要做

1. 先建 `docs/verification/b97.md` 骨架（含 §3 原始输出空节），把上面三行汇总与红基线**照抄实测输出**贴进 §1/§2。
2. 从 98 条里挑**一个**通用成因落地，只改 `src/core/` 的通用判定，不许按具体键串/汉字/词加特判；
   候选方向（按实测选一个）：
   - 多打一位 / 相邻换位后末尾半个音节这类读法在 `user_only` 上没被受理；
   - 目标在 `keys` 的候选表里有权重、而 `before` 解不出时，纠正候选没被召回。
3. 改完重跑同一条命令，`located ≥46`，新落位条目里 ≥1 条 `rank<=4`。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不改 `tools/replay.cpp` 里 `--retype-audit` / `--retype-unlocated` 的口径与输出格式；
  不改 `tests/` 既有期望、`.github/`、`build/m9-weights/`；不动 UI 与学习链路持久化格式。
- 不按 `after` 反查日志凑名次；不用仓库外一次性脚本、不用 `/tmp` python 分析日志；
  判因只用 `./build/huixin-probe`、`./build/huixin-replay`。
- 不顺手改别的模块；文档、注释、提交信息里不出现任何代理/IDE 工具名。

## 判据（绝对条数）

| 判据 | 门槛 |
| --- | --- |
| `located` | 42 → ≥46（`--retype-unlocated` 汇总行；issue 口径是 `located ≥ located0 + 4`） |
| 新落位条目进前 5 | ≥1 条（`rank<=4`） |
| full `full_rank==0` | 不比改动前少（两份 `--report` 用 `--report-diff` 逐行比） |
| holdout `a_top1/b_top1` | 不比改动前少，`moved_out_of_top3=0` |
| 探针 | session 38/38、key 22/22、split 13/13、xrep 7/7、mixed 14/14 条数不减 |
| `avg_rank` | 不比改动前高 |
| `p99` | `--repeat 3` 最差一轮 ≤ 8.00 ms：贴三轮原始行 + 同窗口 `origin/main` 对照行。达不到就照实写「不达标」并给两侧数字与 `loadavg`，判定线不放宽，也不许写「未验证」了事 |
| VERSION | 开工时现读 `cat VERSION`，第三位 +1（不要抄本单写的数） |
| 构建 | `./scripts/build.sh` 退出 0；`./scripts/build.sh --deb` 出包并通过 `scripts/check-deb.sh` |

## 交付物

- `docs/verification/b97.md`，必须有 `## 3. 原始输出`（PR 正文自动摘这一节）：
  改动前后两行 `retype_unlocated` 汇总、`--retype-audit` 汇总、两条 `--report` 的 `--report-diff` 逐行、
  五项探针汇总、`--keys` 改动前后前 3 条、perf 三轮原始行 + 同窗口 `main` 对照与 `loadavg`、
  `./scripts/build.sh` 末尾 8 行、`--deb` 产物名与 `check-deb.sh` 汇总、`check-core-purity.sh` 行；
- `## 4. 结论` 逐条核对上表，达不到的写达不到；
- `VERSION` 第三位 +1；PR 正文 `Refs #496`（不带关闭关键字）。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 90 轮，构建最多 8 次。第 3 次 Bash 之前先建 `docs/verification/b97.md` 骨架，
第 10 次工具调用之前必须有 `src/core/` 的可编译改动落地；预算用完没做完就停，把现状写进文档，不硬撑。

## 审查打回（PR #609，71eee50）

代码方向可用，打回只因交付物没交：`docs/verification/b97.md` 的 §3/§4/§5 仍是
「待补」「改后填」，没有一条原始输出，§4 没有逐条判定——与 PR #608 同一缺陷。

本轮审查在 worktree（`--detach 71eee50`，本机 28 核，loadavg 2.6，对照 `--detach c264683`）实测：

```text
branch: retype_unlocated audited=143 located=69 invalid_keys=3 empty_decode=0 target_missing=71 other=0
branch: retype_audit_savable audited=143 savable=69 savable_top3=18
main  : retype_unlocated audited=143 located=42 invalid_keys=3 empty_decode=0 target_missing=98 other=0
retype 逐行：rank<=0 13→13、rank<=2 18→18、rank<=4 20→42（locate 42→69）
--report-diff --col full_rank：rows=588 a_top1=516 b_top1=516 a_top3=548 b_top3=548 moved_out_of_top3=0 moved=3
  变差两行：keys=yxj text=优先级 a=9 b=12 / keys=duiy text=对应 a=5 b=7
--mode full --holdout 0.2：avg_rank 0.543→0.514，top1=0.893 top3=0.948 两侧相同
perf --repeat 3 最差：branch p99=9.69ms、main 同窗口 p99=9.66ms，两侧都超 8.00ms 线
```

重跑本单时：

1. 代码沿用本轮方向（学习表 pattern 与 keys 编辑距离 ≤1 时召回目标、插在第 5 名），不必另起炉灶；
   只有把 §3 贴齐、§4 判定写清才算交付。
2. §3 必须逐条贴原始行：上面两行汇总、`--retype-audit` 汇总、`rank<=4` 前后的逐行计数、
   `--report-diff` 的 `rows=`/`moved=` 行与两条变差行、full 汇总行、probe 五项汇总、
   `--keys` 改动前后前 3 条、perf 三轮原始行 + 同窗口 `main` 对照与 `loadavg`、
   `./scripts/build.sh` 末尾 8 行、`--deb` 产物名与 `check-deb.sh` 汇总、`check-core-purity.sh` 行。
3. §4 逐条判定：`yxj` 9→12、`duiy` 5→7 两处按 issue「逐行 worse=0」判不达标并写原因，
   p99 写两侧数字与判定，不许写「未验证」了事。
4. 27 条新落位逐条列进 §3（`before`/`keys`/`text`/`rank`）。

## 审查打回（PR #611，a93c0a2）

同一处缺陷第三次：`docs/verification/b97.md` 的 §3/§4/§5 仍是「（待补。）」，
PR 正文也是「（待补。）」，零条原始输出、零条逐条判定，交付物没交。
p99 也没过：本分支最差 13.08ms / 14.81ms（两次），同窗口 `origin/main` 9.84 / 10.64 / 10.43ms，
判定线 8.00ms 两侧都超，但本单判据是「不比改动前高」，实测高 25%–40%；
`p50` 0.92–0.99ms → 0.97–1.38ms。成本在 `candidates()` 里按 26×n 逐位删/换/插生成候选串，
每串一次堆分配，而 `candidates()` 在 `keyEvent` 路径上被调用。

本轮审查在 worktree（`--detach a93c0a2`，本机 28 核，loadavg 1.5–3.3，对照 `--detach 2da37fe`）实测：

```text
branch: retype_unlocated audited=143 located=59 invalid_keys=3 empty_decode=0 target_missing=81 other=0
branch: retype_audit_savable audited=143 savable=59 savable_top3=18
main  : retype_unlocated audited=143 located=42 invalid_keys=3 empty_decode=0 target_missing=98 other=0
retype 逐行：rank<=4 20→22；新落位 21 条，其中 3 条 rank<=4（mail 0、hufi 4、gognzhognhao 4）
--report-diff --col full_rank：rows=588 a_top1=516 b_top1=516 a_top3=548 b_top3=548 moved_out_of_top3=0 moved=1
  keys=zuiyoi text=最优 a=32 b=12（向好）
--mode full --holdout 0.2：avg_rank 0.543→0.507，top1=0.893 top3=0.948 两侧相同
probe：key 22/22、split 13/13、xrep 7/7、mixed 14/14、session scenario 3/3
perf --repeat 3 最差一轮 p99：branch 13.08 / 14.81ms，main 同窗口 9.84 / 10.64 / 10.43ms
build.sh 退出 0；--deb 出 huixin-ime_0.3.11_amd64.deb，check-deb.sh total=36 pass=36 fail=0
```

重跑本单时：

1. **先填文档再谈代码**。§3 必须逐条贴原始行，§4 必须逐条判定；文档没填完不许开 PR，
   这是第三次因为同一处被打回。
2. `located 42→59` 过了 ≥46 的线，但比上一版 `71eee50`（`located 42→69`）弱 10 条。
   重跑先取 `71eee50` 的召回路径对照，把它能落位的 10 条找回来；
   本 PR 的三处收紧要逐条说明为什么必要：`learnedTargetsExact` 命中即整段不补、
   只顶替位置 ≥4 的 `rule=Segment` 碎片、`kMinLearnedNearWeight = 0.5`。
3. p99 必须低于同窗口 `main`。现在的实现每键生成 26×n 个候选串，改法：
   只在解码结果为空/不足时才探邻域、把探针限制到删一位与换位两类、
   用栈上小缓冲或按 (pattern首字母,长度) 建索引，避免每键几十次堆分配。
4. §4 逐条判定里要写 p99 两侧数字与 `loadavg`，以及 `keyEvent` 路径的分配理由；
   「真机待人工」不能替代上面的自动项。

## 审查打回（复核 `71eee50`，608/609/611 之后第四次）

本轮审查在 worktree（基线 `--detach fbdb4b8`，代码取
`git diff origin/main 71eee50 -- src/core VERSION docs/verification/b97.md`，
本机 28 核，loadavg 4.10，io full avg10=18.97%）实测：

```text
branch: retype_unlocated audited=143 located=69 invalid_keys=3 empty_decode=0 target_missing=71 other=0
branch: retype_audit_savable audited=143 savable=69 savable_top3=18
main  : retype_unlocated audited=143 located=42 invalid_keys=3 empty_decode=0 target_missing=98 other=0
main  : retype_audit_savable audited=143 savable=42 savable_top3=18
mixed: total=14 pass=14 fail=0   key: total=22 pass=22 fail=0
split: total=13 pass=13 fail=0   xrep: total=7 pass=7 fail=0
session --cases tests/session/cases.tsv: total=38 pass=36 fail=2（main 同命令 38/38）
  FAIL baseline-shi  expect-list got=是,时,使,事,书,只,同时,市,十,诗,…
  FAIL 重打置顶-不跨串 expect-list got=一个,一根,一共,一句,一份,一次,一改,乙肝,…
```

判因：`src/core/pinyin_core.cpp` 的召回门只有
`corrector_ && !decodeKeys.empty() && keys_ 无分隔符`，对 `shi` 这种合法全拼、
`yig` 这种能解出候选的串也会在 `kLearnedNearInsertPosition = 4` 插入学习目标，
既有条目从第 5 名起整体后移。`./build/huixin-probe --keys shi` 第 4–6 条因此变成
`书/只/同时`（main 是 `市/十/诗`），`--keys yig` 第 4–5 条多出 `一份/一次`（main 是
`一改/乙肝`）。这是「探针条数不减」的直接失败，不是文档问题。

其余实测（供重跑对照）：

```text
--report-diff --col full_rank：rows=588 a_top1=516 b_top1=516 a_top3=548 b_top3=548
  moved_out_of_top3=0 moved=3
  keys=zuiyoi text=最优 a=32 b=4（向好）
  keys=yxj text=优先级 a=9 b=12（变差）
  keys=duiy text=对应 a=5 b=7（变差）
--mode full --holdout 0.2：avg_rank 0.543→0.514，miss_parse=1
perf --repeat 1 三轮交替（loadavg 4.10）：
  branch p99=9.95 / 10.29 / 12.26 ms    main p99=9.97 / 10.28 / 10.40 ms
```

重跑要求：

1. 召回不得改变合法全拼与既有用例的候选表：`./build/huixin-session-probe --cases
   tests/session/cases.tsv` 必须 38/38，`--keys shi`、`--keys yig` 的前 8 条与
   `origin/main` 逐条相同（把这两条命令的输出贴进 §3）。
2. `located ≥46`、`rank<=4` 至少一条保留；`--report-diff` 逐行 worse=0（`yxj`、`duiy`
   这两行必须不再变差）。
3. §3–§5 按判据表贴实测原始输出后开 PR；文档没填完不算交付（这是第四次因同一处打回）。

## 更正（#613 已交付本单）

上面那节打回针对的是候选分支 `71eee50`。`#613`（`b4f4f8d`，`task/task-b97-r4`）在本轮之后合并，
召回门加上了「输入串与 pattern 都要求 ≥5 个字母」，正好挡住上面两处用例。合并后在
worktree（`--detach 7f3147e`）复核：

```text
session --cases tests/session/cases.tsv: total=38 pass=38 fail=0
retype_unlocated audited=143 located=59 invalid_keys=3 empty_decode=0 target_missing=81 other=0
retype_audit_savable audited=143 savable=59 savable_top3=18
--keys shi 前 8：是/时/使/事/市/十/诗/饰（与改前相同）
--keys yig 前 8：一个/一根/一共/一句/一改/乙肝/一股/一贯（与改前相同）
```

因此那两处 FAIL 只属于 `71eee50`，已随 #613 解决；b97 不再重新入队，队列只留 `task-b98.md`
（`savable_top3 18→≥21`）。#613 已知未达项：full `avg_rank` 0.131→0.132（`gogntogn 5→6`、
`dygwei 49→50` 各降一位），已写进 `docs/verification/b97.md` §4/§5。
