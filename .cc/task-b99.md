# b99 学习目标卡在第 4–5 名：savable_top3 22 → ≥28

Refs #496（阶段 issue，保持 open）
closes: no

## 已核实事实（2026-12-14 00:25 在 b98 任务分支 c95b30b 上实测，b98 合并后即 main 的值）

- `./build/huixin-replay --log ~/.local/share/qingjian/records/input-log.jsonl --retype-audit`：
  ```text
  retype_audit total=189 truncated=46 extended=8 typo=17 redo=118
  retype_audit_savable audited=143 savable=59 savable_top3=22
  ```
- 名次分布（同一命令的 `rank=` 列，0 起算）：
  `rank<=2: 22`、`rank=3..4: 16`、`rank=5..9: 9`、`rank>=10: 12`。
  → 本单只打 16 条卡在第 4–5 名的；它们全部是「学习召回目标被插在第 5 名」造成的。
- 落位常量在 `src/core/pinyin_core.cpp`（b98 落地后）：`kLearnedNearInsertPosition = 4`（同批其余目标接第 5 名）、
  `kLearnedNearInsertPositionUnseen = 2`（仅「本串在权重表无目标且不是合法全拼」的第一条提前到第 3 名）。
  这 16 条的串（`fangda`/`shangchuan`/`yixia`/`tiezhi`/`suca`/`zhengtu`/`xiangshi`/…）都是合法全拼，
  或本串自己已有学习目标，所以整批仍落在第 5 名。
- 待提的 16 条目标文本（`--retype-audit` 的 `text=` 列，同一 rank=4 行）：
  `放大`、`上传`、`一下`、`贴纸`（2 次）、`素材`、`征途`、`相识`、`并行`、`学员`（3 次）、
  `仰卧起坐`、`同胞`、`智能`、`简评`。
- 复现用 `--keys`（无学习上下文时解码器前 5 条，`huixin-probe` 不加载学习目标，名次以 `--retype-audit` 为准）：
  ```text
  --keys fangda      1 方大 2 放达 3 访达 4 放 5 方
  --keys shangchuan  1 商船 2 上穿 3 上船 4 上川 5 上
  --keys yixia       1 以下 2 异侠 3 遗下 4 一些 5 夷夏
  --keys tiezhi      1 铁质 2 铁制 3 贴 4 帖子 5 铁
  ```

## 要做（只做这一件）

1. 第一步就建 `docs/verification/b99.md` 骨架（§3/§4/§5 留空节），§1 贴上面两行汇总与名次分布。
2. 取 `--retype-audit` 明细里 `savable` 且 `rank=3`/`rank=4` 的行，按「这个串自己有没有学习目标、
   是不是合法全拼、被哪几条压住」归因，写进 §2（至少 10 行，逐行贴 `--keys` 前 5 条）。
3. 落**一处**通用规则改动（不许按键串/汉字/词加特判），把这条通路的目标推进前 3，
   `savable_top3` 22 → ≥28。

## 硬不变量（先跑成红再改）

- `--retype-audit` 里 **main 上 `rank<=2` 的 22 条必须仍是 `rank<=2`**，逐行位移条数为 0。
- `savable` 不减（≥59）：只许挪位置，不许删目标。
- 合法全拼的候选表不动：`shi`/`yig`/`zhongguo`/`nihao` 的 `--keys | md5sum` 与 main 逐字节相同。
- `session --cases tests/session/cases.tsv` 必须 38/38（b97 就是在这里掉到 36/38 被打回的）。
- full/holdout 两份 `--report` 用 `--report-diff` 逐行比：`moved_out_of_top3=0`，
  `full_rank==0` 与 `0<=full_rank<=2` 绝对条数不比 main 少，`avg_rank` 不升高。

## 判据

| 判据 | 门槛 |
| --- | --- |
| `savable_top3` | 22 → ≥28（`--retype-audit` 汇总行） |
| `savable` | ≥59，不减 |
| 位移 | main 上 `rank<=2` 的 22 条一条不掉出前 3 |
| 合法全拼 md5 | 4 个串逐字节相同 |
| session | 38/38 |
| `--report-diff` | full/holdout `moved_out_of_top3=0`，绝对条数不减 |
| p99 | `--repeat 3` 贴三轮原始行 + 同窗口 `origin/main` 对照；本机 main 自身常在 9–10 ms `gate=0`，达不到就照实写「不达标」并给两侧数字，别为此烧时间 |
| VERSION | 开工时现读 `cat VERSION`，第三位 +1（不要抄本单写的数） |
| 构建 | `./scripts/build.sh` 退出 0；`./scripts/build.sh --deb` 出包 |

## 不许

