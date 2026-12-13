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
