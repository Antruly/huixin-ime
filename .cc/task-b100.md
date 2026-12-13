# b100 冷启动漏一键回捞：suca→素材、qunju→全局 进前 10

Refs #527（阶段 issue，保持 open）
closes: no

## 已核实事实（2026-12-14 01:10 在 origin/main = 5727f53、VERSION = 0.3.12 的独立 worktree 全量构建后实跑）

冷启动数据根（新装 / 换机 / 清过学习）——`XDG_DATA_HOME=$(mktemp -d)`：

```text
$ ./build/huixin-probe --keys suca
0	素擦	correction=false	rule=-	source=suca
1	素	correction=false	rule=-	source=suca
2	速	correction=false	rule=-	source=suca
3	苏	correction=false	rule=-	source=suca
...
$ ./build/huixin-probe --keys qunju
0	群居	correction=false	rule=-	source=qunju
1	群聚	correction=false	rule=-	source=qunju
2	裙裾	correction=false	rule=-	source=qunju
3	群	correction=false	rule=-	source=qunju
...
```

两条目标在前 10 里都不存在（各打印到第 9 条仍无 `素材` / `全局`），且 `correction=false rule=-`
说明纠错通道根本没参与。

词库里有词，只是没被造出来：

```text
$ ./build/huixin-probe --dict-lookup 素材,全局
word=素材	single=0	forms=1	pinyin=su'cai
word=全局	single=0	forms=1	pinyin=quan'ju
```

正写对照（同一冷数据根，一字不差的拼写就都在第 0 条）：

```text
$ ./build/huixin-probe --keys sucai     → 0 素材 1 素菜 2 苏菜
$ ./build/huixin-probe --keys quanju    → 0 全局 1 全剧 2 全
$ ./build/huixin-probe --keys "qun'ju"  → 0 群居 1 群聚 2 裙裾   （加撇号也救不回来）
$ ./build/huixin-probe --segments suca  → count=0
$ ./build/huixin-probe --segments qunju → count=0
```

日志侧对得上：`suca` 是用户真实敲过的串（`--retype-audit` 明细，`rank=-1` 即目标不在候选表）：

```text
retype	bucket=redo	before=suchai	after=suca	of=393	keys=suca	text=素材	rank=-1
```

同一份日志的冷启动汇总（本单的基线，开工先复跑）：

```text
retype_audit total=189 truncated=46 extended=8 typo=17 redo=118
retype_audit_savable audited=143 savable=42 savable_top3=18
retype_unlocated audited=143 located=42 invalid_keys=3 empty_decode=0 target_missing=98 other=0
```

**判因（已核实，不需要再猜）**：`suca` 比正写 `su'cai` 少一个 `i`，`qunju` 比 `quan'ju` 少一个 `a`——
两条都是「漏一个键」，不是切分不认音节、也不是词库没索引。`素擦` 是 `suca` 的合法切分所以被解码器
当真，正写才会落到 `素材`。

## 要做（只做这一件）

1. 第一步就建 `docs/verification/b100.md` 骨架（§3/§4/§5 留空节），§1 贴上面三段实测与冷启动汇总。
2. 在解码通道里加**一条**通用的「单键缺失」回捞：只对 3–16 键的输入，从候选中找回
   删掉一个键后能整串解出的目标词；必须按同一串缓存、每条输入最多解一次，
   冷启动（学习关着、`ranked_` 为空）也要生效——这两条正是用户第一天遇到的路径。
3. 顺手确认它不会把 `素擦` 这类「合法切分」的第 0 条挤掉：新目标只许**末尾追加**或插到第 3 名之后。

## 硬不变量（先跑成红再改）

- `--retype-unlocated` 的 `located` 42 → ≥48，`target_missing` 只许降不许升。
- `savable` ≥ 开局实测值（本次 42）、`savable_top3` ≥ 开局实测值（本次 18，b99 若已抬高以实测为准）。
- 合法全拼候选表不动：`shi`/`yig`/`zhongguo`/`nihao`/`sucai`/`quanju` 六个串的 `--keys | md5sum`
  与 `origin/main` 逐字节相同。
- 只许删**一个**键的回捞；两键以上、换字母（typo）不在本单范围，别顺手扩。
- `session --cases tests/session/cases.tsv` 必须 38/38。
- full / holdout 两份 `--report` 用 `--report-diff` 逐行比：`moved_out_of_top3=0`，
  `full_rank==0` 与 `0<=full_rank<=2` 绝对条数不比开局少，`avg_rank` 不升高
  （权重目录用仓库里的 `build/m9-weights`）。
- 冷启动下 `--keys` 的 `correction=false` 可以变，但第 1、2 条的既有候选顺序不许换。

## 判据

| 判据 | 门槛 |
| --- | --- |
| `--keys suca`（冷数据根） | `素材` 出现在前 10 |
| `--keys qunju`（冷数据根） | `全局` 出现在前 10 |
| 前 5 | 两条里至少一条 `rank<=4` |
| `--global-lookup` | 复现插件会话条件下两条仍在 `rank<=9` |
| `located` | 42 → ≥48 |
| `savable` / `savable_top3` | 不低于开局实测值 |
| 合法全拼 md5 | 6 个串逐字节相同 |
| session | 38/38 |
| `--report-diff` | full/holdout `moved_out_of_top3=0`，绝对条数不减，`avg_rank` 不升高 |
| p99 | `--repeat 3` 贴三轮原始行 + 同窗口 `origin/main` 对照；本机 main 自身常在 9–10 ms `gate=0`，达不到就照实写「不达标」并给两侧数字 |
| VERSION | 开工时现读 `cat VERSION`，第三位 +1（不要抄本单写的数） |
| 构建 | `./scripts/build.sh` 退出 0；`./scripts/build.sh --deb` 出包 |

## 不许

- 不把 `suca`/`qunju`/`素材`/`全局` 或任何具体键串、汉字写进特判分支、typo 表、权重表。
- 不改 `tools/replay.cpp` 的 `--retype-audit` / `--retype-unlocated` 口径与输出格式；不改 `tests/` 期望、`.github/`、`build/m9-weights/`。
- 不用仓库外一次性脚本、不用 `/tmp` python 分析日志；判因只用 `./build/huixin-probe`、`./build/huixin-replay`。
- 不按 `after` 反查日志凑名次；不顺手改召回、标点与 UI。
- 不做无门控的 16 变体全量试解（每条提交都跑会拖垮 p99）；必须按串缓存。
- 前 3 次 Bash 内写出 `docs/verification/b100.md` 骨架，第 10 次工具调用前必须改过 `src/core/`。

## 交付物

- `docs/verification/b100.md`：§2 判因（suca/qunju 各一行，贴 `--keys` 与 `--dict-lookup` 原始行）、
  §3 改动前后 `--keys` 原始输出、`located` 两行、6 个串 md5、session 与 `--report-diff` 原始行、p99 三轮、
  §4 结论表、§5 代价（每条输入多解几次、p99 变化）。
- `VERSION` 第三位 +1。PR 正文 `Refs #527`（不带关闭关键字）。