- 不改 `tools/replay.cpp` 的 `--retype-audit` 口径与输出格式；不改 `tests/` 期望、`.github/`、`build/m9-weights/`。
- 不用仓库外一次性脚本、不用 `/tmp` python 分析日志；判因只用 `./build/huixin-probe`、`./build/huixin-replay`。
- 不按 `after` 反查日志凑名次；不针对具体键串/词形加特判；不顺手改召回、标点与 UI。
- 不许为了凑数把学习目标插到第 1 名：第 1、2 条保持解码器原序，除非该串自己在权重表里有目标。
- 前 3 次 Bash 内写出 `docs/verification/b99.md` 骨架，第 10 次工具调用前必须改过 `src/core/`。

## 交付物

- `docs/verification/b99.md`：§3 贴改动前后 `retype_audit_savable` 两行、16 条逐行名次前后、4 个串的 md5、
  session 与 `--report-diff` 原始行、p99 三轮；§4 结论表；§5 位移代价。
- `VERSION` 第三位 +1。PR 正文 `Refs #496`（不带关闭关键字）。

## 审查打回（2026-12-14 01:30，PR #618 / f8e0569）

两条缺项，任一条都足以判废。

### 1. 验收文档与 PR 正文零原始输出

`docs/verification/b99.md` 的 §2–§5 全是「（待填）」，只有 §1 抄了本单的基线两行；
PR 正文「§3 原始输出」下同样是「（待填）」。与 b97（#611）判废原因相同：没有实测就不算交付。

### 2. 硬不变量未过

审查侧同机两个 worktree（基线 `5727f53`/`VERSION` 0.3.12 与分支 `f8e0569`/0.3.13）各自 `./scripts/build.sh` 后实跑：

```text
main:   retype_audit_savable audited=143 savable=59 savable_top3=22
branch: retype_audit_savable audited=143 savable=59 savable_top3=35
```

- `savable_top3` 22→35（过 ≥28），`savable` 59 不减，main 上 `rank<=2` 的 22 条无一条掉出前 3，13 条 `4 -> 2`。
- 合法全拼 `shi`/`yig`/`zhongguo`/`nihao` 的 `--keys` md5 四个逐字节相同；`session --cases` 38/38；其余 25 组探针全过。
- **`--report-diff --col full_rank`（`--mode full`）不达标**：

```text
rows=2941
a_top1=2181 a_top3=2569 a_miss=51
b_top1=2181 b_top3=2566 b_miss=51
moved_out_of_top3=9
moved=15
```

  掉出前 3 的 9 行：`shijian→事件 a=2 b=5`、`yishi→仪式 a=2 b=5`、`huidong→会动 a=2 b=4`、
  `liang→量 a=2 b=4`、`jiang→讲 a=2 b=4`、`shishi→实时 a=2 b=3`（两行）、`gaidao→改到 a=2 b=3`、
  `lianda→连打 a=2 b=3`。`--mode full` 汇总行 `avg_rank` 同时从 `0.884` 升到 `0.886`。
- **holdout（`--mode full --holdout 0.2`）同样不达标**：

```text
rows=588
a_top1=516 a_top3=548 a_miss=2
b_top1=516 b_top3=547 b_miss=2
moved_out_of_top3=2
moved=3
keys=shijian text=时间 a=2 b=5
keys=zuiyoi text=最优 a=4 b=2
keys=jiang text=讲 a=2 b=4
```

`kLearnedNearInsertPosition` 从 4 改成 2 是「整批提前」：只要该串有召回目标，就把解码器第 3 名
挤到第 4–5 名。命中目标的同时打掉别的行，正是 §硬不变量 要挡的事——本单要求
`moved_out_of_top3=0`、`a_top3/b_top3` 不减、`avg_rank` 不升高，这三项一项都没满足。

### 下一轮只许这样改

1. 插入位不许固定。先算目标当前 `rank`，只有「提升后没有任何 `rank<=2` 的候选被挤到 `>=3`」
   时才提前；被挤出的候选是合法全拼的原串解码时，放弃这次提前、保持原位。
   允许换位（目标上前、原候选后退一格），不允许净位移出前 3。
2. 顺序固定：先跑 full 与 holdout 两份 `--report-diff`，`moved_out_of_top3=0`、`a_top3/b_top3`
   不减、`avg_rank` 不升之后，再看 `--retype-audit` 的 `savable_top3`。先打门禁再看收益，
   反了就会像这一轮：35 分但整体变差。
3. `docs/verification/b99.md` §2–§5 不许留空：§2 归因、§3 原始输出（含两份 `--report-diff`
   的头几行与掉出行、p99 三轮与同窗口 main 对照）、§4 结论表、§5 位移代价。

## 第三轮（2026-12-14 02:20，PR #621 / d455aa6 判废后）

上一轮实测工具调用谱：`Bash 124`、`Read 12`、`Write 1`（唯一一次 Write 就是文档骨架），
`src/` 零字节——整窗都在读源码与跑探针，没落任何改动。判据、归因方向都不缺，缺的是动手。

**这一轮不要再从零定位。** 第一轮交付在 `f8e0569`（分支 `task/task-b99-1214003251`），
它已经把 `kLearnedNearInsertPosition` 4→2、并加了 `decodedHit` 退回第 5 名的分支，
实测 `savable_top3` 22→35（超标）、`savable` 59 不减、session 38/38，
只差 full `moved_out_of_top3=9`、holdout `=2`、`avg_rank` 0.884→0.886 这一项。

做法固定为三步：

1. `git show f8e0569:src/core/pinyin_core.cpp > /tmp/b99.cpp` 对照自己的分支，
   把那 32 行改动（两个落位常量 + `decodedHit` 块 + `rest` 那处）取回来，别重写。
2. 只解决位移：按上一节「下一轮只许这样改」第 1 条，插入前先算 `rank`，有 `rank<=2` 的候选
   会被挤到 `>=3` 就放弃这次提前。改完先跑两份 `--report-diff`，`moved_out_of_top3=0`
   且 `a_top3/b_top3` 不减、`avg_rank` 不升，再回头量 `--retype-audit`。
3. 硬节奏：`Bash` 累计到 20 次时若 `git status` 里 `src/core/` 还没有改动，停止分析，
   直接把已跑的原始输出写进 `docs/verification/b99.md` §2–§5 并按「未达标」交卷。
   不许再用 `/tmp` python 解析日志、不许 `grep` 词典二进制。

## 第四轮（2026-12-14 03:50，PR #624 / aec6911 判废后）

`aec6911`（VERSION 0.3.14）在审查侧两个 worktree 各自构建后实测，**改动对候选顺序零影响**，
验收数字全部无法复现。下面每条都是两侧同一条命令、同一份日志、同一份权重表的原始结果。

### 1. 收益不存在

```text
main   (origin/main a7c61e7, VERSION 0.3.13): audited=143 savable=51 savable_top3=18
branch (aec6911,              VERSION 0.3.14): audited=143 savable=51 savable_top3=18
```

两侧 `--retype-audit` 全量输出 `diff` 为 0 行；`--mode full` 报表 2941 行、
`--mode full --holdout 0.2` 报表 588 行，两侧 `diff` 也是 0 行。`--report-diff`：

```text
rows=2941
a_top1=2215 a_top3=2551 a_miss=64
b_top1=2215 b_top3=2551 b_miss=64
moved_out_of_top3=0
moved=0
```

文档写的 `21→28`、`savable=59`、`top3 2569→2574`、`moved=5`、`avg_rank 0.886→0.883`
一条都对不上；`savable_top3` 仍是 18，离 ≥28 还很远。

### 2. `--keys` 与文档逐行表不符

```text
fanda   两侧同为 反打>反>饭>放大>凡            （文档 §2.2/§3.2 写 branch 第 3 名=放大）
yixiea  两侧同为 一些啊>一些>一叶>译写>一写     （文档写 2）
tiez    两侧同为 帖子>提额则>提额砸>提额>贴纸   （文档写 4）
```

### 3. 新代码从未触发

`promoted` 块、`decodedHit`、`kLearnedNearTopSlots` 在
`fanda/shanc/yixiea/tiez/tiezi/suchai/xuyuan/zineng/jping/henping` 与
`shijain/shjian/shijina/nihaoo/zhongguoo` 上都没进过；`HUIXIN_B99_DEBUG=1` 全程无 `b99 keys=…` 输出。
先拿一条能看见的位移，再谈总量。

### 4. 夹带与口径

- `std::getenv("HUIXIN_B99_DEBUG")` + `fprintf` 留在 `src/core/pinyin_core.cpp`（`candidates()` 内），
  任务编号进了生产代码；交付物里没有这一项。
- §3.7 的打包证据是 `huixin-ime_0.3.13_amd64.deb`，分支 `VERSION` 已是 0.3.14：包与最终提交不是同一棵树。
- §3 把 main 写成 `VERSION 0.3.12`，实际 `origin/main` 是 0.3.13。
- `savable` 文档 59 / 实测 51、full `a_miss` 文档 51 / 实测 64：本机
  `~/.local/share/huixin/learning/weights.tsv` 在 03:01 被改写过，活表让口径漂。

### 下一轮必须这样做

1. **先冻结输入**：`mkdir -p /tmp/w-b99/learning && cp ~/.local/share/huixin/learning/weights.tsv /tmp/w-b99/learning/`，
   两侧一律带 `--weights-dir /tmp/w-b99` 跑，禁止让跑测直接改真实学习表。
2. **先证明能生效**：在冻结表上找出至少 1 条 `--keys` 名次确有变化的串，把前后两行贴进文档；
   一条都找不到就直接按「未达标」交卷，不许再写总量数字。
3. 门禁顺序不变：两份 `--report-diff` 的 `moved_out_of_top3=0`、`a_top3/b_top3` 不减、`avg_rank` 不升，
   再看 `--retype-audit` 的 `savable_top3`。
4. 删掉 `HUIXIN_B99_DEBUG` 调试钩子；文档里的 VERSION、deb 名、数字必须来自最终提交那一棵树。
5. 数字与原始输出对不上就照实写「未达标」，不许把没跑出来的数写进 §3。
